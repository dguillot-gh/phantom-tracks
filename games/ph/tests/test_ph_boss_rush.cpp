// Release-safe tests for PH Boss Rush adapter against the real ph_warp.cpp course table
// and simulated USA/AZEE guest RAM.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>

#include "boss_loadout_injector.hpp"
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

    // Bellum's sea fight: the player's object is the ship. Its hearts are read there, and Link's never written to it.
    {
        ntr::remaster::boss_rush::BossManifestEntry sea;
        sea.boss_id = "ph_bellum_ghost_ship";
        sea.arena_reset_state.vehicle_mode = "ship_cannon";
        adapter.reset_trackers();
        const uint32_t hw = kLink + 8u, before = ram.peek32(hw);
        ram.poke32(kPm + 4u, (16u << 16) | 16u);
        ram.poke32(hw, 0u);  // (still loading)
        CHECK(adapter.sample_telemetry(sea).vehicle_hp == 16);
        ram.poke32(hw, 12u << 16);
        adapter.reapply_health();
        CHECK(ram.peek32(hw) == (12u << 16));
        CHECK(adapter.sample_telemetry(sea).vehicle_hp == 12);
        ram.poke32(hw, 0u);
        CHECK(adapter.sample_telemetry(sea).vehicle_hp == 0);
        // Sunk, then tried again by way of another stop: the new ship is still being set up, and is not a sunk one.
        ram.poke32(kCourse, uint32_t(ph::boss_rush::kStageCyclok));
        adapter.sample_telemetry(sea);
        ram.poke32(kCourse, uint32_t(ph::boss_rush::kStageBellum2));
        CHECK(adapter.sample_telemetry(sea).vehicle_hp == 16);
        ram.poke32(hw, 16u << 16);
        CHECK(adapter.sample_telemetry(sea).vehicle_hp == 16);
        // The game keeps 0 for a sunk ship. Setting up the next try away from the sea makes it whole; at sea it is left.
        ram.poke32(kPm + 4u, 16u);
        adapter.write_loadout(load);
        CHECK(ram.peek32(kPm + 4u) == 16u);
        ram.poke32(kCourse, uint32_t(ph::boss_rush::kStageCyclok));
        adapter.write_loadout(load);
        CHECK(ram.peek32(kPm + 4u) == ((16u << 16) | 16u));
        // A save from before the ship has a cannon: it gets one to fit. One it has is left as it is, other kinds too.
        {
            const uint32_t cannons = kIm + ph::boss_rush::kImShipCannons;
            const auto set = [&](uint32_t a, uint8_t v) {
                const uint32_t sh = (a & 3u) * 8u;
                ram.poke32(a & ~3u, (ram.peek32(a & ~3u) & ~(0xFFu << sh)) | (uint32_t(v) << sh));
            };
            const auto get = [&](uint32_t a) { return uint8_t(ram.peek32(a & ~3u) >> ((a & 3u) * 8u)); };
            auto with = load, without = load;
            with.items.insert("ship_cannon");
            without.items.erase("ship_cannon");
            for (uint32_t k = 0; k < 9u; ++k) set(cannons + k, 0xFFu);
            set(cannons - 1u, 0xFFu), set(cannons + 9u, 0xFFu);
            const uint32_t flag_at = kAdv + 4u, flag = 1u << 16;  // (story flag 48)
            const uint32_t fitted = kIm + ph::boss_rush::kImFittedCannon;
            ram.poke32(ph::boss_rush::kPtrAdvFlags, kAdv);
            ram.poke32(flag_at, 0x00020001u);
            ram.poke32(fitted, 0xFFFFFFFFu);
            adapter.write_loadout(without);
            CHECK(get(cannons) == 0xFFu);
            CHECK(ram.peek32(flag_at) == 0x00020001u && ram.peek32(fitted) == 0xFFFFFFFFu);
            adapter.write_loadout(with);
            CHECK(get(cannons) == 1u);
            CHECK(ram.peek32(flag_at) == (0x00020001u | flag) && ram.peek32(fitted) == 0u);
            ram.poke32(fitted, 4u);
            for (uint32_t k = 1; k < 9u; ++k) CHECK(get(cannons + k) == 0xFFu);
            CHECK(get(cannons - 1u) == 0xFFu && get(cannons + 9u) == 0xFFu);
            set(cannons, 0xFFu), set(cannons + 4u, 2u);
            adapter.write_loadout(with);
            CHECK(get(cannons) == 0xFFu && get(cannons + 4u) == 2u && ram.peek32(fitted) == 4u);
        }
        ram.poke32(kPm + 4u, 0u);  // (no maximum known: nothing written)
        adapter.write_loadout(load);
        CHECK(ram.peek32(kPm + 4u) == 0u);
        ram.poke32(kPm + 4u, (16u << 16) | 16u);
        ram.poke32(kCourse, uint32_t(ph::boss_rush::kStageBellum2));
        ram.poke32(hw, before);
    }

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

