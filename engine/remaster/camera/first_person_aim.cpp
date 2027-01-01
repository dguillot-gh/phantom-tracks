// SPDX-License-Identifier: GPL-3.0-or-later
#include "first_person_aim.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace remaster::camera {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 2.0f * kPi;
constexpr float kEpsilon = 1e-6f;
constexpr float kMaxPerspectiveFovRad = 2.60f;  // ~149 deg safety cap for BOX_TEST inflation

bool IsSupportedGadget(AimGadgetClass gadget) {
    return gadget != AimGadgetClass::None;
}

bool GadgetSupportsMultiLock(AimGadgetClass gadget) {
    return gadget == AimGadgetClass::MultiWaypointPath ||
           gadget == AimGadgetClass::DualStakeTether;
}

}  // namespace

FirstPersonAimController::FirstPersonAimController(const FirstPersonAimConfig& config)
    : config_(config) {}

void FirstPersonAimController::SetConfig(const FirstPersonAimConfig& config) {
    config_ = config;
    if (config_.mode == FirstPersonAimMode::Off) {
        Reset();
    }
}

void FirstPersonAimController::Reset() {
    was_aiming_ = false;
    overhead_fallback_ = false;
    yaw_rad_ = 0.0f;
    pitch_rad_ = 0.0f;
    blend_alpha_ = 0.0f;
    last_gadget_ = AimGadgetClass::None;
    active_locks_.clear();
}

float FirstPersonAimController::Clamp(float v, float lo, float hi) {
    return std::max(lo, std::min(v, hi));
}

float FirstPersonAimController::WrapAngleRad(float rad) {
    while (rad > kPi) {
        rad -= kTwoPi;
    }
    while (rad < -kPi) {
        rad += kTwoPi;
    }
    return rad;
}

AimVec3 FirstPersonAimController::Normalize(AimVec3 v) {
    const float len_sq = v.x * v.x + v.y * v.y + v.z * v.z;
    if (len_sq <= kEpsilon * kEpsilon) {
        return {0.0f, 0.0f, -1.0f};
    }
    const float inv_len = 1.0f / std::sqrt(len_sq);
    return {v.x * inv_len, v.y * inv_len, v.z * inv_len};
}

AimVec3 FirstPersonAimController::Cross(AimVec3 a, AimVec3 b) {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x,
    };
}

