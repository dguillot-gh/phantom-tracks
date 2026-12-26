#include <cassert>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "../remaster/sandbox/SandboxSession.h"
#include "../remaster/theater/CutsceneDialogueDriver.h"
#include "../remaster/theater/CutsceneManifest.h"
#include "../remaster/theater/TheaterPlaybackController.h"
#include "../remaster/theater/TheaterUiModel.h"
#include "../remaster/theater/TheaterUnlockTracker.h"

namespace fs = std::filesystem;
using namespace ntr::remaster;

namespace {

class MockSaveHost : public sandbox::ISaveIsolationHost {
public:
    bool detach_real_sram() override {
        detached = true;
        detach_calls++;
        return true;
    }
    bool mount_ephemeral_sram(const std::vector<uint8_t>& initial_bytes,
                              bool is_snapshot) override {
        mounted_ephemeral = true;
        mounted_snapshot = is_snapshot;
        ephemeral_bytes = initial_bytes;
        return true;
    }
    bool restore_real_sram() override {
        detached = false;
        mounted_ephemeral = false;
        restore_calls++;
        return true;
    }
    bool is_ra_hardcore_enabled() const override { return ra_hardcore; }
    void set_ra_hardcore_enabled(bool enabled) override { ra_hardcore = enabled; }

    bool detached = false;
    bool mounted_ephemeral = false;
    bool mounted_snapshot = false;
    bool ra_hardcore = true;
    int detach_calls = 0;
    int restore_calls = 0;
    std::vector<uint8_t> ephemeral_bytes;
};

class MockAdapter : public hooks::IGameStateAdapter {
public:
    explicit MockAdapter(hooks::GameId id = hooks::GameId::PhantomHourglass) : id_(id) {}

    hooks::GameId game_id() const override { return id_; }

    bool RequestSceneWarp(const hooks::WarpRequest& request) override {
        last_warp = request;
        warp_calls++;
        probe.course_id = request.course_id;
        probe.map_id = request.map_id;
        return true;
    }
    bool SetFlag(uint32_t flag_id, bool value) override {
        flags[flag_id] = value;
        return true;
    }
    bool ReadFlag(uint32_t flag_id) const override {
        auto it = flags.find(flag_id);
        return it != flags.end() ? it->second : false;
    }
    bool SetInventory(const hooks::InventoryPatch& patch) override {
        inventory.push_back(patch);
        return true;
    }
    hooks::DialogueSnapshot ReadDialogue() const override { return dialogue; }
    bool SelectDialogueChoice(int32_t choice_index) override {
        if (!allow_native_dialogue) return false;
        selected_choices.push_back(choice_index);
        return true;
    }
    bool AdvanceDialogue() override {
        if (!allow_native_dialogue) return false;
        advance_calls++;
        return true;
    }
    hooks::CutsceneProbe ProbeCutscene() const override { return probe; }

    hooks::GameId id_;
    hooks::WarpRequest last_warp{};
    int warp_calls = 0;
    std::map<uint32_t, bool> flags;
    std::vector<hooks::InventoryPatch> inventory;
    hooks::DialogueSnapshot dialogue{};
    hooks::CutsceneProbe probe{};
    bool allow_native_dialogue = true;
    std::vector<int32_t> selected_choices;
    int advance_calls = 0;
};

class MockPulseFallback : public hooks::IInputPulseFallback {
public:
    void pulse_confirm() override { confirm_pulses++; }
    void pulse_choice_index(int32_t choice_index, int32_t choice_count) override {
        pulsed_choices.push_back({choice_index, choice_count});
    }
    int confirm_pulses = 0;
    std::vector<std::pair<int32_t, int32_t>> pulsed_choices;
};

class MockProfileHost : public theater::ICinematicProfileHost {
public:
    sandbox::SettingsSnapshot apply_profile(const theater::CinematicProfile& profile) override {
        applied_count++;
        last_profile = profile;
        active = true;
        return sandbox::SettingsSnapshot{[this]() {
            restored_count++;
            active = false;
        }};
    }
    int applied_count = 0;
    int restored_count = 0;
    bool active = false;
    theater::CinematicProfile last_profile{};
};

void write_bytes(const fs::path& path, const std::string& content) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
}

