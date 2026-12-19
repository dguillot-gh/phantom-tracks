// The free camera (the "Free camera" setting, off by default): on land the right stick turns the camera round the
// point it looks at (by Link) and moves it between a lower, closer view and a higher, farther one.
//
// The camera's update (overlay 0 0x02087040, an "after" hook in hooks.txt) runs its active controller, which places
// the camera (+0x260), the point it looks at (+0x26C) and its matrix (+0x1C: rows of right, up, back; the fourth row
// is the position in camera space, -axis . pos). After it, the position is swung round the look-at point and the
// matrix rebuilt the same way, so the game's own culling follows. The player's angle is kept; out of
// plain play (the sea, the pause screen, the game's screens) it eases back to the game's own view and in again after.
//
// The directions on the screen: the game makes them the world's by adding the camera's own angle (+0x226), which its
// controllers keep from frame to frame, so it is not changed here. The turn is added where that angle is read instead:
// the stylus's way from Link (0x020B7BA4, an "at" hook: a finger, the mouse, the analog stick with Button actions off),
// a touch on someone or something (0x0202B8E0, A's tap too) and Button actions (ph_pad_hooks.cpp camera_angle). So up is
// always away from the camera as the player sees it. An item's aim (0x020B0D88) the game takes from the screen as it is,
// so it is turned here too.
//
// The position is the game's own again whenever its camera code runs (ph_freecam_restore): its controllers start from
// where the camera is, and would add the turn to itself.
//
// Ported from LinkFarore's PH-PC-Recomp (commit 4797c2a): runtime/src/assist.c hle_camera_update, free_cam_frame and
// camera(). Its addresses are the USA release's (AZEE): the camera manager 0x027E0F64 and the touch-screen mode
// 0x027E077C (both in DTCM, the same on Europe). The reference reads the per-mode table at 0x02056BE4, but that is the
// Europe release's address (the decomp's `data_02056be4`, byte[64]): its relocs.txt has the USA code load the table
// from 0x02056BA0 (68 places) and never from 0x02056BE4, which on USA is 0x44 past the table's end. So USA uses
// 0x02056BA0. The free camera stays off on Europe until it is played there (its hook is in azee/hooks.txt only).
//
// Where it may turn (Limits): the islands' outdoor maps hold up from every side, so there the camera goes all the way
// round, lower and closer, higher and farther. Everywhere else (the temples, the boss rooms, the Ghost Ship, the ships'
// cabins) the rooms are built for the DS's own angle only: turned past about 45 degrees, or lowered toward the walls,
// the view shows the void past a room's edge and the backs of walls the game never made. There it turns 45 degrees
// either way and only rises from the game's height; the player's angle eases back inside when Link goes in.
//
// Pure here: the game's memory through `peek` (tests/test_freecam.cpp); the hook and its state are in ph_freecam.cpp.
#pragma once

#include <cmath>
#include <cstdint>
#include <functional>

