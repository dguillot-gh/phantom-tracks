// Phantom Hourglass's free camera (frontend/src/ph_freecam.hpp): the camera found, the orbit, the easing, the limits.
#include <cmath>
#include <cstdio>
#include <map>

#include "ph_freecam.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

using namespace ph::freecam;

static bool near(float a, float b, float eps = 0.01f) { return std::fabs(a - b) <= eps; }

static void test_active_camera() {
    std::map<uint32_t, uint32_t> w;
    const Peek peek = [&w](uint32_t a) { auto it = w.find(a & ~3u); return it == w.end() ? 0u : it->second; };
    CHECK(active_camera(peek) == 0);  // (no manager)
    w[kCameraManager] = 0x02100000;
    w[0x02100004] = 0x02200000, w[0x02100008] = 0x02300000;
    w[kUiMode] = 1;
    CHECK(active_camera(peek) == 0x02200000);  // (the table's byte for mode 1 is 0: +4)
    w[(kCameraTableUsa + 1) & ~3u] = 1u << (8 * ((kCameraTableUsa + 1) & 3));
    CHECK(active_camera(peek) == 0x02300000);  // (bit 0 set: +8)
    w[kUiMode] = 300;
    CHECK(active_camera(peek) == 0);
    w[kUiMode] = 64;  // (past the table's 64 modes)
    CHECK(active_camera(peek) == 0);
    // The table per release (the decomp's relocs.txt: USA code loads 0x02056BA0, Europe's 0x02056BE4).
    CHECK(kCameraTableUsa == 0x02056BA0u);
    CHECK(camera_table(false) == 0x02056BA0u && camera_table(true) == 0x02056BE4u);
    w.clear();
    w[kCameraManager] = 0x02100000;
    w[0x02100004] = 0x02200000, w[0x02100008] = 0x02300000;
    w[kUiMode] = 1;
    w[(kCameraTableEurope + 1) & ~3u] = 1u << (8 * ((kCameraTableEurope + 1) & 3));
    CHECK(active_camera(peek) == 0x02200000);                     // (USA reads its own table, not Europe's)
    CHECK(active_camera(peek, camera_table(true)) == 0x02300000);  // (and Europe's when asked)
}

// The matrix's rows (right, up, back by column) and the position row, back in floats.
static void axes(const int32_t m[12], float r[3], float u[3], float b[3], float t[3]) {
    for (int i = 0; i < 3; i++) r[i] = m[3 * i] / 4096.0f, u[i] = m[3 * i + 1] / 4096.0f, b[i] = m[3 * i + 2] / 4096.0f;
    for (int j = 0; j < 3; j++) t[j] = m[9 + j] / 4096.0f;
}

static void test_orbit() {
    // a camera 10 behind (+z) and 10 above the point it looks at: 45 degrees down
    const float p[3] = {0, 10, 10}, l[3] = {0, 0, 0};
    float np[3], r[3], u[3], b[3], t[3];
    int32_t m[12];
    CHECK(orbit(p, l, 0, 0, np, m));  // no turn: the same place
    CHECK(near(np[0], 0) && near(np[1], 10) && near(np[2], 10));
    axes(m, r, u, b, t);
    CHECK(near(b[0], 0) && near(b[1], 0.7071f) && near(b[2], 0.7071f));  // back: toward the camera
    CHECK(near(r[0], 1) && near(r[1], 0) && near(r[2], 0));
    CHECK(near(u[1], 0.7071f) && near(u[2], -0.7071f));
    CHECK(near(t[0], 0) && near(t[1], 0) && near(t[2], -14.142f, 0.02f));  // -axis . pos
    // a quarter turn: round to +x, the same distance and height
    CHECK(orbit(p, l, 1.5707963f, 0, np, m));
    CHECK(near(np[0], 10) && near(np[1], 10) && near(np[2], 0));
    // higher / farther: up to 30 degrees more and 130% of the distance (75 degrees, 18.38)
    CHECK(orbit(p, l, 0, 1, np, m));
    const float d = std::sqrt(np[0] * np[0] + np[1] * np[1] + np[2] * np[2]);
    CHECK(near(d, 14.142f * 1.3f, 0.02f));
    CHECK(near(std::asin(np[1] / d), 75 * 0.0174533f, 0.002f));
    // lower / closer: 13 degrees down (not below 28) and 78% of it
    CHECK(orbit(p, l, 0, -1, np, m));
    const float e = std::sqrt(np[0] * np[0] + np[1] * np[1] + np[2] * np[2]);
    CHECK(near(e, 14.142f * 0.78f, 0.02f));
    CHECK(near(std::asin(np[1] / e), 32 * 0.0174533f, 0.002f));
    // not a camera looking down at the field: left alone
    const float flat[3] = {0, 0.1f, 10}, close[3] = {0, 0.2f, 0.2f};
    CHECK(!orbit(flat, l, 0.5f, 0, np, m));
    CHECK(!orbit(close, l, 0.5f, 0, np, m));
}

