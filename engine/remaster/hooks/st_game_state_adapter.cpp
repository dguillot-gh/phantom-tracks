// Spirit Tracks (BKIE / BKIP) IGameStateAdapter implementation.
#include "st_game_state_adapter.hpp"

#include <algorithm>

namespace ntr::remaster::hooks {
namespace {

// Verified DTCM singleton pointers for Spirit Tracks (zeldaret/st include/Unknown; USA BKIE & Europe BKIP).
// TODO(verify-addr): Japan (BKIJ) DTCM addresses are not verified; guarded by is_supported_rom().
constexpr uint32_t kSceneState  = 0x027E09A4u;  // EntranceInfo at +0x00 (scene s32, room +0x0A, spawn +0x0B, cs +0x0C)
constexpr uint32_t kAdventure   = 0x027E09B8u;  // Adventure flags: u32[32] at +0x14
constexpr uint32_t kPlayerState = 0x027E0CE0u;  // health +0, max +1, ItemManager* +0x2C, tracks +0x34, train +0x38, land +0x40
constexpr uint32_t kPlayerLink  = 0x027E0D34u;  // PlayerLinkActor*

// Link world-space position in DTCM (fx32 Vec3).
// TODO(verify-addr): Confirm exact land/train position offsets on BKIP rev 0/1.
constexpr uint32_t kLandPosDtcm  = 0x027E05CCu;
constexpr uint32_t kTrainPosDtcm = 0x027E0494u;

// ItemManager / Inventory offsets (verified in games/st/frontend/src/st_dev.cpp).
constexpr uint32_t kInvFlagsOffset  = 0x08u;  // u32[2]
constexpr uint32_t kInvRupeesOffset = 0x10u;  // u16
constexpr uint32_t kInvTearsOffset  = 0x16u;  // u8
constexpr uint32_t kInvKeysOffset   = 0x17u;  // u8
constexpr uint32_t kInvArrowsOffset = 0x1Au;  // u8
constexpr uint32_t kInvBombsOffset  = 0x1Bu;  // u8

// Adventure flags offset inside kAdventure.
constexpr uint32_t kAdvStoryOffset  = 0x14u;  // u32[32]

constexpr float kFx32Scale = 1.0f / 4096.0f;

// Canonical ST Inventory::mFlags bit indices (zeldaret/st & phst-randomizer semantics).
// TODO(verify-addr): Double-check secondary upgrade bit indices on Europe Rev 1 (BKIP1).
constexpr uint16_t kStBitSword          = 0;
constexpr uint16_t kStBitShield         = 1;
constexpr uint16_t kStBitWhirlwind      = 2;
constexpr uint16_t kStBitBoomerang      = 3;
constexpr uint16_t kStBitWhip           = 4;
constexpr uint16_t kStBitBow            = 5;
constexpr uint16_t kStBitBombs          = 6;
constexpr uint16_t kStBitSandWand       = 7;
constexpr uint16_t kStBitSpiritFlute    = 8;
constexpr uint16_t kStBitCompassOfLight = 9;
constexpr uint16_t kStBitBowOfLight     = 10;
constexpr uint16_t kStBitLokomoSword    = 11;
constexpr uint16_t kStBitTrainCannon    = 12;
constexpr uint16_t kStBitFreightCar     = 13;
constexpr uint16_t kStBitRailMapForest  = 16;
constexpr uint16_t kStBitRailMapSnow    = 17;
constexpr uint16_t kStBitRailMapOcean   = 18;
constexpr uint16_t kStBitRailMapFire    = 19;
constexpr uint16_t kStBitRailMapSand    = 20;

ItemId st_item_from_bit(uint16_t bit) {
    switch (bit) {
        case kStBitSword:          return ItemId::ProgressiveSword;
        case kStBitShield:         return ItemId::ProgressiveShield;
        case kStBitWhirlwind:      return ItemId::Whirlwind;
        case kStBitBoomerang:      return ItemId::Boomerang;
        case kStBitWhip:           return ItemId::Whip;
        case kStBitBow:            return ItemId::Bow;
        case kStBitBombs:          return ItemId::Bombs;
        case kStBitSandWand:       return ItemId::SandWand;
        case kStBitSpiritFlute:    return ItemId::SpiritFlute;
        case kStBitCompassOfLight: return ItemId::CompassOfLight;
        case kStBitBowOfLight:     return ItemId::BowOfLight;
        case kStBitLokomoSword:    return ItemId::LokomoSword;
        case kStBitTrainCannon:    return ItemId::TrainCannon;
        case kStBitFreightCar:     return ItemId::FreightCar;
        case kStBitRailMapForest:  return ItemId::RailMapForest;
        case kStBitRailMapSnow:    return ItemId::RailMapSnow;
        case kStBitRailMapOcean:   return ItemId::RailMapOcean;
        case kStBitRailMapFire:    return ItemId::RailMapFire;
        case kStBitRailMapSand:    return ItemId::RailMapSand;
        default:                   return ItemId::None;
    }
}

}  // namespace

STGameStateAdapter::STGameStateAdapter(IGameMemoryBridge& bridge) : bridge_(bridge) {}

bool STGameStateAdapter::is_supported_rom() const {
    const RomIdentity id = bridge_.rom_identity();
    if (id.game != GameId::SpiritTracks) return false;
    return id.region == RomRegion::USA || id.region == RomRegion::Europe;
}

uint32_t STGameStateAdapter::read_ptr(uint32_t dtcm_addr) const {
    uint32_t ptr = 0;
    if (!bridge_.read_u32(dtcm_addr, ptr)) return 0;
    return is_in_main_ram(ptr, 4) ? ptr : 0;
}

uint32_t STGameStateAdapter::read_inventory_ptr() const {
    const uint32_t ps = read_ptr(kPlayerState);
    if (ps == 0) return 0;
    const uint32_t inv = bridge_.read_u32_or(ps + 0x2Cu, 0);
    return is_in_main_ram(inv, 0x20) ? inv : 0;
}

SceneInfo STGameStateAdapter::GetCurrentScene() const {
    SceneInfo info;
    if (!is_supported_rom()) return info;

    const uint32_t scene_ptr = read_ptr(kSceneState);
    if (scene_ptr != 0) {
        info.map_id = bridge_.read_i32_or(scene_ptr + 0x00u, -1);
        info.room_id = int32_t(bridge_.read_u8_or(scene_ptr + 0x0Au, 0));
        info.entrance_id = int32_t(bridge_.read_u8_or(scene_ptr + 0x0Bu, 0));
        info.cutscene_active = (bridge_.read_u8_or(scene_ptr + 0x0Cu, 0) != 0);
        info.valid = (info.map_id >= 0);
        info.in_gameplay = info.valid;
    }

    const uint32_t ps = read_ptr(kPlayerState);
    const bool on_train = (ps != 0) && (bridge_.read_u32_or(ps + 0x38u, 0) != 0);
    const uint32_t pos_base = on_train ? kTrainPosDtcm : kLandPosDtcm;
    if (is_in_dtcm(pos_base, 12)) {
        info.link_x = float(bridge_.read_i32_or(pos_base + 0u, 0)) * kFx32Scale;
        info.link_y = float(bridge_.read_i32_or(pos_base + 4u, 0)) * kFx32Scale;
        info.link_z = float(bridge_.read_i32_or(pos_base + 8u, 0)) * kFx32Scale;
    }

    (void)kPlayerLink;
    return info;
}

bool STGameStateAdapter::GetFlag(FlagId flag) const {
    if (!is_supported_rom()) return false;

    uint32_t word_addr = 0;
    if (flag.bank == FlagId::kBankAdventure) {
        const uint32_t adv = read_ptr(kAdventure);
        if (adv == 0 || flag.bit >= 32 * 32) return false;
        word_addr = adv + kAdvStoryOffset + (uint32_t(flag.bit / 32u) * 4u);
    } else if (flag.bank == FlagId::kBankInventory) {
        const uint32_t inv = read_inventory_ptr();
        if (inv == 0 || flag.bit >= 64) return false;
        word_addr = inv + kInvFlagsOffset + (uint32_t(flag.bit / 32u) * 4u);
    } else if (flag.bank == FlagId::kBankWorld) {
        const uint32_t ps = read_ptr(kPlayerState);
        if (ps == 0 || flag.bit >= 128) return false;
        const uint32_t tracks = bridge_.read_u32_or(ps + 0x34u, 0);
        if (!is_in_main_ram(tracks, 0x44)) return false;
        static constexpr uint32_t kTrackOffsets[4] = {0x30u, 0x38u, 0x3Cu, 0x40u};
        word_addr = tracks + kTrackOffsets[flag.bit / 32u];
    } else {
        return false;
    }

    uint32_t word = 0;
    if (!bridge_.read_u32(word_addr, word)) return false;
    return ((word >> (flag.bit % 32u)) & 1u) != 0;
}

bool STGameStateAdapter::SetFlag(FlagId flag, bool value) {
    if (!is_supported_rom()) return false;

    uint32_t word_addr = 0;
    if (flag.bank == FlagId::kBankAdventure) {
        const uint32_t adv = read_ptr(kAdventure);
        if (adv == 0 || flag.bit >= 32 * 32) return false;
        word_addr = adv + kAdvStoryOffset + (uint32_t(flag.bit / 32u) * 4u);
    } else if (flag.bank == FlagId::kBankInventory) {
        const uint32_t inv = read_inventory_ptr();
        if (inv == 0 || flag.bit >= 64) return false;
        word_addr = inv + kInvFlagsOffset + (uint32_t(flag.bit / 32u) * 4u);
    } else if (flag.bank == FlagId::kBankWorld) {
        const uint32_t ps = read_ptr(kPlayerState);
        if (ps == 0 || flag.bit >= 128) return false;
        const uint32_t tracks = bridge_.read_u32_or(ps + 0x34u, 0);
        if (!is_in_main_ram(tracks, 0x44)) return false;
        static constexpr uint32_t kTrackOffsets[4] = {0x30u, 0x38u, 0x3Cu, 0x40u};
        word_addr = tracks + kTrackOffsets[flag.bit / 32u];
    } else {
        return false;
    }

    uint32_t word = 0;
    if (!bridge_.read_u32(word_addr, word)) return false;

    const uint32_t mask = 1u << (flag.bit % 32u);
    const uint32_t next = value ? (word | mask) : (word & ~mask);
    if (next == word) return true;
    return bridge_.write_u32(word_addr, next);
}

InventorySnapshot STGameStateAdapter::GetInventory() const {
    InventorySnapshot inv;
    if (!is_supported_rom()) return inv;

    const uint32_t ps = read_ptr(kPlayerState);
    const uint32_t inv_ptr = read_inventory_ptr();
    if (ps == 0 || inv_ptr == 0) return inv;

    inv.valid = true;
    inv.health = bridge_.read_u8_or(ps + 0x00u, 0);
    inv.max_health = bridge_.read_u8_or(ps + 0x01u, 0);
    inv.rupees = bridge_.read_u16_or(inv_ptr + kInvRupeesOffset, 0);
    inv.tears_or_gems = bridge_.read_u8_or(inv_ptr + kInvTearsOffset, 0);
    inv.small_keys = bridge_.read_u8_or(inv_ptr + kInvKeysOffset, 0);
    inv.arrows = bridge_.read_u8_or(inv_ptr + kInvArrowsOffset, 0);
    inv.bombs = bridge_.read_u8_or(inv_ptr + kInvBombsOffset, 0);

    for (uint32_t w = 0; w < 2; ++w) {
        const uint32_t bits = bridge_.read_u32_or(inv_ptr + kInvFlagsOffset + w * 4u, 0);
        for (uint32_t b = 0; b < 32; ++b) {
            if (((bits >> b) & 1u) != 0) {
                const ItemId id = st_item_from_bit(uint16_t(w * 32u + b));
                if (id != ItemId::None) inv.owned_items.push_back(id);
            }
        }
    }
    return inv;
}

bool STGameStateAdapter::item_bit_for(ItemId item, uint16_t& bank_out, uint16_t& bit_out) const {
    bank_out = FlagId::kBankInventory;
    switch (item) {
        case ItemId::ProgressiveSword:  bit_out = kStBitSword; return true;
        case ItemId::ProgressiveShield: bit_out = kStBitShield; return true;
        case ItemId::Whirlwind:         bit_out = kStBitWhirlwind; return true;
        case ItemId::Boomerang:         bit_out = kStBitBoomerang; return true;
        case ItemId::Whip:              bit_out = kStBitWhip; return true;
        case ItemId::Bow:               bit_out = kStBitBow; return true;
        case ItemId::Bombs:             bit_out = kStBitBombs; return true;
        case ItemId::SandWand:          bit_out = kStBitSandWand; return true;
        case ItemId::SpiritFlute:       bit_out = kStBitSpiritFlute; return true;
        case ItemId::CompassOfLight:    bit_out = kStBitCompassOfLight; return true;
        case ItemId::BowOfLight:        bit_out = kStBitBowOfLight; return true;
        case ItemId::LokomoSword:       bit_out = kStBitLokomoSword; return true;
        case ItemId::TrainCannon:       bit_out = kStBitTrainCannon; return true;
        case ItemId::FreightCar:        bit_out = kStBitFreightCar; return true;
        case ItemId::RailMapForest:     bit_out = kStBitRailMapForest; return true;
        case ItemId::RailMapSnow:       bit_out = kStBitRailMapSnow; return true;
        case ItemId::RailMapOcean:      bit_out = kStBitRailMapOcean; return true;
        case ItemId::RailMapFire:       bit_out = kStBitRailMapFire; return true;
        case ItemId::RailMapSand:       bit_out = kStBitRailMapSand; return true;
        default: return false;
    }
}

bool STGameStateAdapter::GrantItem(ItemId item, int qty) {
    if (!is_supported_rom() || qty <= 0) return false;
    const uint32_t ps = read_ptr(kPlayerState);
    const uint32_t inv_ptr = read_inventory_ptr();
    if (ps == 0 || inv_ptr == 0) return false;

    uint16_t bank = 0, bit = 0;
    if (item_bit_for(item, bank, bit)) {
        return SetFlag({bank, bit}, true);
    }

    switch (item) {
        case ItemId::SmallKey: {
            const uint8_t cur = bridge_.read_u8_or(inv_ptr + kInvKeysOffset, 0);
            return bridge_.write_u8(inv_ptr + kInvKeysOffset, uint8_t(std::min<int>(9, int(cur) + qty)));
        }
        case ItemId::TearOfLight: {
            const uint8_t cur = bridge_.read_u8_or(inv_ptr + kInvTearsOffset, 0);
            return bridge_.write_u8(inv_ptr + kInvTearsOffset, uint8_t(std::min<int>(3, int(cur) + qty)));
        }
        case ItemId::HeartContainer: {
            const uint8_t max_hp = bridge_.read_u8_or(ps + 0x01u, 12);
            const uint8_t next_max = uint8_t(std::min<int>(64, int(max_hp) + 4 * qty));
            return bridge_.write_u8(ps + 0x01u, next_max) && bridge_.write_u8(ps + 0x00u, next_max);
        }
        case ItemId::RupeeGreen:
        case ItemId::RupeeBlue:
        case ItemId::RupeeRed:
        case ItemId::RupeeBigGreen:
        case ItemId::RupeeBigRed:
        case ItemId::RupeeGold: {
            int value = 1;
            if (item == ItemId::RupeeBlue) value = 5;
            else if (item == ItemId::RupeeRed) value = 20;
            else if (item == ItemId::RupeeBigGreen) value = 100;
            else if (item == ItemId::RupeeBigRed) value = 200;
            else if (item == ItemId::RupeeGold) value = 300;
            const uint16_t cur = bridge_.read_u16_or(inv_ptr + kInvRupeesOffset, 0);
            const uint16_t next = uint16_t(std::min<int>(9999, int(cur) + value * qty));
            return bridge_.write_u16(inv_ptr + kInvRupeesOffset, next);
        }
        default:
            return true;
    }
}

bool STGameStateAdapter::RevokeItem(ItemId item) {
    if (!is_supported_rom()) return false;
    uint16_t bank = 0, bit = 0;
    if (item_bit_for(item, bank, bit)) {
        return SetFlag({bank, bit}, false);
    }
    return false;
}

bool STGameStateAdapter::RequestSceneWarp(const WarpRequest& req) {
    if (!is_supported_rom() || !warp_handler_) return false;
    return warp_handler_(req);
}

uint32_t STGameStateAdapter::RegisterCheckIntercept(CheckCallback cb) {
    if (!cb) return 0;
    const uint32_t token = next_token_++;
    interceptors_.emplace_back(token, std::move(cb));
    return token;
}

void STGameStateAdapter::UnregisterCheckIntercept(uint32_t token) {
    interceptors_.erase(
        std::remove_if(interceptors_.begin(), interceptors_.end(),
                       [token](const auto& pair) { return pair.first == token; }),
        interceptors_.end());
    if (interceptors_.empty()) baseline_valid_ = false;
}

void STGameStateAdapter::dispatch_check(CheckEvent& ev) {
    for (auto& [tok, cb] : interceptors_) {
        (void)tok;
        if (cb) cb(ev);
    }
    if (ev.suppress_vanilla && ev.vanilla_item != ItemId::None) {
        RevokeItem(ev.vanilla_item);
    }
}

void STGameStateAdapter::Tick() {
    if (interceptors_.empty() || !is_supported_rom()) return;

    const uint32_t inv_ptr = read_inventory_ptr();
    const uint32_t ps = read_ptr(kPlayerState);
    if (inv_ptr == 0 || ps == 0) {
        baseline_valid_ = false;
        return;
    }

    std::array<uint32_t, 2> cur_items{
        bridge_.read_u32_or(inv_ptr + kInvFlagsOffset + 0u, 0),
        bridge_.read_u32_or(inv_ptr + kInvFlagsOffset + 4u, 0),
    };

    std::array<uint32_t, 4> cur_tracks{};
    const uint32_t tracks = bridge_.read_u32_or(ps + 0x34u, 0);
    if (is_in_main_ram(tracks, 0x44)) {
        cur_tracks[0] = bridge_.read_u32_or(tracks + 0x30u, 0);
        cur_tracks[1] = bridge_.read_u32_or(tracks + 0x38u, 0);
        cur_tracks[2] = bridge_.read_u32_or(tracks + 0x3Cu, 0);
        cur_tracks[3] = bridge_.read_u32_or(tracks + 0x40u, 0);
    }

    if (!baseline_valid_) {
        prev_item_flags_ = cur_items;
        prev_track_flags_ = cur_tracks;
        baseline_valid_ = true;
        return;
    }

    const SceneInfo scene = GetCurrentScene();

    for (uint32_t w = 0; w < 2; ++w) {
        const uint32_t risen = cur_items[w] & ~prev_item_flags_[w];
        if (risen == 0) continue;
        for (uint32_t b = 0; b < 32; ++b) {
            if (((risen >> b) & 1u) == 0) continue;
            const uint16_t bit = uint16_t(w * 32u + b);
            CheckEvent ev;
            ev.source = CheckSource::Chest;
            ev.map_id = scene.map_id;
            ev.room_id = scene.room_id;
            ev.vanilla_item = st_item_from_bit(bit);
            ev.trigger_flag = {FlagId::kBankInventory, bit};
            ev.location_id = "st_item_bit_" + std::to_string(bit);
            dispatch_check(ev);
            if (ev.suppress_vanilla) {
                cur_items[w] &= ~(1u << b);
            }
        }
    }

    for (uint32_t w = 0; w < 4; ++w) {
        const uint32_t risen = cur_tracks[w] & ~prev_track_flags_[w];
        if (risen == 0) continue;
        for (uint32_t b = 0; b < 32; ++b) {
            if (((risen >> b) & 1u) == 0) continue;
            CheckEvent ev;
            ev.source = CheckSource::ForceGemOrChart;
            ev.map_id = scene.map_id;
            ev.room_id = scene.room_id;
            ev.vanilla_item = ItemId::ForceGem;
            ev.trigger_flag = {FlagId::kBankWorld, uint16_t(w * 32u + b)};
            ev.location_id = "st_track_bit_" + std::to_string(w * 32u + b);
            dispatch_check(ev);
        }
    }

    prev_item_flags_ = cur_items;
    prev_track_flags_ = cur_tracks;
}

}  // namespace ntr::remaster::hooks
