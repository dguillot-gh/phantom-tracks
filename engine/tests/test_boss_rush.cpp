#undef NDEBUG  // (a Release test must still run the assertions)
// Comprehensive unit tests for Boss Rush Mode:
// manifests, loadout injection, victory/death detectors, IGT timer/splits, record storage, and mock gauntlet.
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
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
    // Easy: 10 hearts, 1 potion for the whole run (only granted on first boss), Full heal between bosses.
    auto easy_cfg = BossRushConfig::for_preset(BossRushMode::FullPhGauntlet, DifficultyPreset::Easy);
    auto rep = BossLoadoutInjector::apply(adapter, *bellum, easy_cfg, true);
    assert(!rep.injected_required.empty());
    assert(BossLoadoutInjector::has_all_required_items(adapter.loadout, *bellum));
    assert(adapter.loadout.max_quarter_hearts == 40);
    assert(adapter.loadout.current_quarter_hearts == 40);
    assert(adapter.loadout.red_potions == 1);
    assert(adapter.loadout.ammo["bow"] >= 30);
    assert(adapter.loadout.ammo["phantom_sphere"] >= 100);
    assert(adapter.get_flag("ph_intro_bellum_p1_seen"));
    // If potion was used on boss 1, boss 2 on Easy does NOT refill it.
    adapter.loadout.red_potions = 0;
    BossLoadoutInjector::apply(adapter, *bellum, easy_cfg, false);
    assert(adapter.loadout.red_potions == 0);
    assert(adapter.loadout.current_quarter_hearts == 40);

    // Normal: 6 hearts, 0 potions, Full heal.
    auto norm_cfg = BossRushConfig::for_preset(BossRushMode::FullPhGauntlet, DifficultyPreset::Normal);
    BossLoadoutInjector::apply(adapter, *bellum, norm_cfg, true);
    assert(adapter.loadout.max_quarter_hearts == 24);
    assert(adapter.loadout.current_quarter_hearts == 24);
    assert(adapter.loadout.red_potions == 0);

    // Hard: 3 hearts (12 quarter-hearts), 0 potions, Full heal.
    auto hard_cfg = BossRushConfig::for_preset(BossRushMode::FullPhGauntlet, DifficultyPreset::Hard);
    BossLoadoutInjector::apply(adapter, *bellum, hard_cfg, false);
    assert(adapter.loadout.max_quarter_hearts == 12);
    assert(adapter.loadout.current_quarter_hearts == 12);
    assert(adapter.loadout.red_potions == 0);

    // Marathon: 8 hearts, 0 potions, None heal (carries hearts over between bosses).
    auto mar_cfg = BossRushConfig::for_preset(BossRushMode::FullPhGauntlet, DifficultyPreset::Marathon);
    BossLoadoutInjector::apply(adapter, *bellum, mar_cfg, true);
    assert(adapter.loadout.max_quarter_hearts == 32);
    assert(adapter.loadout.current_quarter_hearts == 32);
    assert(adapter.loadout.red_potions == 0);
    adapter.loadout.current_quarter_hearts = 19;  // 4.75 hearts left after boss 1
    BossLoadoutInjector::apply(adapter, *bellum, mar_cfg, false);
    assert(adapter.loadout.max_quarter_hearts == 32);
    assert(adapter.loadout.current_quarter_hearts == 19);

    // Custom: 3-16 hearts, 0-2 potions, Full or None heal.
    auto cust_cfg = BossRushConfig::for_preset(BossRushMode::FullPhGauntlet, DifficultyPreset::Custom);
    cust_cfg.starting_hearts = 14;
    cust_cfg.potion_count = 2;
    cust_cfg.heal_between = HealPolicy::None;
    cust_cfg.skip_intro_cutscenes = false;
    MockAdapter cust_adapter(BossGame::PhantomHourglass);
    BossLoadoutInjector::apply(cust_adapter, *bellum, cust_cfg, true);
    assert(cust_adapter.loadout.max_quarter_hearts == 56);
    assert(cust_adapter.loadout.current_quarter_hearts == 56);
    assert(cust_adapter.loadout.red_potions == 2);
    assert(!cust_adapter.get_flag("ph_intro_bellum_p1_seen"));
    std::printf("[PASS] test_loadout_injector_presets\n");
}

