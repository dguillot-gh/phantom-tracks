#pragma once

#include "ph_release.hpp"

#include <cstdint>

namespace ph::hook_addresses {

// Common to AZEE, AZEP and AZEK.
inline constexpr uint32_t kIrqTable = 0x027E0014;          // DTCM literal loaded by OS_IrqHandler
inline constexpr uint32_t kIrqThreadSwitch = 0x01FFA4E4;   // ITCM return address
inline constexpr uint32_t kOamMgrStep = 0x22D4;           // distance between the two engines' OAM managers

struct Addresses {
    uint32_t move_site, init_touch_movement;  // PlayerControl::func_020b7924's call of InitTouchMovement
    uint32_t roll_site, roll_check;           // LinkStateRoll::vfunc_20's call of PlayerControl::func_020b12d0
    uint32_t camera_get;                      // UnkStruct_027e0f64::func_0208b180 (the map's camera)
    uint32_t seller_get;                      // ActorItemSellerBase::GetCurrentSeller (overlay 31, the shops)
    uint32_t touch_on_point;                  // func_0202b8f8: a touch on a point of the world (a shop's ware)?
    uint32_t touch_on_button;                 // func_02034b90: a touch on a 2D button (the shop's Buy / Quit)?
    // A block held (LinkStateInteract's push hold, ov005): its call of PlayerControl::func_020b0778 (the stylus on
    // the push/pull arrows), and the push step's call of PlayerControl::CheckNotTouching (let go after the step).
    uint32_t push_site, push_check, hold_site, not_touching;
    // The same two calls in LinkStateFollow (ov005): the non-block arrow hold, a wall lever's pull (ph_pad_lever).
    // The check and CheckNotTouching are the very functions above, so only the sites are their own.
    uint32_t lever_site, lever_hold_site;
    uint32_t item_picture;  // func_ov014_021537c8(item): loads the item button's big picture (Thumb)
    uint32_t map_act;       // MapManager::func_ov00_0208583c(manager, Vec3p*, act): the map object there is told; -1, or its answer
    uint32_t world_to_screen;  // ITCM: world point to touch-screen pixels
    uint32_t keys;             // DTCM: u16 held +0, pressed +2, released +4
    uint32_t oam_mgr;          // first 2D engine
    uint32_t single_engine_flag;
    uint32_t text_step;  // UnkStruct_020397f8::vfunc_18
};

// AZEE and AZEP from zeldaret/ph. AZEK rev 0 matched against ARM9 and its overlays.
inline constexpr Addresses kUsa = {
    0x020B79B0, 0x020B7888, 0x020AEC04, 0x020B1270,
    0x0208B120, 0x0217CE7C, 0x0202B8E0, 0x02034B4C,
    0x0210B0E4, 0x020B0718, 0x0210B284, 0x020B0A54,
    0x0210BBC8, 0x0210BD74, 0x02153724, 0x020857DC,
    0x01FFE468, 0x027E05F8, 0x02063DEC, 0x027E0C54,
    0x0203B220,
};
inline constexpr Addresses kEur = {
    0x020B7A10, 0x020B78E8, 0x020AEC64, 0x020B12D0,
    0x0208B180, 0x0217CF1C, 0x0202B8F8, 0x02034B90,
    0x0210B164, 0x020B0778, 0x0210B304, 0x020B0AB4,
    0x0210BC48, 0x0210BDF4, 0x021537C8, 0x0208583C,
    0x01FFE468, 0x027E05F8, 0x02063E4C, 0x027E0C54,
    0x0203B264,
};
inline constexpr Addresses kKorea = {
    0x020B889C, 0x020B8774, 0x020AFAE8, 0x020B2154,
    0x0208BE04, 0x0217E45C, 0x0202B9DC, 0x02034F70,
    0x0210C0F4, 0x020B15FC, 0x0210C294, 0x020B1938,
    0x0210CBD8, 0x0210CD84, 0x0215491C, 0x020864C0,
    0x01FFE52C, 0x027E05F4, 0x02064918, 0x027E0C50,
    0x0203B640,
};

// Allow configuration checks to inspect a release before the runtime supports it.
constexpr const Addresses* for_release(Release release) {
    switch (release) {
    case Release::Usa: return &kUsa;
    case Release::Europe: return &kEur;
    case Release::Korea: return &kKorea;
    default: return nullptr;
    }
}

constexpr const Addresses* for_runtime(Release release) {
    return supports_release(release) ? for_release(release) : nullptr;
}

}  // namespace ph::hook_addresses
