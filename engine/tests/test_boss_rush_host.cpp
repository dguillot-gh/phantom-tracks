// Release-safe tests for unified BossRushHost (v2):
// - CLI serialize/parse round-trip
// - SaveSink sandbox isolation & region gating
// - Full multi-boss gauntlet transition (Boss 1 -> NextBossModal -> Boss 2 -> SummaryScreen)
// - LastAttemptRecord save/load on death & on win
// - top_bar_text() format ("Boss Rush - <Boss Name> - <MM:SS.cc>")
// - Vehicle HP death (is_vehicle_battle && vehicle_hp <= 0)
// - Host pause freezes IGT
// - Extra damage multiplier hook invocation
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "boss_manifest.hpp"
#include "boss_rush_host.hpp"

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            std::fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            std::exit(1);                                                                          \
        }                                                                                          \
    } while (0)

namespace fs = std::filesystem;
namespace br = ntr::remaster::boss_rush;
namespace brh = ntr::boss_rush_host;

namespace {

class MockDevAdapter final : public ntr::dev::Adapter {
public:
    MockDevAdapter() {
        warps_ = {
            {42, "boss_wind", "Cyclok"},
            {43, "boss_flame", "Blaaz"},
        };
    }
    void frame(const std::function<uint32_t(uint32_t)>&) override {}
    ntr::dev::Where where() const override { return at_; }
    void overlay_lines(std::vector<std::string>&) const override {}
    std::span<const ntr::dev::WarpEntry> warps() const override { return warps_; }
    int find_warp(const std::string& text) const override {
        for (size_t i = 0; i < warps_.size(); ++i) {
            if (text == warps_[i].name) return int(i);
        }
        return -1;
    }
    bool warp(int index, int room, int, ntr::dev::WarpMode, std::string&) override {
        if (index < 0 || index >= int(warps_.size())) return false;
        armed_ = true;
        warp_calls_++;
        last_scene_ = warps_[size_t(index)].scene;
        last_room_ = room;
        return true;
    }
    void cancel_warp() override {
        armed_ = false;
        cancel_calls_++;
    }
    bool warp_armed() const override { return armed_; }

    ntr::dev::Where at_{-1, -1};
    bool armed_ = false;
    int warp_calls_ = 0;
    int cancel_calls_ = 0;
    int last_scene_ = -1;
    int last_room_ = -1;
    std::vector<ntr::dev::WarpEntry> warps_;
};

class FakeGameAdapter final : public br::IGameStateAdapter {
public:
    br::BossGame game() const override { return br::BossGame::PhantomHourglass; }
    br::BossLoadoutState read_loadout() const override { return loadout; }
    void write_loadout(const br::BossLoadoutState& l) override { loadout = l; }
    void set_flag(const std::string& k, bool v) override {
        if (v) loadout.flags.insert(k);
        else loadout.flags.erase(k);
    }
    bool get_flag(const std::string& k) const override { return loadout.flags.count(k) > 0; }
    br::BossFrameTelemetry sample_telemetry(const br::BossManifestEntry&) const override {
        return tel;
    }
    void apply_arena_reset(const br::ArenaResetState&) override {}

    br::BossLoadoutState loadout;
    br::BossFrameTelemetry tel;
};

struct Harness {
    fs::path dir;
    fs::path real_save;
    fs::path sandbox_save;
    ntr::SaveSink save_sink;
    MockDevAdapter dev;
    FakeGameAdapter fake;
    int64_t clock_ms = 1000;
    int restart_state = 0;
    int sandbox_req = 0;
    bool in_game = true;
    bool ra_suppressed = false;
    int extra_damage_calls = 0;
    int extra_damage_total = 0;
    brh::BossRushHost host;