void test_timer_splits_and_persistence() {
    BossRushRecordStore store;
    const std::string key =
        BossRushRecordStore::make_category_key(BossGame::SpiritTracks, BossRushMode::FullStGauntlet,
                                               DifficultyPreset::Normal);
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
        BossGame::PhantomHourglass, BossRushMode::Practice, DifficultyPreset::Normal, "ph_blaaz");
    const std::string p2 = BossRushRecordStore::make_category_key(
        BossGame::PhantomHourglass, BossRushMode::Practice, DifficultyPreset::Normal, "ph_bellumbeck");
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
    assert(hud_dead.show_death_prompt && hud_dead.death_actions.size() == 2);
    assert(hud_dead.death_actions[0] == "Try again");
    assert(hud_dead.death_actions[1] == "Exit to your save");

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
    assert(card.is_new_pb && card.title == "All 7 bosses beaten");
    assert(card.splits.size() == 7);

    // Mode/game mismatch is rejected.
    BossRushSession mismatch_sess(adapter, sandbox);
    auto wrong_cfg = BossRushConfig::for_preset(BossRushMode::FullPhGauntlet, DifficultyPreset::Normal);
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
    auto st_cfg = BossRushConfig::for_preset(BossRushMode::FullStGauntlet, DifficultyPreset::Normal);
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


void test_hud_panel_five_window_shapes() {
    struct Shape {
        const char* name;
        float w;
        float h;
    };
    const Shape shapes[] = {
        {"4:3", 1024.0f, 768.0f},
        {"16:10", 1280.0f, 800.0f},
        {"16:9", 1920.0f, 1080.0f},
        {"21:9", 2560.0f, 1080.0f},
        {"tall_phone", 412.0f, 915.0f},
    };
    for (const auto& sh : shapes) {
        const float scale = std::clamp(std::min(sh.w / 1280.0f, sh.h / 720.0f), 0.72f, 2.4f);
        const auto rect = compute_hud_rect(sh.w, sh.h, false, HudCorner::TopRight, scale);
        assert(rect.x >= 0.0f);
        assert(rect.y >= 0.0f);
        assert(rect.w > 0.0f);
        assert(rect.h > 0.0f);
        assert(rect.x + rect.w <= sh.w + 0.01f);
        assert(rect.y + rect.h <= sh.h + 0.01f);
        // Must sit below the top-right DS item button (~29.2% height) in 4:3, 16:10, 16:9, 21:9, and tall windows.
        assert(rect.y >= std::max(74.0f * scale, sh.h * 0.31f) - 0.01f);
    }
    // The minimap in the same corner: the panel goes under it, beside it where there is no room, and else stays.
    const HudRect panel{700, 170, 250, 80};
    const auto under = keep_hud_clear(panel, {680, 100, 270, 180}, 960, 540, 8);
    assert(under.x == 700 && under.y == 288 && under.w == 250 && under.h == 80);
    const auto beside = keep_hud_clear(panel, {680, 100, 270, 400}, 960, 540, 8);
    assert(beside.x == 422 && beside.y == 170);
    const auto far_off = keep_hud_clear(panel, {10, 340, 160, 120}, 960, 540, 8);
    assert(far_off.x == 700 && far_off.y == 170);
    const auto none = keep_hud_clear(panel, {}, 960, 540, 8);
    assert(none.x == 700 && none.y == 170);
    std::printf("[PASS] test_hud_panel_five_window_shapes\n");
}