float FirstPersonAimController::Dot(AimVec3 a, AimVec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

AimVec3 FirstPersonAimController::Sub(AimVec3 a, AimVec3 b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

AimVec3 FirstPersonAimController::Add(AimVec3 a, AimVec3 b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

AimVec3 FirstPersonAimController::Scale(AimVec3 v, float s) {
    return {v.x * s, v.y * s, v.z * s};
}

AimMat4 FirstPersonAimController::BuildLookAt(AimVec3 eye, AimVec3 center, AimVec3 up) {
    const AimVec3 f = Normalize(Sub(center, eye));
    const AimVec3 s = Normalize(Cross(f, up));
    const AimVec3 u = Cross(s, f);

    AimMat4 mat{};
    mat.m = {
        s.x,  u.x, -f.x, 0.0f,
        s.y,  u.y, -f.y, 0.0f,
        s.z,  u.z, -f.z, 0.0f,
        -Dot(s, eye), -Dot(u, eye), Dot(f, eye), 1.0f,
    };
    return mat;
}

AimMat4 FirstPersonAimController::BuildPerspective(float fov_y_rad, float aspect, float near_z, float far_z) {
    const float safe_aspect = std::max(0.1f, aspect);
    const float safe_fov = Clamp(fov_y_rad, 0.1f, kMaxPerspectiveFovRad);
    const float safe_near = std::max(0.01f, near_z);
    const float safe_far = std::max(safe_near + 0.1f, far_z);

    const float tan_half = std::tan(safe_fov * 0.5f);
    const float f = 1.0f / std::max(kEpsilon, tan_half);
    const float nf = 1.0f / (safe_near - safe_far);

    AimMat4 mat{};
    mat.m = {
        f / safe_aspect, 0.0f, 0.0f, 0.0f,
        0.0f, f, 0.0f, 0.0f,
        0.0f, 0.0f, (safe_far + safe_near) * nf, -1.0f,
        0.0f, 0.0f, (2.0f * safe_far * safe_near) * nf, 0.0f,
    };
    return mat;
}

bool FirstPersonAimController::ProjectWorldToNdc(
    AimVec3 world_pos,
    const AimMat4& view,
    const AimMat4& proj,
    float& out_ndc_x,
    float& out_ndc_y) {
    // View-space transform: v = view * [world_pos, 1]
    const float vx = view.m[0] * world_pos.x + view.m[4] * world_pos.y + view.m[8] * world_pos.z + view.m[12];
    const float vy = view.m[1] * world_pos.x + view.m[5] * world_pos.y + view.m[9] * world_pos.z + view.m[13];
    const float vz = view.m[2] * world_pos.x + view.m[6] * world_pos.y + view.m[10] * world_pos.z + view.m[14];
    const float vw = view.m[3] * world_pos.x + view.m[7] * world_pos.y + view.m[11] * world_pos.z + view.m[15];

    // Clip-space transform: c = proj * v
    const float cx = proj.m[0] * vx + proj.m[4] * vy + proj.m[8] * vz + proj.m[12] * vw;
    const float cy = proj.m[1] * vx + proj.m[5] * vy + proj.m[9] * vz + proj.m[13] * vw;
    const float cz = proj.m[2] * vx + proj.m[6] * vy + proj.m[10] * vz + proj.m[14] * vw;
    const float cw = proj.m[3] * vx + proj.m[7] * vy + proj.m[11] * vz + proj.m[15] * vw;

    if (cw <= kEpsilon) {
        out_ndc_x = 0.0f;
        out_ndc_y = 0.0f;
        return false;
    }

    const float inv_w = 1.0f / cw;
    out_ndc_x = cx * inv_w;
    out_ndc_y = cy * inv_w;
    const float ndc_z = cz * inv_w;
    return (out_ndc_x >= -1.0f && out_ndc_x <= 1.0f &&
            out_ndc_y >= -1.0f && out_ndc_y <= 1.0f &&
            ndc_z >= -1.0f && ndc_z <= 1.0f);
}

void FirstPersonAimController::SynthesizeWaypoints(
    AimVec3 player_pos,
    const std::vector<MultiLockNode>& locks,
    std::vector<AimVec3>& out_waypoints) const {
    out_waypoints.clear();
    if (locks.empty()) {
        return;
    }
    out_waypoints.reserve(locks.size() + 1);
    out_waypoints.push_back(player_pos);
    for (const auto& node : locks) {
        out_waypoints.push_back(node.world_pos);
    }
}

FirstPersonAimOutput FirstPersonAimController::Update(
    const FirstPersonAimInput& input,
    const IAimTargetProvider* target_provider,
    const IAimRayProvider* ray_provider) {
    FirstPersonAimOutput out{};

    if (config_.mode == FirstPersonAimMode::Off) {
        Reset();
        return out;
    }

    const float dt = Clamp(input.dt_seconds, 0.0f, 0.1f);

    if (input.active_gadget != last_gadget_) {
        active_locks_.clear();
        overhead_fallback_ = false;
        last_gadget_ = input.active_gadget;
    }

    if (input.clear_locks_pressed) {
        active_locks_.clear();
    }

    if (input.toggle_overhead_fallback_pressed && input.aim_button_held &&
        IsSupportedGadget(input.active_gadget)) {
        overhead_fallback_ = !overhead_fallback_;
    }

    const bool can_aim =
        IsSupportedGadget(input.active_gadget) &&
        input.aim_button_held &&
        !input.cutscene_or_rail_active &&
        !overhead_fallback_;

    if (!can_aim) {
        // If releasing fire while still holding queued locks, emit waypoints before clearing.
        if (input.fire_or_release_triggered && !active_locks_.empty()) {
            SynthesizeWaypoints(input.player_pos, active_locks_, out.synthesized_waypoints);
            active_locks_.clear();
        }
        if (!input.aim_button_held || input.cutscene_or_rail_active) {
            overhead_fallback_ = false;
            active_locks_.clear();
        }
        blend_alpha_ = Clamp(blend_alpha_ - config_.blend_out_speed * dt, 0.0f, 1.0f);
        was_aiming_ = false;
        out.override_active = false;
        out.overhead_fallback_active = overhead_fallback_;
        out.blend_alpha = blend_alpha_;
        return out;
    }

    // Initialize orientation from player facing on first frame of aiming.
    if (!was_aiming_) {
        yaw_rad_ = WrapAngleRad(input.player_facing_yaw_rad);
        pitch_rad_ = 0.0f;
        was_aiming_ = true;
    }

    const float y_sign = config_.invert_y ? -1.0f : 1.0f;
    if (input.look_is_absolute_delta) {
        yaw_rad_ = WrapAngleRad(yaw_rad_ + input.look_x);
        pitch_rad_ += input.look_y * y_sign;
    } else {
        yaw_rad_ = WrapAngleRad(yaw_rad_ + input.look_x * config_.yaw_sensitivity_rad_per_sec * dt);
        pitch_rad_ += input.look_y * y_sign * config_.pitch_sensitivity_rad_per_sec * dt;
    }

    const float effective_pitch_max =
        input.is_indoor_room ? std::min(config_.pitch_max_rad, config_.indoor_pitch_max_rad)
                             : config_.pitch_max_rad;
    pitch_rad_ = Clamp(pitch_rad_, config_.pitch_min_rad, effective_pitch_max);

    blend_alpha_ = Clamp(blend_alpha_ + config_.blend_in_speed * dt, 0.0f, 1.0f);

    // Compute camera basis: yaw = 0 faces -Z, positive yaw turns right (+X).
    const float cos_pitch = std::cos(pitch_rad_);
    const float sin_pitch = std::sin(pitch_rad_);
    const float sin_yaw = std::sin(yaw_rad_);
    const float cos_yaw = std::cos(yaw_rad_);

    const AimVec3 forward = Normalize({
        sin_yaw * cos_pitch,
        sin_pitch,
        -cos_yaw * cos_pitch,
    });
    const AimVec3 flat_forward = Normalize({sin_yaw, 0.0f, -cos_yaw});
    const AimVec3 world_up{0.0f, 1.0f, 0.0f};
    const AimVec3 right = Normalize(Cross(flat_forward, world_up));

    AimVec3 cam_pos = {
        input.player_pos.x,
        input.player_pos.y + config_.eye_height_offset,
        input.player_pos.z,
    };

    if (config_.mode == FirstPersonAimMode::EyeLevelFirstPerson) {
        cam_pos = Add(cam_pos, Scale(flat_forward, config_.eye_forward_offset));
    } else {
        cam_pos = Add(cam_pos, Scale(right, config_.shoulder_right_offset));
        cam_pos = Sub(cam_pos, Scale(flat_forward, config_.shoulder_back_offset));
    }

    const AimVec3 look_center = Add(cam_pos, forward);
    const AimMat4 view = BuildLookAt(cam_pos, look_center, world_up);
    const AimMat4 proj = BuildPerspective(
        config_.fov_y_rad, input.viewport_aspect, config_.near_plane, config_.far_plane);
    const AimMat4 box_proj = BuildPerspective(
        config_.fov_y_rad * config_.box_test_fov_scale,
        input.viewport_aspect,
        config_.near_plane,
        config_.far_plane);

    // Resolve world aim point via ray provider or ground-plane fallback.
    AimVec3 aim_world = Add(cam_pos, Scale(forward, config_.max_aim_distance));
    if (ray_provider != nullptr) {
        const AimRayHit hit = ray_provider->CastRay(cam_pos, forward, config_.max_aim_distance);
        if (hit.hit) {
            aim_world = hit.world_pos;
        }
    } else if (forward.y < -0.02f) {
        const float t = (input.player_pos.y - cam_pos.y) / forward.y;
        if (t > 0.0f && t < config_.max_aim_distance) {
            aim_world = Add(cam_pos, Scale(forward, t));
        }
    }

    // Gather candidate targets for soft magnetism and multi-lock pathing.
    std::vector<AimTargetCandidate> candidates;
    if (target_provider != nullptr) {
        target_provider->GatherCandidates(candidates);
    }

    bool has_mag = false;
    uint32_t mag_id = 0;
    float best_mag_angle = config_.magnetism_cone_rad;
    AimVec3 mag_world = aim_world;

    const bool multi_lock_enabled =
        config_.enable_multi_lock_path && GadgetSupportsMultiLock(input.active_gadget);
    const uint8_t lock_cap =
        (input.active_gadget == AimGadgetClass::DualStakeTether)
            ? static_cast<uint8_t>(2)
            : config_.max_multi_lock_targets;

    float best_lock_angle = config_.multi_lock_cone_rad;
    const AimTargetCandidate* best_lock_candidate = nullptr;

    for (const auto& c : candidates) {
        if (!c.is_valid) {
            continue;
        }
        if (input.active_gadget == AimGadgetClass::DualStakeTether && !c.is_stake) {
            continue;
        }
        const AimVec3 to_target = Sub(c.world_pos, cam_pos);
        const float dist = std::sqrt(Dot(to_target, to_target));
        if (dist <= kEpsilon || dist > config_.max_aim_distance) {
            continue;
        }
        const AimVec3 dir = Scale(to_target, 1.0f / dist);
        const float cos_angle = Clamp(Dot(forward, dir), -1.0f, 1.0f);
        const float angle = std::acos(cos_angle);

        if (config_.enable_reticle_magnetism && angle < best_mag_angle) {
            best_mag_angle = angle;
            has_mag = true;
            mag_id = c.id;
            mag_world = c.world_pos;
        }

        if (multi_lock_enabled && active_locks_.size() < lock_cap && angle < best_lock_angle) {
            const bool already_locked = std::any_of(
                active_locks_.begin(),
                active_locks_.end(),
                [&](const MultiLockNode& n) { return n.target_id == c.id; });
            if (!already_locked) {
                best_lock_angle = angle;
                best_lock_candidate = &c;
            }
        }
    }

    if (has_mag) {
        aim_world = mag_world;
    }

    if (best_lock_candidate != nullptr) {
        MultiLockNode node{};
        node.target_id = best_lock_candidate->id;
        node.world_pos = best_lock_candidate->world_pos;
        active_locks_.push_back(node);
    }

    // Refresh NDC screen positions for HUD pip rendering.
    for (auto& node : active_locks_) {
        node.on_screen = ProjectWorldToNdc(
            node.world_pos, view, proj, node.screen_ndc_x, node.screen_ndc_y);
    }

    if (input.fire_or_release_triggered && multi_lock_enabled && !active_locks_.empty()) {
        SynthesizeWaypoints(input.player_pos, active_locks_, out.synthesized_waypoints);
        active_locks_.clear();
    }

    // Compute planar XZ aim yaw from player position toward aim_world.
    const float dx = aim_world.x - input.player_pos.x;
    const float dz = aim_world.z - input.player_pos.z;
    const float aim_yaw_xz = (dx * dx + dz * dz > kEpsilon * kEpsilon)
                                 ? std::atan2(dx, -dz)
                                 : yaw_rad_;

    out.override_active = true;
    out.overhead_fallback_active = false;
    out.hide_player_mesh =
        (config_.mode == FirstPersonAimMode::EyeLevelFirstPerson) &&
        config_.hide_player_mesh_in_eye_level;
    out.bypass_box_test = config_.bypass_box_test_culling;
    out.blend_alpha = blend_alpha_;
    out.camera_pos = cam_pos;
    out.camera_forward = forward;
    out.yaw_rad = yaw_rad_;
    out.pitch_rad = pitch_rad_;
    out.view_matrix = view;
    out.projection_matrix = proj;
    out.box_test_projection_matrix = box_proj;
    out.aim_world_point = aim_world;
    out.aim_yaw_xz_rad = WrapAngleRad(aim_yaw_xz);
    out.has_magnetized_target = has_mag;
    out.magnetized_target_id = mag_id;
    out.multi_lock_nodes = active_locks_;
    return out;
}

}  // namespace remaster::camera