static void test_frame() {
    FreeCam fc;
    fc.frame(true, true, true, 1.0f, 0.0f, 7);  // stick right: the camera goes round the other way
    CHECK(near(fc.yaw(), -0.045f, 1e-4f));
    CHECK(fc.has_ctrl() && fc.ctrl() == 7);
    CHECK(near(fc.weight(), 0.18f, 1e-4f));
    for (int i = 0; i < 60; i++) fc.frame(true, true, false, 1.0f, 1.0f, 9);  // (not steering: the stick is ignored)
    CHECK(near(fc.yaw(), -0.045f, 1e-4f) && fc.height() == 0 && fc.ctrl() == 7);
    CHECK(fc.weight() > 0.99f);
    for (int i = 0; i < 100; i++) fc.frame(true, true, true, 0.0f, 1.0f, 7);
    CHECK(fc.height() == 1.0f);  // (held at the end)
    for (int i = 0; i < 200; i++) fc.frame(true, true, true, -1.0f, 0.0f, 7);
    CHECK(fc.yaw() <= 3.1416f && fc.yaw() >= -3.1416f);  // (kept to one turn)
    for (int i = 0; i < 60; i++) fc.frame(true, false, false, 0, 0, 0);  // out of play: eases out, the angle kept
    CHECK(fc.weight() < 0.001f && fc.height() == 1.0f);
    fc.frame(false, true, true, 1.0f, 1.0f, 7);  // the setting off: all back to the game's view
    CHECK(fc.weight() == 0 && fc.yaw() == 0 && fc.height() == 0 && !fc.has_ctrl());
}

// A direction on the screen, in the world: as the camera's own axes have it, whatever way it is turned.
static void test_directions() {
    CHECK(game_angle(0) == 0 && game_angle(1.5707963f) == 0x4000 && game_angle(-1.5707963f) == 0xC000);
    const float p[3] = {0, 10, 10}, l[3] = {0, 0, 0};
    for (int k = -6; k <= 6; k++) {
        const float yaw = float(k) * 0.5f;
        float np[3], r[3], u[3], b[3], t[3];
        int32_t m[12];
        CHECK(orbit(p, l, yaw, 0, np, m));
        axes(m, r, u, b, t);
        float x = 0, y = -1;  // up: away from the camera
        turn_stick(x, y, yaw);
        const float bl = std::sqrt(b[0] * b[0] + b[2] * b[2]);
        CHECK(near(x, -b[0] / bl) && near(y, -b[2] / bl));
        x = 1, y = 0;  // right: the camera's right
        turn_stick(x, y, yaw);
        CHECK(near(x, r[0]) && near(y, r[2]));
        x = -1, y = 0;  // left: opposite the camera's right
        turn_stick(x, y, yaw);
        CHECK(near(x, -r[0]) && near(y, -r[2]));
        x = 0, y = 1;  // down: toward the camera
        turn_stick(x, y, yaw);
        CHECK(near(x, b[0] / bl) && near(y, b[2] / bl));
        // the same as the game's angles add up (0 down the screen, 0x4000 right)
        const float a = float((0x4000 + game_angle(yaw)) & 0xFFFF) * (6.2831853f / 65536.0f);
        CHECK(near(std::sin(a), r[0]) && near(std::cos(a), r[2]));
    }
}

