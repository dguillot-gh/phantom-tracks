// SPDX-License-Identifier: GPL-3.0-or-later
#include "engine/remaster/camera/first_person_aim.hpp"
#include "engine/remaster/camera/first_person_aim_hud.hpp"
#include "engine/remaster/camera/first_person_aim_settings.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace {

using namespace remaster::camera;

int g_failures = 0;

void Check(bool cond, const char* expr, int line) {
    if (!cond) {
        std::fprintf(stderr, "FAIL [line %d]: %s\n", line, expr);
        ++g_failures;
    }
}

#define EXPECT_TRUE(x) Check((x), #x, __LINE__)
#define EXPECT_NEAR(a, b, eps) Check(std::fabs((a) - (b)) <= (eps), #a " ~= " #b, __LINE__)

class FakeTargetProvider final : public IAimTargetProvider {
public:
    std::vector<AimTargetCandidate> items;
    void GatherCandidates(std::vector<AimTargetCandidate>& out) const override {
        out = items;
    }
};

class FakeRayProvider final : public IAimRayProvider {
public:
    AimRayHit fixed_hit{};
    AimRayHit CastRay(AimVec3, AimVec3, float) const override {
        return fixed_hit;
    }
};

void TestClassicOffParity() {
    FirstPersonAimController ctrl{};
    EXPECT_TRUE(ctrl.GetConfig().mode == FirstPersonAimMode::Off);

    FirstPersonAimInput in{};
    in.active_gadget = AimGadgetClass::DirectProjectile;
    in.aim_button_held = true;
    const auto out = ctrl.Update(in);
    EXPECT_TRUE(!out.override_active);
    EXPECT_TRUE(!out.hide_player_mesh);
    EXPECT_TRUE(!out.bypass_box_test);
    EXPECT_NEAR(out.blend_alpha, 0.0f, 1e-5f);
}

void TestEyeLevelAndShoulderTransforms() {
    FirstPersonAimConfig cfg{};
    cfg.mode = FirstPersonAimMode::EyeLevelFirstPerson;
    FirstPersonAimController ctrl(cfg);

    FirstPersonAimInput in{};
    in.player_pos = {2.0f, 0.0f, 5.0f};
    in.player_facing_yaw_rad = 0.0f;  // Facing -Z
    in.active_gadget = AimGadgetClass::DirectProjectile;
    in.aim_button_held = true;
    in.dt_seconds = 0.05f;

    const auto eye_out = ctrl.Update(in);
    EXPECT_TRUE(eye_out.override_active);
    EXPECT_TRUE(eye_out.hide_player_mesh);
    EXPECT_TRUE(eye_out.bypass_box_test);
    EXPECT_NEAR(eye_out.camera_pos.x, 2.0f, 1e-4f);
    EXPECT_NEAR(eye_out.camera_pos.y, cfg.eye_height_offset, 1e-4f);
    EXPECT_NEAR(eye_out.camera_pos.z, 5.0f - cfg.eye_forward_offset, 1e-4f);
    // Inflated BOX_TEST projection should have smaller Y scale (wider FOV) than render projection.
    EXPECT_TRUE(eye_out.box_test_projection_matrix.m[5] < eye_out.projection_matrix.m[5]);

    cfg.mode = FirstPersonAimMode::TightOverShoulder;
    ctrl.SetConfig(cfg);
    const auto ots_out = ctrl.Update(in);
    EXPECT_TRUE(ots_out.override_active);
    EXPECT_TRUE(!ots_out.hide_player_mesh);
    EXPECT_NEAR(ots_out.camera_pos.x, 2.0f + cfg.shoulder_right_offset, 1e-4f);
    EXPECT_NEAR(ots_out.camera_pos.z, 5.0f + cfg.shoulder_back_offset, 1e-4f);
}

void TestIndoorCeilingPitchClamp() {
    FirstPersonAimConfig cfg{};
    cfg.mode = FirstPersonAimMode::EyeLevelFirstPerson;
    cfg.pitch_max_rad = 0.35f;
    cfg.indoor_pitch_max_rad = 0.22f;
    FirstPersonAimController ctrl(cfg);

    FirstPersonAimInput in{};
    in.active_gadget = AimGadgetClass::DirectProjectile;
    in.aim_button_held = true;
    in.is_indoor_room = true;
    in.look_is_absolute_delta = true;
    in.look_y = 1.5f;  // Attempt to look straight up into unmodeled ceiling

    const auto out = ctrl.Update(in);
    EXPECT_TRUE(out.override_active);
    EXPECT_NEAR(out.pitch_rad, 0.22f, 1e-4f);
}

