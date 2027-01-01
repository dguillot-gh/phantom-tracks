// Pure unit tests for Over-Shoulder Bow Aim (ntr::freecam::ShoulderAim in free_camera.hpp).
#include "free_camera.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace {

int g_fail = 0;

void check(bool cond, const char* msg, int line) {
    if (!cond) {
        std::fprintf(stderr, "FAIL [line %d]: %s\n", line, msg);
        ++g_fail;
    }
}

#define EXPECT_TRUE(x) check((x), #x, __LINE__)
#define EXPECT_NEAR(a, b, eps) check(std::fabs((a) - (b)) <= (eps), #a " ~= " #b, __LINE__)

constexpr float kRadToDeg = 57.2957795f;

// Standard outdoor DS field camera ~42 degrees down, distance ~10 behind look-at (0, 0, 0).
void field_cam(float p[3], float l[3]) {
    l[0] = 0.0f; l[1] = 0.0f; l[2] = 0.0f;
    const float th = 42.0f * 0.0174533f;
    const float dist = 10.0f;
    p[0] = 0.0f;
    p[1] = std::sin(th) * dist;
    p[2] = std::cos(th) * dist;
}

void test_off_changes_nothing() {
    ntr::freecam::ShoulderAim sa;
    ntr::freecam::ShoulderIn in;
    in.enabled = false;
    in.active = true;
    in.has_aim_yaw = true;
    in.aim_yaw_rad = 1.0f;
    for (int i = 0; i < 60; ++i) sa.step(in);

    EXPECT_NEAR(sa.weight(), 0.0f, 1e-6f);
    EXPECT_TRUE(!sa.active_blend());

    float p[3], l[3], np[3] = {}, turn = 99.0f;
    int32_t m[12] = {};
    field_cam(p, l);
    EXPECT_TRUE(!sa.apply(p, l, np, m, turn));
    EXPECT_NEAR(turn, 0.0f, 1e-6f);
}

void test_ease_in_and_out() {
    ntr::freecam::ShoulderAim sa;
    ntr::freecam::ShoulderIn in;
    in.enabled = true;
    in.active = true;
    in.dt_seconds = 1.0f / 60.0f;

    sa.step(in);
    const float w1 = sa.weight();
    EXPECT_TRUE(w1 > 0.0f && w1 < 1.0f);

    for (int i = 0; i < 90; ++i) sa.step(in);
    EXPECT_TRUE(sa.weight() > 0.99f);

    // Release aim: eases back down smoothly.
    in.active = false;
    sa.step(in);
    EXPECT_TRUE(sa.weight() < 0.99f && sa.weight() > 0.0f);

    for (int i = 0; i < 90; ++i) sa.step(in);
    EXPECT_NEAR(sa.weight(), 0.0f, 1e-6f);
    EXPECT_TRUE(!sa.active_blend());
}

void test_pitch_floor_25_deg() {
    ntr::freecam::ShoulderAim sa;
    ntr::freecam::ShoulderIn in;
    in.enabled = true;
    in.active = true;
    in.dt_seconds = 1.0f / 60.0f;
    for (int i = 0; i < 120; ++i) sa.step(in);

    float p[3], l[3], np[3] = {}, turn = 0.0f;
    int32_t m[12] = {};
    field_cam(p, l);
    EXPECT_TRUE(sa.apply(p, l, np, m, turn));

    const float dx = np[0] - l[0], dy = np[1] - l[1], dz = np[2] - l[2];
    const float horiz = std::sqrt(dx * dx + dz * dz);
    const float pitch_deg = std::atan2(dy, horiz) * kRadToDeg;
    EXPECT_TRUE(pitch_deg >= 24.5f);  // Never drops to 15 degrees or below.
    EXPECT_TRUE(pitch_deg <= 26.5f);
}