void test_records_v1_kept_apart_from_v2() {
    const auto tmp = std::filesystem::temp_directory_path() / "pt_boss_rush_v1_compat.json";
    {
        std::ofstream f(tmp, std::ios::trunc | std::ios::binary);
        f << "{\n"
             "  \"schema_version\": 1,\n"
             "  \"categories\": {\n"
             "    \"ph|full_ph_gauntlet|normal\": {\n"
             "      \"has_pb\": true,\n"
             "      \"pb_total_frames\": 500,\n"
             "      \"pb_damage_qh\": 0,\n"
             "      \"pb_splits\": {\"ph_blaaz\": 500},\n"
             "      \"best_segments\": {\"ph_blaaz\": 500}\n"
             "    }\n"
             "  }\n"
             "}\n";
    }
    BossRushRecordStore store;
    std::string err;
    assert(store.load_from_file(tmp, err));
    assert(store.loaded_schema_version() == 1);
    // Old v1 entry is loaded in legacy_v1_records and does NOT count as a v2 best time.
    assert(store.find("ph|full_ph_gauntlet|normal") == nullptr);
    assert(store.legacy_v1_records().count("ph|full_ph_gauntlet|normal") == 1);

    // Saving writes schema_version 3 while preserving legacy_v1_categories.
    assert(store.save_to_file(tmp, err));
    BossRushRecordStore reloaded;
    assert(reloaded.load_from_file(tmp, err));
    assert(reloaded.loaded_schema_version() == 3);
    assert(reloaded.find("ph|full_ph_gauntlet|normal") == nullptr);
    assert(reloaded.legacy_v1_records().count("ph|full_ph_gauntlet|normal") == 1);

    // Schema v2 records (pre-arrival-clock rule) are also kept apart from v3 best times.
    {
        std::ofstream f(tmp, std::ios::trunc | std::ios::binary);
        f << "{\n"
             "  \"schema_version\": 2,\n"
             "  \"categories\": {\n"
             "    \"ph|full_ph_gauntlet|normal\": {\n"
             "      \"has_pb\": true,\n"
             "      \"pb_total_frames\": 420,\n"
             "      \"pb_damage_qh\": 0,\n"
             "      \"pb_splits\": {\"ph_blaaz\": 420},\n"
             "      \"best_segments\": {\"ph_blaaz\": 420}\n"
             "    }\n"
             "  }\n"
             "}\n";
    }
    BossRushRecordStore v2_store;
    assert(v2_store.load_from_file(tmp, err));
    assert(v2_store.loaded_schema_version() == 2);
    assert(v2_store.find("ph|full_ph_gauntlet|normal") == nullptr);
    assert(v2_store.legacy_v1_records().count("ph|full_ph_gauntlet|normal") == 1);

    std::error_code ec;
    std::filesystem::remove(tmp, ec);
    std::printf("[PASS] test_records_v1_kept_apart_from_v2\n");
}

void test_damaged_history_file_and_cap() {
    const auto dir = std::filesystem::temp_directory_path() / "pt_boss_rush_hist_test";
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);
    const auto hpath = AttemptHistoryStore::history_path(dir, BossGame::PhantomHourglass);

    // Write damaged JSON.
    {
        std::ofstream f(hpath, std::ios::trunc | std::ios::binary);
        f << "{ not valid json !!!";
    }

    AttemptHistoryStore store;
    std::string err;
    std::filesystem::path backup;
    assert(store.load_from_file(hpath, err, &backup));
    assert(!backup.empty());
    assert(std::filesystem::exists(backup, ec));
    assert(store.entries().empty());

    // Append 205 entries -> keeps newest 200.
    for (int i = 1; i <= 205; ++i) {
        AttemptHistoryEntry e;
        e.timestamp_utc = "2026-12-28T00:00:00Z";
        e.game = BossGame::PhantomHourglass;
        e.mode = BossRushMode::FullPhGauntlet;
        e.preset = DifficultyPreset::Normal;
        e.starting_hearts = 6;
        e.boss_reached_index = 3;
        e.total_bosses = 10;
        e.boss_reached_id = "ph_crayk";
        e.boss_reached_name = "Crayk";
        e.result = "died";
        e.total_frames = uint64_t(i) * 60;
        assert(store.append_and_save(hpath, e, err));
    }
    AttemptHistoryStore reloaded;
    assert(reloaded.load_from_file(hpath, err));
    assert(reloaded.entries().size() == AttemptHistoryStore::kMaxEntries);
    assert(reloaded.entries().front().total_frames == 6 * 60);
    assert(reloaded.entries().back().total_frames == 205 * 60);
    const auto rec5 = reloaded.recent(5);
    assert(rec5.size() == 5);
    assert(rec5[0].total_frames == 205 * 60);
    assert(rec5[0].format_short_line().find("Died at Crayk (3 of 10)") == 0);

    std::filesystem::remove_all(dir, ec);
    std::printf("[PASS] test_damaged_history_file_and_cap\n");
}