void TestCutsceneAndUnsupportedGadgetYield() {
    FirstPersonAimConfig cfg{};
    cfg.mode = FirstPersonAimMode::EyeLevelFirstPerson;
    FirstPersonAimController ctrl(cfg);

    FirstPersonAimInput in{};
    in.active_gadget = AimGadgetClass::None;
    in.aim_button_held = true;
    EXPECT_TRUE(!ctrl.Update(in).override_active);

    in.active_gadget = AimGadgetClass::DirectProjectile;
    in.cutscene_or_rail_active = true;
    EXPECT_TRUE(!ctrl.Update(in).override_active);
}

void TestReticleMagnetismAndXzYaw() {
    FirstPersonAimConfig cfg{};
    cfg.mode = FirstPersonAimMode::EyeLevelFirstPerson;
    cfg.magnetism_cone_rad = 0.18f;
    FirstPersonAimController ctrl(cfg);

    FakeTargetProvider targets;
    // Slight offset to the right (+X) while camera looks straight -Z.
    targets.items.push_back({42u, {0.6f, 1.15f, -10.0f}, 0.5f, false, true});

    FakeRayProvider ray;
    ray.fixed_hit = {true, {0.0f, 1.15f, -20.0f}, 20.0f};

    FirstPersonAimInput in{};
    in.player_pos = {0.0f, 0.0f, 0.0f};
    in.player_facing_yaw_rad = 0.0f;
    in.active_gadget = AimGadgetClass::DirectProjectile;
    in.aim_button_held = true;

    const auto out = ctrl.Update(in, &targets, &ray);
    EXPECT_TRUE(out.has_magnetized_target);
    EXPECT_TRUE(out.magnetized_target_id == 42u);
    EXPECT_NEAR(out.aim_world_point.x, 0.6f, 1e-4f);
    EXPECT_NEAR(out.aim_yaw_xz_rad, std::atan2(0.6f, 10.0f), 1e-4f);
}

void TestMultiLockWaypointSynthesis() {
    FirstPersonAimConfig cfg{};
    cfg.mode = FirstPersonAimMode::EyeLevelFirstPerson;
    cfg.max_multi_lock_targets = 5;
    cfg.multi_lock_cone_rad = 0.15f;
    FirstPersonAimController ctrl(cfg);

    FakeTargetProvider targets;
    targets.items = {
        {101u, {0.0f, 1.15f, -10.0f}, 0.5f, false, true},
        {102u, {3.0f, 1.15f, -10.0f}, 0.5f, false, true},
        {103u, {-3.0f, 1.15f, -10.0f}, 0.5f, false, true},
    };

    FirstPersonAimInput in{};
    in.player_pos = {0.0f, 0.0f, 0.0f};
    in.active_gadget = AimGadgetClass::MultiWaypointPath;
    in.aim_button_held = true;
    in.look_is_absolute_delta = true;

    // Frame 1: lock target 101 straight ahead
    auto out = ctrl.Update(in, &targets);
    EXPECT_TRUE(out.multi_lock_nodes.size() == 1);
    EXPECT_TRUE(out.multi_lock_nodes[0].target_id == 101u);

    // Frame 2: pan right to lock 102
    in.look_x = std::atan2(3.0f, 10.0f);
    out = ctrl.Update(in, &targets);
    EXPECT_TRUE(out.multi_lock_nodes.size() == 2);
    EXPECT_TRUE(out.multi_lock_nodes[1].target_id == 102u);

    // Frame 3: pan left to lock 103
    in.look_x = -2.0f * std::atan2(3.0f, 10.0f);
    out = ctrl.Update(in, &targets);
    EXPECT_TRUE(out.multi_lock_nodes.size() == 3);
    EXPECT_TRUE(out.multi_lock_nodes[2].target_id == 103u);

    // Frame 4: release to emit ordered waypoint buffer (player + 3 targets = 4 points)
    in.look_x = 0.0f;
    in.fire_or_release_triggered = true;
    out = ctrl.Update(in, &targets);
    EXPECT_TRUE(out.synthesized_waypoints.size() == 4);
    EXPECT_NEAR(out.synthesized_waypoints[1].x, 0.0f, 1e-4f);
    EXPECT_NEAR(out.synthesized_waypoints[2].x, 3.0f, 1e-4f);
    EXPECT_NEAR(out.synthesized_waypoints[3].x, -3.0f, 1e-4f);
    EXPECT_TRUE(out.multi_lock_nodes.empty());
}

