// Unit tests for engine/remaster/rando/: JSON world loading, Boolean logic solver, deterministic seed generation,
// 100% reachability across presets/seeds, RandoRuntimeController interception/sidecar/toast/0-overhead Classic mode,
// Phase 2 IRandoMutator hooks, and menu/RA Hardcore gating.
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_map>
#include <vector>

#include "melon_game_memory_bridge.hpp"
#include "menu_model.hpp"
#include "ph_game_state_adapter.hpp"
#include "rando_runtime_controller.hpp"
#include "rando_seed_generator.hpp"
#include "rando_spoiler.hpp"
#include "rando_world.hpp"
#include "setting_defaults.hpp"
#include "st_game_state_adapter.hpp"

using namespace ntr::remaster::hooks;
using namespace ntr::remaster::rando;
using namespace ntr::backend::melonds;

namespace {

int g_failures = 0;

#define CHECK(cond)                                                                           \
    do {                                                                                      \
        if (!(cond)) {                                                                        \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);     \
            ++g_failures;                                                                     \
        }                                                                                     \
    } while (0)

struct MockRam {
    std::vector<uint8_t> main_ram = std::vector<uint8_t>(kMainRamSize, 0);
    std::vector<uint8_t> dtcm = std::vector<uint8_t>(kDtcmSize, 0);
    uint64_t reads = 0;
    uint64_t writes = 0;

    uint32_t peek32(uint32_t addr) {
        ++reads;
        addr &= ~3u;
        if (is_in_main_ram(addr, 4)) {
            uint32_t v = 0;
            std::memcpy(&v, &main_ram[addr - kMainRamBase], 4);
            return v;
        }
        if (is_in_dtcm(addr, 4)) {
            uint32_t v = 0;
            std::memcpy(&v, &dtcm[addr - kDtcmBase], 4);
            return v;
        }
        return 0;
    }

    bool poke32(uint32_t addr, uint32_t v) {
        ++writes;
        addr &= ~3u;
        if (is_in_main_ram(addr, 4)) {
            std::memcpy(&main_ram[addr - kMainRamBase], &v, 4);
            return true;
        }
        if (is_in_dtcm(addr, 4)) {
            std::memcpy(&dtcm[addr - kDtcmBase], &v, 4);
            return true;
        }
        return false;
    }

    MelonGameMemoryBridge make_bridge(const std::string& code) {
        return MelonGameMemoryBridge(
            [this](uint32_t a) { return peek32(a); },
            [this](uint32_t a, uint32_t v) { return poke32(a, v); },
            identify_rom(code));
    }
};

void test_logic_evaluator() {
    std::unordered_map<std::string, int> inv;
    CHECK(evaluate_logic("true", inv));
    CHECK(!evaluate_logic("false", inv));
    CHECK(!evaluate_logic("progressive_sword", inv));

    inv["progressive_sword"] = 1;
    inv["small_key"] = 2;
    CHECK(evaluate_logic("progressive_sword", inv));
    CHECK(evaluate_logic("progressive_sword && has(small_key, 2)", inv));
    CHECK(!evaluate_logic("progressive_sword && has(small_key, 3)", inv));
    CHECK(evaluate_logic("(bombs || progressive_sword) && !bow", inv));
}

