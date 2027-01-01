// The over-shoulder bow aim (off by default; Spirit Tracks, outdoors): while the bow is held the camera comes in behind
// Link, looking the way he aims, and goes back to where the player had it. Pure: no game memory
// (engine/tests/test_shoulder_aim.cpp); games/st's st_freecam.cpp places the camera, its main.cpp gives the aim.
//
// The aim is a way in the world, not on the screen: the camera turning under it does not move it. A stick's push counts
// from the view it began in, so the camera coming round does not turn the push with it (that would never end). With the
// stick at rest the aim stays. The camera comes round behind the aim no faster than kSpeed.
//
// Angles are the world's (radians, 0 = +z, pi/2 = +x). A camera behind an aim `a` stands at a + pi round Link, and kSide more.
#pragma once

#include <algorithm>
#include <cmath>

#include "low_camera.hpp"

namespace ntr::shoulder {

using lowcam::kDeg;
using lowcam::Shot;
using lowcam::Vec;
constexpr float kPi = 3.14159265f;
constexpr float kFrame = 1.0f / 60.0f;

constexpr float kHalfLens = 16 * kDeg;  // wider than the game's 6: nearer to Link, and the land ahead in the picture
constexpr float kPitch = 25 * kDeg;     // (the top of the picture stays below the horizon: there is no sky there)
constexpr float kSize = 1.5f;           // Link this much taller in the picture than in the game's own view
constexpr float kUp = 1.1f, kAhead = 1.3f, kRight = 1.2f;  // it looks past him: above his feet, ahead, to his right
constexpr float kSide = 14 * kDeg;      // and stands a little to his right: what is close before him is beside his head, not behind it
constexpr float kSteep = 75 * kDeg;     // a wall right behind him: it looks over it from as high as this...
constexpr float kNear = 0.65f;          // ...rather than come nearer than this part of the way
constexpr float kFlat = 50 * kDeg, kNearer = 0.5f;  // steeper than this he no longer sees who is before him: nearer still, first
constexpr float kSpeed = 200 * kDeg;      // the most it turns in a second...
constexpr float kBackSpeed = 300 * kDeg;  // ...and on the way back to the player's view
constexpr float kPick = 900 * kDeg;       // how fast it gets to that speed (a second, a second)
constexpr float kPull = 7.0f;             // near its place it slows: this much of what is left, a second
constexpr float kIn = 0.60f, kOut = 0.50f;  // seconds to come in, and to go back
constexpr float kKeyTurn = 0.07f;         // the direction keys turn the aim this much a frame (item_aim.hpp key_turn)

inline float wrap(float a) { return std::remainder(a, 2 * kPi); }

// A push on the screen (x right, y down) in a view that stands at `view` round Link, as a way in the world.
inline float way_of(float x, float y, float view) { return wrap(view + std::atan2(x, y)); }

// How well something `dx`, `dz` from him suits a push that means the way `to` (less is better; below 0: not that way).
inline float suits(float dx, float dz, float to) {
    const float off = std::fabs(wrap(std::atan2(dx, dz) - to));
    return off > 67 * kDeg ? -1.0f : std::sqrt(dx * dx + dz * dz) * (1 + off);
}

// What it looks at, `near` (1: as far as it likes) of the way from it: less past him the nearer and the steeper it is, so he
// keeps his place and his size in the picture's corner and does not sink out of it.
inline Vec focus_of(Vec foot, float yaw, float pitch, float near) {
    const Vec right{std::cos(yaw), 0, -std::sin(yaw)}, ahead{-std::sin(yaw), 0, -std::cos(yaw)};
    const float k = std::clamp(near, kNearer, 1.0f), steep = std::min(1.0f, std::sin(kPitch) / std::max(0.1f, std::sin(pitch)));
    return foot + Vec{0, kUp * k, 0} + right * (kRight * k) + ahead * (kAhead * k * steep);
}

// The lowest view from kPitch up that no wall cuts short: up to kFlat, then the same from nearer, then steeper; with none,
// the steepest, nearly from above.
inline lowcam::View over_walls(const lowcam::Walls& w, Vec foot, float yaw, float want) {
    const Vec head = foot + Vec{0, lowcam::kHeadUp, 0};
    lowcam::View near;
    for (float p = kPitch;; p = std::min(kSteep, p + 5 * kDeg)) {
        if (p > kFlat + 0.01f && near.dist > 0) return near;
        float d = lowcam::room(w, focus_of(foot, yaw, p, 1), head, p, yaw, want);
        if (d < want) d = std::min(d, lowcam::room(w, focus_of(foot, yaw, p, d / want), head, p, yaw, want));
        if (d >= kNear * want) return {p, d};
        if (d >= kNearer * want && d > near.dist + 0.1f) near = {p, d};
        if (p >= kSteep) return {kSteep, kNear * want};
    }
}

class Aim {
public:
    void reset() { *this = Aim(); }