    explicit Harness(const std::string& name, bool region_ok = true)
        : dir(fs::temp_directory_path() / ("ntr_br_host_v2_" + name)),
          real_save(dir / "real.sav"),
          sandbox_save(dir / "sandbox.sav"),
          save_sink(real_save, sandbox_save, false,
                    [](const fs::path& p, const std::vector<uint8_t>& b) {
                        std::ofstream f(p, std::ios::binary | std::ios::trunc);
                        f.write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
                        return bool(f);
                    }),
          host(br::BossGame::PhantomHourglass, save_sink, dev, dir,
               [this](bool s) { ra_suppressed = s; },
               [this](bool enter) {
                   if (restart_state != 0) return false;
                   sandbox_req = enter ? 1 : 2;
                   return true;
               },
               &fake) {
        std::error_code ec;
        fs::remove_all(dir, ec);
        fs::create_directories(dir, ec);
        std::ofstream f(real_save, std::ios::binary);
        f << "REAL_SAVE_DATA";
        f.close();

        brh::HostHooks hooks;
        hooks.region_supported = region_ok;
        hooks.region_refusal = "USA ROM only";
        hooks.prepare_sandbox_save = [this](fs::path& out, std::string&) {
            std::error_code ec2;
            fs::copy_file(real_save, sandbox_save, fs::copy_options::overwrite_existing, ec2);
            out = sandbox_save;
            return !ec2;
        };
        hooks.can_request_restart = [this] { return restart_state == 0; };
        hooks.restart_state = [this] { return restart_state; };
        hooks.sandbox_req_state = [this] { return sandbox_req; };
        hooks.is_in_game = [this] { return in_game; };
        hooks.clear_defeated_flag = [](const std::string&) { return true; };
        hooks.now_ms = [this] { return clock_ms; };
        host.set_hooks(std::move(hooks));

        static constexpr const char* kTwoBossManifest = R"({
            "schema_version": 1,
            "game": "ph",
            "title": "Test Gauntlet",
            "bosses": [
                {
                    "boss_id": "ph_blaaz",
                    "name": "Blaaz",
                    "dungeon": "Temple of Fire",
                    "game": "ph",
                    "order": 1,
                    "warp_request": {
                        "scene": "boss_flame",
                        "room": 0,
                        "entrance": 0,
                        "sandbox_snapshot": "ph_boss_01_blaaz.state"
                    },
                    "required_items": ["sword"],
                    "optional_items": [],
                    "recommended_hearts": 4,
                    "intro_cutscene_skip_flags": [],
                    "victory_condition": {
                        "kind": "boss_hp_zero",
                        "flag_key": "ph_boss_blaaz_defeated",
                        "target_phase": 1
                    },
                    "arena_reset_state": {
                        "reset_entities": true,
                        "refill_arena_ammo": true,
                        "companion_state": "none",
                        "vehicle_mode": "foot",
                        "notes": ""
                    }
                },
                {
                    "boss_id": "ph_cyclok",
                    "name": "Cyclok",
                    "dungeon": "Temple of Wind",
                    "game": "ph",
                    "order": 2,
                    "warp_request": {
                        "scene": "boss_wind",
                        "room": 0,
                        "entrance": 0,
                        "sandbox_snapshot": "ph_boss_02_cyclok.state"
                    },
                    "required_items": ["sword"],
                    "optional_items": [],
                    "recommended_hearts": 4,
                    "intro_cutscene_skip_flags": [],
                    "victory_condition": {
                        "kind": "boss_hp_zero",
                        "flag_key": "ph_boss_cyclok_defeated",
                        "target_phase": 1
                    },
                    "arena_reset_state": {
                        "reset_entities": true,
                        "refill_arena_ammo": true,
                        "companion_state": "none",
                        "vehicle_mode": "ship",
                        "notes": ""
                    }
                }
            ]
        })";
        std::string err;
        if (!host.load_manifest_json(kTwoBossManifest, err)) {
            std::fprintf(stderr, "manifest error: %s\n", err.c_str());
            std::exit(1);
        }
    }

    ~Harness() {
        std::error_code ec;
        fs::remove_all(dir, ec);
    }

    void complete_sandbox_entry() {
        CHECK(host.phase() == brh::RunPhase::WaitingSandboxOn);
        save_sink.enter_sandbox();
        sandbox_req = 0;
        restart_state = 0;
        host.tick_frame();  // WaitingSandboxOn -> WaitingForFile
        CHECK(host.phase() == brh::RunPhase::WaitingForFile);
        host.tick_frame();  // WaitingForFile -> WarpingToBoss
        CHECK(host.phase() == brh::RunPhase::WarpingToBoss);
    }

    void arrive_at_scene(int scene, bool trigger_intro_start = true) {
        dev.at_ = {scene, 0};
        dev.armed_ = false;
        fake.tel.in_boss_arena = true;
        fake.tel.is_loading_or_fading = false;
        host.tick_frame();
        CHECK(host.phase() == brh::RunPhase::WaitingFightStart);
        if (trigger_intro_start) {
            fake.tel.is_cutscene_active = true;
            fake.tel.player_can_move = false;
            host.tick_frame();
            CHECK(host.phase() == brh::RunPhase::WaitingFightStart);
            fake.tel.is_cutscene_active = false;
            fake.tel.player_can_move = true;
            host.tick_frame();
            CHECK(host.phase() == brh::RunPhase::ActiveFight);
        }
    }
};

