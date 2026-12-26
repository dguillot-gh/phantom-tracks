#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "SandboxSession.h"
#include "CutsceneDialogueDriver.h"
#include "CutsceneManifest.h"
#include "TheaterPlaybackController.h"
#include "TheaterUiModel.h"
#include "TheaterUnlockTracker.h"
#include "sandbox_save_host.hpp"

namespace fs = std::filesystem;
using namespace ntr::remaster;

static int g_failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            g_failures++;                                                                 \
        }                                                                                 \
    } while (0)

namespace {

fs::path make_unique_temp_dir(const char* prefix) {
    const auto stamp = static_cast<unsigned long long>(
        std::chrono::steady_clock::now().time_since_epoch().count());
    return fs::temp_directory_path() / (std::string(prefix) + "_" + std::to_string(stamp));
}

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
        mount_calls++;
        ephemeral_bytes = initial_bytes;
        return true;
    }
    bool restore_real_sram() override {
        if (fail_restore) return false;
        detached = false;
        mounted_ephemeral = false;
        restore_calls++;
        return true;
    }
    bool is_ra_hardcore_enabled() const override { return ra_hardcore; }
    void set_ra_hardcore_enabled(bool enabled) override {
        if (ra_hardcore != enabled) ra_toggle_count++;
        ra_hardcore = enabled;
    }

    bool detached = false;
    bool mounted_ephemeral = false;
    bool mounted_snapshot = false;
    bool fail_restore = false;
    bool ra_hardcore = true;
    int detach_calls = 0;
    int mount_calls = 0;
    int restore_calls = 0;
    int ra_toggle_count = 0;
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

void write_bytes(const fs::path& path, const std::vector<uint8_t>& content) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(content.data()),
              static_cast<std::streamsize>(content.size()));
}

void write_string(const fs::path& path, const std::string& content) {
    write_bytes(path, std::vector<uint8_t>(content.begin(), content.end()));
}

void test_ptsnap_compression_and_validation() {
    std::vector<uint8_t> raw(4096, 0x00);
    for (size_t i = 0; i < 64; i++) raw[i] = static_cast<uint8_t>(i);
    for (size_t i = 1000; i < 1200; i++) raw[i] = 0xAA;

    const std::vector<uint8_t> encoded = sandbox::encode_ptsnap(raw, true);
    CHECK(sandbox::is_ptsnap_container(encoded));
    CHECK(encoded.size() < raw.size());  // actually compressed

    std::vector<uint8_t> decoded;
    std::string err;
    CHECK(sandbox::decode_ptsnap(encoded, decoded, &err));
    CHECK(decoded == raw);

    // Corrupted payload must fail checksum validation.
    std::vector<uint8_t> corrupt = encoded;
    corrupt.back() ^= 0x55;
    CHECK(!sandbox::decode_ptsnap(corrupt, decoded, &err));
}