namespace ph::freecam {

using Peek = std::function<uint32_t(uint32_t)>;

constexpr uint32_t kCameraManager = 0x027E0F64;  // -> +4 the field's camera, +8 the other one
constexpr uint32_t kUiMode = 0x027E077C;         // the touch screen's mode: 1 in play
// Per touch-screen mode, a byte; bit 0: the camera at +8 (decomp `data_02056be4`, byte[64], main RAM, so it moves).
constexpr uint32_t kCameraTableUsa = 0x02056BA0;     // AZEE
constexpr uint32_t kCameraTableEurope = 0x02056BE4;  // AZEP (not used yet: the free camera and prompt are USA-only)
constexpr uint32_t kCameraTable = kCameraTableUsa;
constexpr uint32_t kItemCtrl = 13;          // the camera's controller (+0x160) while an item is held ready
constexpr uint32_t kGameMode = 0x027E0618;  // 2: in the game

constexpr uint32_t camera_table(bool europe) { return europe ? kCameraTableEurope : kCameraTableUsa; }

// The camera the game projects the field through (0: none), as the reference's camera().
uint32_t active_camera(const Peek& peek, uint32_t table = kCameraTable);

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
constexpr float kIndoorYaw = 45 * 0.0174533f;
constexpr Limits kOutdoors{};
constexpr Limits kIndoors{kIndoorYaw, 0.0f};
// For a course by its internal name (ph_warp.hpp's course_name; nullptr: none): the islands' (isle_*) are outdoors.
inline Limits limits_for(const char* course) {
    const bool isle = course && course[0] == 'i' && course[1] == 's' && course[2] == 'l' && course[3] == 'e' &&
                      course[4] == '_';
    return isle ? kOutdoors : kIndoors;
}

// The player's angle and the weight it is applied with, stepped once a frame on the game thread.
class FreeCam {
public:
    // `enabled`: the setting (and a release it is known for). `live`: plain play on land, where the camera is the
    // field's (it eases in; else out). `steer`: Link is the player's (the right stick turns it). `ctrl`: the
    // camera's controller now (+0x160), noted when steering: another controller (a cutscene's) is left alone. Play has
    // more than one and changes between them while Link is busy, a throw say: each one noted since the last `scene`
    // (a cutscene or a conversation) is play's, and so is the one for an item held ready.
    // `limits`: where it may go here (limits_for): the stick stops at them, and an angle past them (from outside)
    // eases back inside.
    void frame(bool enabled, bool live, bool steer, float stick_x, float stick_y, uint32_t ctrl, bool scene = false,
               Limits limits = kOutdoors);
    float weight() const { return w_; }
    float yaw() const { return yaw_; }
    float height() const { return h_; }
    // Is `ctrl` one of play's controllers? (Any is until one was noted.)
    bool of_play(uint32_t ctrl) const {
        return !have_ctrl_ || ctrl == ctrl_ || (!scene_ && (ctrl == kItemCtrl || (ctrl < 32 && (seen_ >> ctrl & 1))));
    }
    bool has_ctrl() const { return have_ctrl_; }
    uint32_t ctrl() const { return ctrl_; }
    void reset() { *this = FreeCam(); }
    // A scripted test's view (main.cpp's `camera` step): turned by `yaw` and at height `h` (-1..1).
    void set_view(float yaw, float h) { yaw_ = yaw, h_ = h < -1 ? -1 : h > 1 ? 1 : h; }

private:
    float yaw_ = 0, h_ = 0, w_ = 0;
    bool have_ctrl_ = false, scene_ = false;
    uint32_t ctrl_ = 0, seen_ = 0;  // the last one noted, and every one (a bit each)
};

namespace detail {
inline bool in_ram(uint32_t a) { return a >= 0x02000000u && a < 0x02400000u; }
inline uint32_t byte_at(const Peek& peek, uint32_t a) { return (peek(a & ~3u) >> (8 * (a & 3))) & 0xFF; }
inline float q12(uint32_t v) { return float(int32_t(v)) / 4096.0f; }
inline int32_t to_q12(float v) { return int32_t(std::lround(v * 4096.0f)); }
}  // namespace detail

inline uint32_t active_camera(const Peek& peek, uint32_t table) {
    const uint32_t m = peek(kCameraManager);
    if (!detail::in_ram(m)) return 0;
    const uint32_t mode = peek(kUiMode);
    if (mode >= 64) return 0;  // (the table has 64 modes)
    const uint32_t cam = peek(m + ((detail::byte_at(peek, table + mode) & 1) ? 8 : 4));
    return detail::in_ram(cam) ? cam : 0;
}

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
                           bool scene, Limits limits) {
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
        yaw_ -= stick_x * 0.045f;
        if (yaw_ > 3.14159265f) yaw_ -= 6.2831853f;
        else if (yaw_ < -3.14159265f) yaw_ += 6.2831853f;
        h_ += stick_y * 0.025f;
        h_ = h_ < -1 ? -1 : h_ > 1 ? 1 : h_;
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

// The one the hook applies (game thread).
FreeCam& state();
// The setting, for the hook (game thread; main.cpp, each frame).
void set_enabled(bool on);
bool enabled();
// The turn the game's view has now (radians; 0: the game's own view): what the hook last put on the active camera.
float applied_yaw();

}  // namespace ph::freecam