void test_sandbox_isolation_and_crash_recovery() {
    const fs::path dir = fs::temp_directory_path() / "pt_test_sandbox_isolation";
    std::error_code ec;
    fs::remove_all(dir, ec);
    const fs::path real_sav = dir / "player.sav";
    const fs::path marker = dir / "sandbox.dirty";
    const fs::path snap = dir / "boss.ptsnap";

    write_bytes(real_sav, "REAL-PLAYER-SRAM-DATA-12345");
    write_bytes(snap, "SNAPSHOT-PAYLOAD");

    MockSaveHost save_host;
    MockAdapter adapter;
    bool settings_restored = false;

    // Setup outside sandbox must fail.
    {
        sandbox::SandboxSession s;
        std::string err;
        assert(!s.ExecuteSetup(adapter, {11, 0, 0, 0}, {}, {}, &err));
        assert(adapter.warp_calls == 0);
    }

    // Enter, setup, verify RA suppressed, verify RAII exit restores everything cleanly.
    {
        sandbox::SandboxSession s;
        sandbox::SandboxConfig cfg;
        cfg.mode = sandbox::SandboxSramMode::CuratedSnapshot;
        cfg.real_sram_path = real_sav;
        cfg.dirty_marker_path = marker;
        cfg.snapshot_path = snap;
        cfg.session_label = "unit_test";

        std::string err;
        assert(s.EnterSandbox(cfg, save_host, &err));
        assert(s.active());
        assert(save_host.detached);
        assert(save_host.mounted_ephemeral);
        assert(save_host.mounted_snapshot);
        assert(save_host.ephemeral_bytes.size() == 16);
        assert(!save_host.ra_hardcore);
        assert(fs::exists(marker));

        s.attach_settings_snapshot({[&settings_restored]() { settings_restored = true; }});

        assert(s.ExecuteSetup(adapter,
                              {52, 0, 0, 2},
                              {{1001, true}},
                              {{7, 1, true}},
                              &err));
        assert(adapter.warp_calls == 1);
        assert(adapter.last_warp.course_id == 52);
        assert(adapter.ReadFlag(1001));
        assert(adapter.inventory.size() == 1);
    }

    assert(!save_host.detached);
    assert(!save_host.mounted_ephemeral);
    assert(save_host.ra_hardcore);
    assert(settings_restored);
    assert(!fs::exists(marker));

    // Crash recovery: simulate leftover dirty marker after a force-close.
    {
        sandbox::SandboxConfig cfg;
        cfg.real_sram_path = real_sav;
        cfg.dirty_marker_path = marker;
        cfg.restore_on_destroy = false;
        sandbox::SandboxSession crashed;
        assert(crashed.EnterSandbox(cfg, save_host));
        assert(fs::exists(marker));
    }
    assert(fs::exists(marker));
    std::string report;
    assert(sandbox::SandboxSession::RecoverIfDirty(marker, real_sav, &report));
    assert(!fs::exists(marker));
    assert(report.find("intact") != std::string::npos);

    // Real SRAM file bytes must be completely unchanged.
    std::ifstream in(real_sav, std::ios::binary);
    std::string final_sav((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    assert(final_sav == "REAL-PLAYER-SRAM-DATA-12345");

    fs::remove_all(dir, ec);
}

void test_manifests_and_unlock_tracker() {
    const fs::path ph_path = "data/theater/ph_cutscenes.json";
    const fs::path st_path = "data/theater/st_cutscenes.json";

    theater::CutsceneManifest ph, st;
    std::string err;
    assert(theater::load_cutscene_manifest_file(ph_path, ph, &err));
    assert(theater::load_cutscene_manifest_file(st_path, st, &err));

    std::vector<std::string> errors;
    assert(theater::validate_cutscene_manifest(ph, errors));
    assert(theater::validate_cutscene_manifest(st, errors));
    assert(ph.chapters().size() >= 4);
    assert(st.chapters().size() >= 4);

    // Duplicate IDs must fail validation.
    theater::CutsceneManifest bad = ph;
    bad.cutscenes.push_back(bad.cutscenes.front());
    assert(!theater::validate_cutscene_manifest(bad, errors));
    assert(!errors.empty());

    // Unlock tracker defaults to unlock_all = false and hides spoiler titles.
    theater::TheaterUnlockTracker tracker;
    assert(!tracker.unlock_all());
    const auto* ending = ph.find_by_id("ph_ending_credits");
    assert(ending != nullptr);
    assert(!tracker.is_unlocked(ending->id));
    assert(tracker.display_title(*ending).find("???") != std::string::npos);

    // Passive observer unlocks when flag becomes true and caches unchanged frames.
    MockAdapter adapter(hooks::GameId::PhantomHourglass);
    adapter.SetFlag(1001, true);
    hooks::CutsceneProbe probe{};
    probe.course_id = 52;
    probe.cutscene_id = 1;
    assert(tracker.observe(probe, ph, adapter));
    assert(tracker.is_unlocked("ph_intro_opening"));
    assert(!tracker.observe(probe, ph, adapter));  // cached no-op

    // JSON persistence roundtrip.
    const std::string saved = tracker.to_json();
    theater::TheaterUnlockTracker reloaded;
    assert(reloaded.from_json(saved));
    assert(reloaded.is_unlocked("ph_intro_opening"));
    assert(!reloaded.unlock_all());

    reloaded.set_unlock_all(true);
    assert(reloaded.is_unlocked(ending->id));
    assert(reloaded.display_title(*ending) == ending->title);
}

void test_dialogue_driver_state_machine() {
    MockAdapter adapter;
    MockPulseFallback fallback;
    theater::CutsceneDialogueDriver driver;
    theater::DialogueScript script;
    script.choices = {1, 0};

    driver.reset(script);
    driver.set_speed(theater::AutoDialogueSpeed::Normal);

    // Text still printing -> never advances.
    adapter.dialogue = {hooks::DialogueBoxState::Printing, 40, 0, 0};
    auto r = driver.tick(5000, adapter, &fallback);
    assert(!r.advanced_dialogue);
    assert(driver.state() == theater::DriverState::WaitingForTextFinish);

    // Text finished (10 chars, Normal = 900 + 10*40 = 1300 ms).
    adapter.dialogue = {hooks::DialogueBoxState::WaitingForAdvance, 10, 0, 0};
    r = driver.tick(100, adapter, &fallback);  // enters ReadingDelay
    assert(!r.advanced_dialogue);
    assert(driver.target_delay_ms() == 1300);

    r = driver.tick(1299, adapter, &fallback);
    assert(!r.advanced_dialogue);
    r = driver.tick(1, adapter, &fallback);
    assert(r.advanced_dialogue);
    assert(!r.used_fallback_pulse);
    assert(adapter.advance_calls == 1);

    // Choice menu active -> injects canonical choice 1 via native hook.
    adapter.dialogue = {hooks::DialogueBoxState::ChoiceMenuActive, 0, 3, 0};
    r = driver.tick(0, adapter, &fallback);
    assert(!r.selected_choice);
    r = driver.tick(600, adapter, &fallback);
    assert(r.selected_choice);
    assert(r.choice_index == 1);
    assert(adapter.selected_choices.size() == 1);
    assert(adapter.selected_choices[0] == 1);

    // Fallback pulse when native hook returns false.
    adapter.allow_native_dialogue = false;
    driver.set_speed(theater::AutoDialogueSpeed::Instant);
    r = driver.tick(0, adapter, &fallback);  // enter ChoiceDelay (0 ms)
    assert(r.selected_choice);
    assert(r.used_fallback_pulse);
    assert(r.choice_index == 0);
    assert(fallback.confirm_pulses == 1);
    assert(fallback.pulsed_choices.size() == 1);

    // Manual override pauses automation cleanly until resumed.
    driver.notify_user_input(true);
    assert(driver.manual_override());
    adapter.dialogue = {hooks::DialogueBoxState::WaitingForAdvance, 5, 0, 0};
    r = driver.tick(5000, adapter, &fallback);
    assert(!r.advanced_dialogue);
    driver.resume_auto();
    assert(!driver.manual_override());
}

void test_playback_controller_movie_mode_and_ui_model() {
    theater::CutsceneManifest ph;
    std::string err;
    assert(theater::load_cutscene_manifest_file("data/theater/ph_cutscenes.json", ph, &err));

    theater::TheaterUnlockTracker tracker;
    tracker.unlock("ph_intro_opening");
    tracker.unlock("ph_intro_mercay_arrival");

    MockSaveHost save_host;
    MockAdapter adapter(hooks::GameId::PhantomHourglass);
    MockProfileHost profile_host;
    theater::TheaterPlaybackController ctrl;

    // UI model before playback.
    const auto browser = theater::build_theater_browser_state(
        ph, tracker, 0, true, theater::AutoDialogueSpeed::Normal, save_host.ra_hardcore);
    assert(browser.movie_mode_available);
    assert(browser.ra_hardcore_active_warning);
    assert(browser.unlocked_total == 2);

    // Start Movie Mode over the 2 unlocked cutscenes.
    sandbox::SandboxConfig cfg;
    assert(ctrl.start_movie_mode(ph, tracker, cfg, save_host, adapter, &profile_host, &err));
    assert(ctrl.movie_mode());
    assert(ctrl.state() == theater::PlaybackState::Playing);
    assert(profile_host.active);
    assert(!save_host.ra_hardcore);

    const auto overlay = theater::build_theater_overlay_state(ctrl, !save_host.ra_hardcore);
    assert(overlay.visible);
    assert(overlay.playlist_badge == "1 / 2");
    assert(overlay.ra_hardcore_suppressed);

    // End condition for entry 0 (CUTSCENE_FLAG_CLEAR).
    adapter.probe = {true, 52, 0, 1, 1001, true, false};
    auto tick = ctrl.tick(16, adapter, nullptr, &save_host, &profile_host);
    assert(!tick.entered_next_cutscene);

    adapter.probe.end_flag_set = false;
    adapter.probe.in_cutscene = false;
    tick = ctrl.tick(16, adapter, nullptr, &save_host, &profile_host);
    assert(ctrl.state() == theater::PlaybackState::FadingOut);

    tick = ctrl.tick(theater::TheaterPlaybackController::kFadeOutDurationMs,
                     adapter, nullptr, &save_host, &profile_host);
    assert(tick.entered_next_cutscene);
    assert(ctrl.playlist_index() == 1);

    // Skip final cutscene -> fades out and exits cleanly, restoring profile & RA hardcore.
    ctrl.skip_current();
    tick = ctrl.tick(theater::TheaterPlaybackController::kFadeOutDurationMs,
                     adapter, nullptr, &save_host, &profile_host);
    assert(tick.exited_to_menu);
    assert(ctrl.state() == theater::PlaybackState::Menu);
    assert(!profile_host.active);
    assert(save_host.ra_hardcore);
}

}  // namespace

int main() {
    test_sandbox_isolation_and_crash_recovery();
    test_manifests_and_unlock_tracker();
    test_dialogue_driver_state_machine();
    test_playback_controller_movie_mode_and_ui_model();
    std::printf("test_sandbox_theater: all tests passed\n");
    return 0;
}