// A stick that does not rest at 0 leaves the camera alone; past the dead zone it starts slowly, and a full push is full.
static void test_dead_zone() {
    FreeCam fc;
    for (int i = 0; i < 600; i++) fc.frame(true, true, true, 0.14f, -0.15f, 7);  // (ten seconds of a worn stick)
    CHECK(fc.yaw() == 0 && fc.height() == 0);
    fc.frame(true, true, true, 0.24f, 0.0f, 7);
    CHECK(fc.yaw() < 0 && fc.yaw() > -0.045f * 0.05f);
    float x = -1, y = 0;
    stick_dead_zone(x, y);
    CHECK(near(x, -1) && y == 0);
    x = 0.3f, y = 0.4f;  // (the way it is pushed is kept)
    stick_dead_zone(x, y);
    CHECK(near(y / x, 4.0f / 3.0f) && near(std::sqrt(x * x + y * y), (0.5f - kStickDead) / (1 - kStickDead)));
}

// The controllers the camera is turned under: play's own, the item view's too, and not a cutscene's.
static void test_controllers() {
    FreeCam fc;
    fc.set_item_ctrl(kItemCtrl);  // (PH's state() sets it: ph_freecam.cpp)
    CHECK(fc.of_play(3));  // (none noted yet)
    fc.frame(true, true, true, 0, 0, 0);
    CHECK(fc.of_play(0) && fc.of_play(kItemCtrl) && !fc.of_play(3));
    fc.frame(true, true, true, 0, 0, 5);
    fc.frame(true, true, false, 0, 0, 0);  // (Link busy: a throw)
    CHECK(fc.of_play(0) && fc.of_play(5) && fc.of_play(kItemCtrl));
    fc.frame(true, true, false, 0, 0, 0, true);  // (a cutscene: only the one that ran last)
    CHECK(fc.of_play(5) && !fc.of_play(0) && !fc.of_play(kItemCtrl));
    fc.frame(true, true, true, 0, 0, 0);
    CHECK(fc.of_play(0) && fc.of_play(kItemCtrl) && !fc.of_play(40));
}

