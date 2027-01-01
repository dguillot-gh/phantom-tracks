// Lock-on (the "Lock-on" setting, off by default), as in Phantom Hourglass (ph_lock.hpp, whose rules and distances these
// are): a controller's LT held keeps Link facing one enemy while he walks round it. What Link does with it is st_pad.cpp's
// (st::set_lock). While Phantom Zelda is with him LT is her key (st_zelda.hpp), and there is no Lock-on.
//
// Which: the enemy that is nearest, the ones he faces before those behind him, on the touch screen. LT let go and pressed
// again soon: the next one, each in its turn. One that dies, is out of sight for a moment or gets too far is changed for the
// next best one, or let go when there is none.
//
// Pure but for `peek`, a read of the game's memory (games/st/tests/test_st_lock.cpp).
#pragma once

#include <cstdint>
#include <vector>

#include "st_prompt.hpp"

namespace st::lock {

using Peek = prompt::Peek;

constexpr float kFar = 8.5f, kLost = 11.0f;      // units: as far as one is looked for; as it is lost
constexpr float kHigh = 2.5f, kLostHigh = 3.5f;  // ... and above or below him
constexpr float kSame = 0.9f;                    // two this close are one
constexpr uint64_t kAgain = 45;                  // LT pressed again within this many frames: the next one
constexpr uint64_t kUnseen = 20;                 // out of sight this many frames (a blink, the edge): lost

struct In {
    bool held = false;  // LT
    bool able = false;  // the setting on, Link on foot and the player's, Zelda not with him
    float margin = 0;   // the touch screen's wide margins, DS pixels each side
    bool item = false;  // an item is out: what it is aimed at stays, seen or not, while it lives and is near
    bool around = false;  // the view shows one side of him only (the over-shoulder aim): with none in it, one out of it will do
};

class LockOn {
public:
    // One frame. `cam`: the camera the picture is taken with; null: not known now (then nothing is on the screen).
    void frame(const Peek& peek, const prompt::Release& rel, const prompt::Matrices* cam, const In& in, uint64_t frame);
    void reset() { *this = {}; }
    bool on() const { return actor_ != 0; }
    uint32_t actor() const { return actor_; }
    float angle() const { return angle_; }        // the way there from Link (radians, 0 towards +z)
    float distance() const { return distance_; }  // ... how far
    // On the touch screen (DS pixels): its middle (off the picture too, while not shown), and over its head.
    bool shown() const { return on() && shown_; }
    float middle_x() const { return mx_; }
    float middle_y() const { return my_; }
    float top_x() const { return tx_; }
    float top_y() const { return ty_; }

    // Less is better: its distance, half as much again beside him, twice behind.
    static float score(float distance, float cosine) { return distance * (1.0f + 0.5f * (1.0f - cosine)); }

private:
    static constexpr int kBefore = 8;
    uint32_t pick(const prompt::Here& link, const prompt::Matrices* cam, const In& in, int but) const;  // (but the last `but` of before_)
    bool look(const Peek& peek, const prompt::Here& link, const prompt::Matrices* cam, const In& in);   // where it is now; false: gone
    void lock(uint32_t actor);

    std::vector<prompt::Foe> foes_;  // (this frame's)
    bool held_ = false, shown_ = false;
    uint32_t actor_ = 0, before_[kBefore] = {};  // ... and the ones LT has been through, the latest first
    int befores_ = 0;
    uint64_t left_ = 0, seen_ = 0;
    float angle_ = 0, distance_ = 0, mx_ = 0, my_ = 0, tx_ = 0, ty_ = 0;
};

}  // namespace st::lock