void test_history_per_boss_hearts_and_legacy_load() {
    const auto dir = std::filesystem::temp_directory_path() / "pt_boss_rush_hearts_hist";
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);
    const auto hpath = AttemptHistoryStore::history_path(dir, BossGame::PhantomHourglass);

    AttemptHistoryStore store;
    std::string err;
    AttemptHistoryEntry e;
    e.timestamp_utc = "2026-12-28T12:00:00Z";
    e.game = BossGame::PhantomHourglass;
    e.mode = BossRushMode::FullPhGauntlet;
    e.preset = DifficultyPreset::Normal;
    e.starting_hearts = 6;
    e.boss_reached_index = 2;
    e.total_bosses = 2;
    e.boss_reached_id = "ph_cyclok";
    e.boss_reached_name = "Cyclok";
    e.result = "won";
    e.total_frames = 600;
    e.damage_taken_qh = 10;
    {
        AttemptSplitEntry s1;
        s1.boss_id = "ph_blaaz";
        s1.segment_frames = 240;
        s1.damage_taken_qh = 4;
        e.boss_splits.push_back(s1);
        AttemptSplitEntry s2;
        s2.boss_id = "ph_cyclok";
        s2.segment_frames = 360;
        s2.damage_taken_qh = 6;
        e.boss_splits.push_back(s2);
    }
    assert(store.append_and_save(hpath, e, err));

    AttemptHistoryStore reloaded;
    assert(reloaded.load_from_file(hpath, err));
    assert(reloaded.entries().size() == 1);
    assert(reloaded.entries()[0].boss_splits.size() == 2);
    assert(reloaded.entries()[0].boss_splits[0].damage_taken_qh == 4);
    assert(reloaded.entries()[0].boss_splits[1].damage_taken_qh == 6);

    // Older history file without damage_taken_qh field must still load cleanly with 0.
    {
        std::ofstream f(hpath, std::ios::trunc | std::ios::binary);
        f << "{\n"
             "  \"schema_version\": 1,\n"
             "  \"attempts\": [\n"
             "    {\n"
             "      \"timestamp_utc\": \"2026-12-01T00:00:00Z\",\n"
             "      \"game\": \"ph\",\n"
             "      \"mode\": \"full_ph_gauntlet\",\n"
             "      \"difficulty\": \"normal\",\n"
             "      \"starting_hearts\": 6,\n"
             "      \"boss_reached_index\": 1,\n"
             "      \"total_bosses\": 10,\n"
             "      \"boss_reached_id\": \"ph_blaaz\",\n"
             "      \"boss_reached_name\": \"Blaaz\",\n"
             "      \"result\": \"won\",\n"
             "      \"total_frames\": 300,\n"
             "      \"damage_taken_qh\": 4,\n"
             "      \"boss_splits\": [{\"boss_id\": \"ph_blaaz\", \"frames\": 300}]\n"
             "    }\n"
             "  ]\n"
             "}\n";
    }
    AttemptHistoryStore legacy;
    assert(legacy.load_from_file(hpath, err));
    assert(legacy.entries().size() == 1);
    assert(legacy.entries()[0].boss_splits.size() == 1);
    assert(legacy.entries()[0].boss_splits[0].damage_taken_qh == 0);

    std::filesystem::remove_all(dir, ec);
    std::printf("[PASS] test_history_per_boss_hearts_and_legacy_load\n");
}