// Where it may go: all the way round on the islands; in the temples (and every other course) 45 degrees either way and
// not below the game's own height, since their rooms are built for the DS's angle only.
static void test_limits() {
    CHECK(limits_for("isle_main").yaw > 3.14f && limits_for("isle_power").h_lo == -1.0f);
    CHECK(limits_for("isle_small2").yaw > 3.14f);
    for (const char* in : {"dngn_flame", "dngn_main", "dngn_ghost", "boss_wind", "ship", "ship_terry", "isle", "is"}) {
        const Limits lim = limits_for(in);
        CHECK(near(lim.yaw, 45 * 0.0174533f, 1e-5f) && lim.h_lo == 0.0f);
    }
    CHECK(limits_for(nullptr).yaw == kIndoorYaw);
    // the stick stops at the limits
    FreeCam fc;
    for (int i = 0; i < 200; i++) fc.frame(true, true, true, -1.0f, -1.0f, 7, false, kIndoors);
    CHECK(near(fc.yaw(), kIndoorYaw, 1e-5f) && fc.height() == 0.0f);
    for (int i = 0; i < 200; i++) fc.frame(true, true, true, 1.0f, 1.0f, 7, false, kIndoors);
    CHECK(near(fc.yaw(), -kIndoorYaw, 1e-5f) && fc.height() == 1.0f);  // (the high end stays)
    // outdoors it goes round and down as before
    fc.reset();
    for (int i = 0; i < 50; i++) fc.frame(true, true, true, -1.0f, 0, 7, false, limits_for("isle_main"));
    for (int i = 0; i < 50; i++) fc.frame(true, true, true, 0, -1.0f, 7, false, limits_for("isle_main"));
    CHECK(fc.yaw() > 2.0f && fc.height() == -1.0f);
    // into a temple from there: eased back inside, not at once; the stick meanwhile only brings it back
    const float out = fc.yaw();
    fc.frame(true, true, true, 0, 0, 7, false, kIndoors);
    CHECK(fc.yaw() < out && fc.yaw() > kIndoorYaw && fc.height() < 0);
    fc.frame(true, true, true, -1.0f, -1.0f, 7, false, kIndoors);  // (pushed further out: no further)
    const float mid = fc.yaw();
    CHECK(mid < out && mid > kIndoorYaw);
    for (int i = 0; i < 120; i++) fc.frame(true, true, false, 0, 0, 7, false, kIndoors);  // (not steering: still eased)
    CHECK(fc.yaw() == kIndoorYaw && fc.height() == 0.0f);
    // the other way round too
    fc.reset();
    for (int i = 0; i < 50; i++) fc.frame(true, true, true, 1.0f, 0, 7);
    for (int i = 0; i < 120; i++) fc.frame(true, true, true, 0, 0, 7, false, kIndoors);
    CHECK(fc.yaw() == -kIndoorYaw);
    // inside the limits nothing changes
    fc.reset();
    for (int i = 0; i < 10; i++) fc.frame(true, true, true, -1.0f, 0, 7, false, kIndoors);
    for (int i = 0; i < 10; i++) fc.frame(true, true, true, 0, 1.0f, 7, false, kIndoors);
    CHECK(near(fc.yaw(), 0.45f, 1e-4f) && near(fc.height(), 0.25f, 1e-4f));
    // a scripted view (set_view) is held to them as well
    fc.set_view(3.0f, -1.0f);
    for (int i = 0; i < 120; i++) fc.frame(true, true, false, 0, 0, 7, false, kIndoors);
    CHECK(fc.yaw() == kIndoorYaw && fc.height() == 0.0f);
}

