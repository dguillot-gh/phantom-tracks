#pragma once

#include "../../../engine/remaster/camera/third_person_camera.hpp"
#include "../../../engine/remaster/camera/third_person_camera_config_codec.hpp"

namespace ntr::backend {

// Default collision provider returning no hit until room collision meshes/grids are exposed.
class PassthroughCameraCollisionProvider final : public remaster::camera::ICameraCollisionProvider {
public:
    remaster::camera::CollisionHit SphereCast(const remaster::camera::Vec3&,
                                              const remaster::camera::Vec3&,
                                              float max_distance,
                                              float) const override;
};

// Default target-lock provider returning empty until live actor lock-on world coordinates are wired.
class NullTargetLockProvider final : public remaster::camera::ITargetLockProvider {
public:
    std::optional<remaster::camera::LockOnTargetInfo> GetActiveTarget() const override;
};

// Decoupled backend adapter wrapping ThirdPersonCameraRig behind the existing camera override hook.
// When config.mode == ClassicTopDown (0, default), Update() returns override_active=false immediately.
class ThirdPersonCameraAdapter {
public:
    ThirdPersonCameraAdapter() = default;

    void SetMode(int raw_mode) noexcept;
    bool ApplySetting(std::string_view key, std::string_view value) noexcept;
    void SetConfig(const remaster::camera::ThirdPersonCameraConfig& cfg);
    const remaster::camera::ThirdPersonCameraConfig& GetConfig() const noexcept { return rig_.GetConfig(); }

    void SetCollisionProvider(const remaster::camera::ICameraCollisionProvider* provider) noexcept {
        collision_ = provider;
    }
    void SetTargetLockProvider(const remaster::camera::ITargetLockProvider* provider) noexcept {
        target_lock_ = provider;
    }

    void SnapBehindPlayer(const remaster::camera::PlayerCameraAnchor& anchor);

    remaster::camera::CameraRigOutput Update(float dt_seconds,
                                             float viewport_aspect,
                                             const remaster::camera::CameraInputState& input,
                                             const remaster::camera::PlayerCameraAnchor& anchor);

    remaster::camera::Vec2 RemapLeftStickToWorldXZ(const remaster::camera::Vec2& left_stick) const noexcept;

private:
    remaster::camera::ThirdPersonCameraRig rig_{};
    PassthroughCameraCollisionProvider passthrough_collision_{};
    NullTargetLockProvider null_target_lock_{};
    const remaster::camera::ICameraCollisionProvider* collision_ = nullptr;
    const remaster::camera::ITargetLockProvider* target_lock_ = nullptr;
};

}  // namespace ntr::backend
