// Unit tests for engine/remaster/hooks/ (IGameMemoryBridge, PHGameStateAdapter, STGameStateAdapter)
// and backends/melonds/src/melon_game_memory_bridge.{hpp,cpp} using mock ARM9 Main RAM / DTCM.
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "melon_game_memory_bridge.hpp"
#include "ph_game_state_adapter.hpp"
#include "st_game_state_adapter.hpp"

using namespace ntr::remaster::hooks;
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

// Backing store simulating NDS ARM9 Main RAM (4 MB) + DTCM (16 KB) for MelonGameMemoryBridge tests.
struct MockNdsRam {
    std::vector<uint8_t> main_ram = std::vector<uint8_t>(kMainRamSize, 0);
    std::vector<uint8_t> dtcm = std::vector<uint8_t>(kDtcmSize, 0);
    uint64_t reads = 0;
    uint64_t writes = 0;

    uint32_t peek32(uint32_t addr) {
        ++reads;
        addr &= ~3u;
        if (is_in_main_ram(addr, 4)) {
            const size_t off = addr - kMainRamBase;
            uint32_t v = 0;
            std::memcpy(&v, &main_ram[off], 4);
            return v;
        }
        if (is_in_dtcm(addr, 4)) {
            const size_t off = addr - kDtcmBase;
            uint32_t v = 0;
            std::memcpy(&v, &dtcm[off], 4);
            return v;
        }
        return 0;
    }

