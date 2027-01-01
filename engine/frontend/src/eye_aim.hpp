// (A trial) Aiming through Link's eyes, off by default: while the bow is held the camera glides to where his eyes are, the
// stick or the mouse turns the view every way, up and down too, and the arrow flies to what is in the middle of the picture.
// Let go, it glides back to where the player had it. Pure: no game memory (engine/tests/test_eye_aim.cpp); games/st's
// st_freecam.cpp places the camera and sends the arrow, its main.cpp gives the aim.
//
// Angles are the world's (radians): the way he looks, 0 = +z, pi/2 = +x; and how far up, above 0.
#pragma once

#include <algorithm>
#include <cmath>

#include "low_camera.hpp"

namespace ntr::eyes {

using lowcam::kDeg;
using lowcam::Shot;
using lowcam::Vec;
constexpr float kPi = 3.14159265f;

constexpr float kHeight = 1.25f;        // his eyes above his feet
constexpr float kHalfLens = 28 * kDeg;  // half the lens, top to bottom (the game's own: 6)
constexpr float kUpMost = 60 * kDeg, kDownMost = 60 * kDeg;
constexpr float kTurn = 2.6f / 60;      // radians a frame, the stick all the way
constexpr float kRise = 1.9f / 60;      // ...up and down
constexpr float kDead = 0.20f;
constexpr float kIn = 26, kOut = 24;    // frames to glide in, and back
constexpr float kHide = 0.62f;          // from this far in he is not drawn: the camera goes into his head
constexpr float kMuzzle = 0.45f;        // the arrow starts this far before his eyes...
constexpr float kBelow = 0.12f;         // ...and a little under them, as from a bow

inline float wrap(float a) { return std::remainder(a, 2 * kPi); }
inline Vec dir_of(float way, float up) { return {std::cos(up) * std::sin(way), std::sin(up), std::cos(up) * std::cos(way)}; }

class Aim {
public:
    void reset() { *this = Aim(); }

    // The bow comes out: he looks the way he faces, level.
    void start(float way) {
        if (have_) return;
        have_ = true, way_ = wrap(way), up_ = 0, vx_ = vy_ = 0;
    }
    bool has_way() const { return have_; }
    float way() const { return way_; }
    float up() const { return up_; }
    Vec dir() const { return dir_of(way_, up_); }

    // A stick or the direction keys (x right, y down, -1..1), each frame: a small push turns slowly, and it starts and stops
    // softly.
    void push(float x, float y) {
        const float m = std::hypot(x, y);
        float k = 0;
        if (m > kDead) {
            const float t = std::min(1.0f, (m - kDead) / (1 - kDead));
            k = (0.25f * t + 0.75f * t * t) / m;
        }
        vx_ += (x * k - vx_) * 0.35f, vy_ += (y * k - vy_) * 0.35f;
        if (std::fabs(vx_) < 0.002f) vx_ = 0;
        if (std::fabs(vy_) < 0.002f) vy_ = 0;
        look(vx_ * kTurn, vy_ * kRise);
    }
    // Turned by this much (radians; the mouse): right, and down.
    void look(float right, float down) {
        if (!have_) return;
        way_ = wrap(way_ - right);
        up_ = std::clamp(up_ - down, -kDownMost, kUpMost);
    }

    // Each frame. `on`: the bow is held where the view is allowed.
    void step(bool on) {
        on_ = on && have_;
        in_ = std::clamp(in_ + (on_ ? 1 / kIn : -1 / kOut), 0.0f, 1.0f);
        if (!on_ && in_ == 0) have_ = false, placed_ = false;
    }
    bool on() const { return on_; }
    bool busy() const { return on_ || in_ > 0; }
    float weight() const { return in_ * in_ * (3 - 2 * in_); }
    bool hides_link() const { return weight() > kHide; }
    bool settled() const { return on_ && in_ >= 1; }

    Vec eye(Vec link) const { return link + Vec{0, kHeight, 0}; }

    // The view: `own` is where the camera would be without this (the player's own turn in it).
    Shot shot(const Shot& own, Vec link) {
        const Vec d = own.pos - own.look;
        const float n = std::sqrt(dot(d, d));
        if (n < 0.5f || own.half_lens < 0.01f || own.half_lens > 1.2f) return own;
        const float w = weight(), yaw0 = std::atan2(d.x, d.z), pitch0 = std::asin(std::clamp(d.y / n, -1.0f, 1.0f));
        // (the shorter way round as it starts; then on that side, wherever he looks meanwhile)
        const float round = wrap(way_ + kPi - yaw0);
        round_ = placed_ ? round_ + wrap(round - round_) : round, placed_ = true;
        const float yaw = yaw0 + round_ * w, pitch = pitch0 + (-up_ - pitch0) * w;
        const float t0 = std::tan(own.half_lens);
        const float dist = n * std::pow(kClose / n, w) - kClose * w;  // (0 at the end: in his eyes)
        const Vec b = lowcam::back(pitch, yaw);
        Shot out;
        out.pos = own.look + (eye(link) - own.look) * w + b * dist;
        out.look = out.pos - b * 4.0f;
        out.half_lens = std::atan(t0 * std::pow(std::tan(kHalfLens) / t0, w));
        turn_ = wrap(yaw - yaw0);
        return out;
    }
    float turn() const { return turn_; }  // the last shot's, from the camera it was given

private:
    static constexpr float kClose = 0.8f;
    bool have_ = false, on_ = false, placed_ = false;
    float way_ = 0, up_ = 0, vx_ = 0, vy_ = 0, in_ = 0, round_ = 0, turn_ = 0;
};

// An arrow of this speed shot by the one at `eye` who looks along `dir`: from just before his eyes to what the middle of the
// picture shows, as far as the walls let him see.
struct Flight {
    Vec from, speed;
};
inline Flight flight(const lowcam::Walls& walls, Vec eye, Vec dir, float speed) {
    constexpr float kFar = 40.0f;
    const float free = walls.free_part(eye, eye + dir * kFar) * kFar;
    Flight f;
    f.from = eye + dir * std::min(kMuzzle, std::max(0.0f, free - 0.3f)) - Vec{0, kBelow, 0};
    const Vec to = eye + dir * std::max(free, 3.0f) - f.from;
    f.speed = to * (speed / std::sqrt(dot(to, to)));
    return f;
}

}  // namespace ntr::eyes
