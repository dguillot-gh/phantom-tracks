// Phantom Hourglass's pause screen (Start: Continue / Save and Quit over the dimmed field), with HD text on: its two
// buttons are pictures with the words drawn in (not the game's text, which HD text redraws), so they stayed blocky
// next to the HD letters (#296). With HD text on, HD buttons are drawn over the game's own, where they are; a tap or
// the selector's ring there still reaches the game's.
//
// From PH-PC-Recomp (runtime/src/assist.c paused(), pause_stripes(); runtime/src/single.c, the paused one-camera
// view's buttons; GPL-2.0-or-later): the screen is up when, in play (Game::mModeId 2, not the title's course), the
// byte at 0x02058EFC is 0 and the touch screen shows the stripes that dim the field - twelve or more 64x64 sprites of
// one tile. The buttons are the game's backgrounds at fixed places (DS pixels; centred in a wide picture). USA (AZEE).
// Header only (tests/test_pause.cpp).
#pragma once

#include <cstdint>
#include <map>
#include <vector>

#include "obj_rect.hpp"

namespace ph::pause {

constexpr uint32_t kFlagUsa = 0x02058EFCu;  // a byte: 0 while paused (not alone: with the stripes)
constexpr int kStripesNeeded = 12;
constexpr int kSettleFrames = 8;  // seen this many frames in a row before the HD buttons go on

// The stripes that dim the field are up: twelve or more 64x64 sprites with the same tile.
inline bool stripes(const std::vector<ntr::ObjRect>& objs) {
    std::map<int, int> by_tile;
    for (const ntr::ObjRect& o : objs)
        if (o.w() == 64.0f && o.h() == 64.0f && ++by_tile[o.a2 & 0x3FF] >= kStripesNeeded) return true;
    return false;
}

// Paused: in play (`game_mode` 2, `title` false), the flag's byte 0 and the stripes up.
inline bool paused(uint32_t game_mode, bool title, uint32_t flag_word, const std::vector<ntr::ObjRect>& objs) {
    return game_mode == 2 && !title && (flag_word & 0xFF) == 0 && stripes(objs);
}

struct Button {
    int x0, y0, x1, y1;  // DS pixels on the touch screen, x1 / y1 past it
    const char* word;
};
inline constexpr Button kButtons[2] = {{48, 47, 208, 87, "Continue"}, {48, 105, 208, 145, "Save and Quit"}};

// The button's colours (PH-PC-Recomp's, after the game's gold plates).
constexpr uint32_t kEdge = 0xFF1E140Au, kRim = 0xFF5A4614u, kPlate = 0xFFC9B259u, kPlateTop = 0xFFDCC874u,
                   kWord = 0xFF3A2A0Au, kWordDrop = 0x782E2208u;

}  // namespace ph::pause
