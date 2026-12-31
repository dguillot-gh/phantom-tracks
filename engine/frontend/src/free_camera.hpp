// The free camera's own math, for both games (the "Free camera" setting): on land the right stick turns the camera
// round the point it looks at and moves it between a lower, closer view and a higher, farther one. Each game finds its
// camera and hooks its own code (games/ph/frontend/src/ph_freecam.*, games/st/frontend/src/st_freecam.*); the orbit,
// the matrix (NitroSystem's: rows of right, up, back, then the position in camera space, Q12) and the easing are here.
//
// Ported from LinkFarore's PH-PC-Recomp (commit 4797c2a): runtime/src/assist.c free_cam_frame and the orbit in
// hle_camera_update. Pure: no game memory (games/ph/tests/test_freecam.cpp).
#pragma once

#include <cmath>
#include <cstdint>
#include <string_view>

namespace ntr::freecam {

// Setting values (free_cam=): 0 Off, 1 Right stick, 2 Follow Link.
constexpr int kOff = 0;
constexpr int kRightStick = 1;
constexpr int kFollowLink = 2;

inline int parse_mode(std::string_view v) {
    if (v == "1") return kRightStick;
    if (v == "2") return kFollowLink;
    return kOff;
}

inline int clamp_mode(int m) { return (m == kRightStick || m == kFollowLink) ? m : kOff; }

inline float wrap_pi(float a) {
    constexpr float kPi = 3.14159265f;
    constexpr float kTwoPi = 6.28318530f;
    a = std::fmod(a + kPi, kTwoPi);
    if (a < 0.0f) a += kTwoPi;
    return a - kPi;
}

// Inputs for Follow Link mode (free_cam == 2). Pure: no game memory.
struct FollowIn {
    bool on = false;       // free_cam == 2
    bool moving = false;   // Link is walking (Walking, below)
    float link_yaw = 0;    // Link's world facing angle (radians: 0 = +z, pi/2 = +x)
    bool locked = false;   // Lock-on setting is on and an enemy is locked
    float lock_yaw = 0;    // Angle from Link to the locked enemy (radians: 0 = +z, pi/2 = +x)
    float base_yaw = 0;    // The way from the look-at point back to the game's own camera (view_yaw): the turn starts there
};

// The way from a camera's look-at point `l` back to the camera `p`, on the ground (radians: 0 = +z, pi/2 = +x).
inline float view_yaw(const float p[3], const float l[3]) { return std::atan2(p[0] - l[0], p[2] - l[2]); }

// Does Link walk? By his place, so whatever moves him counts alike: the stick, the arrow keys, the D-pad, the stylus.
// Only the way he faces: a lift, a belt or a blow that carries him is no walk, nor is a jump to another place.
class Walking {
public:
    bool step(float x, float z, float facing) {
        const float dx = x - x_, dz = z - z_, d = std::sqrt(dx * dx + dz * dz);
        const bool walked = have_ && d > kLeast && d < kJump && dx * std::sin(facing) + dz * std::cos(facing) > 0.5f * d;
        if (walked) hold_ = kHold;
        else if (hold_ > 0) hold_--;
        x_ = x, z_ = z, have_ = true;
        return hold_ > 0;
    }
    void reset() { *this = Walking(); }

private:
    static constexpr float kLeast = 0.004f, kJump = 1.5f;
    static constexpr int kHold = 6;  // (frames: the game does not move him in every one)
    float x_ = 0, z_ = 0;
    bool have_ = false;
    int hold_ = 0;
};

constexpr int kFollowWaitFrames = 60;          // ~1 s at 60 fps after right stick is let go
constexpr float kFollowMaxDiff = 2.0943951f;   // ~120 degrees: do not spin when walking toward camera
constexpr float kFollowFadeStart = 1.3962634f; // ~80 degrees: fade out smoothly toward kFollowMaxDiff
constexpr float kFollowWalkRate = 0.04f;       // gentle ease while walking
constexpr float kFollowWalkMaxStep = 0.01396263f;  // ~0.8 deg/frame (~48 deg/s at 59.83 Hz) cap while walking
constexpr float kFollowLockRate = 0.10f;       // ease to face the locked enemy

// Pure rule: yaw step (radians) to apply this frame for Follow Link, taking the short way round.
inline float follow_delta(float current_yaw, const FollowIn& f, int wait_left) {
    if (!f.on) return 0.0f;
    constexpr float kPi = 3.14159265f;
    if (f.locked) {
        const float target = wrap_pi(f.lock_yaw - kPi - f.base_yaw);
        const float diff = wrap_pi(target - current_yaw);
        return std::fabs(diff) < 0.002f ? diff : diff * kFollowLockRate;
    }
    if (!f.moving || wait_left > 0) return 0.0f;
    const float target = wrap_pi(f.link_yaw - kPi - f.base_yaw);
    const float diff = wrap_pi(target - current_yaw);
    const float adiff = std::fabs(diff);
    if (adiff >= kFollowMaxDiff) return 0.0f;
    if (adiff < 0.002f) return diff;
    const float fade = adiff > kFollowFadeStart ? (kFollowMaxDiff - adiff) / (kFollowMaxDiff - kFollowFadeStart) : 1.0f;
    const float step = diff * kFollowWalkRate * fade;
    const float cap = kFollowWalkMaxStep * fade;
    return std::fmax(-cap, std::fmin(cap, step));
}

// A camera swung round its look-at point `l` from `p`: by `yaw` radians and, for `h` -1 (lower, closer) .. 1 (higher,
// farther), lowered or raised. Fills the new position and the camera's 4x3 matrix (Q12, row-major as the game keeps
// it at +0x1C). False when it is not a camera looking down at the field (then nothing is changed).
bool orbit(const float p[3], const float l[3], float yaw, float h, float out_p[3], int32_t out_m[12]);

// A turn of the camera (radians) as the game's angles have it (0x10000 a turn).
inline int game_angle(float yaw) { return int(std::lround(yaw * (65536.0f / 6.2831853f))) & 0xFFFF; }

// A direction on the screen (x right, y down) as the world has it (x, z) with the camera turned by `yaw`.
inline void turn_stick(float& x, float& y, float yaw) {
    const float c = std::cos(yaw), s = std::sin(yaw), wx = x * c + y * s;
    y = y * c - x * s, x = wx;
}

// The right stick at rest is seldom quite 0: pushed less than this (of its travel, any way) it does not move the camera,
// and from there it starts slowly. The reference's dead zone (frontend_sdl.c stick(), 22%).
constexpr float kStickDead = 0.22f;
inline void stick_dead_zone(float& x, float& y) {
    const float m = std::sqrt(x * x + y * y);
    const float k = m <= kStickDead ? 0.0f : std::fmin(1.0f, (m - kStickDead) / (1.0f - kStickDead)) / m;
    x *= k, y *= k;
}

// How far the free camera may go where Link is: the turn either way (radians) and the lowest height (-1..0).
struct Limits {
    float yaw = 3.14159265f, h_lo = -1.0f;
};

// The player's angle and the weight it is applied with, stepped once a frame on the game thread.
class FreeCam {
public:
    // `enabled`: the setting (and a release it is known for). `live`: plain play on land, where the camera is the
    // field's (it eases in; else out). `steer`: Link is the player's (the right stick turns it). `ctrl`: the
    // camera's controller now (+0x160), noted when steering: another controller (a cutscene's) is left alone. Play has
    // more than one and changes between them while Link is busy, a throw say: each one noted since the last `scene`
    // (a cutscene or a conversation) is play's, and so is the one for an item held ready.
    // `limits`: where it may go here (each game says): the stick stops at them, and an angle past them (from outside)
    // eases back inside.
    void frame(bool enabled, bool live, bool steer, float stick_x, float stick_y, uint32_t ctrl, bool scene = false,
               Limits limits = {}, FollowIn follow = {});
    float weight() const { return w_; }
    float yaw() const { return yaw_; }
    float height() const { return h_; }
    int follow_wait() const { return follow_wait_; }
    // Is `ctrl` one of play's controllers? (Any is until one was noted.)
    bool of_play(uint32_t ctrl) const {
        return !have_ctrl_ || ctrl == ctrl_ || (!scene_ && (ctrl == item_ctrl_ || (ctrl < 32 && (seen_ >> ctrl & 1))));
    }
    bool has_ctrl() const { return have_ctrl_; }
    uint32_t ctrl() const { return ctrl_; }
    // A controller that is always play's (PH: 13, an item held ready); none by default.
    void set_item_ctrl(uint32_t ctrl) { item_ctrl_ = ctrl; }
    void reset() {
        const uint32_t item = item_ctrl_;
        *this = FreeCam();
        item_ctrl_ = item;
    }
    // The game cut to another view: all of the turn at once, or none of it (no easing across a cut).
    void cut(bool live) { w_ = live ? 1.0f : 0.0f; }
    // A scripted test's view (main.cpp's `camera` step): turned by `yaw` and at height `h` (-1..1).
    void set_view(float yaw, float h) { yaw_ = yaw, h_ = h < -1 ? -1 : h > 1 ? 1 : h; }

private:
    float yaw_ = 0, h_ = 0, w_ = 0;
    int follow_wait_ = 0;
    bool have_ctrl_ = false, scene_ = false;
    uint32_t ctrl_ = 0, seen_ = 0;  // the last one noted, and every one (a bit each)
    uint32_t item_ctrl_ = ~0u;
};

namespace detail {
inline bool in_ram(uint32_t a) { return a >= 0x02000000u && a < 0x02400000u; }
inline float q12(uint32_t v) { return float(int32_t(v)) / 4096.0f; }
inline int32_t to_q12(float v) { return int32_t(std::lround(v * 4096.0f)); }
}  // namespace detail

inline bool orbit(const float p_in[3], const float l[3], float yaw, float h, float out_p[3], int32_t out_m[12]) {
    float d[3];
    for (int i = 0; i < 3; i++) d[i] = p_in[i] - l[i];
    const float n = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (n < 0.5f || d[1] <= 0.05f * n) return false;  // (not a camera looking down at the field)
    constexpr float kDeg = 0.0174533f;
    const float th0 = std::asin(d[1] / n), psi0 = std::atan2(d[0], d[2]);
    // lower / closer: about 13 degrees down and to 78% of the distance (the dungeons are built for the DS's angle);
    // higher / farther: up to 30 degrees more (80 at most) and 130% of it
    const float lo = std::fmax(th0 - 13 * kDeg, std::fmin(th0, 28 * kDeg));
    const float hi = std::fmax(th0, std::fmin(80 * kDeg, th0 + 30 * kDeg));
    const float th = h < 0 ? th0 + h * (th0 - lo) : th0 + h * (hi - th0);
    const float nn = n * (1.0f + (h < 0 ? 0.22f : 0.3f) * h), psi = psi0 + yaw;
    const float b[3] = {std::cos(th) * std::sin(psi), std::sin(th), std::cos(th) * std::cos(psi)};  // back
    float r[3] = {b[2], 0, -b[0]};                                                                 // right = up x back
    const float rl = std::sqrt(r[0] * r[0] + r[2] * r[2]);
    if (rl < 1e-4f) return false;
    r[0] /= rl, r[2] /= rl;
    const float u[3] = {b[1] * r[2] - b[2] * r[1], b[2] * r[0] - b[0] * r[2], b[0] * r[1] - b[1] * r[0]};  // up
    for (int i = 0; i < 3; i++) out_p[i] = l[i] + b[i] * nn;
    const float* ax[3] = {r, u, b};
    for (int i = 0; i < 3; i++)  // row i: (right[i], up[i], back[i])
        for (int j = 0; j < 3; j++) out_m[3 * i + j] = detail::to_q12(ax[j][i]);
    for (int j = 0; j < 3; j++)  // the position in camera space
        out_m[9 + j] = detail::to_q12(-(ax[j][0] * out_p[0] + ax[j][1] * out_p[1] + ax[j][2] * out_p[2]));
    return true;
}

inline void FreeCam::frame(bool enabled, bool live, bool steer, float stick_x, float stick_y, uint32_t ctrl,
                           bool scene, Limits limits, FollowIn follow) {
    if (!enabled) {
        reset();
        return;
    }
    scene_ = scene;
    if (scene) seen_ = 0;
    if (steer) {
        ctrl_ = ctrl, have_ctrl_ = true;
        if (ctrl < 32) seen_ |= 1u << ctrl;
        stick_dead_zone(stick_x, stick_y);
        const float yaw0 = yaw_, h0 = h_;
        const bool stick_used = stick_x != 0.0f || stick_y != 0.0f;
        if (stick_used) {
            follow_wait_ = kFollowWaitFrames;
            yaw_ -= stick_x * 0.045f;
            if (yaw_ > 3.14159265f) yaw_ -= 6.2831853f;
            else if (yaw_ < -3.14159265f) yaw_ += 6.2831853f;
            h_ += stick_y * 0.025f;
            h_ = h_ < -1 ? -1 : h_ > 1 ? 1 : h_;
        } else {
            if (follow.on) yaw_ = wrap_pi(yaw_ + follow_delta(yaw_, follow, follow_wait_));
            if (follow_wait_ > 0) follow_wait_--;
        }
        // not farther past a limit than it was (the stick stops there; one already past it only comes back)
        if (std::fabs(yaw_) > limits.yaw) yaw_ = std::copysign(std::fmax(limits.yaw, std::fmin(std::fabs(yaw_), std::fabs(yaw0))), yaw_);
        if (h_ < limits.h_lo) h_ = std::fmax(h_, std::fmin(h0, limits.h_lo));
    }
    // past a limit (Link came in from outdoors): eased back inside, as the camera eases in and out
    if (std::fabs(yaw_) > limits.yaw) {
        const float y = std::copysign(limits.yaw, yaw_);
        yaw_ = std::fabs(yaw_ - y) < 0.002f ? y : yaw_ + (y - yaw_) * 0.18f;
    }
    if (h_ < limits.h_lo) h_ = limits.h_lo - h_ < 0.002f ? limits.h_lo : h_ + (limits.h_lo - h_) * 0.18f;
    const float want = live ? 1.0f : 0.0f;
    w_ += (want - w_) * 0.18f;
}

}  // namespace ntr::freecam