void test_all_seven_foot_bosses() {
    namespace br = ntr::remaster::boss_rush;
    constexpr uint32_t kMm = 0x02100000u;
    constexpr uint32_t kCourse = 0x02100100u;
    constexpr uint32_t kAdv = 0x02101000u;
    constexpr uint32_t kIm = 0x02102000u;
    constexpr uint32_t kAmmo = 0x02102800u;
    constexpr uint32_t kPm = 0x02103000u;
    constexpr uint32_t kLink = 0x02104000u;

    br::BossManifest manifest;
    std::string err;
    CHECK(br::load_boss_manifest_file(find_repo_root() / "data/boss_rush/ph_bosses.json", manifest, err));

    const auto bosses = ph::boss_rush::foot_bosses();
    CHECK(bosses.size() == 7);

    const auto read_u16 = [](const FakeRam& r, uint32_t addr) -> uint16_t {
        const uint32_t w = r.peek32(addr & ~3u);
        return uint16_t((w >> (8u * (addr & 3u))) & 0xFFFFu);
    };
    const auto read_u8 = [](const FakeRam& r, uint32_t addr) -> uint8_t {
        const uint32_t w = r.peek32(addr & ~3u);
        return uint8_t((w >> (8u * (addr & 3u))) & 0xFFu);
    };

    for (const auto& spec : bosses) {
        const auto* entry = br::find_boss_by_id(manifest, spec.boss_id);
        CHECK(entry != nullptr);
        CHECK(entry->warp_request.room == 0);
        CHECK(entry->warp_request.entrance == 0);
        CHECK(ph::warp::parse_course(entry->warp_request.scene) == spec.course);

        FakeRam ram;
        ram.poke32(ph::boss_rush::kGameModeId, 2u);
        ram.poke32(ph::boss_rush::kPtrMapManager, kMm);
        ram.poke32(kMm, kCourse);
        ram.poke32(kCourse, uint32_t(spec.course));
        ram.poke32(ph::boss_rush::kPtrAdvFlags, kAdv);
        ram.poke32(ph::boss_rush::kPtrItemManager, kIm);
        ram.poke32(kIm + ph::boss_rush::kImAmmoPtr, kAmmo);
        ram.poke32(ph::boss_rush::kPtrPlayerManager, kPm);
        ram.poke32(ph::boss_rush::kPtrPlayerLink, kLink);
        // Stale save health on both PlayerManager and actor, bag sizes 0, ammo 0.
        ram.poke32(kPm, (28u << 16) | 28u);
        ram.poke32(kLink + 0x08u, 28u << 16);

        // Set ALL 7 bosses' defeat flags plus unrelated bits in the same words.
        for (const auto& other : bosses) {
            if (other.adv_byte >= 0 && other.adv_mask != 0) {
                ram.set_adv_bit(kAdv, uint32_t(other.adv_byte), other.adv_mask);
            }
            if (other.item_word >= 0 && other.item_bit >= 0) {
                const uint32_t addr = kIm + ph::boss_rush::kImItemFlags + uint32_t(other.item_word) * 4u;
                ram.poke32(addr, ram.peek32(addr) | (1u << other.item_bit));
            }
        }
        ram.set_adv_bit(kAdv, 3, 0x01u);
        ram.set_adv_bit(kAdv, 31, 0x01u);
        ram.set_adv_bit(kAdv, 47, 0x01u);
        for (const auto& other : bosses) {
            for (const int f : ph::boss_rush::after_win_flags(other.boss_id)) {
                ram.set_adv_bit(kAdv, uint32_t(f) >> 3, uint8_t(1u << (f & 7)));
            }
        }
        // A finished save: every boss room still says that its boss was beaten.
        const auto room = [](int course) {
            return ph::boss_rush::kCourseProgress + uint32_t(course) * ph::boss_rush::kCourseProgressSize;
        };
        for (const auto& other : bosses) ram.poke32(room(other.course), 0x36u);
        // ...and every boss room's map that its chest is open.
        for (uint32_t a = 0; a < 7u * 12u; a += 4u) ram.poke32(0x020EA8FCu + a, 2u + a);
        ram.poke32(kIm + ph::boss_rush::kImEquipped, 0xFFFFFFFFu);  // (and nothing in Link's hand)
        ram.poke32(kIm + ph::boss_rush::kImEquipTimer, 77u << 16);  // (beside the timer: the rupees)
        const FakeRam before = ram;

        ph::boss_rush::PhBossStateAdapter adapter;
        adapter.set_region_supported(true);
        adapter.set_memory_callbacks(
            [&](uint32_t a) { return ram.peek32(a); },
            [&](uint32_t a, uint32_t v) { return ram.poke32(a, v); });

        // Clear ONLY this boss's defeat flag(s).
        CHECK(adapter.clear_boss_defeated_flag(spec.boss_id));
        for (const auto& other : bosses) {
            CHECK(ram.peek32(room(other.course)) == (other.course == spec.course ? 0u : 0x36u));
        }
        for (uint32_t a = 0; a < 7u * 12u; a += 4u) {
            CHECK(ram.peek32(0x020EA8FCu + a) == (a / 12u == uint32_t(spec.course - 42) ? 0u : 2u + a));
        }
        for (uint32_t byte_idx = 0; byte_idx < 52u; ++byte_idx) {
            const uint8_t was = read_u8(before, kAdv + byte_idx);
            const uint8_t now = read_u8(ram, kAdv + byte_idx);
            uint8_t expect = (int(byte_idx) == spec.adv_byte) ? uint8_t(was & ~spec.adv_mask) : was;
            for (const int f : ph::boss_rush::after_win_flags(spec.boss_id)) {
                if (uint32_t(f) >> 3 == byte_idx) expect = uint8_t(expect & ~(1u << (f & 7)));
            }
            CHECK(now == expect);
        }
        for (int w = 0; w < 4; ++w) {
            const uint32_t addr = kIm + ph::boss_rush::kImItemFlags + uint32_t(w) * 4u;
            const uint32_t was = before.peek32(addr);
            const uint32_t now = ram.peek32(addr);
            const uint32_t expect = (w == spec.item_word && spec.item_bit >= 0) ? (was & ~(1u << spec.item_bit)) : was;
            CHECK(now == expect);
        }

        // Apply loadout via BossLoadoutInjector and verify items, bags, ammo counts, and health.
        const auto cfg = br::BossRushConfig::for_preset(br::BossRushMode::Practice, br::DifficultyPreset::Normal);
        br::BossLoadoutInjector::apply(adapter, *entry, cfg, true);
        const uint16_t expect_h = uint16_t(cfg.starting_hearts * 4);
        CHECK(read_u16(ram, kPm + ph::boss_rush::kPmMaxHealth) == expect_h);
        CHECK(read_u16(ram, kPm + ph::boss_rush::kPmHealth) == expect_h);
        CHECK(read_u16(ram, kLink + ph::boss_rush::kLinkHealth) == expect_h);

        const auto has_req = [&](const std::string& name) {
            return std::find(entry->required_items.begin(), entry->required_items.end(), name) !=
                   entry->required_items.end();
        };
        const uint32_t item0 = ram.peek32(kIm + ph::boss_rush::kImItemFlags);
        if (has_req("sword")) CHECK((item0 & (1u << 0)) != 0u);
        if (has_req("boomerang")) CHECK((item0 & (1u << 2)) != 0u);
        if (has_req("bombs")) {
            CHECK((item0 & (1u << 4)) != 0u);
            CHECK(read_u16(ram, kIm + ph::boss_rush::kImBombBagSize) == ph::boss_rush::kFullBagSize);
            CHECK(read_u16(ram, kAmmo + 2u * ph::boss_rush::kAmmoBombs) == ph::boss_rush::kFullBombs);
            CHECK(adapter.read_loadout().ammo["bombs"] == int(ph::boss_rush::kFullBombs));
        }
        if (has_req("bow")) {
            CHECK((item0 & (1u << 5)) != 0u);
            CHECK(read_u16(ram, kIm + ph::boss_rush::kImQuiverSize) == ph::boss_rush::kFullBagSize);
            CHECK(read_u16(ram, kAmmo + 2u * ph::boss_rush::kAmmoBow) == ph::boss_rush::kFullArrows);
            CHECK(adapter.read_loadout().ammo["bow"] == int(ph::boss_rush::kFullArrows));
        }
        if (has_req("grappling_hook")) CHECK((item0 & (1u << 6)) != 0u);
        if (has_req("bombchus")) {
            CHECK((item0 & (1u << 7)) != 0u);
            CHECK(read_u16(ram, kIm + ph::boss_rush::kImBombchuBagSize) == ph::boss_rush::kFullBagSize);
            CHECK(read_u16(ram, kAmmo + 2u * ph::boss_rush::kAmmoBombchus) == ph::boss_rush::kFullBombchus);
            CHECK(adapter.read_loadout().ammo["bombchus"] == int(ph::boss_rush::kFullBombchus));
        }
        if (has_req("hammer")) CHECK((item0 & (1u << 8)) != 0u);

        // An item without ammo of its own works only once the game counts one of it; one not Link's stays at none.
        for (const int tool : {2, 3, 6, 8}) {
            CHECK(read_u16(ram, kAmmo + 2u * uint32_t(tool)) == ((item0 >> tool & 1u) ? 1u : 0u));
        }
        // With nothing in Link's hand he gets one of his items, as the game does it; the rupees stay.
        const uint32_t in_hand = ram.peek32(kIm + ph::boss_rush::kImEquipped);
        if (item0 & 0x1FCu) {
            CHECK(in_hand >= 2u && in_hand <= 8u && (item0 >> in_hand & 1u));
            CHECK(ram.peek32(kIm + ph::boss_rush::kImEquipTimer) == (77u << 16 | 2u));
            ram.poke32(kIm + ph::boss_rush::kImEquipped, 1u);  // (something in hand: left alone)
            adapter.write_loadout(adapter.read_loadout());
            CHECK(ram.peek32(kIm + ph::boss_rush::kImEquipped) == 1u);
        } else {
            CHECK(in_hand == 0xFFFFFFFFu);
        }

        // Win seen from adventure flag rising.
        const auto t0 = adapter.sample_telemetry(*entry);
        CHECK(t0.in_boss_arena && !t0.death_flag_set && t0.boss_hp > 0);
        if (spec.adv_byte >= 0 && spec.adv_mask != 0) {
            ram.set_adv_bit(kAdv, uint32_t(spec.adv_byte), spec.adv_mask);
            const auto t1 = adapter.sample_telemetry(*entry);
            CHECK(t1.death_flag_set && t1.boss_hp == 0);
        }
        // For Cubus Sisters, also verify win seen from item word 1 bit 11 rising alone.
        if (spec.item_word >= 0 && spec.item_bit >= 0) {
            CHECK(adapter.clear_boss_defeated_flag(spec.boss_id));
            CHECK(!adapter.sample_telemetry(*entry).death_flag_set);
            const uint32_t addr = kIm + ph::boss_rush::kImItemFlags + uint32_t(spec.item_word) * 4u;
            ram.poke32(addr, ram.peek32(addr) | (1u << spec.item_bit));
            const auto t_item = adapter.sample_telemetry(*entry);
            CHECK(t_item.death_flag_set && t_item.boss_hp == 0);
        }

        // Death seen when PlayerManager health reaches 0.
        ram.poke32(kPm, uint32_t(expect_h));  // max_h = expect_h, cur_h = 0
        const auto t_dead = adapter.sample_telemetry(*entry);
        CHECK(t_dead.player_quarter_hearts == 0);
    }
    std::printf("[PASS] test_all_seven_foot_bosses\n");
}


