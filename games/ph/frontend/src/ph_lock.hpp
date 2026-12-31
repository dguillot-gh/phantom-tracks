// Lock-on (the "Lock-on" setting, off by default): a controller's LT held keeps Link facing one enemy while he walks round
// it. The idea and most of the rules are PR 234's (Vizpok's fork): which enemy (LockOn::score), how far, and LT again soon
// after for the next one, each in its turn. What Link does with it is ph_pad_hooks.cpp's (set_lock).
//
// Which: the enemy that is nearest, the ones he faces before those behind him, on the touch screen. It is let go when LT
// is, and when Link is not the player's (a message, a scene, the ship, a new room). One that dies, is out of sight for a
// moment or gets too far is changed for the next best one, or let go when there is none.
//
// Pure but for `peek`, a read of the game's memory (games/ph/tests/test_lock.cpp).
#pragma once

#include <cstdint>
#include <functional>

#include "ph_prompt.hpp"

namespace ph::lock {

using Peek = ph::prompt::Peek;

constexpr float kFar = 8.5f, kLost = 11.0f;          // units: as far as one is looked for; as it is lost
constexpr float kHigh = 2.5f, kLostHigh = 3.5f;      // ... and above or below him
constexpr float kSame = 0.9f;                        // two this close are one (a Stalfos and its head)
constexpr uint64_t kAgain = 45;                      // LT pressed again within this many frames: the next one
constexpr uint64_t kUnseen = 20;                     // out of sight this many frames (a blink, the edge): lost

struct In {
    bool held = false;   // LT
    bool able = false;   // the setting on, Link on foot and the player's
    uint32_t cam = 0;    // the camera the picture is taken with (ph::freecam::active_camera)
    float margin = 0;    // the touch screen's wide margins, DS pixels each side
    bool item = false;   // an item is out: what it is aimed at stays, seen or not, while it lives and is near
};

class LockOn {
public:
    // One frame.
    void frame(const Peek& peek, const In& in, uint64_t frame);
    void reset() { *this = {}; }
    bool on() const { return actor_ != 0; }
    uint32_t actor() const { return actor_; }
    // Where it is: in the world; the way there from Link (radians, 0 down the map, a quarter turn right); how far.
    float x() const { return x_; }
    float z() const { return z_; }
    float angle() const { return angle_; }
    float distance() const { return distance_; }
    // On the touch screen (DS pixels): its middle, and over its head.
    bool shown() const { return on() && shown_; }
    float middle_x() const { return mx_; }
    float middle_y() const { return my_; }
    float top_x() const { return tx_; }
    float top_y() const { return ty_; }

    // Less is better: its distance, half as much again beside him, twice behind.
    static float score(float distance, float cosine) { return distance * (1.0f + 0.5f * (1.0f - cosine)); }

private:
    static constexpr int kBefore = 8;
    uint32_t pick(const Peek& peek, const In& in, int but) const;  // (but the last `but` of before_)
    bool look(const Peek& peek, const In& in);  // where it is now; false: gone
    void lock(const Peek& peek, uint32_t actor);

    bool held_ = false, shown_ = false;
    uint32_t actor_ = 0, id_ = 0;
    uint32_t before_[kBefore] = {}, before_id_[kBefore] = {};  // the ones LT has been through, the latest first
    int befores_ = 0;
    uint64_t left_ = 0, seen_ = 0;
    float x_ = 0, z_ = 0, angle_ = 0, distance_ = 0, mx_ = 0, my_ = 0, tx_ = 0, ty_ = 0;
};

}  // namespace ph::lock