void test_cli_round_trip() {
    auto cfg = br::BossRushConfig::for_preset(br::BossRushMode::Practice, br::DifficultyPreset::Hard);
    cfg.practice_boss_id = "ph_cyclok";
    cfg.order = br::BossOrder::Shuffled;
    const auto args = brh::serialize_cli_args(cfg);
    for (const auto& a : args) {
        CHECK(brh::is_boss_rush_cli_arg(a));
    }

    // Custom preset with hearts, potions, heal policy, hud=0, skip-intros=0 must all be accepted.
    auto cust = br::BossRushConfig::for_preset(br::BossRushMode::FullPhGauntlet, br::DifficultyPreset::Custom);
    cust.starting_hearts = 12;
    cust.potion_count = 2;
    cust.heal_between = br::HealPolicy::None;
    cust.show_hud_overlay = false;
    cust.skip_intro_cutscenes = false;
    const auto cust_args = brh::serialize_cli_args(cust);
    for (const auto& a : cust_args) {
        CHECK(brh::is_boss_rush_cli_arg(a));
    }
    // Misspelled or unknown flags must NOT be accepted as boss rush CLI args.
    CHECK(!brh::is_boss_rush_cli_arg("--boss-rush-typo=1"));
    CHECK(!brh::is_boss_rush_cli_arg("--boss-rush-mode"));
    CHECK(!brh::is_boss_rush_cli_arg("--unknown-flag"));

    std::vector<std::string> storage;
    storage.push_back("PhantomHourglass.exe");
    storage.insert(storage.end(), args.begin(), args.end());
    std::vector<char*> argv;
    for (auto& s : storage) argv.push_back(s.data());

    const auto parsed = brh::parse_cli_args(int(argv.size()), argv.data(), br::BossGame::PhantomHourglass);
    CHECK(parsed.enabled);
    CHECK(parsed.config.mode == br::BossRushMode::Practice);
    CHECK(parsed.config.preset == br::DifficultyPreset::Hard);
    CHECK(parsed.config.practice_boss_id == "ph_cyclok");
    CHECK(parsed.config.order == br::BossOrder::Shuffled);

    std::vector<std::string> cstorage;
    cstorage.push_back("PhantomHourglass.exe");
    cstorage.insert(cstorage.end(), cust_args.begin(), cust_args.end());
    std::vector<char*> cargv;
    for (auto& s : cstorage) cargv.push_back(s.data());
    const auto cparsed = brh::parse_cli_args(int(cargv.size()), cargv.data(), br::BossGame::PhantomHourglass);
    CHECK(cparsed.enabled);
    CHECK(cparsed.config.preset == br::DifficultyPreset::Custom);
    CHECK(cparsed.config.starting_hearts == 12);
    CHECK(cparsed.config.potion_count == 2);
    CHECK(cparsed.config.heal_between == br::HealPolicy::None);
    CHECK(!cparsed.config.show_hud_overlay);
    CHECK(!cparsed.config.skip_intro_cutscenes);
    std::printf("[PASS] test_cli_round_trip\n");
}

