#pragma once

#include <array>
#include <cstdint>
#include <optional>

namespace remaster::camera {

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;
};

// Column-major 4x4 matrix matching OpenGL / GLES 3.2 and DS GX fixed-point conversion.
struct Mat4 {
    std::array<float, 16> m{
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f,
    };
};

// ClassicTopDown is always the default (0) to preserve 0.0 ms Classic parity.
enum class CameraStyleMode : std::uint8_t {
    ClassicTopDown = 0,
    FreeOrbitThirdPerson = 1,   // Wide behind-player boom + gentle auto-align while moving
    OverShoulderLockOn = 2,     // Tighter over-shoulder boom + L/ZL lock-on framing
};

struct ThirdPersonCameraConfig {
    CameraStyleMode mode = CameraStyleMode::ClassicTopDown;

    // Spherical boom distances (in DS world units; 1 tile ~= 1.0f normalized).
    float follow_distance = 5.2f;
    float min_distance = 1.6f;
    float max_distance = 9.0f;
    float lock_on_distance = 4.4f;

    // Vertical target anchor above player feet (head/shoulder focus).
    float anchor_height = 1.15f;
    float shoulder_offset_x = 0.45f;  // Subtle right-shoulder offset during lock-on.

    // Pitch limits in radians (negative tilts camera upward toward horizon/sky).
    // Interior/dungeon rooms clamp tighter to hide missing DS ceilings.
    float pitch_min_rad = -0.18f;     // ~ -10 deg (slight upward look)
    float pitch_max_rad = 0.78f;      // ~ +45 deg (elevated view)
    float default_pitch_rad = 0.24f;  // ~ +14 deg low horizon angle
    float indoor_pitch_min_rad = 0.08f;

    // Controls and damping.
    float yaw_speed_rad_s = 2.6f;
    float pitch_speed_rad_s = 1.9f;
    float auto_follow_stiffness = 2.2f;   // Gentle trail behind movement when stick is idle
    float snap_behind_stiffness = 14.0f;  // Crisp target-tap center-behind-player snap
    float zoom_pull_in_stiffness = 24.0f; // Fast wall-collision pullback
    float zoom_recover_stiffness = 6.0f;  // Smooth recovery after clearing obstacle

    // Widescreen Hor+ projection and DS GX hardware culling compensation.
    float base_vertical_fov_deg = 52.0f;
    float near_plane = 0.15f;
    float far_plane = 320.0f;
    float box_test_fov_scale = 1.45f;     // Inflates DS BOX_TEST clip volume to stop pop-in

    bool invert_x = false;
    bool invert_y = false;
    bool camera_relative_movement = true;
    bool enable_lock_on_letterbox = true;
};

struct CameraInputState {
    Vec2 right_stick{0.0f, 0.0f};       // [-1, 1] free orbit look
    Vec2 left_stick{0.0f, 0.0f};        // [-1, 1] movement input
    float zoom_delta = 0.0f;            // Optional scroll / shoulder zoom
    bool target_button_pressed = false; // Rising edge (tap to snap behind player)
    bool target_button_held = false;    // Held (lock-on framing when target exists)
};

struct PlayerCameraAnchor {
    Vec3 position{0.0f, 0.0f, 0.0f};
    float facing_yaw_rad = 0.0f;          // Player facing direction in world XZ
    bool is_moving = false;
    bool is_indoor_room = false;          // True in interiors/dungeons lacking full ceilings
    bool cutscene_or_rail_active = false; // Automatically yields to native DS camera
};

struct LockOnTargetInfo {
    Vec3 world_position{0.0f, 0.0f, 0.0f};
    float focus_height = 1.1f;
    bool valid = false;
};

struct CollisionHit {
    bool hit = false;
    float hit_distance = 0.0f;
    Vec3 normal{0.0f, 1.0f, 0.0f};
};

// Decoupled collision interface implemented in backends/ (reads room collision mesh/grid).
class ICameraCollisionProvider {
public:
    virtual ~ICameraCollisionProvider() = default;
    virtual CollisionHit SphereCast(const Vec3& origin,
                                    const Vec3& direction_unit,
                                    float max_distance,
                                    float probe_radius) const = 0;
};

// Decoupled target-lock interface implemented in backends/ (queries active actor table).
class ITargetLockProvider {
public:
    virtual ~ITargetLockProvider() = default;
    virtual std::optional<LockOnTargetInfo> GetActiveTarget() const = 0;
};

struct CameraRigOutput {
    bool override_active = false;      // False in ClassicTopDown or during cutscenes
    Vec3 eye_position{0.0f, 0.0f, 0.0f};
    Vec3 look_target{0.0f, 0.0f, 0.0f};
    Vec3 up_vector{0.0f, 1.0f, 0.0f};

    Mat4 view_matrix{};
    Mat4 projection_matrix{};
    Mat4 box_test_projection_matrix{}; // Expanded frustum for DS GX BOX_TEST culling

    float current_yaw_rad = 0.0f;
    float current_pitch_rad = 0.0f;
    float current_distance = 5.2f;
    float letterbox_blend = 0.0f;      // [0, 1] cinematic bars during lock-on
    bool is_locked_on = false;
};

class ThirdPersonCameraRig {
public:
    explicit ThirdPersonCameraRig(ThirdPersonCameraConfig config = {});

    void SetConfig(const ThirdPersonCameraConfig& config);
    const ThirdPersonCameraConfig& GetConfig() const noexcept { return config_; }

    // Hard reset (call on room transition / warp to avoid sweeping through walls).
    void SnapBehindPlayer(const PlayerCameraAnchor& anchor);

    // Advances the rig for one frame and computes view/projection/culling matrices.
    CameraRigOutput Update(float dt_seconds,
                           float viewport_aspect,
                           const CameraInputState& input,
                           const PlayerCameraAnchor& anchor,
                           const ICameraCollisionProvider* collision = nullptr,
                           const ITargetLockProvider* target_lock = nullptr);

    // Converts camera-relative left-stick input into world-space XZ movement vector
    // so pushing Up on the stick always moves away from the 3D camera.
    Vec2 RemapLeftStickToWorldXZ(const Vec2& left_stick) const noexcept;

private:
    ThirdPersonCameraConfig config_{};
    float yaw_rad_ = 0.0f;
    float pitch_rad_ = 0.24f;
    float desired_distance_ = 5.2f;
    float current_distance_ = 5.2f;
    float letterbox_blend_ = 0.0f;
    bool snap_behind_active_ = false;
    bool initialized_ = false;
};

} // namespace remaster::camera
