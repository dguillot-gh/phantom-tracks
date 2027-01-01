// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace remaster::camera {

enum class FirstPersonAimMode : uint8_t {
    Off = 0,
    EyeLevelFirstPerson = 1,
    TightOverShoulder = 2,
};

enum class AimGadgetClass : uint8_t {
    None = 0,
    DirectProjectile = 1,
    DirectionalStream = 2,
    PointAnchorTether = 3,
    MultiWaypointPath = 4,
    DualStakeTether = 5,
};

struct AimVec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct AimMat4 {
    // Column-major 4x4 matrix compatible with OpenGL / GLES.
    std::array<float, 16> m = {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f,
    };
};

struct AimTargetCandidate {
    uint32_t id = 0;
    AimVec3 world_pos{};
    float radius = 0.5f;
    bool is_stake = false;
    bool is_valid = false;
};

struct AimRayHit {
    bool hit = false;
    AimVec3 world_pos{};
    float distance = 0.0f;
};

class IAimTargetProvider {
public:
    virtual ~IAimTargetProvider() = default;
    virtual void GatherCandidates(std::vector<AimTargetCandidate>& out_candidates) const = 0;
};

class IAimRayProvider {
public:
    virtual ~IAimRayProvider() = default;
    virtual AimRayHit CastRay(AimVec3 origin, AimVec3 direction, float max_distance) const = 0;
};

struct FirstPersonAimConfig {
    FirstPersonAimMode mode = FirstPersonAimMode::Off;
    bool enable_multi_lock_path = true;
    bool enable_reticle_magnetism = true;
    bool hide_player_mesh_in_eye_level = true;
    bool bypass_box_test_culling = true;

    float eye_height_offset = 1.15f;
    float eye_forward_offset = 0.22f;
    float shoulder_right_offset = 0.42f;
    float shoulder_back_offset = 1.35f;

    // Clamped vertical pitch to avoid exposing unmodeled dungeon ceilings.
    float pitch_min_rad = -0.35f;
    float pitch_max_rad = 0.35f;
    float indoor_pitch_max_rad = 0.24f;

    float yaw_sensitivity_rad_per_sec = 2.20f;
    float pitch_sensitivity_rad_per_sec = 1.70f;
    bool invert_y = false;

    float fov_y_rad = 0.96f;
    float box_test_fov_scale = 1.75f;
    float near_plane = 0.15f;
    float far_plane = 250.0f;

    float blend_in_speed = 14.0f;
    float blend_out_speed = 12.0f;

    float magnetism_cone_rad = 0.14f;
    float multi_lock_cone_rad = 0.12f;
    uint8_t max_multi_lock_targets = 5;
    float max_aim_distance = 32.0f;
};

struct FirstPersonAimInput {
    AimVec3 player_pos{};
    float player_facing_yaw_rad = 0.0f;
    bool is_indoor_room = false;
    bool cutscene_or_rail_active = false;

    AimGadgetClass active_gadget = AimGadgetClass::None;
    bool aim_button_held = false;
    bool toggle_overhead_fallback_pressed = false;
    bool fire_or_release_triggered = false;
    bool clear_locks_pressed = false;

    // Normalized stick [-1, 1] when look_is_absolute_delta is false,
    // or radian deltas (mouse / gyro) when true.
    float look_x = 0.0f;
    float look_y = 0.0f;
    bool look_is_absolute_delta = false;

    float viewport_aspect = 16.0f / 9.0f;
    float dt_seconds = 1.0f / 60.0f;
};

struct MultiLockNode {
    uint32_t target_id = 0;
    AimVec3 world_pos{};
    float screen_ndc_x = 0.0f;
    float screen_ndc_y = 0.0f;
    bool on_screen = false;
};

struct FirstPersonAimOutput {
    bool override_active = false;
    bool overhead_fallback_active = false;
    bool hide_player_mesh = false;
    bool bypass_box_test = false;
    float blend_alpha = 0.0f;

    AimVec3 camera_pos{};
    AimVec3 camera_forward{};
    float yaw_rad = 0.0f;
    float pitch_rad = 0.0f;

    AimMat4 view_matrix{};
    AimMat4 projection_matrix{};
    AimMat4 box_test_projection_matrix{};

    // World point and planar XZ yaw ready for 2D-plane projectile adapters.
    AimVec3 aim_world_point{};
    float aim_yaw_xz_rad = 0.0f;

    bool has_magnetized_target = false;
    uint32_t magnetized_target_id = 0;

    std::vector<MultiLockNode> multi_lock_nodes;
    std::vector<AimVec3> synthesized_waypoints;
};

class FirstPersonAimController {
public:
    FirstPersonAimController() = default;
    explicit FirstPersonAimController(const FirstPersonAimConfig& config);

    void SetConfig(const FirstPersonAimConfig& config);
    [[nodiscard]] const FirstPersonAimConfig& GetConfig() const noexcept { return config_; }

    void Reset();

    [[nodiscard]] FirstPersonAimOutput Update(
        const FirstPersonAimInput& input,
        const IAimTargetProvider* target_provider = nullptr,
        const IAimRayProvider* ray_provider = nullptr);

    [[nodiscard]] static AimMat4 BuildLookAt(AimVec3 eye, AimVec3 center, AimVec3 up);
    [[nodiscard]] static AimMat4 BuildPerspective(float fov_y_rad, float aspect, float near_z, float far_z);
    [[nodiscard]] static bool ProjectWorldToNdc(
        AimVec3 world_pos,
        const AimMat4& view,
        const AimMat4& proj,
        float& out_ndc_x,
        float& out_ndc_y);

private:
    static float Clamp(float v, float lo, float hi);
    static float WrapAngleRad(float rad);
    static AimVec3 Normalize(AimVec3 v);
    static AimVec3 Cross(AimVec3 a, AimVec3 b);
    static float Dot(AimVec3 a, AimVec3 b);
    static AimVec3 Sub(AimVec3 a, AimVec3 b);
    static AimVec3 Add(AimVec3 a, AimVec3 b);
    static AimVec3 Scale(AimVec3 v, float s);

    void SynthesizeWaypoints(
        AimVec3 player_pos,
        const std::vector<MultiLockNode>& locks,
        std::vector<AimVec3>& out_waypoints) const;

    FirstPersonAimConfig config_{};
    bool was_aiming_ = false;
    bool overhead_fallback_ = false;
    float yaw_rad_ = 0.0f;
    float pitch_rad_ = 0.0f;
    float blend_alpha_ = 0.0f;
    AimGadgetClass last_gadget_ = AimGadgetClass::None;
    std::vector<MultiLockNode> active_locks_;
};

}  // namespace remaster::camera
