// Spirit Tracks's push blocks by controller (#310): while Link holds a block, the stick or the D-pad pushes and pulls
// it a square at a time, and B (or A) lets go. Plain logic on the touch screen's sprites and Link's place on it (no
// hooks): games/st/tests/test_st_block.cpp.
//
// From LinkFarore's ST-PC-Recomp (runtime/src/assist_st.c: blk_arrows, blk_frame, blk_release_spot; build 18 and the
// 2026-12-15 fix), where it was checked by buttons on the Tower of Spirits' block floors:
// - On the DS a tap on a block (an actor PSBK 1x1 or PBK2 2x2; st_prompt's "Grab") walks Link to it and he takes hold.
//   Round arrow icons then appear on the touch screen, one each way along the way he faces (push and pull); a tap on
//   one moves it a square; a tap on the ground elsewhere lets go and he steps there.
// - The DS's B hides the arrows but leaves Link holding on, unable to walk. So B never reaches the game here: it lets
//   go the DS's way, by a tap on free ground beside Link, away from the block and its arrows (a tap on a wall or
//   anywhere he can't walk leaves him holding, and one on an arrow moves the block; the spots are tried in turn until
//   the arrows go).
// - The arrows: groups of the touch screen's sprites, joined where they touch, about 20-44 px square, within 110 px of
//   Link, made of the arrow icons' tiles (0x98-0x9F: 16x16 quarters of the frame, 8x8 and 16x8 pieces of the arrow;
//   measured in this port on the Tower of Spirits' floor 18, 2026-12-21, where the ST-PC-Recomp told them from the
//   sprites shown before the grab). Nothing else on the touch screen uses those tiles on foot, so no grab need be
//   seen first: a hold begun by a finger, the mouse or the pointer is found the same way as one begun by A.
// - A way the block cannot go still has its arrow, greyed (its pieces in palettes 6 and 11; a live one has pieces in
//   palette 7: teal, or orange just after a move). A tap on a grey one does nothing but put the other away a moment,
//   so the stick never taps it. (The 2x2 blocks there were greyed both ways for Link.)
// - While the block slides (about 50 frames a square) only the arrow tapped stays up, and a tap then does nothing; the
//   next tap waits for both to be back (so a stick held that way keeps it going, a square at a time).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "obj_rect.hpp"

namespace st::block {

struct Arrow {
    float x = 0, y = 0;
    bool live = false;  // not greyed: the block can go that way
};
constexpr int kMaxArrows = 6;

// One of the arrow icons' sprites (attr2's tile number).
inline bool arrow_tile(const ntr::ObjRect& o) {
    const uint32_t t = o.a2 & 0x3FFu;
    return t >= 0x98 && t <= 0x9F;
}

// The arrows among `objs`: groups of the arrow tiles' sprites (touching within 2 px), 20..44 px square, centred within
// 110 px of Link at (lx, ly). Returns how many (up to kMaxArrows).
inline int find_arrows(const std::vector<ntr::ObjRect>& objs, float lx, float ly, Arrow out[kMaxArrows]) {
    struct Box {
        float x0, y0, x1, y1;
        bool live;
    };
    std::vector<Box> b;
    for (const ntr::ObjRect& o : objs) {
        if (o.w() <= 0 || o.h() <= 0) continue;
        if (!arrow_tile(o)) continue;
        b.push_back({o.x0, o.y0, o.x1, o.y1, o.palette == 7});
    }
    for (bool joined = true; joined;) {
        joined = false;
        for (size_t i = 0; i < b.size() && !joined; i++)
            for (size_t j = i + 1; j < b.size(); j++)
                if (b[i].x0 <= b[j].x1 + 2 && b[j].x0 <= b[i].x1 + 2 && b[i].y0 <= b[j].y1 + 2 &&
                    b[j].y0 <= b[i].y1 + 2) {
                    b[i] = {std::min(b[i].x0, b[j].x0), std::min(b[i].y0, b[j].y0), std::max(b[i].x1, b[j].x1),
                            std::max(b[i].y1, b[j].y1), b[i].live || b[j].live};
                    b.erase(b.begin() + std::ptrdiff_t(j));
                    joined = true;
                    break;
                }
    }
    int n = 0;
    for (const Box& x : b) {
        const float w = x.x1 - x.x0, h = x.y1 - x.y0, cx = (x.x0 + x.x1) / 2, cy = (x.y0 + x.y1) / 2;
        if (w < 20 || h < 20 || w > 44 || h > 44) continue;
        if ((cx - lx) * (cx - lx) + (cy - ly) * (cy - ly) > 110.0f * 110.0f) continue;
        if (n < kMaxArrows) out[n++] = {cx, cy, x.live};
    }
    return n;
}

// The arrow the way (ux, uy) points from Link (screen directions, y down; any length), or -1: the one most nearly that
// way, within about 53 degrees, if it is live (a grey one: -1).
inline int pick(const Arrow* a, int n, float lx, float ly, float ux, float uy) {
    const float m = std::sqrt(ux * ux + uy * uy);
    if (m < 1e-3f) return -1;
    ux /= m, uy /= m;
    int best = -1;
    float best_c = 0.6f;
    for (int i = 0; i < n; i++) {
        const float vx = a[i].x - lx, vy = a[i].y - ly, vm = std::sqrt(vx * vx + vy * vy);
        const float c = vm > 1 ? (vx * ux + vy * uy) / vm : 0;
        if (c > best_c) best_c = c, best = i;
    }
    return best >= 0 && a[best].live ? best : -1;
}

// The k-th spot to let go from (k counts up past spots that can't be used): around Link, 32 px out then 52, away from
// the arrows first (they surround the block), then turning to either side; never within 20 px of an arrow, nor off the
// screen's edge (8 px), nor on a sprite in `objs` (one of the screen's buttons). False: none left.
inline bool release_spot(int& k, float lx, float ly, const Arrow* a, int n, const std::vector<ntr::ObjRect>& objs,
                         float& x, float& y) {
    static const float kTurn[8] = {0, 90, -90, 45, -45, 135, -135, 180};
    float mx = lx + 30, my = ly;
    if (n > 0) {
        mx = my = 0;
        for (int i = 0; i < n; i++) mx += a[i].x, my += a[i].y;
        mx /= float(n), my /= float(n);
    }
    const float bx = lx - mx, by = ly - my;
    const float a0 = bx * bx + by * by > 1 ? std::atan2(by, bx) : 1.5707964f;
    for (; k < 16; k++) {
        const float t = a0 + kTurn[k & 7] * 3.14159265f / 180, d = k < 8 ? 32.0f : 52.0f;
        const float sx = lx + std::cos(t) * d, sy = ly + 4 + std::sin(t) * d;
        if (sx < 8 || sx > 247 || sy < 8 || sy > 183) continue;
        bool bad = false;
        for (int i = 0; i < n && !bad; i++) bad = (sx - a[i].x) * (sx - a[i].x) + (sy - a[i].y) * (sy - a[i].y) < 400;
        for (const ntr::ObjRect& o : objs)
            if (!bad && sx >= o.x0 - 2 && sx < o.x1 + 2 && sy >= o.y0 - 2 && sy < o.y1 + 2) bad = true;
        if (bad) continue;
        x = sx, y = sy, k++;
        return true;
    }
    return false;
}

// Holding a block, frame by frame. In: the touch screen's sprites, Link's place on it (none: not known), the stick
// (x, y in -1..1, y down) and the D-pad's way, the presses of A and B, whether Select is held (Select + D-pad keeps
// the game's screens, #167) and whether a touch sequence is still playing. Out: whether it holds (the stick, the
// D-pad, A and B are then its own: none reach the game or walk Link) and a touch to play.
class Hold {
public:
    static constexpr int kSettle = 8;      // frames after a move's tap before the arrows are looked at again
    static constexpr int kSlideMax = 120;  // frames a move may take (both arrows back sooner: it is done)
    static constexpr int kGone = 20;       // frames without arrows: let go (or the hold ended)
    static constexpr int kTryEvery = 20;   // frames between two tries to let go
    static constexpr int kGiveUp = 240;    // frames trying to let go
    static constexpr int kPause = 30;      // frames it may be paused (Link not the player's a moment: it slides)
    struct In {
        const std::vector<ntr::ObjRect>* objs = nullptr;
        bool link = false;
        float lx = 0, ly = 0;
        float sx = 0, sy = 0;  // the stick, or the D-pad as a unit vector
        bool a = false, b = false, select = false, busy = false;
        bool paused = false;  // not looked at this frame (Link not free, a selector up): a hold keeps its keys a moment
    };
    struct Out {
        bool active = false;
        bool touch = false;   // play a touch: at (x, y) for `frames`
        float x = 0, y = 0;
        int frames = 0;
        bool letting_go = false;
    };
    void reset() { *this = Hold(); }
    bool active() const { return on_; }

