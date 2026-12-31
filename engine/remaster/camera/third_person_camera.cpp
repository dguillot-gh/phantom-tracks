#include "third_person_camera.hpp"

#include <algorithm>
#include <cmath>

namespace remaster::camera {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 2.0f * kPi;
constexpr float kDegToRad = kPi / 180.0f;
constexpr float kStickDeadzone = 0.12f;
constexpr float kCollisionProbeRadius = 0.28f;
constexpr float kWallPadding = 0.22f;

float Clamp(float v, float lo, float hi) {
    return std::max(lo, std::min(v, hi));
}

float WrapAngle(float angle) {
    while (angle > kPi) {
        angle -= kTwoPi;
    }
    while (angle < -kPi) {
        angle += kTwoPi;
    }
    return angle;
}

float ExpAlpha(float stiffness, float dt) {
    if (dt <= 0.0f) {
        return 0.0f;
    }
    return 1.0f - std::exp(-stiffness * dt);
}

float Lerp(float a, float b, float t) {
    return a + (b - a) * t;
}

float LerpAngle(float current, float target, float t) {
    const float delta = WrapAngle(target - current);
    return WrapAngle(current + delta * t);
}

Vec3 Add(const Vec3& a, const Vec3& b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

Vec3 Sub(const Vec3& a, const Vec3& b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

Vec3 Scale(const Vec3& v, float s) {
    return {v.x * s, v.y * s, v.z * s};
}

float Dot(const Vec3& a, const Vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x,
    };
}

float Length(const Vec3& v) {
    return std::sqrt(Dot(v, v));
}

Vec3 Normalize(const Vec3& v) {
    const float len = Length(v);
    if (len <= 1e-6f) {
        return {0.0f, 0.0f, 1.0f};
    }
    return Scale(v, 1.0f / len);
}

Mat4 BuildLookAt(const Vec3& eye, const Vec3& target, const Vec3& up) {
    const Vec3 f = Normalize(Sub(target, eye));
    const Vec3 s = Normalize(Cross(f, up));
    const Vec3 u = Cross(s, f);

    Mat4 out{};
    out.m[0] = s.x;
    out.m[1] = u.x;
    out.m[2] = -f.x;
    out.m[3] = 0.0f;

    out.m[4] = s.y;
    out.m[5] = u.y;
    out.m[6] = -f.y;
    out.m[7] = 0.0f;

    out.m[8] = s.z;
    out.m[9] = u.z;
    out.m[10] = -f.z;
    out.m[11] = 0.0f;

    out.m[12] = -Dot(s, eye);
    out.m[13] = -Dot(u, eye);
    out.m[14] = Dot(f, eye);
    out.m[15] = 1.0f;
    return out;
}

Mat4 BuildPerspective(float vfov_deg, float aspect, float near_z, float far_z) {
    const float safe_aspect = std::max(aspect, 0.25f);
    const float safe_fov = Clamp(vfov_deg, 20.0f, 120.0f) * kDegToRad;
    const float f = 1.0f / std::tan(safe_fov * 0.5f);

    Mat4 out{};
    out.m.fill(0.0f);
    out.m[0] = f / safe_aspect;
    out.m[5] = f;
    out.m[10] = (far_z + near_z) / (near_z - far_z);
    out.m[11] = -1.0f;
    out.m[14] = (2.0f * far_z * near_z) / (near_z - far_z);
    return out;
}

} // namespace

ThirdPersonCameraRig::ThirdPersonCameraRig(ThirdPersonCameraConfig config)
    : config_(config),
      pitch_rad_(config.default_pitch_rad),
      desired_distance_(config.follow_distance),
      current_distance_(config.follow_distance) {}

void ThirdPersonCameraRig::SetConfig(const ThirdPersonCameraConfig& config) {
    config_ = config;
    desired_distance_ = Clamp(desired_distance_, config_.min_distance, config_.max_distance);
}

void ThirdPersonCameraRig::SnapBehindPlayer(const PlayerCameraAnchor& anchor) {
    yaw_rad_ = WrapAngle(anchor.facing_yaw_rad);
    const float min_pitch = anchor.is_indoor_room ? config_.indoor_pitch_min_rad
                                                  : config_.pitch_min_rad;
    pitch_rad_ = Clamp(config_.default_pitch_rad, min_pitch, config_.pitch_max_rad);
    desired_distance_ = Clamp(config_.follow_distance, config_.min_distance, config_.max_distance);
    current_distance_ = desired_distance_;
    snap_behind_active_ = false;
    initialized_ = true;
}

CameraRigOutput ThirdPersonCameraRig::Update(float dt_seconds,
                                             float viewport_aspect,
                                             const CameraInputState& input,
                                             const PlayerCameraAnchor& anchor,
                                             const ICameraCollisionProvider* collision,
                                             const ITargetLockProvider* target_lock) {
    CameraRigOutput out{};

    // ClassicTopDown or active cutscenes yield immediately (0.0 ms parity path).
    if (config_.mode == CameraStyleMode::ClassicTopDown || anchor.cutscene_or_rail_active) {
        out.override_active = false;
        return out;
    }

    if (!initialized_) {
        SnapBehindPlayer(anchor);
    }

    const float dt = Clamp(dt_seconds, 0.0f, 0.1f);
    const float min_pitch = anchor.is_indoor_room ? config_.indoor_pitch_min_rad
                                                  : config_.pitch_min_rad;

    // 1. Check active lock-on state.
    std::optional<LockOnTargetInfo> lock_target;
    if (input.target_button_held && target_lock != nullptr) {
        auto candidate = target_lock->GetActiveTarget();
        if (candidate.has_value() && candidate->valid) {
            lock_target = candidate;
        }
    }

    const Vec3 player_focus{
        anchor.position.x,
        anchor.position.y + config_.anchor_height,
        anchor.position.z,
    };

    // 2. Update desired spherical yaw/pitch.
    const bool has_right_stick =
        (std::fabs(input.right_stick.x) > kStickDeadzone) ||
        (std::fabs(input.right_stick.y) > kStickDeadzone);

    if (lock_target.has_value()) {
        // Lock-on framing: align yaw along player -> target vector.
        snap_behind_active_ = false;
        const Vec3 to_target = Sub(lock_target->world_position, anchor.position);
        if (to_target.x * to_target.x + to_target.z * to_target.z > 1e-4f) {
            const float target_yaw = std::atan2(to_target.x, to_target.z);
            yaw_rad_ = LerpAngle(yaw_rad_, target_yaw, ExpAlpha(config_.snap_behind_stiffness, dt));
        }
        pitch_rad_ = Lerp(pitch_rad_,
                          Clamp(config_.default_pitch_rad * 0.85f, min_pitch, config_.pitch_max_rad),
                          ExpAlpha(8.0f, dt));
        out.is_locked_on = true;
    } else {
        if (input.target_button_pressed) {
            snap_behind_active_ = true;
        }

        if (has_right_stick) {
            snap_behind_active_ = false;
            const float sx = config_.invert_x ? -input.right_stick.x : input.right_stick.x;
            const float sy = config_.invert_y ? -input.right_stick.y : input.right_stick.y;
            yaw_rad_ = WrapAngle(yaw_rad_ - sx * config_.yaw_speed_rad_s * dt);
            pitch_rad_ = Clamp(pitch_rad_ + sy * config_.pitch_speed_rad_s * dt,
                               min_pitch,
                               config_.pitch_max_rad);
        } else if (snap_behind_active_) {
            const float alpha = ExpAlpha(config_.snap_behind_stiffness, dt);
            yaw_rad_ = LerpAngle(yaw_rad_, anchor.facing_yaw_rad, alpha);
            pitch_rad_ = Lerp(pitch_rad_,
                              Clamp(config_.default_pitch_rad, min_pitch, config_.pitch_max_rad),
                              alpha);
            if (std::fabs(WrapAngle(anchor.facing_yaw_rad - yaw_rad_)) < 0.02f) {
                snap_behind_active_ = false;
            }
        } else if (anchor.is_moving && config_.mode == CameraStyleMode::FreeOrbitThirdPerson) {
            // Gentle lazy follow while moving without right-stick input.
            yaw_rad_ = LerpAngle(yaw_rad_,
                                 anchor.facing_yaw_rad,
                                 ExpAlpha(config_.auto_follow_stiffness, dt));
        }
    }

    // 3. Compute desired boom length and optional zoom adjustment.
    desired_distance_ = Clamp(desired_distance_ + input.zoom_delta,
                              config_.min_distance,
                              config_.max_distance);
    const float target_boom = out.is_locked_on ? config_.lock_on_distance : desired_distance_;

    // 4. Compute look target (player focus, or weighted midpoint during lock-on).
    Vec3 look_target = player_focus;
    if (lock_target.has_value()) {
        const Vec3 target_focus{
            lock_target->world_position.x,
            lock_target->world_position.y + lock_target->focus_height,
            lock_target->world_position.z,
        };
        look_target = Add(Scale(player_focus, 0.65f), Scale(target_focus, 0.35f));
    }

    // 5. Spherical offset from focus -> ideal eye position (behind player along -forward).
    const float cos_pitch = std::cos(pitch_rad_);
    const Vec3 forward_dir{
        std::sin(yaw_rad_) * cos_pitch,
        -std::sin(pitch_rad_),
        std::cos(yaw_rad_) * cos_pitch,
    };
    const Vec3 boom_dir = Normalize(Scale(forward_dir, -1.0f));
    const Vec3 right_dir = Normalize(Cross(forward_dir, {0.0f, 1.0f, 0.0f}));

    // Subtle right-shoulder offset in OverShoulderLockOn mode or during active lock-on.
    const bool apply_shoulder =
        out.is_locked_on || config_.mode == CameraStyleMode::OverShoulderLockOn;
    const Vec3 shoulder_origin =
        apply_shoulder ? Add(player_focus, Scale(right_dir, config_.shoulder_offset_x))
                       : player_focus;

    // 6. Spring-arm wall/ceiling collision pullback.
    float unobstructed_distance = target_boom;
    if (collision != nullptr) {
        const CollisionHit hit =
            collision->SphereCast(shoulder_origin, boom_dir, target_boom, kCollisionProbeRadius);
        if (hit.hit) {
            unobstructed_distance = std::max(0.45f, hit.hit_distance - kWallPadding);
        }
    }

    const float dist_stiffness = (unobstructed_distance < current_distance_)
                                     ? config_.zoom_pull_in_stiffness
                                     : config_.zoom_recover_stiffness;
    current_distance_ = Lerp(current_distance_, unobstructed_distance, ExpAlpha(dist_stiffness, dt));

    const Vec3 eye_pos = Add(shoulder_origin, Scale(boom_dir, current_distance_));

    // 7. Cinematic letterbox blend during lock-on.
    const float target_letterbox =
        (out.is_locked_on && config_.enable_lock_on_letterbox) ? 1.0f : 0.0f;
    letterbox_blend_ = Lerp(letterbox_blend_, target_letterbox, ExpAlpha(10.0f, dt));

    // 8. Build final matrices (including inflated BOX_TEST frustum for DS GX hardware culling).
    out.override_active = true;
    out.eye_position = eye_pos;
    out.look_target = look_target;
    out.up_vector = {0.0f, 1.0f, 0.0f};
    out.view_matrix = BuildLookAt(eye_pos, look_target, out.up_vector);
    out.projection_matrix = BuildPerspective(
        config_.base_vertical_fov_deg, viewport_aspect, config_.near_plane, config_.far_plane);
    out.box_test_projection_matrix = BuildPerspective(
        config_.base_vertical_fov_deg * config_.box_test_fov_scale,
        viewport_aspect,
        config_.near_plane,
        config_.far_plane * 1.5f);
    out.current_yaw_rad = yaw_rad_;
    out.current_pitch_rad = pitch_rad_;
    out.current_distance = current_distance_;
    out.letterbox_blend = letterbox_blend_;
    return out;
}

Vec2 ThirdPersonCameraRig::RemapLeftStickToWorldXZ(const Vec2& left_stick) const noexcept {
    if (!config_.camera_relative_movement) {
        return left_stick;
    }

    const float s = std::sin(yaw_rad_);
    const float c = std::cos(yaw_rad_);
    return {
        left_stick.y * s + left_stick.x * c,
        left_stick.y * c - left_stick.x * s,
    };
}

} // namespace remaster::camera
