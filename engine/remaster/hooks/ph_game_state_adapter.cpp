// Phantom Hourglass (AZEE / AZEP) IGameStateAdapter implementation.
#include "ph_game_state_adapter.hpp"

#include <algorithm>

namespace ntr::remaster::hooks {
namespace {

// Verified DTCM singleton pointers for Phantom Hourglass (zeldaret/ph config/usa & eur).
// TODO(verify-addr): Japan (AZEJ) DTCM addresses are not verified; guarded by is_supported_rom().
constexpr uint32_t kGameModeId       = 0x027E0618u;  // Game::mModeId (2 = Adventure)
constexpr uint32_t kPtrMapManager    = 0x027E0E60u;  // MapManager*
constexpr uint32_t kPtrAdvFlags      = 0x027E0F74u;  // AdventureFlags*
constexpr uint32_t kPtrPlayer        = 0x027E0F90u;  // PlayerBase*
constexpr uint32_t kPtrItemManager   = 0x027E0FB4u;  // ItemManager*
constexpr uint32_t kPtrPlayerManager = 0x027E0FBCu;  // PlayerManager*

// Adventure heap offsets relative to gAdventureFlags (verified on AZEE).
// TODO(verify-addr): Verify relative stage/room offsets on AZEP if different from MapManager fallback.
constexpr int32_t kRelStage = -0x26E8;
constexpr int32_t kRelRoom  = -0x26D6;

// ItemManager field offsets (zeldaret/ph include/Item/ItemManager.hpp).
constexpr uint32_t kImRupees         = 0x022u;  // u16
constexpr uint32_t kImNumGems        = 0x024u;  // u8[3] (Courage, Power, Wisdom)
constexpr uint32_t kImQuiverSize     = 0x0B4u;  // u16 (0..2)
constexpr uint32_t kImBombBagSize    = 0x0B6u;  // u16 (0..2)
constexpr uint32_t kImBombchuBagSize = 0x0B8u;  // u16 (0..2)
constexpr uint32_t kImItemFlags      = 0x128u;  // u32[4]
constexpr uint32_t kImSalvageFlags   = 0x138u;  // u32

// PlayerManager field offsets (zeldaret/ph include/Player/PlayerManager.hpp).
constexpr uint32_t kPmMaxHealth      = 0x00u;   // u16 quarter-hearts
constexpr uint32_t kPmHealth         = 0x02u;   // u16 quarter-hearts

// PlayerBase world position offsets (fx32 Vec3 at +0x00 in Actor base).
// TODO(verify-addr): Confirm exact PlayerBase position offset across all PH scenes.
constexpr uint32_t kPlayerPosOffset  = 0x00u;

constexpr float kFx32Scale = 1.0f / 4096.0f;

// Canonical PH ItemManager::mItemFlags bit indices (zeldaret/ph & ph-randomizer semantics).
// Word 0 bits 0..31; Word 1 bits 32..63; etc.
constexpr uint16_t kPhBitSword            = 0;   // Oshus's Sword
constexpr uint16_t kPhBitShield           = 1;   // Wooden Shield
constexpr uint16_t kPhBitBoomerang        = 2;
constexpr uint16_t kPhBitShovel           = 3;
constexpr uint16_t kPhBitBombs            = 4;
constexpr uint16_t kPhBitBow              = 5;
constexpr uint16_t kPhBitGrapplingHook    = 6;
constexpr uint16_t kPhBitHammer           = 7;
constexpr uint16_t kPhBitBombchus         = 8;
constexpr uint16_t kPhBitPhantomHourglass = 9;
constexpr uint16_t kPhBitCannon           = 10;
constexpr uint16_t kPhBitSalvageArm       = 11;
constexpr uint16_t kPhBitFishingRod       = 12;
constexpr uint16_t kPhBitSunKey           = 13;
constexpr uint16_t kPhBitGhostKey         = 14;
constexpr uint16_t kPhBitKingsKey         = 15;
constexpr uint16_t kPhBitCrimsonine       = 16;
constexpr uint16_t kPhBitAzurine          = 17;
constexpr uint16_t kPhBitAquanine         = 18;
constexpr uint16_t kPhBitSeaChartSW       = 20;
constexpr uint16_t kPhBitSeaChartNW       = 21;
constexpr uint16_t kPhBitSeaChartSE       = 22;
constexpr uint16_t kPhBitSeaChartNE       = 23;
constexpr uint16_t kPhBitCycloneSlate     = 24;

constexpr uint16_t kMaxAdvFlagBits = 32 * 32;  // 32 words

ItemId ph_item_from_bit(uint16_t bit) {
    switch (bit) {
        case kPhBitSword:            return ItemId::ProgressiveSword;
        case kPhBitShield:           return ItemId::ProgressiveShield;
        case kPhBitBoomerang:        return ItemId::Boomerang;
        case kPhBitShovel:           return ItemId::Shovel;
        case kPhBitBombs:            return ItemId::Bombs;
        case kPhBitBow:              return ItemId::Bow;
        case kPhBitGrapplingHook:    return ItemId::GrapplingHook;
        case kPhBitHammer:           return ItemId::Hammer;
        case kPhBitBombchus:         return ItemId::Bombchus;
        case kPhBitPhantomHourglass: return ItemId::PhantomHourglass;
        case kPhBitCannon:           return ItemId::Cannon;
        case kPhBitSalvageArm:       return ItemId::SalvageArm;
        case kPhBitFishingRod:       return ItemId::FishingRod;
        case kPhBitSunKey:           return ItemId::SunKey;
        case kPhBitGhostKey:         return ItemId::GhostKey;
        case kPhBitKingsKey:         return ItemId::KingsKey;
        case kPhBitCrimsonine:       return ItemId::Crimsonine;
        case kPhBitAzurine:          return ItemId::Azurine;
        case kPhBitAquanine:         return ItemId::Aquanine;
        case kPhBitSeaChartSW:       return ItemId::SeaChartSW;
        case kPhBitSeaChartNW:       return ItemId::SeaChartNW;
        case kPhBitSeaChartSE:       return ItemId::SeaChartSE;
        case kPhBitSeaChartNE:       return ItemId::SeaChartNE;
        case kPhBitCycloneSlate:     return ItemId::CycloneSlate;
        default:                     return ItemId::None;
    }
}

}  // namespace

PHGameStateAdapter::PHGameStateAdapter(IGameMemoryBridge& bridge) : bridge_(bridge) {}

bool PHGameStateAdapter::is_supported_rom() const {
    const RomIdentity id = bridge_.rom_identity();
    if (id.game != GameId::PhantomHourglass) return false;
    return id.region == RomRegion::USA || id.region == RomRegion::Europe;
}

uint32_t PHGameStateAdapter::read_ptr(uint32_t dtcm_addr) const {
    uint32_t ptr = 0;
    if (!bridge_.read_u32(dtcm_addr, ptr)) return 0;
    return is_in_main_ram(ptr, 4) ? ptr : 0;
}

SceneInfo PHGameStateAdapter::GetCurrentScene() const {
    SceneInfo info;
    if (!is_supported_rom()) return info;

    const uint32_t mode = bridge_.read_u32_or(kGameModeId, 0);
    info.in_gameplay = (mode == 2u);

    const uint32_t adv = read_ptr(kPtrAdvFlags);
    if (adv != 0 && is_in_main_ram(static_cast<uint32_t>(int64_t(adv) + kRelStage), 4)) {
        info.map_id = bridge_.read_i32_or(static_cast<uint32_t>(int64_t(adv) + kRelStage), -1);
        info.room_id = int32_t(bridge_.read_u8_or(static_cast<uint32_t>(int64_t(adv) + kRelRoom), 0));
        info.valid = (info.map_id >= 0);
    }

    if (!info.valid) {
        const uint32_t map_mgr = read_ptr(kPtrMapManager);
        if (map_mgr != 0) {
            const uint32_t course = bridge_.read_u32_or(map_mgr, 0);
            if (is_in_main_ram(course, 0x20)) {
                info.map_id = bridge_.read_i32_or(course, -1);
                info.valid = (info.map_id >= 0);
            }
        }
    }

    const uint32_t player = read_ptr(kPtrPlayer);
    if (player != 0 && is_in_main_ram(player + kPlayerPosOffset, 12)) {
        info.link_x = float(bridge_.read_i32_or(player + kPlayerPosOffset + 0u, 0)) * kFx32Scale;
        info.link_y = float(bridge_.read_i32_or(player + kPlayerPosOffset + 4u, 0)) * kFx32Scale;
        info.link_z = float(bridge_.read_i32_or(player + kPlayerPosOffset + 8u, 0)) * kFx32Scale;
    }

    return info;
}

bool PHGameStateAdapter::GetFlag(FlagId flag) const {
    if (!is_supported_rom()) return false;

    uint32_t base = 0;
    uint16_t max_bits = 0;
    switch (flag.bank) {
        case FlagId::kBankAdventure:
            base = read_ptr(kPtrAdvFlags);
            max_bits = kMaxAdvFlagBits;
            break;
        case FlagId::kBankInventory: {
            const uint32_t im = read_ptr(kPtrItemManager);
            if (im != 0) base = im + kImItemFlags;
            max_bits = 128;
            break;
        }
        case FlagId::kBankWorld: {
            const uint32_t im = read_ptr(kPtrItemManager);
            if (im != 0) base = im + kImSalvageFlags;
            max_bits = 32;
            break;
        }
        default:
            return false;
    }

    if (base == 0 || flag.bit >= max_bits) return false;
    const uint32_t word_addr = base + (uint32_t(flag.bit / 32u) * 4u);
    uint32_t word = 0;
    if (!bridge_.read_u32(word_addr, word)) return false;
    return ((word >> (flag.bit % 32u)) & 1u) != 0;
}

bool PHGameStateAdapter::SetFlag(FlagId flag, bool value) {
    if (!is_supported_rom()) return false;

    uint32_t base = 0;
    uint16_t max_bits = 0;
    switch (flag.bank) {
        case FlagId::kBankAdventure:
            base = read_ptr(kPtrAdvFlags);
            max_bits = kMaxAdvFlagBits;
            break;
        case FlagId::kBankInventory: {
            const uint32_t im = read_ptr(kPtrItemManager);
            if (im != 0) base = im + kImItemFlags;
            max_bits = 128;
            break;
        }
        case FlagId::kBankWorld: {
            const uint32_t im = read_ptr(kPtrItemManager);
            if (im != 0) base = im + kImSalvageFlags;
            max_bits = 32;
            break;
        }
        default:
            return false;
    }

    if (base == 0 || flag.bit >= max_bits) return false;
    const uint32_t word_addr = base + (uint32_t(flag.bit / 32u) * 4u);
    uint32_t word = 0;
    if (!bridge_.read_u32(word_addr, word)) return false;

    const uint32_t mask = 1u << (flag.bit % 32u);
    const uint32_t next = value ? (word | mask) : (word & ~mask);
    if (next == word) return true;
    return bridge_.write_u32(word_addr, next);
}

InventorySnapshot PHGameStateAdapter::GetInventory() const {
    InventorySnapshot inv;
    if (!is_supported_rom()) return inv;

    const uint32_t im = read_ptr(kPtrItemManager);
    const uint32_t pm = read_ptr(kPtrPlayerManager);
    if (im == 0) return inv;

    inv.valid = true;
    inv.rupees = bridge_.read_u16_or(im + kImRupees, 0);
    inv.quiver_tier = uint8_t(bridge_.read_u16_or(im + kImQuiverSize, 0));
    inv.bomb_bag_tier = uint8_t(bridge_.read_u16_or(im + kImBombBagSize, 0));
    inv.bombchu_bag_tier = uint8_t(bridge_.read_u16_or(im + kImBombchuBagSize, 0));

    const uint8_t courage = bridge_.read_u8_or(im + kImNumGems + 0u, 0);
    const uint8_t power = bridge_.read_u8_or(im + kImNumGems + 1u, 0);
    const uint8_t wisdom = bridge_.read_u8_or(im + kImNumGems + 2u, 0);
    inv.tears_or_gems = uint8_t(std::min<int>(255, int(courage) + int(power) + int(wisdom)));

    if (pm != 0) {
        inv.max_health = bridge_.read_u16_or(pm + kPmMaxHealth, 0);
        inv.health = bridge_.read_u16_or(pm + kPmHealth, 0);
    }

    for (uint32_t w = 0; w < 4; ++w) {
        const uint32_t bits = bridge_.read_u32_or(im + kImItemFlags + w * 4u, 0);
        for (uint32_t b = 0; b < 32; ++b) {
            if (((bits >> b) & 1u) != 0) {
                const ItemId id = ph_item_from_bit(uint16_t(w * 32u + b));
                if (id != ItemId::None) inv.owned_items.push_back(id);
            }
        }
    }

    return inv;
}

bool PHGameStateAdapter::item_bit_for(ItemId item, uint16_t& bank_out, uint16_t& bit_out) const {
    bank_out = FlagId::kBankInventory;
    switch (item) {
        case ItemId::ProgressiveSword:  bit_out = kPhBitSword; return true;
        case ItemId::ProgressiveShield: bit_out = kPhBitShield; return true;
        case ItemId::Boomerang:         bit_out = kPhBitBoomerang; return true;
        case ItemId::Shovel:            bit_out = kPhBitShovel; return true;
        case ItemId::Bombs:             bit_out = kPhBitBombs; return true;
        case ItemId::Bow:               bit_out = kPhBitBow; return true;
        case ItemId::GrapplingHook:     bit_out = kPhBitGrapplingHook; return true;
        case ItemId::Hammer:            bit_out = kPhBitHammer; return true;
        case ItemId::Bombchus:          bit_out = kPhBitBombchus; return true;
        case ItemId::PhantomHourglass:  bit_out = kPhBitPhantomHourglass; return true;
        case ItemId::Cannon:            bit_out = kPhBitCannon; return true;
        case ItemId::SalvageArm:        bit_out = kPhBitSalvageArm; return true;
        case ItemId::FishingRod:        bit_out = kPhBitFishingRod; return true;
        case ItemId::SunKey:            bit_out = kPhBitSunKey; return true;
        case ItemId::GhostKey:          bit_out = kPhBitGhostKey; return true;
        case ItemId::KingsKey:          bit_out = kPhBitKingsKey; return true;
        case ItemId::Crimsonine:        bit_out = kPhBitCrimsonine; return true;
        case ItemId::Azurine:           bit_out = kPhBitAzurine; return true;
        case ItemId::Aquanine:          bit_out = kPhBitAquanine; return true;
        case ItemId::SeaChartSW:        bit_out = kPhBitSeaChartSW; return true;
        case ItemId::SeaChartNW:        bit_out = kPhBitSeaChartNW; return true;
        case ItemId::SeaChartSE:        bit_out = kPhBitSeaChartSE; return true;
        case ItemId::SeaChartNE:        bit_out = kPhBitSeaChartNE; return true;
        case ItemId::CycloneSlate:      bit_out = kPhBitCycloneSlate; return true;
        default: return false;
    }
}

bool PHGameStateAdapter::GrantItem(ItemId item, int qty) {
    if (!is_supported_rom() || qty <= 0) return false;
    const uint32_t im = read_ptr(kPtrItemManager);
    if (im == 0) return false;

    uint16_t bank = 0, bit = 0;
    if (item_bit_for(item, bank, bit)) {
        return SetFlag({bank, bit}, true);
    }

    switch (item) {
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
            const uint16_t cur = bridge_.read_u16_or(im + kImRupees, 0);
            const uint16_t next = uint16_t(std::min<int>(9999, int(cur) + value * qty));
            return bridge_.write_u16(im + kImRupees, next);
        }
        case ItemId::HeartContainer: {
            const uint32_t pm = read_ptr(kPtrPlayerManager);
            if (pm == 0) return false;
            const uint16_t max_hp = bridge_.read_u16_or(pm + kPmMaxHealth, 12);
            const uint16_t next_max = uint16_t(std::min<int>(64, int(max_hp) + 4 * qty));
            return bridge_.write_u16(pm + kPmMaxHealth, next_max) && bridge_.write_u16(pm + kPmHealth, next_max);
        }
        case ItemId::CourageGem:
        case ItemId::PowerGem:
        case ItemId::WisdomGem: {
            const uint32_t idx = (item == ItemId::CourageGem) ? 0u : (item == ItemId::PowerGem ? 1u : 2u);
            const uint8_t cur = bridge_.read_u8_or(im + kImNumGems + idx, 0);
            const uint8_t next = uint8_t(std::min<int>(20, int(cur) + qty));
            return bridge_.write_u8(im + kImNumGems + idx, next);
        }
        case ItemId::QuiverUpgrade: {
            const uint16_t cur = bridge_.read_u16_or(im + kImQuiverSize, 0);
            return bridge_.write_u16(im + kImQuiverSize, uint16_t(std::min<int>(2, int(cur) + qty)));
        }
        case ItemId::BombBagUpgrade: {
            const uint16_t cur = bridge_.read_u16_or(im + kImBombBagSize, 0);
            return bridge_.write_u16(im + kImBombBagSize, uint16_t(std::min<int>(2, int(cur) + qty)));
        }
        case ItemId::BombchuBagUpgrade: {
            const uint16_t cur = bridge_.read_u16_or(im + kImBombchuBagSize, 0);
            return bridge_.write_u16(im + kImBombchuBagSize, uint16_t(std::min<int>(2, int(cur) + qty)));
        }
        default:
            // Filler / key / collectible items handled via virtual sidecar inventory when no direct RAM slot exists.
            return true;
    }
}

