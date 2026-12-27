#undef NDEBUG  // (a Release test must still run the assertions)
// Comprehensive unit tests for Boss Rush Mode:
// manifests, loadout injection, victory/death detectors, IGT timer/splits, record storage, and mock gauntlet.
#include <cassert>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

#include "boss_detectors.hpp"
#include "boss_loadout_injector.hpp"
#include "boss_manifest.hpp"
#include "boss_rush_entry.hpp"
#include "boss_rush_hud.hpp"
#include "boss_rush_menu.hpp"
#include "boss_rush_session.hpp"
#include "boss_rush_timer.hpp"

using namespace ntr::remaster::boss_rush;

namespace {

class MockAdapter : public IGameStateAdapter {
public:
    explicit MockAdapter(BossGame g) : game_(g) {}
    BossGame game() const override { return game_; }
    BossLoadoutState read_loadout() const override { return loadout; }
    void write_loadout(const BossLoadoutState& l) override { loadout = l; }
    void set_flag(const std::string& key, bool val) override { flags[key] = val; }
    bool get_flag(const std::string& key) const override {
        auto it = flags.find(key);
        return it != flags.end() && it->second;
    }
    BossFrameTelemetry sample_telemetry(const BossManifestEntry&) const override { return telemetry; }
    void apply_arena_reset(const ArenaResetState& r) override {
        reset_count++;
        last_reset = r;
    }

    BossGame game_;
    BossLoadoutState loadout;
    std::unordered_map<std::string, bool> flags;
    BossFrameTelemetry telemetry;
    int reset_count = 0;
    ArenaResetState last_reset;
};

class MockSandbox : public ISandboxSession {
public:
    bool enter_sandbox(BossGame g) override {
        active = true;
        entered_game = g;
        return true;
    }
    void exit_sandbox() override { active = false; }
    bool is_active() const override { return active; }
    void set_ra_hardcore_suppressed(bool s) override { hardcore_suppressed = s; }
    bool is_ra_hardcore_suppressed() const override { return hardcore_suppressed; }
    bool warp_to(const WarpRequest& req) override {
        last_warp = req;
        warp_count++;
        return true;
    }
    bool is_warp_complete() const override { return warp_ready; }

