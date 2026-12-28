// Release-safe tests for PH Boss Rush adapter against the real ph_warp.cpp course table
// and simulated USA/AZEE guest RAM.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>

#include "boss_manifest.hpp"
#include "ntr/recomp.h"
#include "ph_boss_rush.hpp"
#include "ph_warp.hpp"

// Stubs for ph_warp.cpp symbols referenced only by ph::warp::take() (not exercised here).
extern "C" {
uint32_t ntr_read8_slow(NtrCpu*, uint32_t) { return 0; }
uint32_t ntr_read32_slow(NtrCpu*, uint32_t) { return 0; }
void ntr_write8_slow(NtrCpu*, uint32_t, uint32_t) {}
void ntr_write32_slow(NtrCpu*, uint32_t, uint32_t) {}
}

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            std::fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            std::exit(1);                                                                          \
        }                                                                                          \
    } while (0)

namespace {

struct FakeRam {
    std::unordered_map<uint32_t, uint32_t> words;
    uint32_t peek32(uint32_t addr) const {
        auto it = words.find(addr & ~3u);
        return it == words.end() ? 0u : it->second;
    }
    bool poke32(uint32_t addr, uint32_t val) {
        words[addr & ~3u] = val;
        return true;
    }
    void set_adv_bit(uint32_t adv_base, uint32_t byte_idx, uint8_t mask) {
        const uint32_t aligned = (adv_base + byte_idx) & ~3u;
        const uint32_t shift = 8u * ((adv_base + byte_idx) & 3u);
        words[aligned] |= (uint32_t(mask) << shift);
    }
};

std::filesystem::path find_repo_root() {
    auto p = std::filesystem::current_path();
    for (int i = 0; i < 6; ++i) {
        if (std::filesystem::exists(p / "data/boss_rush/ph_bosses.json")) return p;
        if (!p.has_parent_path()) break;
        p = p.parent_path();
    }
    return std::filesystem::current_path();
}

void test_real_ph_warp_table() {
    ntr::remaster::boss_rush::BossManifest ph;
    std::string err;
    CHECK(ntr::remaster::boss_rush::load_boss_manifest_file(
        find_repo_root() / "data/boss_rush/ph_bosses.json", ph, err));
    CHECK(ph.bosses.size() == 10);
    for (const auto& b : ph.bosses) {
        const int id = ph::warp::parse_course(b.warp_request.scene);
        CHECK(id >= 42 && id <= 51);
    }
    std::printf("[PASS] test_real_ph_warp_table\n");
}

void test_ph_adapter_loadout_and_defeat_detection() {
    constexpr uint32_t kMm = 0x02100000u;
    constexpr uint32_t kCourse = 0x02100100u;
    constexpr uint32_t kAdv = 0x02101000u;
    constexpr uint32_t kIm = 0x02102000u;
    constexpr uint32_t kPm = 0x02103000u;
    constexpr uint32_t kLink = 0x02104000u;

    FakeRam ram;
    ram.poke32(ph::boss_rush::kGameModeId, 2u);
    ram.poke32(ph::boss_rush::kPtrMapManager, kMm);
    ram.poke32(kMm, kCourse);
    ram.poke32(kCourse, uint32_t(ph::boss_rush::kStageBlaaz));
    ram.poke32(ph::boss_rush::kPtrAdvFlags, kAdv);
    ram.poke32(ph::boss_rush::kPtrItemManager, kIm);
    ram.poke32(ph::boss_rush::kPtrPlayerManager, kPm);
    ram.poke32(ph::boss_rush::kPtrPlayerLink, kLink);
    // Simulate Link's actor holding the save file's stale health (28 quarter-hearts).
    ram.poke32(kLink + 0x08u, 28u << 16);

    ph::boss_rush::PhBossStateAdapter adapter;
    adapter.set_region_supported(true);
    adapter.set_memory_callbacks(
        [&](uint32_t a) { return ram.peek32(a); },
        [&](uint32_t a, uint32_t v) { return ram.poke32(a, v); });

    // Write 3-Heart Hero loadout + Boomerang + Phantom Hourglass.
    ntr::remaster::boss_rush::BossLoadoutState load;
    load.max_quarter_hearts = 12;
    load.current_quarter_hearts = 12;
    load.items.insert({"sword", "boomerang", "phantom_hourglass"});
    adapter.write_loadout(load);

    const uint32_t pm_word = ram.peek32(kPm);
    CHECK((pm_word & 0xFFFFu) == 12u);          // max_health
    CHECK(((pm_word >> 16) & 0xFFFFu) == 12u);  // health
    CHECK(((ram.peek32(kLink + 0x08u) >> 16) & 0xFFFFu) == 12u);  // actor health synced

    // Simulate room load overwriting both PlayerManager and actor health back to 28, then reapply on arrival.
    ram.poke32(kPm, (28u << 16) | 28u);
    ram.poke32(kLink + 0x08u, 28u << 16);
    adapter.reapply_health();
    CHECK((ram.peek32(kPm) & 0xFFFFu) == 12u);
    CHECK(((ram.peek32(kPm) >> 16) & 0xFFFFu) == 12u);
    CHECK(((ram.peek32(kLink + 0x08u) >> 16) & 0xFFFFu) == 12u);

    // Null actor pointer must not be dereferenced / written.
    ram.poke32(ph::boss_rush::kPtrPlayerLink, 0u);
    ram.poke32(kPm, (28u << 16) | 28u);
    adapter.reapply_health();
    CHECK(((ram.peek32(kPm) >> 16) & 0xFFFFu) == 12u);
    ram.poke32(ph::boss_rush::kPtrPlayerLink, kLink);
    CHECK((ram.peek32(kIm + ph::boss_rush::kImItemFlags) & (1u << 2)) != 0u);  // boomerang
    CHECK(ram.peek32(kIm + ph::boss_rush::kImHourglassFrames) == ph::boss_rush::kMaxHourglassFrames);

    // Sample Blaaz telemetry before and after defeat flag rise.
    ntr::remaster::boss_rush::BossManifestEntry blaaz;
    blaaz.boss_id = "ph_blaaz";
    blaaz.victory_condition.kind = ntr::remaster::boss_rush::VictoryKind::BossHpZero;
    blaaz.victory_condition.target_phase = 1;

    auto t0 = adapter.sample_telemetry(blaaz);
    CHECK(t0.in_boss_arena && t0.player_quarter_hearts == 12 && t0.boss_hp > 0);
    ram.set_adv_bit(kAdv, 3, 0x20u);
    auto t1 = adapter.sample_telemetry(blaaz);
    CHECK(t1.boss_hp == 0 && t1.death_flag_set);

    // Clear Blaaz defeated flag (simulates entering boss on a finished save or second run).
    for (int i = 0; i < ph::boss_rush::kMinStableInGameFrames - 1; ++i) {
        CHECK(!adapter.is_in_game_for_course(ph::boss_rush::kStageBlaaz));
    }
    CHECK(adapter.is_in_game_for_course(ph::boss_rush::kStageBlaaz));
    CHECK(adapter.clear_blaaz_defeated_flag());
    CHECK((ram.peek32(kAdv) & (0x20u << 24)) == 0u);
    auto t2 = adapter.sample_telemetry(blaaz);
    CHECK(!t2.death_flag_set && t2.boss_hp > 0);
    ram.set_adv_bit(kAdv, 3, 0x20u);
    auto t3 = adapter.sample_telemetry(blaaz);
    CHECK(t3.boss_hp == 0 && t3.death_flag_set);

    // Verify Bellum 1 -> 2 stage transition.
    adapter.reset_trackers();
    ntr::remaster::boss_rush::BossManifestEntry b1;
    b1.boss_id = "ph_bellum_phase1";
    b1.victory_condition.kind = ntr::remaster::boss_rush::VictoryKind::PhaseTransition;
    b1.victory_condition.target_phase = 2;
    ram.poke32(kCourse, uint32_t(ph::boss_rush::kStageBellum1));
    CHECK(!adapter.sample_telemetry(b1).phase_transition_triggered);
    ram.poke32(kCourse, uint32_t(ph::boss_rush::kStageBellum2));
    CHECK(adapter.sample_telemetry(b1).phase_transition_triggered);

    // Verify Europe gating safely disables RAM access.
    ph::boss_rush::PhBossStateAdapter eu;
    eu.set_region_supported(false);
    eu.set_memory_callbacks(
        [&](uint32_t) -> uint32_t { CHECK(false); return 0; },
        [&](uint32_t, uint32_t) -> bool { CHECK(false); return false; });
    eu.write_loadout(load);
    CHECK(!eu.sample_telemetry(blaaz).in_boss_arena);
    std::printf("[PASS] test_ph_adapter_loadout_and_defeat_detection\n");
}

}  // namespace