void test_world_json_and_solver_determinism() {
    WorldDefinition ph_world;
    WorldDefinition st_world;

#ifdef NTR_RANDO_DATA_DIR
    std::string err;
    const std::string ph_path = std::string(NTR_RANDO_DATA_DIR) + "/ph_world.json";
    const std::string st_path = std::string(NTR_RANDO_DATA_DIR) + "/st_world.json";
    CHECK(load_world_from_file(ph_path, ph_world, &err));
    CHECK(load_world_from_file(st_path, st_world, &err));
    CHECK(ph_world.locations.size() >= 50);
    CHECK(st_world.locations.size() >= 40);
#else
    ph_world = load_builtin_world(GameId::PhantomHourglass);
    st_world = load_builtin_world(GameId::SpiritTracks);
#endif

    // Determinism check: identical seed + config -> identical hash, placements, and spoiler logs.
    RandoConfig cfg;
    cfg.enabled = true;
    cfg.seed = "PHANTOM7";
    cfg.apply_preset(RandoPreset::Standard);

    const GeneratedSeed s1 = RandoSeedGenerator::generate(ph_world, cfg);
    const GeneratedSeed s2 = RandoSeedGenerator::generate(ph_world, cfg);
    CHECK(s1.solvable);
    CHECK(s2.solvable);
    CHECK(s1.seed_hash == s2.seed_hash);
    CHECK(s1.placements.size() == s2.placements.size());
    CHECK(format_spoiler_json(s1) == format_spoiler_json(s2));
    CHECK(format_spoiler_text(s1) == format_spoiler_text(s2));

    // Stress-test 25 distinct seeds across all 3 presets for BOTH PH and ST (100% beatable guarantee).
    const RandoPreset presets[3] = {RandoPreset::Standard, RandoPreset::Keysanity, RandoPreset::QuickRun};
    for (int i = 0; i < 25; ++i) {
        RandoConfig run_cfg;
        run_cfg.enabled = true;
        run_cfg.seed = generate_random_seed_string(0x1000ULL + uint64_t(i) * 7919ULL);
        run_cfg.apply_preset(presets[i % 3]);

        GeneratedSeed ph_seed = RandoSeedGenerator::generate(ph_world, run_cfg);
        CHECK(ph_seed.solvable);
        CHECK(RandoSeedGenerator::verify_solvable(ph_world, ph_seed));

        GeneratedSeed st_seed = RandoSeedGenerator::generate(st_world, run_cfg);
        CHECK(st_seed.solvable);
        CHECK(RandoSeedGenerator::verify_solvable(st_world, st_seed));
    }
}

void test_controller_classic_zero_overhead_and_interception() {
    MockRam ram;
    auto bridge = ram.make_bridge("AZEE");
    PHGameStateAdapter adapter(bridge);

    constexpr uint32_t kAdvBase = 0x021B553Cu;
    constexpr uint32_t kImBase  = 0x021C0000u;
    constexpr uint32_t kPmBase  = 0x021C1000u;
    bridge.write_u32(0x027E0618u, 2u);
    bridge.write_u32(0x027E0F74u, kAdvBase);
    bridge.write_u32(0x027E0FB4u, kImBase);
    bridge.write_u32(0x027E0FBCu, kPmBase);
    bridge.write_u32(kAdvBase - 0x26E8u, 11u);

    const WorldDefinition world = load_builtin_world(GameId::PhantomHourglass);
    RandoRuntimeController ctrl(adapter);

    // Classic mode (OFF): zero memory reads/writes on tick(), RA Hardcore still allowed.
    RandoConfig off_cfg;
    off_cfg.enabled = false;
    CHECK(ctrl.start_session(world, off_cfg));
    CHECK(!ctrl.is_active());
    CHECK(!ctrl.disables_ra_hardcore());
    const uint64_t reads_before = ram.reads;
    const uint64_t writes_before = ram.writes;
    for (int f = 0; f < 120; ++f) ctrl.tick();
    CHECK(ram.reads == reads_before);
    CHECK(ram.writes == writes_before);

    // Active mode: check interception, toast, sidecar persistence, spoiler export, anti-softlock warp.
    const std::filesystem::path tmp_dir = std::filesystem::temp_directory_path() / "pt_rando_unit_test";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);

    RandoConfig on_cfg;
    on_cfg.enabled = true;
    on_cfg.seed = "TRIFORCE";
    on_cfg.anti_softlock = true;
    CHECK(ctrl.start_session(world, on_cfg, tmp_dir.string()));
    CHECK(ctrl.is_active());
    CHECK(ctrl.disables_ra_hardcore());
    CHECK(ctrl.current_toast() != nullptr);

    // Trigger check for Mercay Oshus's Sword chest.
    const ItemId expected_reward = ctrl.active_seed().location_to_item.at("ph_mercay_oshus_sword");
    CheckEvent ev;
    ev.location_id = "ph_mercay_oshus_sword";
    ev.source = CheckSource::Chest;
    ev.map_id = 11;
    ev.room_id = 0;
    ev.vanilla_item = ItemId::ProgressiveSword;
    ctrl.handle_check_event(ev);

    CHECK(ctrl.is_location_checked("ph_mercay_oshus_sword"));
    CHECK(ctrl.checked_count() == 1);
    if (expected_reward != ItemId::ProgressiveSword) {
        CHECK(ev.suppress_vanilla);
    }

    // Export spoiler log (.txt and .json).
    std::string txt_path, json_path;
    CHECK(ctrl.export_spoiler_log((tmp_dir / "spoilers").string(), &txt_path, &json_path));
    CHECK(std::filesystem::exists(txt_path));
    CHECK(std::filesystem::exists(json_path));

    // Reloading session with same seed restores sidecar checked state.
    RandoRuntimeController ctrl2(adapter);
    CHECK(ctrl2.start_session(world, on_cfg, tmp_dir.string()));
    CHECK(ctrl2.is_location_checked("ph_mercay_oshus_sword"));
    CHECK(ctrl2.checked_count() == 1);

    // Anti-softlock warp delegates to native warp handler.
    bool warped = false;
    adapter.SetNativeWarpHandler([&](const WarpRequest& req) {
        warped = (req.map_id == 11 && req.room_id == 0 && req.entrance_id == 0);
        return warped;
    });
    CHECK(ctrl2.request_safe_return_to_entrance());
    CHECK(warped);

    std::filesystem::remove_all(tmp_dir, ec);
}

