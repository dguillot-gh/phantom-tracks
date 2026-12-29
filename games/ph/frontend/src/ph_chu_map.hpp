// The Bombchu's map by controller (issue: ROUND-2 fault 8, v0.2.1). With the Bombchu held ready the game puts its map on
// the touch screen: a path is drawn from Link's picture, then GO! or CANCEL is tapped. The pointer (pointer.hpp) is the
// pen there. This puts it on Link's picture as the map comes up, makes RT draw as A does (as with the other items),
// and takes it to GO! once the game asks, where the D-pad goes between GO! and CANCEL. Pure: main.cpp gives it the
// map's sprites (tests/test_assist.cpp).
#pragma once

#include <cmath>
#include <cstdint>
#include <vector>

#include "obj_rect.hpp"

namespace ph::chumap {

constexpr uint32_t kKeyA = 1u << 0, kDpad = 0xF0u;  // (DS bits: ntr::KeyA; Right, Left, Up, Down)
constexpr uint32_t kKeyRight = 1u << 4, kKeyLeft = 1u << 5;
constexpr int kGoX = 92, kGoY = 159, kCancelX = 164, kCancelY = 159;
// The touch screen's modes (MapInTalk::kTouchMode) of this map, its own: it comes up (11, 12), it takes the pen (13),
// it goes (14, 15).
constexpr uint32_t kComing = 11, kOpen = 13;
constexpr bool up(uint32_t mode) { return mode >= kComing && mode <= kOpen; }
constexpr float kPullOn = 0.5f, kPullOff = 0.3f;  // RT

// What the map shows now: Link's picture (its middle), and the game's question.
struct Seen {
    bool link = false, asks = false;
    float link_x = 0, link_y = 0;
};

// From the touch screen's sprites, as measured (USA): Link's round picture is 16x16, palette 4, tile 4; GO!'s and
// CANCEL's plates start with a 64x32 sprite each, at (59, 140) and (131, 140), palettes 0 and 1.
inline Seen look(const std::vector<ntr::ObjRect>& objs) {
    Seen s;
    bool go = false, cancel = false;
    for (const ntr::ObjRect& o : objs) {
        if (o.affine) continue;
        if (o.w() == 16 && o.h() == 16 && o.palette == 4 && (o.a2 & 0x3FF) == 4)
            s.link = true, s.link_x = o.x0 + 8, s.link_y = o.y0 + 8;
        if (o.w() == 64 && o.h() == 32 && std::fabs(o.y0 - 140) <= 2) {
            go |= o.palette == 0 && std::fabs(o.x0 - 59) <= 2;
            cancel |= o.palette == 1 && std::fabs(o.x0 - 131) <= 2;
        }
    }
    s.asks = go && cancel;
    return s;
}

class ChuMap {
public:
    struct In {
        bool on = false;          // the map is up, or coming up (up())
        bool open = true;         // ... and takes the pen (kOpen)
        Seen seen;
        uint32_t held = 0, pressed = 0;  // the player's DS buttons
        float stick = 0;          // how far a stick is pushed (the pointer's)
        float rt = 0;             // RT (0 where it is a DS button of the player's)
    };
    struct Out {
        bool move = false;        // put the pointer at x, y
        float x = 0, y = 0;
        bool a = false, a_pressed = false;  // RT is A for the pointer
        uint32_t keys = 0;        // the buttons the pointer must not see
    };

    Out step(const In& in) {
        Out o;
        if (!in.on) {
            *this = ChuMap{};
            return o;
        }
        if (!in.open) {  // (still coming up: with Link's picture)
            if (in.seen.link) o.move = true, o.x = in.seen.link_x, o.y = in.seen.link_y;
            return o;
        }
        // RT held from before (it took the item out, or tapped GO!) draws nothing until it is let go and pulled again.
        const bool was = pull_;
        pull_ = in.rt > (pull_ ? kPullOff : kPullOn);
        if (first_) old_ = pull_ || (in.held & kKeyA), rt_old_ = pull_, first_ = false;
        if (!pull_) rt_old_ = false;
        if (!pull_ && !(in.held & kKeyA)) old_ = false;
        o.a = pull_ && !rt_old_, o.a_pressed = o.a && !was;
        // On Link until the player moves it or draws.
        // (not by the press still held from before: it opened the map, or tapped CANCEL)
        if (((in.held | in.pressed) & kDpad) || (!old_ && (((in.held | in.pressed) & kKeyA) || o.a)) || in.stick > 0.2f) moved_ = true;
        if (!moved_ && in.seen.link) o.move = true, o.x = in.seen.link_x, o.y = in.seen.link_y;
        if (in.seen.asks) {
            const uint32_t dir = in.pressed & kDpad;
            if (!asked_ || (dir & ~(kKeyLeft | kKeyRight))) o.move = true, o.x = kGoX, o.y = kGoY;
            if (dir & kKeyLeft) o.move = true, o.x = kGoX, o.y = kGoY;
            if (dir & kKeyRight) o.move = true, o.x = kCancelX, o.y = kCancelY;
            o.keys = kDpad;
        } else if (asked_) {
            moved_ = false, old_ = true;  // (answered: CANCEL, and the path is drawn again from Link)
        }
        asked_ = in.seen.asks;
        return o;
    }

private:
    bool first_ = true, moved_ = false, asked_ = false;
    bool pull_ = false, rt_old_ = false, old_ = false;
};

}  // namespace ph::chumap