static void test_follow_and_lock() {
    using namespace ntr::freecam;
    constexpr float kPi = 3.14159265f;

    // Mode parsing: 0/1 kept, 2 survives, invalid -> 0 (Off).
    CHECK(parse_mode("0") == kOff && parse_mode("1") == kRightStick && parse_mode("2") == kFollowLink);
    CHECK(parse_mode("3") == kOff && parse_mode("-1") == kOff && parse_mode("abc") == kOff && parse_mode("") == kOff);
    CHECK(clamp_mode(0) == kOff && clamp_mode(1) == kRightStick && clamp_mode(2) == kFollowLink && clamp_mode(99) == kOff);

    // free_cam 1 (follow.on == false) ignores link_yaw and lock_yaw completely.
    {
        FreeCam fc;
        FollowIn f;
        f.on = false, f.moving = true, f.link_yaw = kPi * 0.5f, f.locked = true, f.lock_yaw = kPi * 0.25f;
        for (int i = 0; i < 60; i++) fc.frame(true, true, true, 0, 0, 7, false, kOutdoors, f);
        CHECK(fc.yaw() == 0.0f && fc.height() == 0.0f && fc.weight() > 0.99f);
    }

    // Follow Link turns behind Link while walking (short way round, including across +-pi).
    {
        FreeCam fc;
        fc.set_view(kPi - 0.1f, 0.0f);  // camera looks toward -0.1 rad (+z slightly left)
        FollowIn f;
        f.on = true, f.moving = true, f.link_yaw = 0.1f;  // target yaw = wrap_pi(0.1 - pi) = -pi + 0.1
        fc.frame(true, true, true, 0, 0, 7, false, kOutdoors, f);
        // Short way from +(pi - 0.1) to -(pi - 0.1) crosses +pi -> yaw wraps negative.
        CHECK(fc.yaw() < 0.0f || fc.yaw() > kPi - 0.1f);
        for (int i = 0; i < 120; i++) fc.frame(true, true, true, 0, 0, 7, false, kOutdoors, f);
        CHECK(near(wrap_pi(fc.yaw() - wrap_pi(f.link_yaw - kPi)), 0.0f, 0.02f));
    }

    // Stops immediately for the right stick and waits ~1 s (kFollowWaitFrames) after it is let go.
    {
        FreeCam fc;
        FollowIn f;
        f.on = true, f.moving = true, f.link_yaw = kPi * 0.5f;  // target yaw = -pi/2
        fc.frame(true, true, true, 1.0f, 0.0f, 7, false, kOutdoors, f);
        CHECK(fc.follow_wait() == kFollowWaitFrames);
        const float after_stick = fc.yaw();
        for (int i = 0; i < kFollowWaitFrames; i++) fc.frame(true, true, true, 0.0f, 0.0f, 7, false, kOutdoors, f);
        CHECK(near(fc.yaw(), after_stick, 1e-5f));  // still waiting
        fc.frame(true, true, true, 0.0f, 0.0f, 7, false, kOutdoors, f);
        CHECK(fc.yaw() < after_stick);  // follow resumed after wait elapsed
    }

    // Does not spin when Link walks toward the camera (> 120 degrees off).
    {
        FreeCam fc;
        FollowIn f;
        f.on = true, f.moving = true, f.link_yaw = 0.0f;  // target yaw = -pi (180 deg from 0)
        for (int i = 0; i < 60; i++) fc.frame(true, true, true, 0, 0, 7, false, kOutdoors, f);
        CHECK(fc.yaw() == 0.0f);
    }

    // Stays inside the indoor limit.
    {
        FreeCam fc;
        FollowIn f;
        f.on = true, f.moving = true, f.link_yaw = kPi * 0.5f;  // wants -pi/2, indoor limit is +-45 deg
        for (int i = 0; i < 120; i++) fc.frame(true, true, true, 0, 0, 7, false, kIndoors, f);
        CHECK(near(fc.yaw(), -kIndoorYaw, 1e-4f));
    }

    // Does nothing in a cutscene (steer = false).
    {
        FreeCam fc;
        FollowIn f;
        f.on = true, f.moving = true, f.link_yaw = kPi * 0.5f, f.locked = true, f.lock_yaw = kPi * 0.5f;
        for (int i = 0; i < 30; i++) fc.frame(true, true, false, 0, 0, 7, true, kOutdoors, f);
        CHECK(fc.yaw() == 0.0f);
    }

    // Lock-on eases to the enemy's side even when standing still, and lets go without a jump.
    {
        FreeCam fc;
        FollowIn f;
        f.on = true, f.moving = false, f.locked = true, f.lock_yaw = kPi * 0.5f;  // target yaw = -pi/2
        for (int i = 0; i < 60; i++) fc.frame(true, true, true, 0, 0, 7, false, kOutdoors, f);
        const float locked_yaw = fc.yaw();
        CHECK(near(locked_yaw, -kPi * 0.5f, 0.02f));
        f.locked = false;
        fc.frame(true, true, true, 0, 0, 7, false, kOutdoors, f);
        CHECK(fc.yaw() == locked_yaw);  // no jump on release
    }

    // Stick held sideways for 2 seconds (120 frames) with Link's angle following the camera:
    // each frame and total turn stay within kFollowWalkMaxStep.
    {
        FreeCam fc;
        FollowIn f;
        f.on = true, f.moving = true;
        float total_turn = 0.0f;
        for (int i = 0; i < 120; i++) {
            const float prev = fc.yaw();
            f.link_yaw = wrap_pi(fc.yaw() + kPi * 0.5f);  // Link faces 90 deg off the camera's look
            fc.frame(true, true, true, 0, 0, 7, false, kOutdoors, f);
            const float step = std::fabs(wrap_pi(fc.yaw() - prev));
            CHECK(step <= kFollowWalkMaxStep + 1e-5f);
            total_turn += step;
        }
        CHECK(total_turn > 0.1f && total_turn <= 120.0f * kFollowWalkMaxStep + 1e-4f);
    }

    // Edge near 120 degrees fades smoothly to zero with no jump.
    {
        constexpr float kDeg = 0.0174533f;
        FollowIn f;
        f.on = true, f.moving = true;
        const auto at = [&](float deg_off) {
            f.link_yaw = wrap_pi(kPi + deg_off * kDeg);  // target yaw = deg_off * kDeg
            return std::fabs(follow_delta(0.0f, f, 0));
        };
        const float d115 = at(115.0f), d119 = at(119.0f), d119_9 = at(119.9f), d120 = at(120.0f), d120_1 = at(120.1f);
        CHECK(d115 > d119 && d119 > d119_9 && d119_9 >= d120);
        CHECK(d119_9 < 0.001f && d120 == 0.0f && d120_1 == 0.0f);
    }

    // Behind Link also where the game's own camera does not look north: the picture's camera (base + turn) ends up
    // opposite the way he faces, and with a locked enemy opposite the way to it.
    for (const float base : {0.0f, 0.7f, -1.4f, 3.0f}) {
        FreeCam fc;
        FollowIn f;
        f.on = true, f.moving = true, f.base_yaw = base, f.link_yaw = wrap_pi(base + kPi + 0.9f);
        for (int i = 0; i < 400; i++) fc.frame(true, true, true, 0, 0, 7, false, kOutdoors, f);
        CHECK(near(wrap_pi(base + fc.yaw() - f.link_yaw - kPi), 0.0f, 0.02f));
        f.locked = true, f.lock_yaw = wrap_pi(f.link_yaw + 2.0f);
        for (int i = 0; i < 200; i++) fc.frame(true, true, true, 0, 0, 7, false, kOutdoors, f);
        CHECK(near(wrap_pi(base + fc.yaw() - f.lock_yaw - kPi), 0.0f, 0.02f));
    }

    // Where the game's camera stands: north of what it looks at is pi, east pi/2.
    {
        const float l[3] = {1, 0, 1}, south[3] = {1, 5, 9}, east[3] = {9, 5, 1}, north[3] = {1, 5, -9};
        CHECK(near(view_yaw(south, l), 0.0f) && near(view_yaw(east, l), kPi * 0.5f));
        CHECK(near(std::fabs(view_yaw(north, l)), kPi));
    }
}