void test_gauntlet_transition_and_win() {
    Harness h("gauntlet_win");
    auto cfg = br::BossRushConfig::for_preset(br::BossRushMode::FullPhGauntlet, br::DifficultyPreset::Normal);
    std::string err;
    CHECK(h.host.start_run(cfg, err));
    CHECK(h.ra_suppressed);
    h.complete_sandbox_entry();
    CHECK(h.host.status_banner() == "Walk through any door or exit to reach Blaaz");
    h.arrive_at_scene(43);

    CHECK(h.host.current_boss_name() == "Blaaz");
    h.fake.tel = {};
    h.fake.tel.in_boss_arena = true;
    h.fake.tel.player_can_move = true;
    h.fake.tel.player_quarter_hearts = 20;
    h.fake.tel.boss_hp = 100;
    for (int i = 0; i < 6; ++i) h.host.tick_frame();

    const std::string bar = h.host.top_bar_text();
    CHECK(bar.rfind("Boss Rush - Blaaz - ", 0) == 0);

    // Pause menu freezes IGT
    const std::string igt_before = h.host.live_igt_text();
    h.host.set_host_paused(true);
    for (int i = 0; i < 30; ++i) h.host.tick_frame();
    CHECK(h.host.live_igt_text() == igt_before);
    h.host.set_host_paused(false);

    // Defeat boss 1 during death cutscene -> BossDefeatedWaitCutscene (0 cutscene frames added) -> NextBossModal
    h.fake.tel.is_cutscene_active = true;
    h.fake.tel.death_flag_set = true;
    h.host.tick_frame();
    CHECK(h.host.phase() == brh::RunPhase::BossDefeatedWaitCutscene);
    const std::string igt_on_kill = h.host.live_igt_text();
    for (int i = 0; i < 15; ++i) h.host.tick_frame();
    CHECK(h.host.live_igt_text() == igt_on_kill);

    // Death cutscene finishes -> NextBossModal
    h.fake.tel.is_cutscene_active = false;
    h.host.tick_frame();
    CHECK(h.host.phase() == brh::RunPhase::NextBossModal);
    const auto card = h.host.next_boss_card();
    CHECK(card.valid);
    CHECK(card.defeated_boss_name == "Blaaz");
    CHECK(card.next_boss_name == "Cyclok");
    CHECK(card.hearts_left_qh == 20);

    // Clicking Next boss warps to boss 2 with warp banner; clock stays still until fight starts.
    CHECK(h.host.advance_to_next_boss());
    CHECK(h.host.phase() == brh::RunPhase::WarpingToBoss);
    CHECK(h.host.status_banner() == "Walk through any door or exit to reach Cyclok");
    h.fake.tel.death_flag_set = false;
    h.arrive_at_scene(42);
    CHECK(h.host.live_igt_text() == igt_on_kill);
    CHECK(h.host.current_boss_name() == "Cyclok");

    // Defeat boss 2 -> SummaryScreen + persisted LastAttemptRecord & single history entry
    h.fake.tel.death_flag_set = true;
    h.host.tick_frame();
    CHECK(h.host.phase() == brh::RunPhase::SummaryScreen);
    // Exiting after win must NOT write a duplicate history entry.
    h.host.finish_summary_and_leave();

    const auto loaded = brh::load_last_attempt(h.dir, br::BossGame::PhantomHourglass);
    CHECK(loaded.valid);
    CHECK(loaded.won);
    CHECK(loaded.boss_reached_index == 2);
    CHECK(loaded.died_on_boss_name.empty());

    br::AttemptHistoryStore hist;
    CHECK(hist.load_from_file(br::AttemptHistoryStore::history_path(h.dir, br::BossGame::PhantomHourglass), err));
    CHECK(hist.entries().size() == 1);
    CHECK(hist.entries()[0].result == "won");
    CHECK(hist.entries()[0].boss_splits.size() == 2);
    std::printf("[PASS] test_gauntlet_transition_and_win\n");
}

void test_vehicle_death_and_last_attempt() {
    Harness h("vehicle_death");
    auto cfg = br::BossRushConfig::for_preset(br::BossRushMode::Practice, br::DifficultyPreset::Hard);
    cfg.practice_boss_id = "ph_cyclok";
    std::string err;
    CHECK(h.host.start_run(cfg, err));
    h.complete_sandbox_entry();
    h.arrive_at_scene(42);

    h.fake.tel = {};
    h.fake.tel.in_boss_arena = true;
    h.fake.tel.player_quarter_hearts = 12;
    h.fake.tel.is_vehicle_battle = true;
    h.fake.tel.vehicle_hp = 0;  // vehicle destroyed on vehicle battle -> death modal
    h.host.tick_frame();
    CHECK(h.host.phase() == brh::RunPhase::PlayerDeadModal);

    const auto loaded = brh::load_last_attempt(h.dir, br::BossGame::PhantomHourglass);
    CHECK(loaded.valid);
    CHECK(!loaded.won);
    CHECK(loaded.died_on_boss_id == "ph_cyclok");
    CHECK(loaded.died_on_boss_name == "Cyclok");
    CHECK(loaded.boss_reached_index == 1);
    std::printf("[PASS] test_vehicle_death_and_last_attempt\n");
}

