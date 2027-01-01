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

constexpr uint32_t kFlagEurope = 0x02058F40u;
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

// The pause screen or one of its questions, for the controller's pointer: Link counts as free under it, so it would
// stay away and the buttons could not be pressed. By the stripes alone, which every release has; `message`: a message box
// is open (its answers are the choice selector's).
inline bool needs_pointer(uint32_t game_mode, bool title, bool message, const std::vector<ntr::ObjRect>& objs) {
    return game_mode == 2 && !title && !message && stripes(objs);
}

// Game Over's two plates (Continue above Save and Quit): the game still counts it as Link's last scene, where the pointer
// stays away, so a controller could not press them. Each is 160 wide in the middle of the touch screen, its two ends the
// same 16x32 sprite, and the two are the same but for their words (another tile), one some 55 pixels under the other.
inline bool game_over(const std::vector<ntr::ObjRect>& objs) {
    for (const ntr::ObjRect& a : objs) {
        if (a.w() != 16.0f || a.h() != 32.0f || a.x0 != 48.0f) continue;
        const auto has = [&](float x, float y) {
            for (const ntr::ObjRect& o : objs)
                if (o.x0 == x && o.y0 == y && o.w() == 16.0f && o.h() == 32.0f && o.a2 == a.a2) return true;
            return false;
        };
        if (!has(192.0f, a.y0)) continue;
        for (const ntr::ObjRect& b : objs)
            if (b.x0 == 48.0f && b.y0 >= a.y0 + 40.0f && b.y0 <= a.y0 + 80.0f && has(48.0f, b.y0) && has(192.0f, b.y0))
                return true;
    }
    return false;
}

// Game Over from its plates to its end: Save and Quit's questions after them ("Save your progress?", "End the game?")
// come without the game's message flag, so nothing else brings up a way to answer them. Not by Link's hearts: a sunk ship
// ends the game with all of them left. All of it is one scene, over as an answer is taken (Continue, or the title), which
// ends this too; so does another `course`. The plates are still drawn for some frames after: they count again only once
// they have gone, or the scene Link comes back with would be taken for Game Over.
struct GameOver {
    bool up = false;
    bool step(bool cutscene, int course, const std::vector<ntr::ObjRect>& objs) {
        const bool plates = game_over(objs) && !stripes(objs);  // (the pause screen's two buttons are such plates too)
        if (!plates) seen_ = false;
        if (up) {
            up = cutscene && course == course_;
        } else if (cutscene && plates && !seen_) {
            up = seen_ = true, course_ = course;
        }
        return up;
    }
    bool ended() const { return !up && !seen_; }  // nothing to follow any more

private:
    bool seen_ = false;  // these plates have had their Game Over
    int course_ = -1;
};

struct Button {
    int x0, y0, x1, y1;  // DS pixels on the touch screen, x1 / y1 past it
    const char* word;
};
inline constexpr Button kButtons[2] = {{48, 47, 208, 87, "Continue"}, {48, 105, 208, 145, "Save and Quit"}};

// Where the game does not let the player save (the fight with Jolene), its pause screen has Continue alone, in the middle.
inline constexpr Button kOneButton = {48, 77, 208, 117, "Continue"};

// That one button is up: the two ends of a plate, as Game Over's (a 16x32 sprite, the same at x 48 and 192), at its height
// (a pixel or two lower while it is pressed), and no other plate. On the usual screen they are higher and lower than that.
inline bool one_button(const std::vector<ntr::ObjRect>& objs) {
    bool middle = false;
    for (const ntr::ObjRect& a : objs) {
        if (a.w() != 16.0f || a.h() != 32.0f || a.x0 != 48.0f) continue;
        for (const ntr::ObjRect& b : objs) {
            if (b.x0 != 192.0f || b.y0 != a.y0 || b.w() != 16.0f || b.h() != 32.0f || b.a2 != a.a2) continue;
            if (a.y0 < 68.0f || a.y0 > 80.0f) return false;
            middle = true;
        }
    }
    return middle;
}

// The button's colours (PH-PC-Recomp's, after the game's gold plates).
constexpr uint32_t kEdge = 0xFF1E140Au, kRim = 0xFF5A4614u, kPlate = 0xFFC9B259u, kPlateTop = 0xFFDCC874u,
                   kWord = 0xFF3A2A0Au, kWordDrop = 0x782E2208u;

}  // namespace ph::pause
