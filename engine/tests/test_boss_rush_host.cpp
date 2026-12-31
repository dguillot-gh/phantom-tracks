// Release-safe tests for unified BossRushHost (v2):
// - CLI serialize/parse round-trip and Spirit Tracks disabled message
// - SaveSink sandbox isolation & region gating
// - Full multi-boss gauntlet transition (Boss 1 -> NextBossModal -> Boss 2 -> SummaryScreen)
// - LastAttemptRecord save/load on death & on win
// - top_bar_text() format ("Boss Rush - <Boss Name> - <MM:SS.cc>")
// - Vehicle HP death (is_vehicle_battle && vehicle_hp <= 0)
// - Host pause freezes IGT
// - Instant reload via intermediate stop, wait-to-leave on retry, heart re-write on arrival
// - Clock starts on arena arrival (with/without cutscene), win during cutscene, pre-intro leave warning
// - Live deltas, Next Boss delta lines, and unified win/death Results screen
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
    bool warp(int index, int room, int, ntr::dev::WarpMode mode, std::string&) override {
        if (index < 0 || index >= int(warps_.size())) return false;
        if (refuse_warps_ > 0) {  // (as the game does while a room loads: "not in a course yet")
            refuse_warps_--;
            return false;
        }
        armed_ = true;
        warp_calls_++;
        last_scene_ = warps_[size_t(index)].scene;
        last_room_ = room;
        last_mode_ = mode;
        return true;
    }
    void cancel_warp() override {
        armed_ = false;
        cancel_calls_++;
    }
    bool warp_armed() const override { return armed_; }
    bool can_warp_now() const override { return true; }

    ntr::dev::Where at_{-1, -1};
    bool armed_ = false;
    int refuse_warps_ = 0;
    int warp_calls_ = 0;
    int cancel_calls_ = 0;
    int last_scene_ = -1;
    int last_room_ = -1;
    ntr::dev::WarpMode last_mode_ = ntr::dev::WarpMode::Armed;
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
    int on_arena_arrive_calls = 0;
    int start_kept = 0, start_asked = 0, start_back = 0;
    brh::BossRushHost host;

    explicit Harness(const std::string& name, bool region_ok = true, bool ship = false)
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
        hooks.on_arena_arrive = [this]() { on_arena_arrive_calls++; };
        hooks.keep_start = [this] { start_kept++; };
        hooks.back_to_start = [this] { start_asked++; };
        hooks.start_is_back = [this] { return start_back; };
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
        std::string manifest = kTwoBossManifest;
        if (ship) {  // (the second one is a fight at sea)
            const std::string foot = "\"vehicle_mode\": \"foot\"";
            manifest.replace(manifest.rfind(foot), foot.size(), "\"vehicle_mode\": \"ship_cannon\"");
        }
        if (!host.load_manifest_json(manifest, err)) {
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

    // With Round 3 clock rule, arriving at the boss arena enters ActiveFight immediately.
    void arrive_at_scene(int scene, bool simulate_intro_cutscene = false) {
        dev.at_ = {scene, 0};
        dev.armed_ = false;
        fake.tel.in_boss_arena = true;
        fake.tel.is_loading_or_fading = false;
        fake.tel.is_cutscene_active = false;
        fake.tel.player_can_move = true;
        host.tick_frame();
        CHECK(host.phase() == brh::RunPhase::ActiveFight);
        if (simulate_intro_cutscene) {
            fake.tel.is_cutscene_active = true;
            fake.tel.player_can_move = false;
            for (int i = 0; i < 90; ++i) host.tick_frame();
            fake.tel.is_cutscene_active = false;
            fake.tel.player_can_move = true;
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
    CHECK(parsed.disabled_message.empty());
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

void test_st_boss_rush_disabled_cli() {
    std::vector<std::string> storage = {"SpiritTracks.exe", "--boss-rush", "--boss-rush-mode=gauntlet"};
    std::vector<char*> argv;
    for (auto& s : storage) argv.push_back(s.data());

    const auto parsed = brh::parse_cli_args(int(argv.size()), argv.data(), br::BossGame::SpiritTracks);
    CHECK(!parsed.enabled);
    CHECK(parsed.disabled_message == "Boss Rush is coming soon for Spirit Tracks");

    // Without --boss-rush, Spirit Tracks starts normally with no disabled message.
    std::vector<std::string> plain_storage = {"SpiritTracks.exe"};
    std::vector<char*> plain_argv = {plain_storage[0].data()};
    const auto plain = brh::parse_cli_args(int(plain_argv.size()), plain_argv.data(), br::BossGame::SpiritTracks);
    CHECK(!plain.enabled);
    CHECK(plain.disabled_message.empty());
    std::printf("[PASS] test_st_boss_rush_disabled_cli\n");
}

void test_gauntlet_transition_and_win() {
    Harness h("gauntlet_win");
    auto cfg = br::BossRushConfig::for_preset(br::BossRushMode::FullPhGauntlet, br::DifficultyPreset::Normal);
    std::string err;
    CHECK(h.host.start_run(cfg, err));
    CHECK(h.ra_suppressed);
    h.complete_sandbox_entry();
    // Instant warp: no "Walk through any door or exit..." prompt.
    CHECK(h.host.status_banner() == "Get ready: Blaaz");
    CHECK(h.dev.last_mode_ == ntr::dev::WarpMode::Now);
    h.arrive_at_scene(43);

    CHECK(h.host.current_boss_name() == "Blaaz");
    CHECK(h.on_arena_arrive_calls == 1);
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

    // Clicking Next boss warps directly to boss 2; clock stays still until arrival.
    CHECK(h.host.advance_to_next_boss());
    CHECK(h.host.phase() == brh::RunPhase::WarpingToBoss);
    CHECK(h.host.status_banner() == "Get ready: Cyclok");
    h.fake.tel.death_flag_set = false;
    h.arrive_at_scene(42);
    CHECK(h.host.live_igt_text() == igt_on_kill);
    CHECK(h.host.current_boss_name() == "Cyclok");
    CHECK(h.on_arena_arrive_calls == 2);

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
    h.fake.tel.vehicle_hp = 0;  // vehicle destroyed on vehicle battle -> defeat results card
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

// The ship is hit and then sinks in a cutscene: its hearts count as lost, and the defeat is seen at once.
void test_ship_sinks_in_a_cutscene() {
    Harness h("ship_sinks");
    auto cfg = br::BossRushConfig::for_preset(br::BossRushMode::Practice, br::DifficultyPreset::Normal);
    cfg.practice_boss_id = "ph_cyclok";
    std::string err;
    CHECK(h.host.start_run(cfg, err));
    h.complete_sandbox_entry();
    h.fake.tel.is_vehicle_battle = true;
    h.fake.tel.vehicle_hp = 16;
    h.arrive_at_scene(42);
    CHECK(h.host.phase() == brh::RunPhase::ActiveFight);
    h.fake.tel.in_boss_arena = true;
    h.fake.tel.player_quarter_hearts = 24;
    h.fake.tel.is_vehicle_battle = true;
    h.fake.tel.vehicle_hp = 16;
    h.host.tick_frame();
    h.fake.tel.vehicle_hp = 12;
    h.host.tick_frame();
    CHECK(h.host.damage_taken_quarter_hearts() == 4);
    h.fake.tel.is_cutscene_active = true;
    h.host.tick_frame();
    CHECK(h.host.phase() == brh::RunPhase::ActiveFight);
    h.fake.tel.vehicle_hp = 0;
    h.host.tick_frame();
    CHECK(h.host.phase() == brh::RunPhase::PlayerDeadModal);
    CHECK(h.host.damage_taken_quarter_hearts() == 16);
    std::printf("[PASS] test_ship_sinks_in_a_cutscene\n");
}

// A ship that sank: the retry goes back to the run's start point, not through another room (the sea would be empty). With no
// start point it goes the old way, and a run without a sea fight keeps none.
void test_sunk_ship_goes_back_to_the_start() {
    for (const int back : {1, -1}) {
        Harness h(back == 1 ? "sunk_back" : "sunk_no_start", true, true);
        auto cfg = br::BossRushConfig::for_preset(br::BossRushMode::Practice, br::DifficultyPreset::Normal);
        cfg.practice_boss_id = "ph_cyclok";
        std::string err;
        CHECK(h.host.start_run(cfg, err));
        h.complete_sandbox_entry();
        h.fake.tel = {};
        h.fake.tel.player_quarter_hearts = 24;
        h.fake.tel.boss_hp = 100;
        h.fake.tel.is_vehicle_battle = true;
        h.fake.tel.vehicle_hp = 16;
        h.arrive_at_scene(42);
        CHECK(h.start_kept == 1);
        h.fake.tel.vehicle_hp = 0;
        h.host.tick_frame();
        CHECK(h.host.phase() == brh::RunPhase::PlayerDeadModal);
        const int calls = h.dev.warp_calls_;
        CHECK(h.host.retry_current_boss());
        CHECK(h.start_asked == 1);
        CHECK(h.dev.warp_calls_ == calls);
        h.host.tick_frame();  // (not back yet: the sunk ship is still there, and is no arrival)
        CHECK(h.host.phase() == brh::RunPhase::WarpingToBoss);
        h.start_back = back;
        if (back == 1) h.fake.tel.vehicle_hp = 16;
        h.host.tick_frame();
        CHECK(h.host.phase() == brh::RunPhase::WarpingToBoss);
        if (back == 1) {
            h.host.tick_frame();
            CHECK(h.host.phase() == brh::RunPhase::ActiveFight);
            CHECK(h.dev.warp_calls_ == calls);
            CHECK(h.start_kept == 1);
            CHECK(h.host.damage_taken_quarter_hearts() == 0);
        } else {
            CHECK(h.dev.warp_calls_ == calls + 1);
        }
    }
    Harness h("no_ship");
    auto cfg = br::BossRushConfig::for_preset(br::BossRushMode::Practice, br::DifficultyPreset::Normal);
    cfg.practice_boss_id = "ph_blaaz";
    std::string err;
    CHECK(h.host.start_run(cfg, err));
    h.complete_sandbox_entry();
    h.fake.tel = {};
    h.fake.tel.player_quarter_hearts = 24;
    h.fake.tel.boss_hp = 100;
    h.arrive_at_scene(43);
    CHECK(h.start_kept == 0);
    std::printf("[PASS] test_sunk_ship_goes_back_to_the_start\n");
}

// Bellum's fights follow one another without a jump: the game has taken Link to the next one by the time "Next boss" is
// pressed. The run goes on there, and to its end.
void test_game_goes_to_the_next_boss_itself() {
    Harness h("next_by_itself");
    auto cfg = br::BossRushConfig::for_preset(br::BossRushMode::FullPhGauntlet, br::DifficultyPreset::Normal);
    std::string err;
    CHECK(h.host.start_run(cfg, err));
    h.complete_sandbox_entry();
    h.fake.tel = {};
    h.fake.tel.in_boss_arena = true;
    h.fake.tel.player_quarter_hearts = 24;
    h.fake.tel.boss_hp = 100;
    h.arrive_at_scene(43);
    h.dev.at_ = {42, 0};
    h.fake.tel.death_flag_set = true;
    h.host.tick_frame();
    CHECK(h.host.phase() == brh::RunPhase::NextBossModal);
    h.fake.tel.death_flag_set = false;
    const int calls = h.dev.warp_calls_;
    CHECK(h.host.advance_to_next_boss());
    h.host.tick_frame();
    CHECK(h.dev.warp_calls_ == calls);
    CHECK(h.host.phase() == brh::RunPhase::ActiveFight);
    CHECK(h.host.current_boss_name() == "Cyclok");
    h.fake.tel.death_flag_set = true;
    h.host.tick_frame();
    CHECK(h.host.phase() == brh::RunPhase::SummaryScreen);
    std::printf("[PASS] test_game_goes_to_the_next_boss_itself\n");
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

    // Round 3 clock rules: clock starts immediately on arena arrival (with or without cutscene);
    // pauses during cutscene; leaving before a heart was lost AND before intro keeps clock running
    // and shows "Go back to Blaaz"; returning continues fight; leaving after damage or intro ends run.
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
        CHECK(h.host.phase() == brh::RunPhase::ActiveFight);

        // Walking around with no cutscene ticks the clock immediately.
        for (int i = 0; i < 6; ++i) h.host.tick_frame();
        const std::string igt_after_walk = h.host.live_igt_text();
        CHECK(igt_after_walk != "00:00.00");

        // Leaving before a heart was lost and before intro keeps clock running and warns.
        h.fake.tel.in_boss_arena = false;
        h.host.tick_frame();
        CHECK(h.host.phase() == brh::RunPhase::ActiveFight);
        CHECK(h.host.status_banner() == "Go back to Blaaz");
        for (int i = 0; i < 6; ++i) h.host.tick_frame();
        CHECK(h.host.live_igt_text() != igt_after_walk);

        // Returning to arena clears warning and continues fight.
        h.fake.tel.in_boss_arena = true;
        h.host.tick_frame();
        CHECK(h.host.status_banner().empty());

        // Cutscene pauses the clock.
        const std::string igt_before_cs = h.host.live_igt_text();
        h.fake.tel.is_cutscene_active = true;
        for (int i = 0; i < 12; ++i) h.host.tick_frame();
        CHECK(h.host.live_igt_text() == igt_before_cs);
        h.fake.tel.is_cutscene_active = false;

        // Being hit (!player_can_move) does NOT stop the clock.
        h.fake.tel.player_can_move = false;
        h.fake.tel.player_quarter_hearts = 20;
        for (int i = 0; i < 6; ++i) h.host.tick_frame();
        CHECK(h.host.live_igt_text() != igt_before_cs);

        // Leaving after intro/damage now ends the run.
        h.fake.tel.in_boss_arena = false;
        h.host.tick_frame();
        CHECK(h.host.phase() == brh::RunPhase::LeavingSandbox);
    }

    // Dying in full run -> no checkpoints (retry_current_boss refused),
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

    // Practice: retry_current_boss resets clock to 0; stop_run after death does not double-write history.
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

    // Marathon: carries remaining hearts over from boss 1 to boss 2.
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

    // The short scene of walking through a door, on the way in and on the way out, is not the boss's intro: stepping
    // back out only warns, and the fight goes on once Link is back.
    {
        Harness h("step_back_out");
        auto cfg = br::BossRushConfig::for_preset(br::BossRushMode::FullPhGauntlet, br::DifficultyPreset::Normal);
        std::string err;
        CHECK(h.host.start_run(cfg, err));
        h.complete_sandbox_entry();
        h.fake.tel = {};
        h.fake.tel.in_boss_arena = true;
        h.fake.tel.player_quarter_hearts = 24;
        h.fake.tel.boss_hp = 100;
        h.arrive_at_scene(43);
        for (int door = 0; door < 4; ++door) {
            h.fake.tel.in_boss_arena = true;
            h.fake.tel.is_cutscene_active = true;
            for (int i = 0; i < 30; ++i) h.host.tick_frame();
            h.fake.tel.is_cutscene_active = false;
            h.host.tick_frame();
            CHECK(h.host.status_banner().empty());
            h.fake.tel.is_cutscene_active = true;
            for (int i = 0; i < 40; ++i) h.host.tick_frame();
            h.fake.tel.is_cutscene_active = false;
            h.fake.tel.in_boss_arena = false;
            h.host.tick_frame();
            CHECK(h.host.phase() == brh::RunPhase::ActiveFight);
            CHECK(h.host.status_banner() == "Go back to Blaaz");
        }
    }

    // Leaving boss room during ActiveFight after intro ends the run and records "left".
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
        h.arrive_at_scene(43, true);  // intro seen
        h.host.tick_frame();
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

void test_retry_same_course_bounce_and_wait_leave() {
    Harness h("same_course_bounce");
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
    CHECK(h.on_arena_arrive_calls == 1);
    for (int i = 0; i < 10; ++i) h.host.tick_frame();

    // Die while still in scene 43 (Blaaz's arena).
    h.fake.tel.player_quarter_hearts = 0;
    h.host.tick_frame();
    CHECK(h.host.phase() == brh::RunPhase::PlayerDeadModal);

    // Retry while still in scene 43 -> must bounce via intermediate stop (boss_wind = 42),
    // show ready curtain, and NOT treat scene 43 as already arrived!
    CHECK(h.host.retry_current_boss());
    CHECK(h.host.phase() == brh::RunPhase::WarpingToBoss);
    CHECK(h.host.show_ready_curtain());
    CHECK(h.dev.last_scene_ == 42);  // intermediate stop

    // Still in scene 43 for a few frames before the bounce warp fires: must remain WarpingToBoss!
    for (int i = 0; i < 4; ++i) {
        h.host.tick_frame();
        CHECK(h.host.phase() == brh::RunPhase::WarpingToBoss);
        CHECK(h.host.live_igt_text() == "00:00.00");
        CHECK(h.host.damage_taken_quarter_hearts() == 0);
    }

    // Arrive at intermediate stop (scene 42): must NOT count as arrival, clock stays 0,
    // damage/death ignored, no extra history entry, and immediately issues warp to target 43.
    h.dev.at_ = {42, 0};
    h.dev.armed_ = false;
    h.fake.tel.player_quarter_hearts = 0;  // even 0 HP at intermediate stop must not kill
    h.host.tick_frame();
    CHECK(h.host.phase() == brh::RunPhase::WarpingToBoss);
    CHECK(h.dev.last_scene_ == 43);  // now warping to real target
    CHECK(h.host.live_igt_text() == "00:00.00");
    CHECK(h.host.damage_taken_quarter_hearts() == 0);
    CHECK(h.host.show_ready_curtain());

    // Now arrive at Blaaz (scene 43): curtain clears, hearts re-written, fight starts cleanly!
    h.dev.at_ = {43, 0};
    h.dev.armed_ = false;
    h.fake.tel.player_quarter_hearts = 24;
    h.host.tick_frame();
    CHECK(h.host.phase() == brh::RunPhase::ActiveFight);
    CHECK(!h.host.show_ready_curtain());
    CHECK(h.on_arena_arrive_calls == 2);
    CHECK(h.host.live_igt_text() == "00:00.00");
    std::printf("[PASS] test_retry_same_course_bounce_and_wait_leave\n");
}

void test_retry_waits_for_the_stop_to_load() {
    for (const bool never : {false, true}) {
        Harness h(never ? "stop_never_loads" : "stop_loads_slowly");
        auto cfg = br::BossRushConfig::for_preset(br::BossRushMode::Practice, br::DifficultyPreset::Normal);
        cfg.practice_boss_id = "ph_blaaz";
        std::string err;
        CHECK(h.host.start_run(cfg, err));
        h.complete_sandbox_entry();
        h.fake.tel = {};
        h.fake.tel.player_quarter_hearts = 24;
        h.fake.tel.boss_hp = 100;
        h.arrive_at_scene(43);
        h.fake.tel.player_quarter_hearts = 0;
        h.host.tick_frame();
        CHECK(h.host.phase() == brh::RunPhase::PlayerDeadModal);
        CHECK(h.host.retry_current_boss());
        CHECK(h.dev.last_scene_ == 42);

        // Link has left the arena, but the stop is still loading: no jump is asked for yet.
        const int calls = h.dev.warp_calls_;
        h.dev.at_ = {42, 0};
        h.dev.armed_ = false;
        h.fake.tel.in_boss_arena = false;
        h.fake.tel.is_loading_or_fading = true;
        for (int i = 0; i < 5; ++i) h.host.tick_frame();
        CHECK(h.dev.warp_calls_ == calls);
        CHECK(h.host.phase() == brh::RunPhase::WarpingToBoss);

        // The game refuses the jump for a few more frames: the run goes on and asks again.
        h.fake.tel.is_loading_or_fading = false;
        h.dev.refuse_warps_ = never ? 1000000 : 3;
        for (int i = 0; i < 3; ++i) {
            h.host.tick_frame();
            CHECK(h.host.phase() == brh::RunPhase::WarpingToBoss);
            CHECK(h.dev.last_scene_ == 42);
        }
        if (never) {  // ...but not for ever
            h.clock_ms += 20000;
            h.host.tick_frame();
            CHECK(h.host.phase() != brh::RunPhase::WarpingToBoss);
            continue;
        }
        h.host.tick_frame();
        CHECK(h.dev.last_scene_ == 43);
        h.fake.tel.player_quarter_hearts = 24;
        h.arrive_at_scene(43);
        CHECK(h.host.live_igt_text() == "00:00.00");
    }
    std::printf("[PASS] test_retry_waits_for_the_stop_to_load\n");
}

void test_win_during_cutscene_from_start() {
    Harness h("win_in_cutscene");
    auto cfg = br::BossRushConfig::for_preset(br::BossRushMode::Practice, br::DifficultyPreset::Normal);
    cfg.practice_boss_id = "ph_blaaz";
    std::string err;
    CHECK(h.host.start_run(cfg, err));
    h.complete_sandbox_entry();

    // Arrive while a cutscene is active and win flag rises during the cutscene.
    h.dev.at_ = {43, 0};
    h.dev.armed_ = false;
    h.fake.tel = {};
    h.fake.tel.in_boss_arena = true;
    h.fake.tel.is_cutscene_active = true;
    h.fake.tel.player_quarter_hearts = 24;
    h.fake.tel.boss_hp = 100;
    h.host.tick_frame();
    CHECK(h.host.phase() == brh::RunPhase::ActiveFight);
    // Clock stays paused during the cutscene.
    for (int i = 0; i < 10; ++i) h.host.tick_frame();
    CHECK(h.host.live_igt_text() == "00:00.00");

    // Boss dies during cutscene -> detected immediately!
    h.fake.tel.death_flag_set = true;
    h.host.tick_frame();
    CHECK(h.host.phase() == brh::RunPhase::BossDefeatedWaitCutscene);

    // Cutscene ends -> SummaryScreen.
    h.fake.tel.is_cutscene_active = false;
    h.host.tick_frame();
    CHECK(h.host.phase() == brh::RunPhase::SummaryScreen);
    std::printf("[PASS] test_win_during_cutscene_from_start\n");
}

void test_live_deltas_next_boss_and_results_win_and_death() {
    Harness h("deltas_and_results");
    auto cfg = br::BossRushConfig::for_preset(br::BossRushMode::FullPhGauntlet, br::DifficultyPreset::Normal);
    std::string err;

    // --- Run 1: No best run yet (Boss 1 = 120f + 4qh dmg, Boss 2 = 180f + 8qh dmg -> total 300f) ---
    CHECK(h.host.start_run(cfg, err));
    h.complete_sandbox_entry();
    h.fake.tel = {};
    h.fake.tel.in_boss_arena = true;
    h.fake.tel.player_can_move = true;
    h.fake.tel.player_quarter_hearts = 24;
    h.fake.tel.boss_hp = 100;
    h.arrive_at_scene(43);

    for (int i = 0; i < 60; ++i) h.host.tick_frame();
    h.fake.tel.player_quarter_hearts = 20;  // 4 qh lost on Blaaz
    for (int i = 0; i < 60; ++i) h.host.tick_frame();

    // No best run yet -> HUD row has no delta and no target.
    const auto hud1 = h.host.live_hud_view(4);
    CHECK(hud1.rows.size() == 2);
    CHECK(!hud1.rows[0].has_delta);
    CHECK(hud1.rows[0].target_text.empty());

    // Defeat Boss 1 -> Next Boss card has no "best" comparison yet.
    h.fake.tel.death_flag_set = true;
    h.host.tick_frame();
    CHECK(h.host.phase() == brh::RunPhase::NextBossModal);
    const auto nb1 = h.host.next_boss_card();
    CHECK(nb1.this_fight_line.find("This fight:") == 0);
    CHECK(nb1.this_fight_line.find("best") == std::string::npos);
    CHECK(nb1.run_delta_line.empty());

    CHECK(h.host.advance_to_next_boss());
    h.fake.tel.death_flag_set = false;
    h.fake.tel.player_quarter_hearts = 24;
    h.arrive_at_scene(42);
    for (int i = 0; i < 90; ++i) h.host.tick_frame();
    h.fake.tel.player_quarter_hearts = 16;  // 8 qh lost on Cyclok
    for (int i = 0; i < 90; ++i) h.host.tick_frame();
    h.fake.tel.death_flag_set = true;
    h.host.tick_frame();
    CHECK(h.host.phase() == brh::RunPhase::SummaryScreen);

    const auto sum1 = h.host.summary_card();
    CHECK(sum1.won);
    CHECK(sum1.is_new_pb);
    CHECK(sum1.title == "All 2 bosses beaten");
    CHECK(sum1.splits.size() == 2);
    CHECK(sum1.splits[0].hearts_lost_qh == 4);
    CHECK(sum1.splits[1].hearts_lost_qh == 8);
    CHECK(sum1.retry_label == "Start over");
    CHECK(sum1.exit_label == "Exit to your save");

    // --- Run 2 (Start over): Ahead on Boss 1 (60f vs 120f), then die on Boss 2 ---
    CHECK(h.host.retry_gauntlet());
    h.fake.tel.death_flag_set = false;
    h.fake.tel.player_quarter_hearts = 24;
    h.arrive_at_scene(43);

    // Mid-fight while ahead (30f < 120f): HUD shows target time, no delta yet.
    for (int i = 0; i < 30; ++i) h.host.tick_frame();
    const auto hud2_ahead = h.host.live_hud_view(4);
    CHECK(!hud2_ahead.rows[0].has_delta);
    CHECK(!hud2_ahead.rows[0].target_text.empty());

    // Defeat Boss 1 at 60f (60f ahead of 120f best).
    for (int i = 0; i < 30; ++i) h.host.tick_frame();
    h.fake.tel.death_flag_set = true;
    h.host.tick_frame();
    CHECK(h.host.phase() == brh::RunPhase::NextBossModal);
    const auto nb2 = h.host.next_boss_card();
    CHECK(nb2.has_fight_delta && nb2.fight_is_ahead);
    CHECK(nb2.this_fight_line.find("best ") != std::string::npos);
    CHECK(nb2.has_run_delta && nb2.run_is_ahead);
    CHECK(nb2.run_delta_line.find("ahead of your best") != std::string::npos);

    // Advance to Boss 2, run past total PB (60 + 280 = 340 > 300 -> live growing '+'), then die.
    CHECK(h.host.advance_to_next_boss());
    h.fake.tel.death_flag_set = false;
    h.fake.tel.player_quarter_hearts = 24;
    h.arrive_at_scene(42);
    for (int i = 0; i < 280; ++i) h.host.tick_frame();
    const auto hud2_behind = h.host.live_hud_view(4);
    CHECK(hud2_behind.rows[0].is_cleared && hud2_behind.rows[0].has_delta && hud2_behind.rows[0].is_ahead);
    CHECK(hud2_behind.rows[1].is_current && hud2_behind.rows[1].has_delta && !hud2_behind.rows[1].is_ahead);
    CHECK(!hud2_behind.rows[1].delta_text.empty() && hud2_behind.rows[1].delta_text[0] == '+');

    // Die on Boss 2 -> unified defeat results card.
    h.fake.tel.player_quarter_hearts = 0;
    h.host.tick_frame();
    CHECK(h.host.phase() == brh::RunPhase::PlayerDeadModal);
    const auto sum_loss = h.host.summary_card();
    CHECK(!sum_loss.won);
    CHECK(!sum_loss.is_new_pb);  // Lost run is never a new best time.
    CHECK(sum_loss.title == "Defeated by Cyclok, boss 2 of 2");
    // Total delta compares ONLY beaten bosses (Boss 1 was 60f vs 120f -> ahead!).
    CHECK(sum_loss.has_total_delta && sum_loss.total_is_ahead);
    CHECK(sum_loss.splits.size() == 2);
    CHECK(!sum_loss.splits[0].is_lost && sum_loss.splits[0].is_cleared);
    CHECK(sum_loss.splits[1].is_lost);
    CHECK(sum_loss.splits[1].boss_name == "Cyclok");
    CHECK(sum_loss.splits[1].time_text != "00:00.00");
    CHECK(sum_loss.retry_label == "Start over");
    CHECK(sum_loss.exit_label == "Exit to your save");
    std::printf("[PASS] test_live_deltas_next_boss_and_results_win_and_death\n");
}

}  // namespace

int main() {
    test_cli_round_trip();
    test_st_boss_rush_disabled_cli();
    test_gauntlet_transition_and_win();
    test_vehicle_death_and_last_attempt();
    test_ship_sinks_in_a_cutscene();
    test_sunk_ship_goes_back_to_the_start();
    test_game_goes_to_the_next_boss_itself();
    test_region_gate_and_new_rules();
    test_retry_same_course_bounce_and_wait_leave();
    test_retry_waits_for_the_stop_to_load();
    test_win_during_cutscene_from_start();
    test_live_deltas_next_boss_and_results_win_and_death();
    std::printf("All BossRushHost v2 tests passed.\n");
    return 0;
}
