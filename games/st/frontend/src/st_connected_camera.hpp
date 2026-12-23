// Connected Dual-Screen Merge detector for Spirit Tracks (games/st/).
// Pure Peek-based detector for stacked top+bottom 3D views (tall bosses, Tower of Spirits,
// train vistas), cleanly restoring the normal frustum on menus/maps/room exits.
#pragma once

#include <cstdint>
#include <functional>

#include "camera_enhancements.hpp"

namespace st::connected_camera {

using Peek = std::function<uint32_t(uint32_t)>;

// Spirit Tracks stacked-screen scene descriptor provided by the game hook / runtime.
// Matches zeldaret/st dual-screen 3D split projection (top view shifted by ~2 screen heights).
struct ProbeInput {
    bool display_capture_dual_3d = false;  // Both screens drew 3D since last flush
    bool in_gameplay = false;              // Active play (not title, pause, rail map, or menu)
    bool projection_split_active = false;  // Top screen's projection matrix has vertical gap shift
    uint32_t room_id = 0;                  // Current course/room hash or ID
};

inline ntr::remaster::ConnectedScreenState probe(const ProbeInput& in) {
    ntr::remaster::ConnectedScreenState state{};
    state.room_id = in.room_id;

    if (!in.in_gameplay) {
        state.in_menu_or_map = true;
        state.stacked_3d_active = false;
        return state;
    }

    state.in_menu_or_map = false;
    state.stacked_3d_active = in.display_capture_dual_3d || in.projection_split_active;
    state.merge_scale = 1.90f;
    state.merge_y_offset = in.projection_split_active ? 0.5f : 0.0f;
    return state;
}

}  // namespace st::connected_camera
