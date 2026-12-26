// Backend-agnostic game-state adapter interface shared by Randomizer, Warp/Sandbox, Boss Rush, Co-op, and Archipelago.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "game_memory_bridge.hpp"

namespace ntr::remaster::hooks {

// Current scene, room, entrance, dialog/cutscene state, and Link world coordinates.
struct SceneInfo {
    int32_t map_id = -1;       // PH: course index; ST: scene index (-1 if title/file select)
    int32_t room_id = -1;      // current room within map/scene
    int32_t entrance_id = -1;  // spawn/entrance index
    int32_t layer_id = 0;      // active scene layer (0 default)
    bool in_gameplay = false;  // true while in active Adventure mode
    bool cutscene_active = false;
    bool dialog_active = false;
    float link_x = 0.0f;       // world-space coordinates (converted from fx32 / 4096.0f)
    float link_y = 0.0f;
    float link_z = 0.0f;
    bool valid = false;
};

// Game-specific flag bank + bit index.
struct FlagId {
    static constexpr uint16_t kBankAdventure = 0;  // Story / adventure progression flags
    static constexpr uint16_t kBankInventory = 1;  // ItemManager / Inventory owned bitflags
    static constexpr uint16_t kBankWorld     = 2;  // PH salvage flags / ST spirit track flags
    static constexpr uint16_t kBankMisc      = 3;  // ST songs/stamps/letters or PH gems/charts

    uint16_t bank = kBankAdventure;
    uint16_t bit = 0;

    bool operator==(const FlagId& o) const = default;
};

// Unified item identifiers shared across PH and ST adapters and the Randomizer engine.
enum class ItemId : uint32_t {
    None = 0,

    // Core equipment (shared / progressive)
    ProgressiveSword = 1,
    ProgressiveShield = 2,
    Boomerang = 3,
    Bombs = 4,
    Bow = 5,
    Shovel = 6,
    GrapplingHook = 7,
    Hammer = 8,
    Bombchus = 9,
    Whirlwind = 10,
    Whip = 11,
    SandWand = 12,
    SpiritFlute = 13,
    PhantomHourglass = 14,
    SunKey = 15,
    GhostKey = 16,
    KingsKey = 17,
    Crimsonine = 18,
    Azurine = 19,
    Aquanine = 20,

    // PH Sea Charts
    SeaChartSW = 30,
    SeaChartNW = 31,
    SeaChartSE = 32,
    SeaChartNE = 33,
    Cannon = 34,
    SalvageArm = 35,
    FishingRod = 36,
    CycloneSlate = 37,

    // ST Rail Maps & Spirit Train upgrades
    RailMapForest = 40,
    RailMapSnow = 41,
    RailMapOcean = 42,
    RailMapFire = 43,
    RailMapSand = 44,
    TrainCannon = 45,
    FreightCar = 46,
    CompassOfLight = 47,
    BowOfLight = 48,
    LokomoSword = 49,

    // Dungeon keys & collectibles
    SmallKey = 60,
    BossKey = 61,
    HeartContainer = 62,
    ForceGem = 63,
    TearOfLight = 64,
    PowerGem = 65,
    WisdomGem = 66,
    CourageGem = 67,
    Stamp = 68,
    GoldenFrog = 69,
    ShipPart = 70,
    TrainPart = 71,

    // Upgrades & consumables / filler
    QuiverUpgrade = 80,
    BombBagUpgrade = 81,
    BombchuBagUpgrade = 82,
    RupeeGreen = 90,
    RupeeBlue = 91,
    RupeeRed = 92,
    RupeeBigGreen = 93,
    RupeeBigRed = 94,
    RupeeGold = 95,
    RedPotion = 96,
    PurplePotion = 97,
    Treasure = 98,
    SandOfHours = 99,
};

const char* item_id_name(ItemId id);
ItemId item_id_from_name(const std::string& name);

struct InventorySnapshot {
    uint16_t rupees = 0;
    uint16_t health = 0;         // quarter-hearts
    uint16_t max_health = 0;     // quarter-hearts
    uint8_t small_keys = 0;
    uint8_t tears_or_gems = 0;
    uint8_t arrows = 0;
    uint8_t bombs = 0;
    uint8_t quiver_tier = 0;
    uint8_t bomb_bag_tier = 0;
    uint8_t bombchu_bag_tier = 0;
    std::vector<ItemId> owned_items;
    bool valid = false;

    bool has_item(ItemId id) const {
        for (ItemId item : owned_items) {
            if (item == id) return true;
        }
        return false;
    }
};

// Native scene transition request (never raw position teleport hacks).
struct WarpRequest {
    int32_t map_id = 0;
    int32_t room_id = 0;
    int32_t entrance_id = 0;
    int32_t layer_id = 0;
    bool immediate = true;      // true: trigger native warp handler; false: arm next exit
    bool skip_cutscene = true;
};

enum class CheckSource : uint8_t {
    Unknown = 0,
    Chest = 1,
    BossReward = 2,
    NpcGift = 3,
    ShopPurchase = 4,
    SalvageOrDig = 5,
    StampOrFrog = 6,
    ForceGemOrChart = 7,
};

struct CheckEvent {
    std::string location_id;       // canonical world location ID (e.g. "ph_mercay_oshus_sword")
    CheckSource source = CheckSource::Unknown;
    int32_t map_id = -1;
    int32_t room_id = -1;
    ItemId vanilla_item = ItemId::None;
    FlagId trigger_flag{};
    bool suppress_vanilla = false; // callback may set true to revoke/replace the vanilla grant
};

using CheckCallback = std::function<void(CheckEvent&)>;
using NativeWarpHandler = std::function<bool(const WarpRequest&)>;

// Unified high-level game-state interface implemented per game (PHGameStateAdapter, STGameStateAdapter).
class IGameStateAdapter {
public:
    virtual ~IGameStateAdapter() = default;

    virtual GameId game_id() const = 0;
    virtual bool is_supported_rom() const = 0;

    virtual SceneInfo GetCurrentScene() const = 0;
    virtual bool GetFlag(FlagId flag) const = 0;
    virtual bool SetFlag(FlagId flag, bool value) = 0;
    virtual InventorySnapshot GetInventory() const = 0;
    virtual bool GrantItem(ItemId item, int qty = 1) = 0;
    virtual bool RevokeItem(ItemId item) = 0;
    virtual bool RequestSceneWarp(const WarpRequest& req) = 0;

    virtual uint32_t RegisterCheckIntercept(CheckCallback cb) = 0;
    virtual void UnregisterCheckIntercept(uint32_t token) = 0;

    // Optional native warp hook injected by the game frontend (ph::warp / st::warp).
    virtual void SetNativeWarpHandler(NativeWarpHandler handler) = 0;

    // Called once per frame when active hooks/interceptors are registered.
    // Must perform zero work if no intercept callbacks are registered.
    virtual void Tick() = 0;
};

}  // namespace ntr::remaster::hooks