void test_sandbox_isolation_failure_safety_and_savesink_bridge() {
    const fs::path dir = make_unique_temp_dir("pt_test_sandbox_iso");
    std::error_code ec;
    fs::remove_all(dir, ec);
    const fs::path real_sav = dir / "player.sav";
    const fs::path sandbox_sav = dir / "sandbox.sav";
    const fs::path marker = dir / "sandbox.dirty";
    const fs::path snap = dir / "boss.ptsnap";

    write_string(real_sav, "REAL-PLAYER-SRAM-DATA-12345");
    const std::vector<uint8_t> snap_raw(1024, 0x42);
    write_bytes(snap, sandbox::encode_ptsnap(snap_raw, true));

    MockSaveHost save_host;
    MockAdapter adapter;
    bool settings_restored = false;

    // Setup outside sandbox must fail.
    {
        sandbox::SandboxSession s;
        std::string err;
        CHECK(!s.ExecuteSetup(adapter, {11, 0, 0, 0}, {}, {}, &err));
        CHECK(adapter.warp_calls == 0);
    }

    // Enter with compressed .ptsnap, verify RA suppressed, verify RAII exit restores cleanly.
    {
        sandbox::SandboxSession s;
        sandbox::SandboxConfig cfg;
        cfg.mode = sandbox::SandboxSramMode::CuratedSnapshot;
        cfg.real_sram_path = real_sav;
        cfg.dirty_marker_path = marker;
        cfg.snapshot_path = snap;
        // Include hostile substrings to verify line-anchored dirty-marker parser.
        cfg.session_label = "theater exists=0 size=999 hash=0";

        std::string err;
        CHECK(s.EnterSandbox(cfg, save_host, &err));
        CHECK(s.active());
        CHECK(save_host.detached);
        CHECK(save_host.mounted_ephemeral);
        CHECK(save_host.mounted_snapshot);
        CHECK(save_host.ephemeral_bytes == snap_raw);
        CHECK(!save_host.ra_hardcore);
        CHECK(fs::exists(marker));

        s.attach_settings_snapshot({[&settings_restored]() { settings_restored = true; }});
        CHECK(s.ExecuteSetup(adapter, {52, 0, 0, 2}, {{1001, true}}, {{7, 1, true}}, &err));
        CHECK(adapter.warp_calls == 1);
        CHECK(adapter.ReadFlag(1001));
    }

    CHECK(!save_host.detached);
    CHECK(!save_host.mounted_ephemeral);
    CHECK(save_host.ra_hardcore);
    CHECK(settings_restored);
    CHECK(!fs::exists(marker));

    // Failed restore must NEVER re-enable RA Hardcore or drop the dirty marker.
    {
        sandbox::SandboxSession s;
        sandbox::SandboxConfig cfg;
        cfg.real_sram_path = real_sav;
        cfg.dirty_marker_path = marker;
        cfg.restore_on_destroy = false;
        CHECK(s.EnterSandbox(cfg, save_host));
        CHECK(!save_host.ra_hardcore);

        save_host.fail_restore = true;
        std::string err;
        CHECK(!s.ExitSandbox(&err));
        CHECK(s.active());
        CHECK(!save_host.ra_hardcore);  // must remain suppressed!
        CHECK(fs::exists(marker));

        save_host.fail_restore = false;
        CHECK(s.ExitSandbox(&err));
        CHECK(!s.active());
        CHECK(save_host.ra_hardcore);
        CHECK(!fs::exists(marker));
    }

    // Crash recovery with hostile session_label in dirty marker.
    {
        sandbox::SandboxConfig cfg;
        cfg.real_sram_path = real_sav;
        cfg.dirty_marker_path = marker;
        cfg.restore_on_destroy = false;
        cfg.session_label = "crash size=1 hash=2 exists=0";
        sandbox::SandboxSession crashed;
        CHECK(crashed.EnterSandbox(cfg, save_host));
        CHECK(fs::exists(marker));
    }
    std::string report;
    CHECK(sandbox::SandboxSession::RecoverIfDirty(marker, real_sav, &report));
    CHECK(!fs::exists(marker));
    CHECK(report.find("intact") != std::string::npos);

    // Real ntr::SaveSink + SaveSinkIsolationHost integration.
    {
        ntr::SaveSink sink(real_sav, sandbox_sav, false,
                           [](const fs::path& file, const std::vector<uint8_t>& bytes) {
                               write_bytes(file, bytes);
                               return true;
                           });
        std::atomic<bool> sandboxed_flag{false};
        std::atomic<bool> ra_hardcore{true};
        ntr::SaveSinkIsolationHost bridge(sink, sandboxed_flag, ra_hardcore);

        sandbox::SandboxSession s;
        sandbox::SandboxConfig cfg;
        cfg.real_sram_path = real_sav;
        cfg.dirty_marker_path = marker;
        CHECK(s.EnterSandbox(cfg, bridge));
        CHECK(sink.sandboxed());
        CHECK(sandboxed_flag.load());
        CHECK(!ra_hardcore.load());

        // Guest saves during sandbox must hit sandbox.sav only.
        CHECK(sink.write({'S', 'A', 'N', 'D', 'B', 'O', 'X'}, false));
        CHECK(fs::exists(sandbox_sav));
        CHECK(s.ExitSandbox());
        CHECK(!sink.sandboxed());
        CHECK(!sandboxed_flag.load());
        CHECK(ra_hardcore.load());
    }

    std::ifstream in(real_sav, std::ios::binary);
    std::string final_sav((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    CHECK(final_sav == "REAL-PLAYER-SRAM-DATA-12345");

    fs::remove_all(dir, ec);
}

void test_manifests_and_unlock_tracker() {
    theater::CutsceneManifest ph, st;
    std::string err;
    CHECK(theater::load_cutscene_manifest_file("data/theater/ph_cutscenes.json", ph, &err));
    CHECK(theater::load_cutscene_manifest_file("data/theater/st_cutscenes.json", st, &err));

    std::vector<std::string> errors;
    CHECK(theater::validate_cutscene_manifest(ph, errors));
    CHECK(theater::validate_cutscene_manifest(st, errors));
    CHECK(ph.chapters().size() >= 4);
    CHECK(st.chapters().size() >= 4);

    // SCENE_TRANSITION with target_course_id == warp_request.course_id must be rejected.
    theater::CutsceneManifest bad_transition = ph;
    bad_transition.cutscenes[0].end_condition.type = theater::EndConditionType::SceneTransition;
    bad_transition.cutscenes[0].end_condition.target_course_id =
        bad_transition.cutscenes[0].warp_request.course_id;
    CHECK(!theater::validate_cutscene_manifest(bad_transition, errors));
    CHECK(!errors.empty());

    // Unicode \uXXXX escape parsing in manifests.
    theater::CutsceneManifest uni;
    const std::string uni_json =
        "{\"schema_version\":1,\"game\":\"ph\",\"cutscenes\":[{"
        "\"id\":\"u1\",\"game\":\"ph\",\"title\":\"Caf\\u00e9\",\"chapter\":\"Intro\","
        "\"spoiler_tier\":0,\"unlock_flag\":1,\"playback_mode\":\"NATIVE_WARP_FLAG\","
        "\"warp_request\":{\"course_id\":11},\"end_condition\":{\"type\":\"PLAYER_CONTROL\"}}]}";
    CHECK(theater::load_cutscene_manifest_json(uni_json, uni, &err));
    CHECK(uni.cutscenes.size() == 1 && uni.cutscenes[0].title == "Caf\xC3\xA9");

    // Unlock tracker defaults & strict JSON rejection (preserves state on invalid input).
    theater::TheaterUnlockTracker tracker;
    CHECK(!tracker.unlock_all());
    const auto* ending = ph.find_by_id("ph_ending_credits");
    CHECK(ending != nullptr);
    CHECK(!tracker.is_unlocked(ending->id));
    CHECK(tracker.display_title(*ending).find("???") != std::string::npos);

    MockAdapter adapter(hooks::GameId::PhantomHourglass);
    adapter.SetFlag(1001, true);
    hooks::CutsceneProbe probe{};
    probe.course_id = 52;
    probe.cutscene_id = 1;
    CHECK(tracker.observe(probe, ph, adapter));
    CHECK(tracker.is_unlocked("ph_intro_opening"));
    CHECK(!tracker.observe(probe, ph, adapter));  // cached no-op

    // Corrupt JSON must fail and NOT wipe existing unlocks.
    CHECK(!tracker.from_json("not valid json at all", &err));
    CHECK(tracker.is_unlocked("ph_intro_opening"));
    CHECK(tracker.unlocked_count() == 1);

    const std::string saved = tracker.to_json();
    theater::TheaterUnlockTracker reloaded;
    CHECK(reloaded.from_json(saved, &err));
    CHECK(reloaded.is_unlocked("ph_intro_opening"));
    CHECK(!reloaded.unlock_all());

    reloaded.set_unlock_all(true);
    CHECK(reloaded.is_unlocked(ending->id));
    CHECK(reloaded.display_title(*ending) == ending->title);
}

void test_dialogue_driver_state_machine() {
    MockAdapter adapter;
    MockPulseFallback fallback;
    theater::CutsceneDialogueDriver driver;
    theater::DialogueScript script;
    script.choices = {1, 0};

    driver.reset(script);
    driver.set_speed(theater::AutoDialogueSpeed::Normal);

    // Printing -> never advances.
    adapter.dialogue = {hooks::DialogueBoxState::Printing, 40, 0, 0};
    auto r = driver.tick(5000, adapter, &fallback);
    CHECK(!r.advanced_dialogue);
    CHECK(driver.state() == theater::DriverState::WaitingForTextFinish);

    // Finished (10 chars, Normal = 900 + 10*40 = 1300 ms).
    adapter.dialogue = {hooks::DialogueBoxState::WaitingForAdvance, 10, 0, 0};
    r = driver.tick(100, adapter, &fallback);
    CHECK(!r.advanced_dialogue);
    CHECK(driver.target_delay_ms() == 1300);

    r = driver.tick(1299, adapter, &fallback);
    CHECK(!r.advanced_dialogue);
    r = driver.tick(1, adapter, &fallback);
    CHECK(r.advanced_dialogue);
    CHECK(adapter.advance_calls == 1);
    CHECK(driver.state() == theater::DriverState::AwaitingBoxDismiss);

    // Multi-frame dismissal: same box still on screen must NOT double-advance even in Instant mode!
    driver.set_speed(theater::AutoDialogueSpeed::Instant);
    r = driver.tick(16, adapter, &fallback);
    CHECK(!r.advanced_dialogue);
    CHECK(adapter.advance_calls == 1);

    // Once game transitions to Inactive, driver becomes Idle again.
    adapter.dialogue = {hooks::DialogueBoxState::Inactive, 0, 0, 0};
    r = driver.tick(16, adapter, &fallback);
    CHECK(driver.state() == theater::DriverState::Idle);

    // Failing choice injection with no fallback must NOT burn choice_cursor!
    adapter.allow_native_dialogue = false;
    adapter.dialogue = {hooks::DialogueBoxState::ChoiceMenuActive, 0, 3, 0};
    r = driver.tick(0, adapter, nullptr);
    CHECK(!r.selected_choice);
    CHECK(driver.choice_cursor() == 0);

    // With native enabled, choice 1 is selected and cursor advances to 1.
    adapter.allow_native_dialogue = true;
    r = driver.tick(0, adapter, &fallback);
    CHECK(r.selected_choice);
    CHECK(r.choice_index == 1);
    CHECK(driver.choice_cursor() == 1);

    // Dismiss choice menu, then test fallback pulse for choice 0.
    adapter.dialogue = {hooks::DialogueBoxState::Inactive, 0, 0, 0};
    driver.tick(16, adapter, &fallback);
    adapter.allow_native_dialogue = false;
    adapter.dialogue = {hooks::DialogueBoxState::ChoiceMenuActive, 0, 2, 0};
    r = driver.tick(0, adapter, &fallback);
    CHECK(r.selected_choice && r.used_fallback_pulse && r.choice_index == 0);
    CHECK(driver.choice_cursor() == 2);

    // Immediate user tap (take_manual_control=false) advances waiting dialogue without leaving auto mode.
    adapter.allow_native_dialogue = true;
    adapter.dialogue = {hooks::DialogueBoxState::WaitingForAdvance, 25, 0, 0};
    const int before_adv = adapter.advance_calls;
    CHECK(driver.notify_user_input(false, &adapter, &fallback));
    CHECK(adapter.advance_calls == before_adv + 1);
    CHECK(!driver.manual_override());

    // Manual override pauses automation cleanly until resumed.
    driver.notify_user_input(true);
    CHECK(driver.manual_override());
    adapter.dialogue = {hooks::DialogueBoxState::WaitingForAdvance, 5, 0, 0};
    r = driver.tick(5000, adapter, &fallback);
    CHECK(!r.advanced_dialogue);
    driver.resume_auto();
    CHECK(!driver.manual_override());
}

void test_playback_controller_movie_mode_no_flap() {
    theater::CutsceneManifest ph;
    std::string err;
    CHECK(theater::load_cutscene_manifest_file("data/theater/ph_cutscenes.json", ph, &err));

    theater::TheaterUnlockTracker tracker;
    tracker.unlock("ph_intro_opening");
    tracker.unlock("ph_intro_mercay_arrival");

    MockSaveHost save_host;
    MockAdapter adapter(hooks::GameId::PhantomHourglass);
    MockProfileHost profile_host;
    theater::TheaterPlaybackController ctrl;

    const auto browser = theater::build_theater_browser_state(
        ph, tracker, 0, true, theater::AutoDialogueSpeed::Normal, save_host.ra_hardcore);
    CHECK(browser.movie_mode_available);
    CHECK(browser.ra_hardcore_active_warning);
    CHECK(browser.unlocked_total == 2);

    sandbox::SandboxConfig cfg;
    CHECK(ctrl.start_movie_mode(ph, tracker, cfg, save_host, adapter, &profile_host, &err));
    CHECK(ctrl.movie_mode());
    CHECK(ctrl.state() == theater::PlaybackState::Playing);
    CHECK(!ctrl.is_emulation_paused());
    CHECK(profile_host.active);
    CHECK(!save_host.ra_hardcore);
    CHECK(save_host.detach_calls == 1);
    CHECK(save_host.ra_toggle_count == 1);

    ctrl.toggle_pause();
    CHECK(ctrl.is_emulation_paused());
    ctrl.toggle_pause();
    CHECK(!ctrl.is_emulation_paused());

    // End condition for entry 0 (CUTSCENE_FLAG_CLEAR on flag 1001) checked via adapter.ReadFlag!
    adapter.SetFlag(1001, true);
    adapter.probe = {true, 52, 0, 1, 0, false, false};
    auto tick = ctrl.tick(16, adapter);  // note: no save_host re-passed!
    CHECK(!tick.entered_next_cutscene);

    adapter.SetFlag(1001, false);
    adapter.probe.in_cutscene = false;
    tick = ctrl.tick(16, adapter);
    CHECK(ctrl.state() == theater::PlaybackState::FadingOut);

    tick = ctrl.tick(theater::TheaterPlaybackController::kFadeOutDurationMs, adapter);
    CHECK(tick.entered_next_cutscene);
    CHECK(ctrl.playlist_index() == 1);
    // Crucial: Movie Mode stayed in the SAME sandbox — zero SRAM restore/detach or RA flap!
    CHECK(save_host.detach_calls == 1);
    CHECK(save_host.restore_calls == 0);
    CHECK(save_host.mount_calls == 2);
    CHECK(save_host.ra_toggle_count == 1);
    CHECK(!save_host.ra_hardcore);

    // Skip final cutscene -> fades out and exits cleanly, restoring profile & RA hardcore once.
    ctrl.skip_current();
    tick = ctrl.tick(theater::TheaterPlaybackController::kFadeOutDurationMs, adapter);
    CHECK(tick.exited_to_menu);
    CHECK(ctrl.state() == theater::PlaybackState::Menu);
    CHECK(!profile_host.active);
    CHECK(save_host.restore_calls == 1);
    CHECK(save_host.ra_hardcore);
    CHECK(save_host.ra_toggle_count == 2);
}

}  // namespace

int main() {
    test_ptsnap_compression_and_validation();
    test_sandbox_isolation_failure_safety_and_savesink_bridge();
    test_manifests_and_unlock_tracker();
    test_dialogue_driver_state_machine();
    test_playback_controller_movie_mode_no_flap();
    if (g_failures == 0) {
        std::printf("test_sandbox_theater: all tests passed\n");
    } else {
        std::fprintf(stderr, "test_sandbox_theater: %d check(s) failed\n", g_failures);
    }
    return g_failures == 0 ? 0 : 1;
}
