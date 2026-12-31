// Item-aware aiming (engine item_aim.hpp), Phantom Hourglass's side: the item Link has equipped and where he is on the
// touch screen, read from the game each frame into an AimCtx, and which way each item is aimed.
//
// The item: gItemManager (DTCM 0x027E0FB4 in both releases, zeldaret/ph include/Item/ItemManager.hpp) -> ItemManager
// + 0x00 mEquippedItem, an ItemFlag (-1 none). Held ready: L or R held with Link free to move (as Button actions'
// pointer has it); PlayerControl + 0x79 mUsingEquipItem is in the debug line only, until it is checked in the game.
// Where Link is and the way he faces: Button actions' hooks (ph_pad_hooks.cpp), each frame he can move.
#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "item_aim.hpp"

namespace ph::aim {

// ItemFlag (zeldaret/ph include/Item/Item.hpp): the items an L / R press holds ready.
enum Item : int {
    kBoomerang = 2, kShovel = 3, kBombBag = 4, kBow = 5, kGrapplingHook = 6, kBombchuBag = 7, kHammer = 8,
};

// The way an item is aimed (None: the Classic pointer - the potions, anything else).
constexpr ntr::AimProfile profile_of(int item) {
    switch (item) {
        case kBow: case kBombBag: return ntr::AimProfile::Radial;
        case kBoomerang: case kBombchuBag: return ntr::AimProfile::Path;
        case kGrapplingHook: case kHammer: case kShovel: return ntr::AimProfile::Reticle;
        default: return ntr::AimProfile::None;
    }
}

// The item Link has chosen (Item below), out or not; -1: not known.
int equipped(const std::function<uint32_t(uint32_t)>& peek32);

// One frame (game thread): `peek32` reads the game's memory; `held`: the player's DS buttons; `link_free`: Link can
// move this frame. The profile is None wherever the pointer stays (no item held ready, the temple's hall).
ntr::AimCtx context(const std::function<uint32_t(uint32_t)>& peek32, uint32_t held, bool link_free);
// The last frame given to context(): the game has the item in use (its button on the touch screen too, not only L / R).
bool using_item();
// The Shooting Range (Molida, course 12, map 11) lends Link a bow and keeps it in his hands, whatever item he has
// equipped: it is aimed at once, as if L or R were held.
bool range_bow(int course, int map, const std::function<uint32_t(uint32_t)>& peek32);
// The bow is out now, his own or one lent to him (the Shooting Range's).
bool bow_in_hand(const std::function<uint32_t(uint32_t)>& peek32);
// The last context built: hold the pen up. Its Path seed (the anchor) is older than the hooks' cadence at
// the item's ready edge and a fresh one is awaited; the wait is bounded (a few frames, then the stale
// anchor is used, as before). The caller skips the aim step while it holds - the aim is not reset either.
bool seed_hold();
// The last context's raw readings, for the PH_PAD_DEBUG line ("item 5 using 1 ...").
std::string debug_text();

}  // namespace ph::aim
