#include "third_person_camera_adapter.hpp"

namespace ntr::backend {

remaster::camera::CollisionHit PassthroughCameraCollisionProvider::SphereCast(
    const remaster::camera::Vec3&,
    const remaster::camera::Vec3&,
    float max_distance,
    float) const {
    return {false, max_distance, {0.0f, 1.0f, 0.0f}};
}

std::optional<remaster::camera::LockOnTargetInfo> NullTargetLockProvider::GetActiveTarget() const {
    return std::nullopt;
}

void ThirdPersonCameraAdapter::SetMode(int raw_mode) noexcept {
    auto cfg = rig_.GetConfig();
    cfg.mode = remaster::camera::ModeFromInt(raw_mode);
    rig_.SetConfig(cfg);
}

bool ThirdPersonCameraAdapter::ApplySetting(std::string_view key, std::string_view value) noexcept {
    auto cfg = rig_.GetConfig();
    if (!remaster::camera::ApplyConfigKeyValue(cfg, key, value)) {
        return false;
    }
    rig_.SetConfig(cfg);
    return true;
}

void ThirdPersonCameraAdapter::SetConfig(const remaster::camera::ThirdPersonCameraConfig& cfg) {
    rig_.SetConfig(remaster::camera::SanitizeConfig(cfg));
}

void ThirdPersonCameraAdapter::SnapBehindPlayer(const remaster::camera::PlayerCameraAnchor& anchor) {
    rig_.SnapBehindPlayer(anchor);
}

remaster::camera::CameraRigOutput ThirdPersonCameraAdapter::Update(
    float dt_seconds,
    float viewport_aspect,
    const remaster::camera::CameraInputState& input,
    const remaster::camera::PlayerCameraAnchor& anchor) {
    // ClassicTopDown (0) short-circuits immediately for 0.0 ms parity.
    if (rig_.GetConfig().mode == remaster::camera::CameraStyleMode::ClassicTopDown) {
        return {};
    }
    const auto* col = collision_ ? collision_ : &passthrough_collision_;
    const auto* lock = target_lock_ ? target_lock_ : &null_target_lock_;
    return rig_.Update(dt_seconds, viewport_aspect, input, anchor, col, lock);
}

remaster::camera::Vec2 ThirdPersonCameraAdapter::RemapLeftStickToWorldXZ(
    const remaster::camera::Vec2& left_stick) const noexcept {
    if (rig_.GetConfig().mode == remaster::camera::CameraStyleMode::ClassicTopDown) {
        return left_stick;
    }
    return rig_.RemapLeftStickToWorldXZ(left_stick);
}

}  // namespace ntr::backend