void test_instant_exits_snap_to_zero() {
    for (int reason = 0; reason < 7; ++reason) {
        ntr::freecam::ShoulderAim sa;
        ntr::freecam::ShoulderIn in;
        in.enabled = true;
        in.active = true;
        in.has_aim_yaw = true;
        in.aim_yaw_rad = 0.8f;
        in.dt_seconds = 1.0f / 60.0f;
        for (int i = 0; i < 45; ++i) sa.step(in);
        EXPECT_TRUE(sa.weight() > 0.9f);

        if (reason == 6) {
            sa.reset();  // save-state load / restart
        } else {
            // cutscene, menu, door, damage, map change, two displays all set instant_exit = true
            in.instant_exit = true;
            in.active = false;
            sa.step(in);
        }
        EXPECT_NEAR(sa.weight(), 0.0f, 1e-6f);
        EXPECT_TRUE(!sa.active_blend());
        EXPECT_TRUE(!sa.has_yaw());
    }
}

void test_occlusion_pullback_and_bailout() {
    float p[3], l[3], np_clear[3] = {}, np_pull[3] = {}, turn = 0.0f;
    int32_t m[12] = {};
    field_cam(p, l);

    ntr::freecam::ShoulderAim sa;
    ntr::freecam::ShoulderIn in;
    in.enabled = true;
    in.active = true;
    in.dt_seconds = 1.0f / 60.0f;
    for (int i = 0; i < 120; ++i) sa.step(in);
    EXPECT_TRUE(sa.apply(p, l, np_clear, m, turn));
    const float dist_clear = std::hypot(np_clear[0], np_clear[1], np_clear[2]);

    // Moderate obstacle pulls camera closer while staying active.
    in.occluded = true;
    in.occlusion_fraction = 0.6f;
    sa.step(in);
    EXPECT_TRUE(sa.apply(p, l, np_pull, m, turn));
    const float dist_pull = std::hypot(np_pull[0], np_pull[1], np_pull[2]);
    EXPECT_TRUE(dist_pull < dist_clear);

    // Very close obstacle falls below kMinDist and keeps the normal view (apply returns false).
    in.occlusion_fraction = 0.1f;
    sa.step(in);
    EXPECT_TRUE(!sa.apply(p, l, np_pull, m, turn));
}

void test_aim_direction_matches_reticle() {
    ntr::freecam::ShoulderAim sa;
    ntr::freecam::ShoulderIn in;
    in.enabled = true;
    in.active = true;
    in.has_aim_yaw = true;
    in.aim_yaw_rad = 0.65f;
    in.dt_seconds = 1.0f / 60.0f;
    for (int i = 0; i < 120; ++i) sa.step(in);

    float p[3], l[3], np[3] = {}, turn = 0.0f;
    int32_t m[12] = {};
    field_cam(p, l);  // starts at yaw 0 (+z)
    EXPECT_TRUE(sa.apply(p, l, np, m, turn));
    EXPECT_NEAR(turn, 0.65f, 0.02f);

    // Game angle conversion matches turn_of(camera) used by st_freecam_angle.
    const int g_ang = ntr::freecam::game_angle(turn);
    const float back_rad = float(int16_t(g_ang)) * (6.2831853f / 65536.0f);
    EXPECT_NEAR(back_rad, turn, 0.002f);

    // Forward stick (0, -1) turned by camera yaw matches the aim direction vector.
    float sx = 0.0f, sy = -1.0f;
    ntr::freecam::turn_stick(sx, sy, turn);
    EXPECT_NEAR(sx, -std::sin(turn), 0.002f);
    EXPECT_NEAR(sy, -std::cos(turn), 0.002f);
}

}  // namespace

int main() {
    test_off_changes_nothing();
    test_ease_in_and_out();
    test_pitch_floor_25_deg();
    test_instant_exits_snap_to_zero();
    test_occlusion_pullback_and_bailout();
    test_aim_direction_matches_reticle();
    if (g_fail != 0) {
        std::fprintf(stderr, "test_shoulder_aim: %d failure(s)\n", g_fail);
        return EXIT_FAILURE;
    }
    std::printf("test_shoulder_aim: all 6 suites passed\n");
    return EXIT_SUCCESS;
}