    bool poke32(uint32_t addr, uint32_t v) {
        ++writes;
        addr &= ~3u;
        if (is_in_main_ram(addr, 4)) {
            const size_t off = addr - kMainRamBase;
            std::memcpy(&main_ram[off], &v, 4);
            return true;
        }
        if (is_in_dtcm(addr, 4)) {
            const size_t off = addr - kDtcmBase;
            std::memcpy(&dtcm[off], &v, 4);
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

void test_rom_identification() {
    const auto ph_us = identify_rom("AZEE", 0, "abc", false);
    CHECK(ph_us.game == GameId::PhantomHourglass);
    CHECK(ph_us.region == RomRegion::USA);

    const auto ph_eu = identify_rom("AZEP");
    CHECK(ph_eu.game == GameId::PhantomHourglass);
    CHECK(ph_eu.region == RomRegion::Europe);

    const auto st_us = identify_rom("BKIE");
    CHECK(st_us.game == GameId::SpiritTracks);
    CHECK(st_us.region == RomRegion::USA);

    const auto st_jp = identify_rom("BKIJ");
    CHECK(st_jp.game == GameId::SpiritTracks);
    CHECK(st_jp.region == RomRegion::Japan);
}

void test_bridge_bounds_and_rw() {
    MockNdsRam ram;
    auto bridge = ram.make_bridge("AZEE");

    // Out-of-bounds reads/writes must fail safely.
    uint32_t out32 = 0xDEADBEEFu;
    CHECK(!bridge.read_u32(0x00000000u, out32));
    CHECK(!bridge.write_u32(0x00000000u, 0x12345678u));
    CHECK(!bridge.write_u32(kMainRamBase + kMainRamSize, 0x12345678u));

    // Aligned and unaligned read/write in Main RAM.
    CHECK(bridge.write_u32(0x02100000u, 0x11223344u));
    CHECK(bridge.read_u32(0x02100000u, out32));
    CHECK(out32 == 0x11223344u);

    CHECK(bridge.write_u8(0x02100001u, 0xAAu));
    uint8_t out8 = 0;
    CHECK(bridge.read_u8(0x02100001u, out8));
    CHECK(out8 == 0xAAu);

    CHECK(bridge.write_u16(0x02100003u, 0xBEEFu));  // crosses 4-byte boundary
    uint16_t out16 = 0;
    CHECK(bridge.read_u16(0x02100003u, out16));
    CHECK(out16 == 0xBEEFu);

    // Frame tick subscription & unsubscription.
    uint64_t ticks = 0;
    const uint32_t tok = bridge.register_frame_tick([&](uint64_t f) { ticks = f; });
    CHECK(tok != 0);
    bridge.on_frame_tick();
    bridge.on_frame_tick();
    CHECK(ticks == 2);
    CHECK(bridge.frame_count() == 2);
    bridge.unregister_frame_tick(tok);
    bridge.on_frame_tick();
    CHECK(ticks == 2);
}

void test_ph_adapter() {
    MockNdsRam ram;
    auto bridge = ram.make_bridge("AZEE");
    PHGameStateAdapter adapter(bridge);
    CHECK(adapter.is_supported_rom());

    // Populate verified PH DTCM pointers.
    constexpr uint32_t kAdvBase = 0x021B553Cu;
    constexpr uint32_t kImBase  = 0x021C0000u;
    constexpr uint32_t kPmBase  = 0x021C1000u;
    constexpr uint32_t kPlBase  = 0x021C2000u;

    CHECK(bridge.write_u32(0x027E0618u, 2u));       // Game::mModeId = Adventure
    CHECK(bridge.write_u32(0x027E0F74u, kAdvBase)); // gAdventureFlags
    CHECK(bridge.write_u32(0x027E0FB4u, kImBase));  // gItemManager
    CHECK(bridge.write_u32(0x027E0FBCu, kPmBase));  // gPlayerManager
    CHECK(bridge.write_u32(0x027E0F90u, kPlBase));  // gPlayer

    // Stage 11 (Mercay), room 3, Link at (10.0, 2.0, -5.0).
    CHECK(bridge.write_u32(kAdvBase - 0x26E8u, 11u));
    CHECK(bridge.write_u8(kAdvBase - 0x26D6u, 3u));
    CHECK(bridge.write_u32(kPlBase + 0u, static_cast<uint32_t>(10 * 4096)));
    CHECK(bridge.write_u32(kPlBase + 4u, static_cast<uint32_t>(2 * 4096)));
    CHECK(bridge.write_u32(kPlBase + 8u, static_cast<uint32_t>(-5 * 4096)));

    // Health: 12 / 12 quarter-hearts.
    CHECK(bridge.write_u16(kPmBase + 0u, 12u));
    CHECK(bridge.write_u16(kPmBase + 2u, 12u));

    const SceneInfo scene = adapter.GetCurrentScene();
    CHECK(scene.valid);
    CHECK(scene.in_gameplay);
    CHECK(scene.map_id == 11);
    CHECK(scene.room_id == 3);
    CHECK(std::fabs(scene.link_x - 10.0f) < 0.01f);
    CHECK(std::fabs(scene.link_z + 5.0f) < 0.01f);

    // Flags & Inventory grant/revoke.
    CHECK(adapter.SetFlag({FlagId::kBankAdventure, 42}, true));
    CHECK(adapter.GetFlag({FlagId::kBankAdventure, 42}));
    CHECK(adapter.SetFlag({FlagId::kBankAdventure, 42}, false));
    CHECK(!adapter.GetFlag({FlagId::kBankAdventure, 42}));

    CHECK(adapter.GrantItem(ItemId::ProgressiveSword, 1));
    CHECK(adapter.GrantItem(ItemId::SeaChartSW, 1));
    CHECK(adapter.GrantItem(ItemId::RupeeBigGreen, 1));
    CHECK(adapter.GrantItem(ItemId::HeartContainer, 1));

    const InventorySnapshot inv = adapter.GetInventory();
    CHECK(inv.valid);
    CHECK(inv.has_item(ItemId::ProgressiveSword));
    CHECK(inv.has_item(ItemId::SeaChartSW));
    CHECK(inv.rupees == 100);
    CHECK(inv.max_health == 16);

    // Native warp handler delegation.
    WarpRequest captured{};
    adapter.SetNativeWarpHandler([&](const WarpRequest& r) {
        captured = r;
        return true;
    });
    CHECK(adapter.RequestSceneWarp({28, 1, 0, 0, true, true}));
    CHECK(captured.map_id == 28 && captured.room_id == 1);

    // Edge-triggered check interception with vanilla suppression.
    ItemId intercepted_vanilla = ItemId::None;
    const uint32_t tok = adapter.RegisterCheckIntercept([&](CheckEvent& ev) {
        intercepted_vanilla = ev.vanilla_item;
        ev.suppress_vanilla = true;
    });
    adapter.Tick();  // establishes baseline
    CHECK(adapter.GrantItem(ItemId::Boomerang, 1));
    adapter.Tick();  // detects newly set Boomerang bit and revokes it
    CHECK(intercepted_vanilla == ItemId::Boomerang);
    CHECK(!adapter.GetInventory().has_item(ItemId::Boomerang));
    adapter.UnregisterCheckIntercept(tok);

    // Unsupported region (JP) must fail closed.
    auto jp_bridge = ram.make_bridge("AZEJ");
    PHGameStateAdapter jp_adapter(jp_bridge);
    CHECK(!jp_adapter.is_supported_rom());
    CHECK(!jp_adapter.GrantItem(ItemId::ProgressiveSword, 1));
}

void test_st_adapter() {
    MockNdsRam ram;
    auto bridge = ram.make_bridge("BKIE");
    STGameStateAdapter adapter(bridge);
    CHECK(adapter.is_supported_rom());

    constexpr uint32_t kScenePtr = 0x021D0000u;
    constexpr uint32_t kAdvPtr   = 0x021D1000u;
    constexpr uint32_t kPsPtr    = 0x021D2000u;
    constexpr uint32_t kInvPtr   = 0x021D3000u;
    constexpr uint32_t kTrkPtr   = 0x021D4000u;

    CHECK(bridge.write_u32(0x027E09A4u, kScenePtr));
    CHECK(bridge.write_u32(0x027E09B8u, kAdvPtr));
    CHECK(bridge.write_u32(0x027E0CE0u, kPsPtr));
    CHECK(bridge.write_u32(kPsPtr + 0x2Cu, kInvPtr));
    CHECK(bridge.write_u32(kPsPtr + 0x34u, kTrkPtr));
    CHECK(bridge.write_u8(kPsPtr + 0x00u, 12u));
    CHECK(bridge.write_u8(kPsPtr + 0x01u, 12u));

    CHECK(bridge.write_u32(kScenePtr + 0x00u, 41u));  // Hyrule Castle Town
    CHECK(bridge.write_u8(kScenePtr + 0x0Au, 2u));    // room 2
    CHECK(bridge.write_u8(kScenePtr + 0x0Bu, 1u));    // spawn 1
    CHECK(bridge.write_u8(kScenePtr + 0x0Cu, 0u));    // no cutscene

    const SceneInfo scene = adapter.GetCurrentScene();
    CHECK(scene.valid);
    CHECK(scene.map_id == 41);
    CHECK(scene.room_id == 2);
    CHECK(scene.entrance_id == 1);
    CHECK(!scene.cutscene_active);

    CHECK(adapter.GrantItem(ItemId::SpiritFlute, 1));
    CHECK(adapter.GrantItem(ItemId::RailMapForest, 1));
    CHECK(adapter.GrantItem(ItemId::SmallKey, 2));
    CHECK(adapter.GrantItem(ItemId::RupeeRed, 3));

    const InventorySnapshot inv = adapter.GetInventory();
    CHECK(inv.valid);
    CHECK(inv.has_item(ItemId::SpiritFlute));
    CHECK(inv.has_item(ItemId::RailMapForest));
    CHECK(inv.small_keys == 2);
    CHECK(inv.rupees == 60);

    // Check interception on Whip acquisition.
    ItemId seen = ItemId::None;
    const uint32_t tok = adapter.RegisterCheckIntercept([&](CheckEvent& ev) {
        seen = ev.vanilla_item;
        ev.suppress_vanilla = true;
    });
    adapter.Tick();
    CHECK(adapter.GrantItem(ItemId::Whip, 1));
    adapter.Tick();
    CHECK(seen == ItemId::Whip);
    CHECK(!adapter.GetInventory().has_item(ItemId::Whip));
    adapter.UnregisterCheckIntercept(tok);
}

}  // namespace

int main() {
    test_rom_identification();
    test_bridge_bounds_and_rw();
    test_ph_adapter();
    test_st_adapter();
    if (g_failures > 0) {
        std::fprintf(stderr, "test_runtime_hooks: %d failure(s)\n", g_failures);
        return 1;
    }
    std::printf("test_runtime_hooks: all checks passed\n");
    return 0;
}