bool PHGameStateAdapter::RevokeItem(ItemId item) {
    if (!is_supported_rom()) return false;
    uint16_t bank = 0, bit = 0;
    if (item_bit_for(item, bank, bit)) {
        return SetFlag({bank, bit}, false);
    }
    return false;
}

bool PHGameStateAdapter::RequestSceneWarp(const WarpRequest& req) {
    if (!is_supported_rom() || !warp_handler_) return false;
    return warp_handler_(req);
}

uint32_t PHGameStateAdapter::RegisterCheckIntercept(CheckCallback cb) {
    if (!cb) return 0;
    const uint32_t token = next_token_++;
    interceptors_.emplace_back(token, std::move(cb));
    return token;
}

void PHGameStateAdapter::UnregisterCheckIntercept(uint32_t token) {
    interceptors_.erase(
        std::remove_if(interceptors_.begin(), interceptors_.end(),
                       [token](const auto& pair) { return pair.first == token; }),
        interceptors_.end());
    if (interceptors_.empty()) baseline_valid_ = false;
}

void PHGameStateAdapter::dispatch_check(CheckEvent& ev) {
    for (auto& [tok, cb] : interceptors_) {
        (void)tok;
        if (cb) cb(ev);
    }
    if (ev.suppress_vanilla && ev.vanilla_item != ItemId::None) {
        RevokeItem(ev.vanilla_item);
    }
}