// Follow Link's "he walks": by his place, not by a button.
static void test_walking() {
    using ntr::freecam::Walking;
    constexpr float kPi = 3.14159265f;
    Walking w;
    float x = 3, z = -2;
    CHECK(!w.step(x, z, 0));                                  // the first look says nothing
    for (int i = 0; i < 10; i++) CHECK(!w.step(x, z, 0));     // standing
    for (int i = 0; i < 20; i++) {                            // walking south, moved in every other frame
        if (i % 2 == 0) z += 0.1f;
        CHECK(w.step(x, z, 0));
    }
    int still = 0;
    while (w.step(x, z, 0) && still < 60) still++;
    CHECK(still < 8);                                         // he stopped: soon over
    for (int i = 0; i < 20; i++) CHECK(!w.step(x += 0.1f, z, 0));     // carried sideways
    for (int i = 0; i < 20; i++) CHECK(!w.step(x, z -= 0.1f, 0));     // knocked back
    CHECK(!w.step(x, z += 40.0f, 0));                         // set down somewhere else
    CHECK(w.step(x += 0.02f, z, kPi * 0.5f));                 // slowly, to the east
    w.reset();
    CHECK(!w.step(x += 0.1f, z, kPi * 0.5f));                 // after a reset: the first look again
}

int main() {
    test_active_camera();
    test_orbit();
    test_frame();
    test_directions();
    test_dead_zone();
    test_controllers();
    test_limits();
    test_follow_and_lock();
    test_walking();
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    else std::printf("freecam: all tests passed\n");
    return failures ? 1 : 0;
}