    bool active = false;
    bool hardcore_suppressed = false;
    bool warp_ready = true;
    int warp_count = 0;
    BossGame entered_game = BossGame::PhantomHourglass;
    WarpRequest last_warp;
};

std::filesystem::path find_repo_root() {
    std::filesystem::path p = std::filesystem::current_path();
    for (int i = 0; i < 6; ++i) {
        if (std::filesystem::exists(p / "data/boss_rush/ph_bosses.json")) return p;
        if (!p.has_parent_path()) break;
        p = p.parent_path();
    }
    return std::filesystem::current_path();
}

void test_manifests_and_schema() {
    const auto root = find_repo_root();
    BossManifest ph, st;
    std::string err;

    assert(load_boss_manifest_file(root / "data/boss_rush/ph_bosses.json", ph, err));
    assert(ph.bosses.size() == 10);
    const auto ph_val = validate_boss_manifest(ph);
    assert(ph_val.ok);

    // Check critical PH required tools.
    const auto* dongorongo = find_boss_by_id(ph, "ph_dongorongo");
    assert(dongorongo != nullptr);
    bool has_bombchus = false, has_gongoron = false;
    for (const auto& it : dongorongo->required_items) {
        if (it == "bombchus") has_bombchus = true;
        if (it == "companion_gongoron") has_gongoron = true;
    }
    assert(has_bombchus && has_gongoron);

    const auto* ship = find_boss_by_id(ph, "ph_bellum_ghost_ship");
    assert(ship != nullptr);
    assert(ship->arena_reset_state.vehicle_mode == "ship_cannon");

    assert(load_boss_manifest_file(root / "data/boss_rush/st_bosses.json", st, err));
    assert(st.bosses.size() == 7);
    const auto st_val = validate_boss_manifest(st);
    assert(st_val.ok);

    const auto* malladus = find_boss_by_id(st, "st_malladus_final");
    assert(malladus != nullptr);
    bool has_lokomo = false, has_bow_light = false, has_zelda = false, has_flute = false;
    for (const auto& it : malladus->required_items) {
        if (it == "lokomo_sword") has_lokomo = true;
        if (it == "bow_of_light") has_bow_light = true;
        if (it == "companion_phantom_zelda") has_zelda = true;
        if (it == "spirit_flute") has_flute = true;
    }
    assert(has_lokomo && has_bow_light && has_zelda && has_flute);

    // Invalid manifest rejection: empty required_items, duplicate boss_id, non-contiguous order, wrong field type.
    BossManifest bad = ph;
    bad.bosses[0].required_items.clear();
    assert(!validate_boss_manifest(bad).ok);
    bad = ph;
    bad.bosses[1].boss_id = bad.bosses[0].boss_id;
    assert(!validate_boss_manifest(bad).ok);
    bad = ph;
    bad.bosses[9].order = 99;
    assert(!validate_boss_manifest(bad).ok);
    BossManifest parsed_bad;
    assert(!parse_boss_manifest_json(
        R"({"schema_version":1,"game":"ph","bosses":[{"boss_id":"b1","name":"B","game":"ph","order":1,"recommended_hearts":4,"required_items":["sword"],"warp_request":{"scene":"s","room":"bad","entrance":0},"victory_condition":{"kind":"boss_hp_zero"},"arena_reset_state":{}}]})",
        parsed_bad, err));
    std::printf("[PASS] test_manifests_and_schema\n");
}

void test_loadout_injector_presets() {
    const auto root = find_repo_root();
    BossManifest ph;
    std::string err;
    assert(load_boss_manifest_file(root / "data/boss_rush/ph_bosses.json", ph, err));
    const auto* bellum = find_boss_by_id(ph, "ph_bellum_phase1");
    assert(bellum != nullptr);

    MockAdapter adapter(BossGame::PhantomHourglass);
    // Standard injects all missing tools and refills hearts/potion.
    auto std_cfg = BossRushConfig::for_preset(BossRushMode::FullPhGauntlet, DifficultyPreset::Standard);
    auto rep = BossLoadoutInjector::apply(adapter, *bellum, std_cfg, true);
    assert(!rep.injected_required.empty());
    assert(BossLoadoutInjector::has_all_required_items(adapter.loadout, *bellum));
    assert(adapter.loadout.max_quarter_hearts == bellum->recommended_hearts * 4);
    assert(adapter.loadout.red_potions == 1);
    assert(adapter.loadout.ammo["bow"] >= 30);
    assert(adapter.loadout.ammo["phantom_sphere"] >= 100);
    assert(adapter.get_flag("ph_intro_bellum_p1_seen"));

    // 3-Heart Hero locks to 3 hearts (12 quarter-hearts), 0 potions.
    auto hero_cfg = BossRushConfig::for_preset(BossRushMode::FullPhGauntlet, DifficultyPreset::ThreeHeartHero);
    BossLoadoutInjector::apply(adapter, *bellum, hero_cfg, false);
    assert(adapter.loadout.max_quarter_hearts == 12);
    assert(adapter.loadout.current_quarter_hearts == 12);
    assert(adapter.loadout.red_potions == 0);

    // Glass Cannon locks to 1 quarter-heart (1-hit KO) with 1.5x sword damage toggle.
    auto gc_cfg = BossRushConfig::for_preset(BossRushMode::FullPhGauntlet, DifficultyPreset::GlassCannon);
    BossLoadoutInjector::apply(adapter, *bellum, gc_cfg, true);
    assert(adapter.loadout.current_quarter_hearts == 1);
    assert(std::fabs(adapter.loadout.sword_damage_mult - 1.5f) < 0.001f);

    // Current Save Loadout with auto-supplement OFF reports missing tools and does NOT inject unowned ammo.
    MockAdapter empty_adapter(BossGame::PhantomHourglass);
    auto cur_cfg = BossRushConfig::for_preset(BossRushMode::FullPhGauntlet, DifficultyPreset::CurrentSaveLoadout);
    cur_cfg.auto_supplement_required = false;
    cur_cfg.skip_intro_cutscenes = false;
    auto missing_rep = BossLoadoutInjector::apply(empty_adapter, *bellum, cur_cfg, true);
    assert(!missing_rep.missing_required.empty());
    assert(!BossLoadoutInjector::has_all_required_items(empty_adapter.loadout, *bellum));
    assert(empty_adapter.loadout.ammo.find("bow") == empty_adapter.loadout.ammo.end());
    assert(!empty_adapter.get_flag("ph_intro_bellum_p1_seen"));
    std::printf("[PASS] test_loadout_injector_presets\n");
}

void test_timer_splits_and_persistence() {
    BossRushRecordStore store;
    const std::string key =
        BossRushRecordStore::make_category_key(BossGame::SpiritTracks, BossRushMode::FullStGauntlet,
                                               DifficultyPreset::Standard);
    BossRushTimer timer(60.0);
    timer.reset(nullptr);
    timer.set_running(false);
    timer.tick_active_frame(50);  // ignored while paused/loading
    assert(timer.total_frames() == 0);

    timer.set_running(true);
    timer.tick_active_frame(120);  // 2.00s
    auto s1 = timer.split_boss("st_stagnox");
    assert(s1.segment_frames == 120 && s1.cumulative_frames == 120 && s1.is_gold_split);
    timer.tick_active_frame(180);  // 3.00s
    auto s2 = timer.split_boss("st_fraaz");
    assert(s2.segment_frames == 180 && s2.cumulative_frames == 300);
    assert(BossRushTimer::format_igt(s2.cumulative_frames, 60.0) == "00:05.00");

    assert(store.commit_run(key, timer.total_frames(), 4, timer.splits(), true));

    // Second run: faster first split (gold, -0.50s), slower cumulative second (+1.00s).
    timer.reset(store.find(key));
    timer.set_running(true);
    timer.tick_active_frame(90);
    auto r1 = timer.split_boss("st_stagnox");
    assert(r1.is_gold_split && r1.has_pb_delta && r1.delta_vs_pb_frames == -30);
    assert(BossRushTimer::format_delta(r1.delta_vs_pb_frames, 60.0) == "-00.50");
    timer.tick_active_frame(270);
    auto r2 = timer.split_boss("st_fraaz");
    assert(!r2.is_gold_split && r2.delta_vs_pb_frames == 60);
    assert(BossRushTimer::format_delta(r2.delta_vs_pb_frames, 60.0) == "+01.00");

    // Practice mode category keys are isolated per boss_id.
    const std::string p1 = BossRushRecordStore::make_category_key(
        BossGame::PhantomHourglass, BossRushMode::Practice, DifficultyPreset::Standard, "ph_blaaz");
    const std::string p2 = BossRushRecordStore::make_category_key(
        BossGame::PhantomHourglass, BossRushMode::Practice, DifficultyPreset::Standard, "ph_bellumbeck");
    assert(p1 != p2);

    // Persistence round-trip.
    const auto tmp = std::filesystem::temp_directory_path() / "pt_boss_rush_test_records.json";
    std::string err;
    assert(store.save_to_file(tmp, err));
    BossRushRecordStore reloaded;
    assert(reloaded.load_from_file(tmp, err));
    const auto* rec = reloaded.find(key);
    assert(rec != nullptr && rec->has_pb && rec->pb_total_frames == 300);
    std::error_code ec;
    std::filesystem::remove(tmp, ec);
    std::printf("[PASS] test_timer_splits_and_persistence\n");
}

void test_coordinator_mock_gauntlet_and_practice() {
    const auto root = find_repo_root();
    const auto tmp_dir = std::filesystem::temp_directory_path() / "pt_boss_rush_coord_test";
    std::error_code ec;
    std::filesystem::create_directories(tmp_dir, ec);

    MockAdapter adapter(BossGame::SpiritTracks);
    MockSandbox sandbox;
    BossRushCoordinator coord(adapter, sandbox, tmp_dir);
    std::string err;
    assert(coord.load_manifest(root / "data/boss_rush/st_bosses.json", err));

    // Practice mode: start on Stagnox, die, verify death prompt, live HUD toggle, telemetry pause, and instant retry.
    coord.menu().cycle_mode(1);  // FullStGauntlet -> Practice Mode
    assert(coord.menu().config().mode == BossRushMode::Practice);
    assert(coord.dispatch(BossRushAction::StartRun, err));
    assert(sandbox.is_active() && sandbox.is_ra_hardcore_suppressed());

    adapter.telemetry = {true, true, 100, 100, 1, false, false, false, 16, 100, false, false, false, false};
    coord.tick_frame();  // transitions LoadingBoss -> ActiveCombat (load frame not counted as combat)
    assert(coord.session().state() == BossRushState::ActiveCombat);
    assert(coord.timer().total_frames() == 0);
    coord.tick_frame();  // first active combat frame
    assert(coord.timer().total_frames() == 1);

    // In-game cutscene/pause telemetry freezes IGT.
    adapter.telemetry.is_cutscene_active = true;
    coord.tick_frame();
    assert(coord.timer().total_frames() == 1);
    adapter.telemetry.is_cutscene_active = false;

    // Live ToggleHud updates running session's HUD visibility immediately.
    assert(coord.hud_view().visible);
    coord.dispatch(BossRushAction::ToggleHud, err);
    assert(!coord.hud_view().visible);
    coord.dispatch(BossRushAction::ToggleHud, err);
    assert(coord.hud_view().visible);

    // Pause freezes IGT.
    coord.dispatch(BossRushAction::TogglePause, err);
    coord.tick_frame();
    assert(coord.timer().total_frames() == 1);
    coord.dispatch(BossRushAction::TogglePause, err);

    // Trigger player death.
    adapter.telemetry.player_quarter_hearts = 0;
    coord.tick_frame();
    assert(coord.session().state() == BossRushState::PlayerDead);
    const auto hud_dead = coord.hud_view();
    assert(hud_dead.show_death_prompt && hud_dead.death_actions.size() == 1);
    assert(hud_dead.death_actions[0] == "Retry Boss");

    assert(coord.dispatch(BossRushAction::RetryBoss, err));
    assert(coord.session().state() == BossRushState::LoadingBoss);

    // Clean abort restores RA Hardcore and exits sandbox.
    coord.dispatch(BossRushAction::AbortRun, err);
    assert(!sandbox.is_active() && !sandbox.is_ra_hardcore_suppressed());

    // Full ST Gauntlet run end-to-end: clears all 7 bosses, exits sandbox, saves PB, ASCII summary card.
    coord.menu().cycle_mode(1);  // Practice -> FullStGauntlet
    assert(coord.menu().config().mode == BossRushMode::FullStGauntlet);
    assert(coord.dispatch(BossRushAction::StartRun, err));
    assert(sandbox.is_active() && sandbox.is_ra_hardcore_suppressed());
    for (int i = 0; i < 7; ++i) {
        adapter.telemetry = {true, true, 100, 100, 1, false, false, false, 16, 100, false, false, false, false};
        coord.tick_frame();  // LoadingBoss -> ActiveCombat
        assert(coord.session().state() == BossRushState::ActiveCombat);
        coord.tick_frame();  // 1 active combat frame
        // Trigger victory according to current boss's victory_condition.
        const auto* b = coord.session().current_boss();
        assert(b != nullptr);
        switch (b->victory_condition.kind) {
            case VictoryKind::BossHpZero: adapter.telemetry.boss_hp = 0; break;
            case VictoryKind::DeathFlag: adapter.telemetry.death_flag_set = true; break;
            case VictoryKind::HeartContainerSpawn: adapter.telemetry.heart_container_spawned = true; break;
            case VictoryKind::PhaseTransition:
                adapter.telemetry.phase_transition_triggered = true;
                adapter.telemetry.boss_phase = b->victory_condition.target_phase;
                break;
        }
        coord.tick_frame();  // clears boss & advances
    }
    assert(coord.session().state() == BossRushState::GauntletComplete);
    assert(!sandbox.is_active() && !sandbox.is_ra_hardcore_suppressed());
    assert(coord.last_run_was_new_pb());
    const auto card = coord.summary_card();
    assert(card.is_new_pb && card.title == "Boss Rush Complete - NEW PB!");
    assert(card.splits.size() == 7);

    // Mode/game mismatch is rejected.
    BossRushSession mismatch_sess(adapter, sandbox);
    auto wrong_cfg = BossRushConfig::for_preset(BossRushMode::FullPhGauntlet, DifficultyPreset::Standard);
    assert(!mismatch_sess.start(coord.manifest(), wrong_cfg, err));

    // Failed warp in advance_after_clear() must abort cleanly, exit sandbox, and restore RA Hardcore.
    struct FailingWarpSandbox : MockSandbox {
        bool fail_next = false;
        bool warp_to(const WarpRequest& req) override {
            if (fail_next) return false;
            return MockSandbox::warp_to(req);
        }
    };
    FailingWarpSandbox fail_sb;
    BossRushSession fail_sess(adapter, fail_sb);
    auto st_cfg = BossRushConfig::for_preset(BossRushMode::FullStGauntlet, DifficultyPreset::Standard);
    assert(fail_sess.start(coord.manifest(), st_cfg, err));
    adapter.telemetry = {true, true, 100, 100, 1, false, false, false, 16, 100, false, false, false, false};
    fail_sess.tick();  // LoadingBoss -> ActiveCombat
    adapter.telemetry.boss_hp = 0;
    fail_sess.tick();  // BossCleared
    assert(fail_sess.state() == BossRushState::BossCleared);
    fail_sb.fail_next = true;
    fail_sess.advance_after_clear();
    assert(fail_sess.state() == BossRushState::Aborted);
    assert(!fail_sb.is_active());
    assert(!fail_sb.is_ra_hardcore_suppressed());
    assert(!fail_sess.last_error().empty());

    // HUD layout rect checks for single-screen, dual-screen, and tiny native DS 256x192 viewport.
    const auto r_single = compute_hud_rect(1280.0f, 720.0f, false, HudCorner::TopRight, 1.0f);
    const auto r_dual = compute_hud_rect(1280.0f, 720.0f, true, HudCorner::TopLeft, 1.0f);
    const auto r_tiny = compute_hud_rect(256.0f, 192.0f, false, HudCorner::BottomRight, 1.0f);
    assert(r_single.x > 0 && r_single.w > 0 && r_dual.w > 0);
    assert(r_tiny.w > 0 && r_tiny.w <= 256.0f && r_tiny.h > 0 && r_tiny.h <= 192.0f);

    std::filesystem::remove_all(tmp_dir, ec);
    std::printf("[PASS] test_coordinator_mock_gauntlet_and_practice\n");
}

}  // namespace

int main() {
    test_manifests_and_schema();
    test_loadout_injector_presets();
    test_timer_splits_and_persistence();
    test_coordinator_mock_gauntlet_and_practice();
    std::printf("All Boss Rush tests passed!\n");
    return 0;
}