void test_ph_instant_warp_go_and_armed_separate() {
    ph::warp::disarm();
    CHECK(!ph::warp::armed());
    CHECK(!ph::warp::go_pending());

    // Armed warp does not trigger go_pending.
    ph::warp::arm(43, 0, 0);
    CHECK(ph::warp::armed());
    CHECK(!ph::warp::go_pending());

    // Instant go sets go_pending and disarms any stale exit-armed warp (matches st_warp).
    ph::warp::go(42, 0, 0);
    CHECK(ph::warp::go_pending());
    int gc = -1, gm = -1, ge = -1;
    CHECK(ph::warp::peek_go(gc, gm, ge));
    CHECK(gc == 42 && gm == 0 && ge == 0);
    CHECK(!ph::warp::armed());

    ph::warp::complete_go();
    CHECK(!ph::warp::go_pending());

    // disarm clears both armed and go_pending.
    ph::warp::go(43, 0, 0);
    CHECK(ph::warp::go_pending());
    ph::warp::disarm();
    CHECK(!ph::warp::armed());
    CHECK(!ph::warp::go_pending());
    std::printf("[PASS] test_ph_instant_warp_go_and_armed_separate\n");
}

int main() {
    test_real_ph_warp_table();
    test_ph_adapter_loadout_and_defeat_detection();
    test_in_game_rejects_title_and_unstable_course();
    test_all_seven_foot_bosses();
    test_ph_instant_warp_go_and_armed_separate();
    std::printf("All PH Boss Rush tests passed!\n");
    return 0;
}