void PHGameStateAdapter::Tick() {
    if (interceptors_.empty() || !is_supported_rom()) return;

    const uint32_t im = read_ptr(kPtrItemManager);
    if (im == 0) {
        baseline_valid_ = false;
        return;
    }

    std::array<uint32_t, 4> cur_items{};
    for (uint32_t w = 0; w < 4; ++w) {
        cur_items[w] = bridge_.read_u32_or(im + kImItemFlags + w * 4u, 0);
    }
    const uint32_t cur_salvage = bridge_.read_u32_or(im + kImSalvageFlags, 0);

    if (!baseline_valid_) {
        prev_item_flags_ = cur_items;
        prev_salvage_flags_ = cur_salvage;
        baseline_valid_ = true;
        return;
    }

    const SceneInfo scene = GetCurrentScene();

    for (uint32_t w = 0; w < 4; ++w) {
        const uint32_t risen = cur_items[w] & ~prev_item_flags_[w];
        if (risen == 0) continue;
        for (uint32_t b = 0; b < 32; ++b) {
            if (((risen >> b) & 1u) == 0) continue;
            const uint16_t bit = uint16_t(w * 32u + b);
            CheckEvent ev;
            ev.source = CheckSource::Chest;
            ev.map_id = scene.map_id;
            ev.room_id = scene.room_id;
            ev.vanilla_item = ph_item_from_bit(bit);
            ev.trigger_flag = {FlagId::kBankInventory, bit};
            ev.location_id = "ph_item_bit_" + std::to_string(bit);
            dispatch_check(ev);
            if (ev.suppress_vanilla) {
                cur_items[w] &= ~(1u << b);
            }
        }
    }

    const uint32_t salvage_risen = cur_salvage & ~prev_salvage_flags_;
    if (salvage_risen != 0) {
        for (uint32_t b = 0; b < 32; ++b) {
            if (((salvage_risen >> b) & 1u) == 0) continue;
            CheckEvent ev;
            ev.source = CheckSource::SalvageOrDig;
            ev.map_id = scene.map_id;
            ev.room_id = scene.room_id;
            ev.vanilla_item = ItemId::Treasure;
            ev.trigger_flag = {FlagId::kBankWorld, uint16_t(b)};
            ev.location_id = "ph_salvage_" + std::to_string(b);
            dispatch_check(ev);
        }
    }

    prev_item_flags_ = cur_items;
    prev_salvage_flags_ = cur_salvage;
}

}  // namespace ntr::remaster::hooks