    Out frame(const In& in) {
        Out o;
        if (in.paused) {
            if (!on_ || ++paused_ > kPause) return reset(), o;
            o.active = true, o.letting_go = letting_ > 0;
            return o;
        }
        paused_ = 0;
        n_ = in.objs && in.link ? find_arrows(*in.objs, in.lx, in.ly, a_) : 0;
        if (!on_) {
            if (n_ == 0) return o;
            on_ = true, gone_ = 0, moving_ = 0, letting_ = 0;
        }
        o.active = true;
        if (n_ == 0) {
            if (++gone_ > (letting_ && tried_ ? 4 : kGone)) return reset(), Out{};
        } else {
            gone_ = 0;
        }
        if (moving_ > 0) {  // (a move under way: until both arrows are back)
            moving_++;
            if (moving_ > kSlideMax || (moving_ > kSettle && n_ >= 2)) moving_ = 0;
        }
        if (letting_) {  // (letting go: free spots beside Link, one every kTryEvery frames, until the arrows go - not
                         // while the block slides: the arrow behind him is away then, and its place would be tapped)
            o.letting_go = true;
            if (++letting_ > kGiveUp) return reset(), Out{};
            if (n_ > 0 && !in.busy && moving_ == 0 && letting_ >= next_try_) {
                float x, y;
                if (release_spot(k_, in.lx, in.ly, a_, n_, *in.objs, x, y))
                    o.touch = true, o.x = x, o.y = y, o.frames = 12;
                tried_ = true, next_try_ = letting_ + kTryEvery;
            }
            return o;
        }
        if (in.a || in.b) {
            letting_ = 1, k_ = 0, tried_ = false, next_try_ = 0;
            o.letting_go = true;
            return o;
        }
        const float m = std::sqrt(in.sx * in.sx + in.sy * in.sy);
        if (m > 0.45f && n_ > 0 && !in.busy && moving_ == 0 && !in.select) {
            const int k = pick(a_, n_, in.lx, in.ly, in.sx, in.sy);
            if (k >= 0) o.touch = true, o.x = a_[k].x, o.y = a_[k].y, o.frames = 5, moving_ = 1;
        }
        return o;
    }

private:
    Arrow a_[kMaxArrows];
    int n_ = 0, paused_ = 0, gone_ = 0, moving_ = 0, letting_ = 0, k_ = 0, next_try_ = 0;
    bool on_ = false, tried_ = false;
};

}  // namespace st::block
