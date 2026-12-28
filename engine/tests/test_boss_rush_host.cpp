// Release-safe tests for unified BossRushHost (v2):
// - CLI serialize/parse round-trip
// - SaveSink sandbox isolation & region gating
// - Full multi-boss gauntlet transition (Boss 1 -> BossClearedHold -> Boss 2 -> SummaryScreen)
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
        hooks.apply_extra_damage = [this](int qh) {
            extra_damage_calls++;
            extra_damage_total += qh;
        };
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

    void arrive_at_scene(int scene) {
        dev.at_ = {scene, 0};
        dev.armed_ = false;
        fake.tel.in_boss_arena = true;
        fake.tel.is_loading_or_fading = false;
        host.tick_frame();
        CHECK(host.phase() == brh::RunPhase::ActiveFight);
    }
};

void test_cli_round_trip() {
    auto cfg = br::BossRushConfig::for_preset(br::BossRushMode::Practice, br::DifficultyPreset::ThreeHeartHero);
    cfg.practice_boss_id = "ph_cyclok";
    cfg.order = br::BossOrder::Shuffled;
    const auto args = brh::serialize_cli_args(cfg);

    std::vector<std::string> storage;
    storage.push_back("PhantomHourglass.exe");
    storage.insert(storage.end(), args.begin(), args.end());
    std::vector<char*> argv;
    for (auto& s : storage) argv.push_back(s.data());

    const auto parsed = brh::parse_cli_args(int(argv.size()), argv.data(), br::BossGame::PhantomHourglass);
    CHECK(parsed.enabled);
    CHECK(parsed.config.mode == br::BossRushMode::Practice);
    CHECK(parsed.config.preset == br::DifficultyPreset::ThreeHeartHero);
    CHECK(parsed.config.practice_boss_id == "ph_cyclok");
    CHECK(parsed.config.order == br::BossOrder::Shuffled);
    std::printf("[PASS] test_cli_round_trip\n");
}

void test_gauntlet_transition_and_win() {
    Harness h("gauntlet_win");
    auto cfg = br::BossRushConfig::for_preset(br::BossRushMode::FullPhGauntlet, br::DifficultyPreset::Standard);
    std::string err;
    CHECK(h.host.start_run(cfg, err));
    CHECK(h.ra_suppressed);
    h.complete_sandbox_entry();
    h.arrive_at_scene(43);

    CHECK(h.host.current_boss_name() == "Blaaz");
    h.fake.tel = {};
    h.fake.tel.in_boss_arena = true;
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

    // Defeat boss 1 -> BossClearedHold -> warp to boss 2
    h.fake.tel.death_flag_set = true;
    h.host.tick_frame();
    CHECK(h.host.phase() == brh::RunPhase::BossClearedHold);

    for (uint64_t i = 0; i < brh::BossRushHost::kBossClearedHoldFrames; ++i) {
        h.host.tick_frame();
    }
    CHECK(h.host.phase() == brh::RunPhase::WarpingToBoss);
    h.arrive_at_scene(42);
    CHECK(h.host.current_boss_name() == "Cyclok");

    // Defeat boss 2 -> SummaryScreen + persisted LastAttemptRecord (won)
    h.fake.tel.death_flag_set = true;
    h.host.tick_frame();
    CHECK(h.host.phase() == brh::RunPhase::SummaryScreen);

    const auto loaded = brh::load_last_attempt(h.dir, br::BossGame::PhantomHourglass);
    CHECK(loaded.valid);
    CHECK(loaded.won);
    CHECK(loaded.boss_reached_index == 2);
    CHECK(loaded.died_on_boss_name.empty());
    std::printf("[PASS] test_gauntlet_transition_and_win\n");
}

void test_vehicle_death_and_last_attempt() {
    Harness h("vehicle_death");
    auto cfg = br::BossRushConfig::for_preset(br::BossRushMode::Practice, br::DifficultyPreset::GlassCannon);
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

void test_region_gate_and_extra_damage() {
    {
        Harness h("europe_gate", false);
        std::string err;
        CHECK(!h.host.start_boss("ph_blaaz", err));
        CHECK(err == "USA ROM only");
        CHECK(!h.ra_suppressed);
    }
    {
        Harness h("extra_dmg");
        auto cfg = br::BossRushConfig::for_preset(br::BossRushMode::Practice, br::DifficultyPreset::Custom);
        cfg.practice_boss_id = "ph_blaaz";
        cfg.incoming_damage_mult = 2.0f;
        std::string err;
        CHECK(h.host.start_run(cfg, err));
        h.complete_sandbox_entry();
        h.arrive_at_scene(43);

        h.fake.tel = {};
        h.fake.tel.in_boss_arena = true;
        h.fake.tel.player_quarter_hearts = 20;
        h.host.tick_frame();
        h.fake.tel.player_quarter_hearts = 16;  // took 4 qh -> 2x should subtract 4 extra qh
        h.host.tick_frame();
        CHECK(h.extra_damage_calls == 1);
        CHECK(h.extra_damage_total == 4);
    }
    std::printf("[PASS] test_region_gate_and_extra_damage\n");
}

}  // namespace

int main() {
    test_cli_round_trip();
    test_gauntlet_transition_and_win();
    test_vehicle_death_and_last_attempt();
    test_region_gate_and_extra_damage();
    std::printf("All BossRushHost v2 tests passed.\n");
    return 0;
}