void test_phase2_mutator_hooks() {
    struct CountingMutator final : public IRandoMutator {
        mutable int calls = 0;
        const char* name() const override { return "test_mutator"; }
        bool enabled_for(const RandoConfig& cfg) const override { return cfg.shuffle_entrances; }
        void mutate_world(WorldDefinition&, uint64_t) const override { ++calls; }
    };

    const WorldDefinition world = load_builtin_world(GameId::SpiritTracks);
    CountingMutator mut;
    RandoConfig cfg;
    cfg.enabled = true;
    cfg.seed = "MUTATE01";
    cfg.shuffle_entrances = false;
    RandoSeedGenerator::generate(world, cfg, {&mut});
    CHECK(mut.calls == 0);

    cfg.shuffle_entrances = true;
    RandoSeedGenerator::generate(world, cfg, {&mut});
    CHECK(mut.calls == 1);
}

void test_menu_and_ra_hardcore_gating() {
    CHECK(ntr::kRandomizerDefault == false);
    CHECK(ntr::ra_hardcore_allowed(false) == true);
    CHECK(ntr::ra_hardcore_allowed(true) == false);

    for (ntr::MenuGame g : {ntr::MenuGame::PhantomHourglass, ntr::MenuGame::SpiritTracks}) {
        ntr::MenuState s;
        s.game = g;
        CHECK(!s.rando_enabled);

        const auto rows = ntr::build_rows(s, ntr::MenuTab::Game, ntr::MenuPage::Main);
        int found = 0;
        for (const auto& r : rows) {
            if (std::strncmp(r.key, "rando.", 6) == 0) ++found;
        }
        CHECK(found == 8);

        CHECK(ntr::choose_row(ntr::kRowRandoEnabled, 1, s) == ntr::MenuResult::Changed);
        CHECK(s.rando_enabled);
        CHECK(!ntr::ra_hardcore_allowed(s.rando_enabled));
        CHECK(ntr::choose_row(ntr::kRowRandoSeed, 0, s) == ntr::MenuResult::RandoGenerateSeed);
        CHECK(ntr::choose_row(ntr::kRowRandoExportSpoiler, 0, s) == ntr::MenuResult::RandoExportSpoiler);
    }
}

}  // namespace

int main() {
    test_logic_evaluator();
    test_world_json_and_solver_determinism();
    test_controller_classic_zero_overhead_and_interception();
    test_phase2_mutator_hooks();
    test_menu_and_ra_hardcore_gating();
    if (g_failures > 0) {
        std::fprintf(stderr, "test_randomizer: %d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("test_randomizer: all checks passed\n");
    return 0;
}