void TestOverheadFallbackAndDualStakeCap() {
    FirstPersonAimConfig cfg{};
    cfg.mode = FirstPersonAimMode::EyeLevelFirstPerson;
    FirstPersonAimController ctrl(cfg);

    FakeTargetProvider targets;
    targets.items = {
        {1u, {0.0f, 1.15f, -8.0f}, 0.5f, true, true},
        {2u, {2.0f, 1.15f, -8.0f}, 0.5f, true, true},
        {3u, {4.0f, 1.15f, -8.0f}, 0.5f, true, true},
        {4u, {0.0f, 1.15f, -8.0f}, 0.5f, false, true},  // Non-stake ignored in DualStakeTether
    };

    FirstPersonAimInput in{};
    in.active_gadget = AimGadgetClass::DualStakeTether;
    in.aim_button_held = true;
    in.look_is_absolute_delta = true;

    auto out = ctrl.Update(in, &targets);
    EXPECT_TRUE(out.multi_lock_nodes.size() == 1);
    EXPECT_TRUE(out.multi_lock_nodes[0].target_id == 1u);

    in.look_x = std::atan2(2.0f, 8.0f);
    out = ctrl.Update(in, &targets);
    EXPECT_TRUE(out.multi_lock_nodes.size() == 2);

    // Attempt to lock 3rd stake: must stay capped at 2
    in.look_x = std::atan2(4.0f, 8.0f) - std::atan2(2.0f, 8.0f);
    out = ctrl.Update(in, &targets);
    EXPECT_TRUE(out.multi_lock_nodes.size() == 2);

    // One-button overhead fallback toggle for blind corners
    in.look_x = 0.0f;
    in.toggle_overhead_fallback_pressed = true;
    out = ctrl.Update(in, &targets);
    EXPECT_TRUE(!out.override_active);
    EXPECT_TRUE(out.overhead_fallback_active);
}

void TestSettingsCodecAndHudGeometry() {
    EXPECT_TRUE(ParseFirstPersonAimMode("off") == FirstPersonAimMode::Off);
    EXPECT_TRUE(ParseFirstPersonAimMode("eye") == FirstPersonAimMode::EyeLevelFirstPerson);
    EXPECT_TRUE(ParseFirstPersonAimMode("shoulder") == FirstPersonAimMode::TightOverShoulder);
    EXPECT_TRUE(ParseFirstPersonAimMode("unknown") == FirstPersonAimMode::Off);

    FirstPersonAimMode parsed = FirstPersonAimMode::Off;
    EXPECT_TRUE(TryParseFirstPersonAimCliArg("--first-person-aim=eye", parsed));
    EXPECT_TRUE(parsed == FirstPersonAimMode::EyeLevelFirstPerson);
    EXPECT_TRUE(!TryParseFirstPersonAimCliArg("--other-flag=1", parsed));

    FirstPersonAimConfig cfg{};
    cfg.mode = FirstPersonAimMode::EyeLevelFirstPerson;
    FirstPersonAimController ctrl(cfg);

    FakeTargetProvider targets;
    targets.items.push_back({7u, {0.0f, 1.15f, -10.0f}, 0.5f, false, true});

    FirstPersonAimInput in{};
    in.active_gadget = AimGadgetClass::MultiWaypointPath;
    in.aim_button_held = true;
    in.dt_seconds = 0.05f;
    const auto aim_out = ctrl.Update(in, &targets);

    const auto hud = BuildFirstPersonAimHudGeometry(aim_out, 16.0f / 9.0f);
    EXPECT_TRUE(hud.visible);
    EXPECT_TRUE(hud.locked_highlight);
    EXPECT_TRUE(hud.reticle_quads.size() == 5);
    EXPECT_TRUE(hud.lock_pips.size() == 1);
    EXPECT_TRUE(hud.lock_pips[0].sequence_index == 1);
}

}  // namespace

int main() {
    TestClassicOffParity();
    TestEyeLevelAndShoulderTransforms();
    TestIndoorCeilingPitchClamp();
    TestCutsceneAndUnsupportedGadgetYield();
    TestReticleMagnetismAndXzYaw();
    TestMultiLockWaypointSynthesis();
    TestOverheadFallbackAndDualStakeCap();
    TestSettingsCodecAndHudGeometry();

    if (g_failures == 0) {
        std::printf("ALL 8 FIRST-PERSON AIM SUITES PASSED\n");
        return EXIT_SUCCESS;
    }
    std::fprintf(stderr, "%d FAILURE(S)\n", g_failures);
    return EXIT_FAILURE;
}
