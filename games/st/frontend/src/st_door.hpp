// Spirit Tracks's two-ringed doors by controller or keyboard: letting go of a ring Link holds. Plain logic (no hooks):
// games/st/tests/test_st_door.cpp.
//
// A on a ring makes Link take hold of it (map object DRTW, +0x16: 1 held), and he waits there for Zelda at the other one.
// On the DS only the stylus lets go: a tap on the floor away from the door (four frames are enough, measured on the Tower's
// room 36, 2027-01-01). B, A and walking do nothing there, and a tap towards the door has him take it again. So B or A, or the stick
// held away from the door, makes that tap here.
//
// - The keys are Link's only while he has the stick: the caller leaves them out (`link` false) while Zelda is steered, whose A and
//   B are her own. A stick still held from steering her lets nothing go: it has to come to rest first.
// - The tap stays off Zelda, enemies and the screen's buttons (`avoid`, `objs`): one there is an order, a strike or a menu.
#pragma once

#include <cmath>
#include <vector>

#include "obj_rect.hpp"

namespace st::door {

struct Box {
    float x0, y0, x1, y1;
};

// The k-th spot to let go from, `k` counting on past those that can't be used: on the floor behind Link (at (lx, ly), facing
// (fx, fy) on the screen, y down), straight back first, then to either side, 32 px out, then 48 and 20. False: none left.
inline bool release_spot(int& k, float lx, float ly, float fx, float fy, const std::vector<ntr::ObjRect>& objs,
                         const std::vector<Box>& avoid, float& x, float& y) {
    static constexpr float kTurn[5] = {0, 40, -40, 75, -75}, kOut[3] = {32, 48, 20};
    const float back = std::atan2(-fy, -fx);
    for (; k < 15; k++) {
        const float t = back + kTurn[k % 5] * 3.14159265f / 180, d = kOut[k / 5];
        const float sx = lx + std::cos(t) * d, sy = ly + std::sin(t) * d;
        if (sx < 8 || sx > 247 || sy < 8 || sy > 183) continue;
        bool bad = false;
        for (const ntr::ObjRect& o : objs) bad |= sx >= o.x0 - 2 && sx < o.x1 + 2 && sy >= o.y0 - 2 && sy < o.y1 + 2;
        for (const Box& b : avoid) bad |= sx >= b.x0 && sx < b.x1 && sy >= b.y0 && sy < b.y1;
        if (bad) continue;
        x = sx, y = sy, k++;
        return true;
    }
    return false;
}

class Hold {
public:
    static constexpr int kFresh = 15;     // frames after he took hold before a press counts (A mashed to take it)
    static constexpr int kAway = 15;      // frames the stick is held away from the door
    static constexpr int kTryEvery = 20;  // frames between two tries
    static constexpr int kGiveUp = 120;
    static constexpr int kTap = 4;
    struct In {
        bool held = false;  // Link holds a ring (st::prompt::held_ring)
        bool link = false;  // the stick, A and B are Link's (not Zelda's, no menu, no message)
        bool place = false;  // Link's place on the screen and the way he faces are known
        float lx = 0, ly = 0, fx = 0, fy = -1;
        float sx = 0, sy = 0;
        bool a = false, b = false;  // pressed this frame
        bool busy = false;          // a touch is still played
        const std::vector<ntr::ObjRect>* objs = nullptr;
        const std::vector<Box>* avoid = nullptr;
    };
    struct Out {
        bool active = false;  // A and B are the door's: the game sees neither
        bool hint = false;    // "B: Let go"
        bool touch = false;   // tap (x, y) for kTap frames
        float x = 0, y = 0;
    };
    void reset() { *this = Hold(); }

    Out frame(const In& in) {
        Out o;
        if (!in.held) return reset(), o;
        if (fresh_ < kFresh) fresh_++;
        const float m = std::hypot(in.sx, in.sy);
        if (!in.link) return letting_ = away_ = 0, rested_ = false, o;
        if (m < 0.3f) rested_ = true;
        o.active = true, o.hint = letting_ == 0;
        if (letting_ == 0) {
            const bool back = rested_ && m > 0.6f && in.place && (in.sx * in.fx + in.sy * in.fy) / m < -0.7f;
            away_ = back ? away_ + 1 : 0;
            if (fresh_ < kFresh || !(in.a || in.b || away_ >= kAway)) return o;
            letting_ = 1, next_ = 1, k_ = 0;
        }
        if (letting_ >= next_ && !in.busy && in.place && in.objs && in.avoid) {
            o.touch = release_spot(k_, in.lx, in.ly, in.fx, in.fy, *in.objs, *in.avoid, o.x, o.y);
            next_ = letting_ + kTryEvery;
        }
        if (++letting_ > kGiveUp) letting_ = away_ = 0;
        return o;
    }

private:
    int fresh_ = 0, away_ = 0, letting_ = 0, next_ = 0, k_ = 0;
    bool rested_ = false;
};

}  // namespace st::door
