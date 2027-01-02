// Skipping a scene with the buttons, the same in both games. In a scene the DS's Start brings up "Skip" for a moment, at
// the touch screen's right edge - at the top, or at the bottom where the picture fills both screens or a speech bubble
// has the top - and only a tap on it skips: a controller, whose pointer stays away in a scene, had
// no way to. Start again while it is up taps it, and the game does not see that Start (which would only put it away).
// The first press never skips, nor one too soon after it (a button that bounces, a press twice by accident).
// Plain logic, no SDL (engine/tests/test_scene_skip.cpp).
#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

#include "ntr/runtime.hpp"
#include "obj_rect.hpp"

namespace ntr {

// "Skip" among the touch screen's sprites `objs`: 16 pixel high pieces of one palette in a row along the top edge, or
// the bottom one, up to the right edge (Phantom Hourglass: x 180-253; Spirit Tracks: 155-253, y 0 or 172). The word is a
// picture, wider or narrower in another language. False: not up. `x`, `y`: where to tap it (DS pixels). `out`: how far
// past its edge it may still be (it slides in and out).
inline bool find_skip(const std::vector<ObjRect>& objs, int& x, int& y, float out = 1.0f) {
    for (const bool bottom : {false, true}) {
        std::vector<ObjRect> row;
        for (const ObjRect& o : objs) {
            const bool at = bottom ? o.y0 >= 168.0f && o.y1 <= 191.0f + out : o.y0 >= -out && o.y0 <= 4.0f;
            if (at && o.h() == 16.0f && o.x0 >= 100.0f && !o.affine) row.push_back(o);
        }
        if (row.size() < 2) continue;
        std::sort(row.begin(), row.end(), [](const ObjRect& a, const ObjRect& b) { return a.x1 > b.x1; });
        const float right = row[0].x1;
        float left = row[0].x0;
        bool word = right >= 232.0f;
        for (const ObjRect& o : row) {
            if (o.palette != row[0].palette || o.x1 < left - 4.0f) word = false;  // (a gap: other things there)
            left = std::min(left, o.x0);
        }
        if (!word || right - left < 40.0f) continue;
        x = int(std::min(right, 256.0f)) - 16, y = int(row[0].y0) + 8;
        return true;
    }
    return false;
}

// The sprites to look for it among. `touch_objs(layer, out)`: a screen's sprites (1: the touch screen's). With 3D on both
// screens the DS's picture with the sprites changes screens every frame, and they are read a frame late: the touch
// screen's are then in the top screen's list (with the software renderer only every other frame: kSeenFrames).
template <class TouchObjs>
inline std::vector<ObjRect> skip_objs(TouchObjs&& touch_objs) {
    std::vector<ObjRect> objs;
    touch_objs(1, objs);
    int x = 0, y = 0;
    if (find_skip(objs, x, y, 15.0f)) return objs;
    std::vector<ObjRect> other;
    touch_objs(0, other);
    return find_skip(other, x, y, 15.0f) ? other : objs;
}

class SceneSkip {
public:
    static constexpr int kTapFrames = 4;
    static constexpr int kSettleFrames = 30;  // half a second after the first Start is let go
    struct Out {
        bool touch = false;  // the touch screen is touched this frame, at x, y (DS pixels)
        int x = 0, y = 0;
        uint32_t keys = 0;  // the keys the game must not see this frame
    };
    // It counts as up this long after it was last seen: the word counts as a HUD to the games' own check for a scene, which
    // finds none again only half a second later (hud_missing, 30 frames), and the minimap would blink in between.
    static constexpr int kUpFrames = 40;
    // ...and a Start taps it this long after it was last seen in its place (skip_objs).
    static constexpr int kSeenFrames = 3;
    // "Skip" is on the touch screen: what is drawn over that screen's corner (the minimap) leaves it alone.
    bool up() const { return up_ > 0; }
    // One frame. `scene`: a scene plays; `objs`: the touch screen's sprites; the player's DS buttons.
    Out step(bool scene, const std::vector<ObjRect>& objs, uint32_t held, uint32_t pressed) {
        Out o;
        int sx = 0, sy = 0;
        if (scene && (find_skip(objs, sx, sy, 15.0f) || (pressed & KeyStart))) up_ = kUpFrames;  // (Start: from before it shows)
        else if (up_ > 0) up_--;
        if (scene && find_skip(objs, sx, sy)) seen_ = kSeenFrames, seen_x_ = sx, seen_y_ = sy;
        else if (seen_ > 0) seen_ = scene ? seen_ - 1 : 0;
        if (tap_ == 0 && !mine_ && scene && (pressed & KeyStart)) {
            if (quiet_ < kSettleFrames) mine_ = true;  // (too soon: nobody's, "Skip" stays up)
            else if (seen_ > 0) tap_ = kTapFrames, mine_ = true, x_ = seen_x_, y_ = seen_y_;
            else first_ = true, quiet_ = 0;  // (the game's: it brings "Skip" up)
        }
        if (!(held & KeyStart)) first_ = false;
        if (!first_ && quiet_ < kSettleFrames) quiet_++;
        if (tap_ > 0) tap_--, o.touch = true, o.x = x_, o.y = y_;
        if (mine_) {
            o.keys = KeyStart;  // (until it is let go)
            if (!(held & KeyStart) && tap_ == 0) mine_ = false;
        }
        return o;
    }

private:
    int tap_ = 0, x_ = 0, y_ = 0;
    int seen_ = 0, seen_x_ = 0, seen_y_ = 0;  // frames it still counts as in its place, and where
    int up_ = 0;                 // frames "Skip" still counts as up
    int quiet_ = kSettleFrames;  // frames since the first Start was let go
    bool mine_ = false;          // this Start is not the game's
    bool first_ = false;         // the first Start is still held
};

}  // namespace ntr