    // --- the aim, each frame while the bow is held ---
    // The way he faces, or to what he is locked on to, as the bow comes out.
    void start(float way) {
        if (have_way_) return;
        way_ = look_ = wrap(way), have_way_ = true;
    }
    bool has_way() const { return have_way_; }
    float way() const { return way_; }
    // A stick's or the keys' push (0, 0: at rest). The keys have eight directions, so they turn the aim a little at a time.
    void push(float x, float y, bool keys) {
        if (x == 0 && y == 0) {
            pushed_ = false;
            return;
        }
        if (!pushed_) pushed_ = true, push_view_ = wrap(view() - kSide * weight());  // (up is the way he aims)
        const float to = way_of(x, y, push_view_);
        way_ = look_ = keys ? wrap(way_ + std::clamp(wrap(to - way_), -kKeyTurn, kKeyTurn)) : to;
        have_way_ = true;
    }
    bool pushed() const { return pushed_; }
    // What a push means now.
    float push_way(float x, float y) const { return way_of(x, y, view() - kSide * weight()); }
    // Aimed at something (a chosen target, the lock-on).
    void at(float way) { way_ = look_ = wrap(way), have_way_ = true; }
    // Aimed by the mouse, in the picture: the camera stays, or the aim would run away from under it.
    void mouse(float way) { way_ = wrap(way), have_way_ = true, pushed_ = false; }

    // --- the camera, each frame ---
    // `on`: the bow is held where the view is allowed. `free_turn`: the player's own turn of the camera (the free camera).
    void step(bool on, float free_turn) {
        if (!busy()) turn_ = free_turn, speed_ = 0;
        if (!on) have_way_ = pushed_ = false;
        on_ = on;
        in_ = std::clamp(in_ + (on ? kFrame / kIn : -kFrame / kOut), 0.0f, 1.0f);
        const float want = on && have_way_ ? wrap(look_ + kPi + kSide - base_) : free_turn;
        float left = wrap(want - turn_);
        if (std::fabs(left) > 150 * kDeg && left * speed_ < 0) left += std::copysign(2 * kPi, speed_);  // (half round: on, not back)
        const float most = on ? kSpeed : kBackSpeed;
        const float go = std::clamp(left * kPull, -most, most);
        // (up to speed softly; slowing down follows what is left, so it never goes past)
        speed_ = go * speed_ >= 0 && std::fabs(go) <= std::fabs(speed_) ? go : speed_ + std::clamp(go - speed_, -kPick * kFrame, kPick * kFrame);
        float by = speed_ * kFrame;
        if (std::fabs(left) < 0.1f * kDeg || (by * left > 0 && std::fabs(by) > std::fabs(left))) by = left, speed_ = 0;
        turn_ = wrap(turn_ + by);
        home_ = !on && std::fabs(wrap(turn_ - free_turn)) < 0.2f * kDeg;
        if (in_ == 0 && home_) settled_ = false;
    }
    bool busy() const { return on_ || in_ > 0 || (!home_ && turn_ != 0); }
    float weight() const { return in_ * in_ * (3 - 2 * in_); }
    float turn() const { return turn_; }  // from the game's own view
    float view() const { return wrap(base_ + turn_); }
    void set_base(float yaw) { base_ = yaw; }  // where the game's own camera stands round what it looks at

    // The view: `game` as the game has it, `own` as the player has it (the free camera's height; its turn left out).
    Shot shot(const Shot& own, Vec link, const lowcam::Walls& walls) {
        const Vec d = own.pos - own.look;
        const float n = std::sqrt(dot(d, d));
        if (n < 0.5f || own.half_lens < 0.01f || own.half_lens > 1.2f) return own;
        const Vec jump = link - foot_;
        if (!settled_ || dot(jump, jump) > 9.0f) foot_ = link;
        foot_.x = link.x, foot_.z = link.z, foot_.y += (link.y - foot_.y) * 0.25f;  // (steps and jumps: softly)
        const float yaw = view(), w = weight(), pitch0 = std::asin(std::clamp(d.y / n, -1.0f, 1.0f));
        const float want = 29.0f * std::tan(6 * kDeg) / std::tan(kHalfLens) / kSize;
        const lowcam::View v = over_walls(walls, foot_, yaw, want);
        if (!settled_) now_ = v, settled_ = true;
        now_.pitch += (v.pitch - now_.pitch) * 0.10f;
        now_.dist += (v.dist - now_.dist) * (v.dist < now_.dist ? 0.30f : 0.06f);
        const Vec focus = focus_of(foot_, yaw, now_.pitch, now_.dist / want);
        Shot out;
        const float t0 = std::tan(own.half_lens);
        out.look = own.look + (focus - own.look) * w;
        out.pos = out.look + lowcam::back(pitch0 + (now_.pitch - pitch0) * w, yaw) * (n * std::pow(now_.dist / n, w));
        out.half_lens = std::atan(t0 * std::pow(std::tan(kHalfLens) / t0, w));
        return out;
    }

private:
    bool have_way_ = false, pushed_ = false;
    float way_ = 0, look_ = 0, push_view_ = 0;
    bool on_ = false, home_ = true, settled_ = false;
    float in_ = 0, turn_ = 0, speed_ = 0, base_ = 0;
    Vec foot_;
    lowcam::View now_;
};

}  // namespace ntr::shoulder