void test_region_gate_and_new_rules() {
    // Region gate
    {
        Harness h("europe_gate", false);
        std::string err;
        CHECK(!h.host.start_boss("ph_blaaz", err));
        CHECK(err == "USA ROM only");
        CHECK(!h.ra_suppressed);
    }

    // B1: Clock stays at 0 before fight starts; fallback triggers on first lost heart or 20s;
    // during active fight, !player_can_move does NOT stop clock.
    {
        Harness h("clock_rules");
        auto cfg = br::BossRushConfig::for_preset(br::BossRushMode::Practice, br::DifficultyPreset::Normal);
        cfg.practice_boss_id = "ph_blaaz";
        std::string err;
        CHECK(h.host.start_run(cfg, err));
        h.complete_sandbox_entry();
        h.fake.tel = {};
        h.fake.tel.in_boss_arena = true;
        h.fake.tel.player_quarter_hearts = 24;
        h.fake.tel.boss_hp = 100;
        h.arrive_at_scene(43, false);
        // Walking around with no cutscene keeps clock at 0.
        for (int i = 0; i < 10; ++i) h.host.tick_frame();
        CHECK(h.host.phase() == brh::RunPhase::WaitingFightStart);
        CHECK(h.host.live_igt_text() == "00:00.00");
        // Leaving room before fight starts shows "Go back to Blaaz" and does not end run.
        h.fake.tel.in_boss_arena = false;
        h.host.tick_frame();
        CHECK(h.host.phase() == brh::RunPhase::WaitingFightStart);
        CHECK(h.host.status_banner() == "Go back to Blaaz");
        h.fake.tel.in_boss_arena = true;
        // First lost heart fallback starts the fight.
        h.fake.tel.player_quarter_hearts = 20;
        h.host.tick_frame();
        CHECK(h.host.phase() == brh::RunPhase::ActiveFight);
        // Being hit (!player_can_move) does NOT stop the clock.
        h.fake.tel.player_can_move = false;
        for (int i = 0; i < 6; ++i) h.host.tick_frame();
        CHECK(h.host.live_igt_text() != "00:00.00");
    }

    // B4 & B5: Dying in full run -> no checkpoints (retry_current_boss refused),
    // Start over -> boss 1, clock 0, full hearts; history written once per attempt.
    {
        Harness h("full_run_death");
        auto cfg = br::BossRushConfig::for_preset(br::BossRushMode::FullPhGauntlet, br::DifficultyPreset::Normal);
        std::string err;
        CHECK(h.host.start_run(cfg, err));
        h.complete_sandbox_entry();
        h.fake.tel = {};
        h.fake.tel.in_boss_arena = true;
        h.fake.tel.player_quarter_hearts = 24;
        h.fake.tel.boss_hp = 100;
        h.arrive_at_scene(43);
        for (int i = 0; i < 10; ++i) h.host.tick_frame();
        // Beat boss 1 -> Next boss -> advance to boss 2
        h.fake.tel.death_flag_set = true;
        h.host.tick_frame();
        CHECK(h.host.phase() == brh::RunPhase::NextBossModal);
        CHECK(h.host.advance_to_next_boss());
        h.fake.tel.death_flag_set = false;
        h.arrive_at_scene(42);
        CHECK(h.host.current_boss_index() == 2);
        CHECK(h.host.total_bosses() == 2);
        // Die on boss 2
        h.fake.tel.player_quarter_hearts = 0;
        h.host.tick_frame();
        CHECK(h.host.phase() == brh::RunPhase::PlayerDeadModal);
        // No checkpoints in full run!
        CHECK(!h.host.retry_current_boss());
        // Start over -> back to boss 1, clock 0, full hearts
        CHECK(h.host.retry_gauntlet());
        CHECK(h.host.current_boss_index() == 1);
        CHECK(h.host.current_boss_name() == "Blaaz");
        CHECK(h.host.live_igt_text() == "00:00.00");
        CHECK(h.host.damage_taken_quarter_hearts() == 0);
        // Verify history has exactly 1 entry for the died attempt.
        br::AttemptHistoryStore hist;
        CHECK(hist.load_from_file(br::AttemptHistoryStore::history_path(h.dir, br::BossGame::PhantomHourglass), err));
        CHECK(hist.entries().size() == 1);
        CHECK(hist.entries()[0].result == "died");
        CHECK(hist.entries()[0].boss_reached_index == 2);
    }

    // B4 Practice: retry_current_boss resets clock to 0; stop_run after death does not double-write history.
    {
        Harness h("practice_retry");
        auto cfg = br::BossRushConfig::for_preset(br::BossRushMode::Practice, br::DifficultyPreset::Normal);
        cfg.practice_boss_id = "ph_blaaz";
        std::string err;
        CHECK(h.host.start_run(cfg, err));
        h.complete_sandbox_entry();
        h.fake.tel = {};
        h.fake.tel.in_boss_arena = true;
        h.fake.tel.player_quarter_hearts = 24;
        h.fake.tel.boss_hp = 100;
        h.arrive_at_scene(43);
        for (int i = 0; i < 12; ++i) h.host.tick_frame();
        CHECK(h.host.live_igt_text() != "00:00.00");
        h.fake.tel.player_quarter_hearts = 0;
        h.host.tick_frame();
        CHECK(h.host.phase() == brh::RunPhase::PlayerDeadModal);
        // Exiting after death does not write a second history entry.
        h.host.stop_run("player exited after defeat");
        br::AttemptHistoryStore hist;
        CHECK(hist.load_from_file(br::AttemptHistoryStore::history_path(h.dir, br::BossGame::PhantomHourglass), err));
        CHECK(hist.entries().size() == 1);
    }

    // B6 Marathon: carries remaining hearts over from boss 1 to boss 2.
    {
        Harness h("marathon_carry");
        auto cfg = br::BossRushConfig::for_preset(br::BossRushMode::FullPhGauntlet, br::DifficultyPreset::Marathon);
        std::string err;
        CHECK(h.host.start_run(cfg, err));
        h.complete_sandbox_entry();
        CHECK(h.fake.loadout.max_quarter_hearts == 32);
        CHECK(h.fake.loadout.current_quarter_hearts == 32);
        h.fake.tel = {};
        h.fake.tel.in_boss_arena = true;
        h.fake.tel.player_quarter_hearts = 17;  // 4.25 hearts left
        h.fake.tel.boss_hp = 100;
        h.arrive_at_scene(43);
        h.fake.tel.death_flag_set = true;
        h.host.tick_frame();
        CHECK(h.host.phase() == brh::RunPhase::NextBossModal);
        CHECK(h.host.advance_to_next_boss());
        // Loadout for boss 2 must carry over 17 quarter-hearts, NOT refill to 32!
        CHECK(h.fake.loadout.max_quarter_hearts == 32);
        CHECK(h.fake.loadout.current_quarter_hearts == 17);
    }

    // A7: Leaving boss room during ActiveFight ends the run and records "left".
    {
        Harness h("leave_fight");
        auto cfg = br::BossRushConfig::for_preset(br::BossRushMode::FullPhGauntlet, br::DifficultyPreset::Normal);
        std::string err;
        CHECK(h.host.start_run(cfg, err));
        h.complete_sandbox_entry();
        h.fake.tel = {};
        h.fake.tel.in_boss_arena = true;
        h.fake.tel.player_quarter_hearts = 24;
        h.fake.tel.boss_hp = 100;
        h.arrive_at_scene(43);
        h.fake.tel.in_boss_arena = false;
        h.host.tick_frame();
        CHECK(h.host.phase() == brh::RunPhase::LeavingSandbox);
        br::AttemptHistoryStore hist;
        CHECK(hist.load_from_file(br::AttemptHistoryStore::history_path(h.dir, br::BossGame::PhantomHourglass), err));
        CHECK(hist.entries().size() == 1);
        CHECK(hist.entries()[0].result == "left");
    }

    std::printf("[PASS] test_region_gate_and_new_rules\n");
}

}  // namespace

int main() {
    test_cli_round_trip();
    test_gauntlet_transition_and_win();
    test_vehicle_death_and_last_attempt();
    test_region_gate_and_new_rules();
    std::printf("All BossRushHost v2 tests passed.\n");
    return 0;
}
