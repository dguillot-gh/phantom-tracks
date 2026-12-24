// Camera Suite: Zoom Out, Perspective/FOV, and Connected Dual-Screen Merge.
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#pragma once

#include <cstdint>

#include "i_render_scene_capture.hpp"
#include "remaster_types.hpp"

namespace ntr::remaster {

inline constexpr float kCameraZoomOutMin = 1.0f;
inline constexpr float kCameraZoomOutMax = 1.45f;
inline constexpr float kCameraPerspectiveMin = 1.0f;
inline constexpr float kCameraPerspectiveMax = 1.35f;

// Settings wired to suite_settings. All default to OFF / 1.0 (Classic).
struct CameraSuiteSettings {
    bool enhanced_camera_override = false;
    float camera_zoom_out = 1.0f;         // [1.0 .. 1.45]
    float camera_perspective = 1.0f;      // [1.0 .. 1.35]
    bool enhanced_connected_screens = false;

    constexpr bool any_active() const noexcept {
        return enhanced_camera_override || enhanced_connected_screens;
    }
};

// State reported by per-game connected dual-screen detectors (games/ph/ & games/st/).
struct ConnectedScreenState {
    bool stacked_3d_active = false;  // True when top + bottom screens show a stacked 3D scene
    bool in_menu_or_map = false;     // True on menus, maps, pauses, or transitions (restores normal frustum)
    uint32_t room_id = 0;            // Current room/course ID; changes trigger clean frustum reset
    float merge_scale = 1.85f;       // Vertical/frustum scale unifying top + bottom views
    float merge_y_offset = 0.0f;     // Vertical clip offset shifting the merged view center
};

// Applies Zoom Out, Perspective/FOV, and Connected Dual-Screen Merge via IRenderSceneCapture.
// Zero overhead (clears override and returns immediately) when all toggles are OFF.
class CameraEnhancer {
public:
    void setSettings(const CameraSuiteSettings& settings) noexcept;
    const CameraSuiteSettings& settings() const noexcept { return settings_; }

    // Clamps Zoom Out to [1.0, 1.45] and Perspective to [1.0, 1.35].
    static float clampZoomOut(float z) noexcept;
    static float clampPerspective(float p) noexcept;

    // Computes modified projection matrix with Zoom Out and Perspective multipliers applied.
    void applyToProjection(const Mat4& base_proj,
                           const ConnectedScreenState& connected,
                           Mat4& out_proj) const noexcept;

    // Evaluates current state and pushes or clears CameraOverride on `capture`.
    // Returns true when an enhanced override is actively applied, false in Classic/restored mode.
    bool updateAndApply(IRenderSceneCapture& capture,
                        const Mat4& base_view,
                        const Mat4& base_proj,
                        const ConnectedScreenState& connected);

    bool isMergedActive() const noexcept { return merged_active_; }
    void reset() noexcept;

private:
    CameraSuiteSettings settings_{};
    uint32_t last_room_id_ = 0;
    bool have_room_ = false;
    bool merged_active_ = false;
};

}  // namespace ntr::remaster