void test_in_game_rejects_title_and_unstable_course() {
    constexpr uint32_t kMm = 0x02100000u;
    constexpr uint32_t kCourse = 0x02100100u;
    constexpr uint32_t kPm = 0x02103000u;

    FakeRam ram;
    // Title screen as observed in the real game: mode 2 + valid PlayerManager + demo_title (53).
    ram.poke32(ph::boss_rush::kGameModeId, 2u);
    ram.poke32(ph::boss_rush::kPtrPlayerManager, kPm);
    ram.poke32(ph::boss_rush::kPtrMapManager, kMm);
    ram.poke32(kMm, kCourse);
    ram.poke32(kCourse, 53u);

    ph::boss_rush::PhBossStateAdapter adapter;
    adapter.set_region_supported(true);
    adapter.set_memory_callbacks(
        [&](uint32_t a) { return ram.peek32(a); },
        [&](uint32_t a, uint32_t v) { return ram.poke32(a, v); });

    // Demo courses 52..55 (op, title, end, chase), -1, and 71 must never be in_game.
    for (int c : {52, 53, 54, 55, -1, 71}) {
        ram.poke32(kCourse, uint32_t(c));
        for (int i = 0; i < 80; ++i) {
            CHECK(!adapter.is_in_game_for_course(c));
        }
    }

    // Wrong game mode or invalid player pointer must never be in_game.
    ram.poke32(ph::boss_rush::kGameModeId, 1u);
    for (int i = 0; i < 80; ++i) CHECK(!adapter.is_in_game_for_course(11));
    ram.poke32(ph::boss_rush::kGameModeId, 2u);
    ram.poke32(ph::boss_rush::kPtrPlayerManager, 0u);
    for (int i = 0; i < 80; ++i) CHECK(!adapter.is_in_game_for_course(11));
    ram.poke32(ph::boss_rush::kPtrPlayerManager, kPm);

    // Unstable course (switches mid-load) resets the 60-frame counter.
    for (int i = 0; i < 50; ++i) CHECK(!adapter.is_in_game_for_course(11));
    for (int i = 0; i < 59; ++i) CHECK(!adapter.is_in_game_for_course(43));
    CHECK(adapter.is_in_game_for_course(43));

    // Reset clears stability.
    adapter.reset_in_game_tracker();
    CHECK(!adapter.is_in_game_for_course(43));

    std::printf("[PASS] test_in_game_rejects_title_and_unstable_course\n");
}

int main() {
    test_real_ph_warp_table();
    test_ph_adapter_loadout_and_defeat_detection();
    test_in_game_rejects_title_and_unstable_course();
    std::printf("All PH Boss Rush tests passed!\n");
    return 0;
}
