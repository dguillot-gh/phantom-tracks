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

// The words on the game's buttons, by the tile of their first sprite (32x16, 16 right of the plate's left end and 12 under
// its top).
struct Word {
    int tile;
    const char* word;
};
inline constexpr Word kWords[3] = {{0x000, "Continue"}, {0x06C, "Save and Quit"}, {0x0DC, "Quit Minigame"}};
constexpr int kUnderPlate = 3;  // the button's top under its plate's sprites

// The buttons on the screen now, from its sprites, top to bottom: Continue and Save and Quit; Continue alone, in the
// middle, where the game does not let the player save (the fight with Jolene, the salvage arm); Continue and Quit
// Minigame (the Cannon Game). A plate is told by its two ends, as Game Over's. Packed for the drawing, 16 bits each:
// its word (1 and up) << 8 | its top, DS pixels. 0, and the game's own buttons stay as they are, with any other word on
// one of them, or other than one or two of them.
inline uint32_t shown_buttons(const std::vector<ntr::ObjRect>& objs) {
    std::map<int, int> found;  // (its top -> its word)
    for (const ntr::ObjRect& a : objs) {
        if (a.w() != 16.0f || a.h() != 32.0f || a.x0 != 48.0f || a.y0 < 0.0f || a.y0 > 149.0f) continue;
        bool plate = false;
        int word = 0;
        for (const ntr::ObjRect& o : objs) {
            plate |= o.x0 == 192.0f && o.y0 == a.y0 && o.w() == 16.0f && o.h() == 32.0f && o.a2 == a.a2;
            if (o.x0 == 64.0f && o.y0 == a.y0 + 12.0f && o.w() == 32.0f && o.h() == 16.0f)
                for (int i = 0; i < 3; i++)
                    if ((o.a2 & 0x3FF) == kWords[i].tile) word = i + 1;
        }
        if (!plate) continue;
        if (!word) return 0;
        found[int(a.y0) + kUnderPlate] = word;
    }
    if (found.empty() || found.size() > 2) return 0;
    uint32_t packed = 0;
    int shift = 0;
    for (const auto& [top, word] : found) packed |= uint32_t(word << 8 | top) << shift, shift += 16;
    return packed;
}

// Button `i` (0, 1) of `packed`. False: none.
inline bool button_of(uint32_t packed, int i, Button& b) {
    const int v = int(packed >> (16 * i) & 0xFFFF), word = v >> 8;
    if (word < 1 || word > 3) return false;
    b = {48, v & 0xFF, 208, (v & 0xFF) + 40, kWords[word - 1].word};
    return true;
}

// The button's colours (PH-PC-Recomp's, after the game's gold plates).
constexpr uint32_t kEdge = 0xFF1E140Au, kRim = 0xFF5A4614u, kPlate = 0xFFC9B259u, kPlateTop = 0xFFDCC874u,
                   kWord = 0xFF3A2A0Au, kWordDrop = 0x782E2208u;

}  // namespace ph::pause
