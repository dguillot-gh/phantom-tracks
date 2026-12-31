#include "engine/remaster/camera/third_person_camera.hpp"
#include "engine/remaster/camera/third_person_camera_config_codec.hpp"
#include "engine/remaster/camera/third_person_camera_gl_overlay.hpp"

#include <cassert>
#include <cmath>
#include <iostream>

using namespace remaster::camera;

namespace {

class WallCollisionStub final : public ICameraCollisionProvider {
public:
    bool enable_wall = false;
    float wall_dist = 2.0f;

    CollisionHit SphereCast(const Vec3&, const Vec3&, float max_dist, float) const override {
        if (enable_wall && wall_dist < max_dist) {
            return {true, wall_dist, {0.0f, 0.0f, 1.0f}};
        }
        return {false, max_dist, {0.0f, 1.0f, 0.0f}};
    }
};

class TargetLockStub final : public ITargetLockProvider {
public:
    std::optional<LockOnTargetInfo> target;
    std::optional<LockOnTargetInfo> GetActiveTarget() const override { return target; }
};

void TestClassicParityOffByDefault() {
    ThirdPersonCameraRig rig;
    PlayerCameraAnchor anchor{};
    CameraInputState input{};
    const auto out = rig.Update(1.0f / 60.0f, 16.0f / 9.0f, input, anchor);
    assert(rig.GetConfig().mode == CameraStyleMode::ClassicTopDown);
    assert(!out.override_active);
    assert(!out.is_locked_on);
    assert(out.letterbox_blend == 0.0f);
}

void TestCutsceneAutoYield() {
    ThirdPersonCameraConfig cfg;
    cfg.mode = CameraStyleMode::FreeOrbitThirdPerson;
    ThirdPersonCameraRig rig(cfg);

    PlayerCameraAnchor anchor{};
    anchor.cutscene_or_rail_active = true;
    CameraInputState input{};
    const auto out = rig.Update(1.0f / 60.0f, 16.0f / 9.0f, input, anchor);
    assert(!out.override_active);
}

void TestIndoorCeilingPitchClamp() {
    ThirdPersonCameraConfig cfg;
    cfg.mode = CameraStyleMode::FreeOrbitThirdPerson;
    ThirdPersonCameraRig rig(cfg);

    PlayerCameraAnchor anchor{};
    anchor.is_indoor_room = true;
    CameraInputState input{};
    input.right_stick = {0.0f, -1.0f};

    CameraRigOutput out{};
    for (int i = 0; i < 90; ++i) {
        out = rig.Update(1.0f / 60.0f, 16.0f / 9.0f, input, anchor);
    }
    assert(out.override_active);
    assert(out.current_pitch_rad >= cfg.indoor_pitch_min_rad - 1e-4f);
}

void TestSpringArmWallPullbackAndRecovery() {
    ThirdPersonCameraConfig cfg;
    cfg.mode = CameraStyleMode::FreeOrbitThirdPerson;
    ThirdPersonCameraRig rig(cfg);

    PlayerCameraAnchor anchor{};
    CameraInputState input{};
    WallCollisionStub wall;
    wall.enable_wall = true;
    wall.wall_dist = 2.0f;

    CameraRigOutput out{};
    for (int i = 0; i < 30; ++i) {
        out = rig.Update(1.0f / 60.0f, 16.0f / 9.0f, input, anchor, &wall, nullptr);
    }
    assert(out.current_distance < 2.0f);

    wall.enable_wall = false;
    for (int i = 0; i < 120; ++i) {
        out = rig.Update(1.0f / 60.0f, 16.0f / 9.0f, input, anchor, &wall, nullptr);
    }
    assert(out.current_distance > 4.8f);
}

void TestLockOnMidpointAndLetterbox() {
    ThirdPersonCameraConfig cfg;
    cfg.mode = CameraStyleMode::OverShoulderLockOn;
    ThirdPersonCameraRig rig(cfg);

    PlayerCameraAnchor anchor{};
    CameraInputState input{};
    input.target_button_held = true;

    TargetLockStub lock;
    lock.target = LockOnTargetInfo{{10.0f, 0.0f, 0.0f}, 1.4f, true};

    CameraRigOutput out{};
    for (int i = 0; i < 45; ++i) {
        out = rig.Update(1.0f / 60.0f, 16.0f / 9.0f, input, anchor, nullptr, &lock);
    }
    assert(out.is_locked_on);
    assert(out.letterbox_blend > 0.9f);
    // Look target should be shifted toward enemy on +X (35% of 10.0f = 3.5f).
    assert(std::fabs(out.look_target.x - 3.5f) < 1e-3f);

    const auto bars = ComputeLockOnLetterbox(out.letterbox_blend);
    assert(bars.visible);
    assert(bars.bar_height_fraction > 0.08f);
}

void TestBoxTestProjectionWiderThanRenderProjection() {
    ThirdPersonCameraConfig cfg;
    cfg.mode = CameraStyleMode::FreeOrbitThirdPerson;
    ThirdPersonCameraRig rig(cfg);

    PlayerCameraAnchor anchor{};
    CameraInputState input{};
    const auto out = rig.Update(1.0f / 60.0f, 16.0f / 9.0f, input, anchor);
    // Wider FOV produces a smaller projection[5] (1 / tan(fov/2)).
    assert(out.box_test_projection_matrix.m[5] < out.projection_matrix.m[5]);
}

void TestCameraRelativeStickRemap() {
    ThirdPersonCameraConfig cfg;
    cfg.mode = CameraStyleMode::FreeOrbitThirdPerson;
    ThirdPersonCameraRig rig(cfg);

    PlayerCameraAnchor anchor{};
    anchor.facing_yaw_rad = 1.5707963f; // +90 deg (+X forward)
    rig.SnapBehindPlayer(anchor);

    const Vec2 world_move = rig.RemapLeftStickToWorldXZ({0.0f, 1.0f});
    assert(std::fabs(world_move.x - 1.0f) < 1e-4f);
    assert(std::fabs(world_move.y) < 1e-4f);
}

void TestConfigCodecDefaultsAndClamping() {
    ThirdPersonCameraConfig cfg{};
    assert(ModeToInt(cfg.mode) == 0);
    assert(ModeFromInt(99) == CameraStyleMode::ClassicTopDown);

    assert(ApplyConfigKeyValue(cfg, kKeyThirdPersonMode, "2"));
    assert(cfg.mode == CameraStyleMode::OverShoulderLockOn);

    assert(ApplyConfigKeyValue(cfg, kKeyThirdPersonFov, "250.0"));
    assert(cfg.base_vertical_fov_deg <= 85.0f);

    assert(ApplyConfigKeyValue(cfg, kKeyThirdPersonInvertX, "1"));
    assert(cfg.invert_x);

    const std::string ini = SerializeConfigIni(cfg);
    assert(ini.find("camera.third_person_mode=2") != std::string::npos);
}

} // namespace

int main() {
    TestClassicParityOffByDefault();
    TestCutsceneAutoYield();
    TestIndoorCeilingPitchClamp();
    TestSpringArmWallPullbackAndRecovery();
    TestLockOnMidpointAndLetterbox();
    TestBoxTestProjectionWiderThanRenderProjection();
    TestCameraRelativeStickRemap();
    TestConfigCodecDefaultsAndClamping();
    std::cout << "All 8 ThirdPersonCameraRig test suites passed.\n";
    return 0;
}
