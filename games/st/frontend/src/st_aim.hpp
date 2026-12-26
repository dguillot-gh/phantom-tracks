// Item-aware aiming (engine item_aim.hpp), Spirit Tracks's side: the item Link has equipped and where he is on the
// touch screen, read from the game each frame into an AimCtx, and which way each item is aimed.
//
// The item: data_027e0ce0 (DTCM 0x027E0CE0 in every release, zeldaret/st include/Unknown/UnkStruct_027e0ce0.hpp) ->
// + 0x2C ItemManager* -> + 0x00 mEquippedItem, an ItemFlag (-1 none; 0 is the Whirlwind). The hub carries two
// ItemManager twins: + 0x2C (mUnk_2C) is the adventure/gameplay manager, the one the HUD's equip display and
// the item actors read, while + 0x28 is the scene-init/course manager, written by the save import at load and
// dormant in gameplay; reading it reports its resting 0 whatever is equipped (the layout is st_hooks.hpp's).
// Held ready: L or R held with Link free to move
// (as Button actions' pointer has it); the item's own overlay among those loaded (gOverlayManager: 103 PlayerTornado
// .. 108 PlayerBomb) is in the debug line only, until it is checked in the game. Where Link is and the way he faces:
// Button actions' hooks (st_pad.cpp, st_pad_a_tap), each field update.
#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "item_aim.hpp"

namespace st::aim {

// ItemFlag (zeldaret/st include/Item/Item.hpp).
enum Item : int { kWhirlwind = 0, kBoomerang = 1, kWhip = 2, kBow = 3, kBombs = 4, kSandRod = 5 };

// The way an item is aimed (None: the Classic pointer).
constexpr ntr::AimProfile profile_of(int item) {
    switch (item) {
        case kWhirlwind: case kBow: case kBombs: return ntr::AimProfile::Radial;
        case kBoomerang: return ntr::AimProfile::Path;
        case kWhip: return ntr::AimProfile::Reticle;
        case kSandRod: return ntr::AimProfile::Brush;
        default: return ntr::AimProfile::None;
    }
}
// The item's own code (OverlayIndex, zeldaret/st include/System/OverlayManager.hpp): 103 PlayerTornado, 104
// PlayerBoomerang, 105 PlayerWhip, 106 PlayerBow, 107 PlayerSandrock, 108 PlayerBomb; 0: none.
constexpr uint32_t overlay_of(int item) {
    switch (item) {
        case kWhirlwind: return 103;
        case kBoomerang: return 104;
        case kWhip: return 105;
        case kBow: return 106;
        case kSandRod: return 107;
        case kBombs: return 108;
        default: return 0;
    }
}

// One frame (game thread): `peek32` reads the game's memory; `held`: the player's DS buttons; `link_free`: Link can
// move this frame (st::link_free_frame); `loaded`, `count`: the overlays loaded (gOverlayManager's slots).
ntr::AimCtx context(const std::function<uint32_t(uint32_t)>& peek32, uint32_t held, bool link_free,
                    const uint32_t* loaded, int count);
// The item in hand now (ItemFlag; -1 none, or not to be read).
int equipped(const std::function<uint32_t(uint32_t)>& peek32);
// The Whip Race (f_forest3, course 56) and the Pirate Hideout (59) put the whip or the bow in Link's hands and keep it
// there: it is aimed at once, as if L or R were held. The game marks an item so kept out with the bits of both (DTCM
// 0x027E057C; clear once Put Away is tapped).
bool game_holds_item(int course, const std::function<uint32_t(uint32_t)>& peek32);
// How far from Link the reticle goes: `range`, but across the whole screen for the whip in the Whip Race (its first pole
// is 165 pixels away, and the ledges' are no nearer).
constexpr float reach(int course, int item, float range) { return course == 56 && item == 2 ? 320.0f : range; }
// The last context's raw readings, for the ST_PAD_DEBUG line ("item 3 overlay 1 ...").
std::string debug_text();

}  // namespace st::aim