void test_hud_deltas_targets_and_summary_cards() {
    BossManifest manifest;
    std::string err;
    assert(load_boss_manifest_file(find_repo_root() / "data/boss_rush/ph_bosses.json", manifest, err));
    manifest.bosses.resize(2);  // ph_blaaz, ph_cyclok
    manifest.bosses[0].victory_condition.kind = VictoryKind::DeathFlag;
    manifest.bosses[1].victory_condition.kind = VictoryKind::DeathFlag;

    auto cfg = BossRushConfig::for_preset(BossRushMode::FullPhGauntlet, DifficultyPreset::Normal);
    MockAdapter adapter(BossGame::PhantomHourglass);
    MockSandbox sandbox;
    BossRushSession session(adapter, sandbox);
    assert(session.start(manifest, cfg, err));
    adapter.telemetry = {true, true, 100, 100, 1, false, false, false, 24, 100, false, false, false, false};
    session.tick();  // LoadingBoss -> ActiveCombat

    // 1. No best run yet: HUD shows times alone, no deltas, no targets, no dashes.
    BossRushTimer timer_no_pb(60.0);
    timer_no_pb.reset(nullptr);
    timer_no_pb.set_running(true);
    timer_no_pb.tick_active_frame(60);
    const auto vm_no_pb = build_hud_view_model(session, timer_no_pb, 4);
    assert(vm_no_pb.rows.size() == 2);
    assert(vm_no_pb.rows[0].is_current);
    assert(!vm_no_pb.rows[0].has_delta);
    assert(vm_no_pb.rows[0].target_text.empty());
    assert(vm_no_pb.rows[0].delta_text.empty());

    // 2. With a best run: Boss 1 PB = 180 frames, Boss 2 cumulative PB = 480 frames (300f seg).
    CategoryRecord pb;
    pb.has_pb = true;
    pb.pb_total_frames = 480;
    pb.pb_cumulative_splits["ph_blaaz"] = 180;
    pb.pb_cumulative_splits["ph_cyclok"] = 480;
    pb.best_segments["ph_blaaz"] = 180;
    pb.best_segments["ph_cyclok"] = 300;

    BossRushTimer timer_pb(60.0);
    timer_pb.reset(&pb);
    timer_pb.set_running(true);
    // While ahead of PB (60 < 180), running row shows target_text and no delta yet.
    timer_pb.tick_active_frame(60);
    const auto vm_ahead = build_hud_view_model(session, timer_pb, 4);
    assert(!vm_ahead.rows[0].has_delta);
    assert(!vm_ahead.rows[0].target_text.empty());

    // Beat boss 1 in 120 frames (60 frames ahead -> green '-').
    timer_pb.tick_active_frame(60);
    timer_pb.split_boss("ph_blaaz", 4);
    adapter.telemetry.death_flag_set = true;
    session.tick();  // Boss 1 defeated -> BossVictoryHold / LoadingBoss
    adapter.telemetry.death_flag_set = false;
    session.advance_after_clear();
    session.tick();

    // Run boss 2 past PB total (120 + 420 = 540 > 480 -> +60 frames behind, growing '+').
    timer_pb.tick_active_frame(420);
    const auto vm_behind = build_hud_view_model(session, timer_pb, 4);
    assert(vm_behind.rows[0].is_cleared);
    assert(vm_behind.rows[0].has_delta && vm_behind.rows[0].is_ahead);
    assert(!vm_behind.rows[0].delta_text.empty() && vm_behind.rows[0].delta_text[0] == '-');
    assert(vm_behind.rows[1].is_current);
    assert(vm_behind.rows[1].has_delta && !vm_behind.rows[1].is_ahead);
    assert(!vm_behind.rows[1].delta_text.empty() && vm_behind.rows[1].delta_text[0] == '+');

    // Complete boss 2 -> build_summary_card on win.
    timer_pb.split_boss("ph_cyclok", 8);
    adapter.telemetry.death_flag_set = true;
    session.tick();
    const auto sum = build_summary_card(session, timer_pb, false);
    assert(sum.won);
    assert(sum.title == "All 2 bosses beaten");
    assert(sum.has_total_delta && !sum.total_is_ahead);
    assert(!sum.total_delta_text.empty() && sum.total_delta_text[0] == '+');
    assert(sum.splits.size() == 2);
    assert(std::string(boss_order_name(BossOrder::Canonical)) == "Game order");
    assert(sum.splits[0].hearts_lost_qh == 4 && sum.splits[0].hearts_lost_text == "1");
    assert(sum.splits[1].hearts_lost_qh == 8 && sum.splits[1].hearts_lost_text == "2");
    std::printf("[PASS] test_hud_deltas_targets_and_summary_cards\n");
}
}  // namespace

int main() {
    test_manifests_and_schema();
    test_loadout_injector_presets();
    test_timer_splits_and_persistence();
    test_coordinator_mock_gauntlet_and_practice();
    test_hud_panel_five_window_shapes();
    test_records_v1_kept_apart_from_v2();
    test_damaged_history_file_and_cap();
    test_history_per_boss_hearts_and_legacy_load();
    test_hud_deltas_targets_and_summary_cards();
    std::printf("All Boss Rush tests passed!\n");
    return 0;
}
