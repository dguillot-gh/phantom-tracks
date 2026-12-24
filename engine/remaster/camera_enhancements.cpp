// Implementation of the Camera Suite (Zoom Out, Perspective/FOV, Connected Dual-Screen Merge).
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#include "camera_enhancements.hpp"

#include <algorithm>

namespace ntr::remaster {

float CameraEnhancer::clampZoomOut(float z) noexcept {
    return std::max(kCameraZoomOutMin, std::min(kCameraZoomOutMax, z));
}

float CameraEnhancer::clampPerspective(float p) noexcept {
    return std::max(kCameraPerspectiveMin, std::min(kCameraPerspectiveMax, p));
}

void CameraEnhancer::setSettings(const CameraSuiteSettings& settings) noexcept {
    settings_.enhanced_camera_override = settings.enhanced_camera_override;
    settings_.camera_zoom_out = clampZoomOut(settings.camera_zoom_out);
    settings_.camera_perspective = clampPerspective(settings.camera_perspective);
    settings_.enhanced_connected_screens = settings.enhanced_connected_screens;
    if (!settings_.enhanced_connected_screens) {
        merged_active_ = false;
    }
}

void CameraEnhancer::reset() noexcept {
    last_room_id_ = 0;
    have_room_ = false;
    merged_active_ = false;
}

void CameraEnhancer::applyToProjection(const Mat4& base_proj,
                                       const ConnectedScreenState& connected,
                                       Mat4& out_proj) const noexcept {
    out_proj = base_proj;
    if (!settings_.any_active() || connected.in_menu_or_map) {
        return;
    }

    float scale_x = 1.0f;
    float scale_y = 1.0f;

    if (settings_.enhanced_camera_override) {
        // Zoom Out scales both axes inversely so more of the world fits in the frame.
        const float zoom_inv = 1.0f / clampZoomOut(settings_.camera_zoom_out);
        // Perspective multiplier widens vertical FOV slightly (inverse scale on Y, milder on X).
        const float persp = clampPerspective(settings_.camera_perspective);
        const float persp_inv = 1.0f / persp;
        scale_x *= zoom_inv * (1.0f / (1.0f + (persp - 1.0f) * 0.5f));
        scale_y *= zoom_inv * persp_inv;
    }

    if (settings_.enhanced_connected_screens && connected.stacked_3d_active) {
        const float merge_s = std::max(1.0f, connected.merge_scale);
        const float merge_inv = 1.0f / merge_s;
        scale_x *= merge_inv;
        scale_y *= merge_inv;
        // Shift column-major clip Y offset (m[9] corresponds to Y/W clip shift in projection).
        // (Scaled with the rest of the row below.)
        out_proj.m[9] -= connected.merge_y_offset;
    }

    // Column-major projection scaling: column 0 (X) and column 1 (Y).
    out_proj.m[0] *= scale_x;
    out_proj.m[4] *= scale_x;
    out_proj.m[8] *= scale_x;
    out_proj.m[12] *= scale_x;

    out_proj.m[1] *= scale_y;
    out_proj.m[5] *= scale_y;
    out_proj.m[9] *= scale_y;
    out_proj.m[13] *= scale_y;
}

bool CameraEnhancer::updateAndApply(IRenderSceneCapture& capture,
                                    const Mat4& base_view,
                                    const Mat4& base_proj,
                                    const ConnectedScreenState& connected) {
    // Classic mode fast path: 0.0 ms overhead.
    if (!settings_.any_active()) {
        merged_active_ = false;
        capture.setCameraOverride(CameraOverride{});
        return false;
    }

    // Detect room transition or menu/map state: cleanly restore normal frustum.
    const bool room_changed = have_room_ && (connected.room_id != last_room_id_);
    last_room_id_ = connected.room_id;
    have_room_ = true;

    if (connected.in_menu_or_map || room_changed) {
        merged_active_ = false;
        capture.setCameraOverride(CameraOverride{});
        return false;
    }

    const bool do_merge = settings_.enhanced_connected_screens && connected.stacked_3d_active;
    merged_active_ = do_merge;

    if (!settings_.enhanced_camera_override && !do_merge) {
        capture.setCameraOverride(CameraOverride{});
        return false;
    }

    CameraOverride ov{};
    ov.active = true;
    ov.view = base_view;
    applyToProjection(base_proj, connected, ov.projection);
    capture.setCameraOverride(ov);
    return true;
}

}  // namespace ntr::remaster
