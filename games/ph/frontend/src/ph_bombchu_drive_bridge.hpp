#pragma once

// Phantom Hourglass Overlay 58 & RAM bridge for Bombchu Drive (Way A).
//
// IMPORTANT:
// - Populate the address tables ONLY after completing Step 1 of PROMPT-bombchu.md.
// - Never guess an address, struct offset, actor ID, or flag.
// - Europe (azep) addresses must be located by matching code, NEVER by adding a constant
//   offset to USA (azee). Leave any unverified Europe address as 0 so the menu row greys out.

#include "ph_bombchu_drive.hpp"

namespace ph {

// Verified address tables per region.
// USA (azee) addresses verified against the recompiled code and zeldaret-ph symbol tables.
// Europe (azep) keeps unverified DTCM / ov014 addresses at 0 so the menu row stays greyed out.
inline constexpr BombchuAddressTable kBombchuAddressesUSA_AZEE{
    /* touch_mode_addr = */ 0x027E077Cu,            // gTouchMode (DTCM u32)
    /* equip_bombchu_start_fn = */ 0x02199360u,     // EquipBombchu::func_ov058_02199400 (ov058)
    /* equip_bombchu_tile_test_fn = */ 0x021993F8u, // EquipBombchu::func_ov058_02199498 (ov058)
    /* equip_bombchu_route_ptr = */ 0x0213ECF0u,    // EquipBombchu::func_ov014_0213ed94(idx) (ov014)
    /* equip_bombchu_detonate_fn = */ 0x02124D18u,  // ActorBombchu detonate fn (ov014, arg1 = 2)
    /* item_count_addr = */ 0x027E0FB4u,            // gItemManager* (ammo array *(+0xB0), slot [7])
};

// Verified USA (azee) struct offsets & limits for Way A live route feeding.
namespace bombchu_offsets {
inline constexpr uint32_t kMaxRouteTiles = 0x64u;        // 100 tiles (checked in 0x021993F8)
inline constexpr uint32_t kEquipRouteCount = 0x18u;      // EquipBombchu::mUnk_18 (s32)
inline constexpr uint32_t kEquipRouteTiles = 0x1Cu;      // EquipBombchu::mUnk_1c (TilePos*)
inline constexpr uint32_t kEquipRouteActive = 0x47u;     // EquipBombchu::mUnk_47 (bool)
inline constexpr uint32_t kActorRouteIndex = 0x174u;     // ActorBombchu route read index (s32)
inline constexpr uint32_t kActorActiveFlag = 0x17Eu;     // ActorBombchu active flag (u8)
inline constexpr uint32_t kActorTypeBombchu = 0x424D5459u; // 'BMTY'
inline constexpr uint32_t kItemAmmoArrayPtr = 0xB0u;     // ItemManager + 0xB0 -> u16[11]
inline constexpr uint32_t kBombchuAmmoSlot = 7u;         // ItemFlag_BombchuBag
inline constexpr uint32_t kEquipHelperReset = 0x0213ECFCu; // EquipBombchu::func_ov014_0213eda0
inline constexpr uint32_t kEquipHelperGetActor = 0x0213ECD0u; // EquipBombchu::func_ov014_0213ed74
inline constexpr uint32_t kEquipHelperActivate = 0x0213EB9Cu; // EquipBombchu::func_ov014_0213ec40
inline constexpr uint32_t kEquipHelperClear = 0x0213EBC0u;    // EquipBombchu::func_ov014_0213ec64
}  // namespace bombchu_offsets

inline constexpr BombchuAddressTable kBombchuAddressesEUR_AZEP{
    /* touch_mode_addr = */ 0,            // unverified on EUR (never derive by +offset)
    /* equip_bombchu_start_fn = */ 0x02199400u,     // ov058 symbol match
    /* equip_bombchu_tile_test_fn = */ 0x02199498u, // ov058 symbol match
    /* equip_bombchu_route_ptr = */ 0,              // unverified on EUR
    /* equip_bombchu_detonate_fn = */ 0,            // unverified on EUR
    /* item_count_addr = */ 0,                      // unverified on EUR
};

inline const BombchuAddressTable& get_bombchu_addresses(BombchuRegion region) noexcept {
  static constexpr BombchuAddressTable kEmpty{};
  switch (region) {
    case BombchuRegion::USA_AZEE:
      return kBombchuAddressesUSA_AZEE;
    case BombchuRegion::EUR_AZEP:
      return kBombchuAddressesEUR_AZEP;
    case BombchuRegion::Unknown:
    default:
      return kEmpty;
  }
}

// Runtime memory & overlay bridge context wired in games/ph/frontend/src/main.cpp
// near the existing ph_chu_map.hpp integration (~line 2174).
struct BombchuFrontendContext {
  BombchuRegion region = BombchuRegion::Unknown;
  bool ov058_loaded = false;
  uint64_t save_state_generation = 0;

  // Callbacks to bind to the recomp runtime's ARM9 RAM accessors:
  //   read_u8 / read_u16 / read_u32 / read_s32
  //   write_u8 / write_u16 / write_u32 / write_s32
  //   call_tile_validator(TileCoord) -> bool
  //   call_start_bombchu(TileCoord, float) -> bool
  //   call_detonate() -> void
  //
  // Overlay 58 note:
  //   Overlays are loaded and unloaded dynamically.
  //   In games/ph/frontend/config/{azee,azep}/hooks.txt, every hook inside ov058
  //   MUST include the overlay name on its line per hooks.txt header format.
};

// Remaining-distance HUD bar geometry helper (works in Single, Both, Touch, widescreen, Android).
struct BombchuGaugeRect {
  float x = 0.0f;
  float y = 0.0f;
  float width = 0.0f;
  float height = 0.0f;
  float fill_fraction = 0.0f;
  bool visible = false;
};

inline BombchuGaugeRect compute_bombchu_gauge_rect(float viewport_w,
                                                   float viewport_h,
                                                   BombchuDriveState state,
                                                   float remaining_fraction) noexcept {
  BombchuGaugeRect r{};
  if (state != BombchuDriveState::Running || viewport_w <= 0.0f || viewport_h <= 0.0f) {
    return r;
  }
  r.visible = true;
  r.width = viewport_w * 0.18f;
  r.height = (viewport_h * 0.014f > 6.0f) ? (viewport_h * 0.014f) : 6.0f;
  r.x = (viewport_w - r.width) * 0.5f;
  r.y = viewport_h * 0.88f;
  r.fill_fraction = (remaining_fraction < 0.0f)
                        ? 0.0f
                        : ((remaining_fraction > 1.0f) ? 1.0f : remaining_fraction);
  return r;
}

}  // namespace ph
