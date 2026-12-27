// Connected Dual-Screen Merge detector for Phantom Hourglass (games/ph/).
// Reads verified zeldaret/ph camera state symbols (shared with ph_freecam.hpp) via a pure Peek
// callback so it is unit-testable without melonDS or game ROM data.
#pragma once

#include <cstdint>

#include "camera_enhancements.hpp"
#include "ph_freecam.hpp"

namespace ph::connected_camera {

using Peek = ph::freecam::Peek;

// Touch-screen UI modes from zeldaret/ph (kUiMode = 0x027E077C):
//   1 = active gameplay (field / sea / boss room)
//   other values = pause / map / menu / title / transition
inline constexpr uint32_t kUiModePlay = 1u;
inline constexpr uint32_t kGameModeInGame = 2u;

// Camera controller IDs indicating a stacked top+bottom 3D view (tall bosses, sailing vistas).
struct ProbeInput {
    bool display_capture_dual_3d = false;  // Both screens drew 3D since last flush
    bool europe_rom = false;
    uint32_t room_id = 0;                  // Current course/room hash or ID
};

// Reads zeldaret/ph state and populates ConnectedScreenState.
// Cleanly marks in_menu_or_map = true on menus/maps/pauses so CameraEnhancer restores the
// normal frustum immediately.
inline ntr::remaster::ConnectedScreenState probe(const Peek& peek, const ProbeInput& in) {
    ntr::remaster::ConnectedScreenState state{};
    state.room_id = in.room_id;

    if (!peek) {
        state.in_menu_or_map = true;
        return state;
    }

    const uint32_t game_mode = peek(ph::freecam::kGameMode);
    const uint32_t ui_mode = peek(ph::freecam::kUiMode);
    if (game_mode != kGameModeInGame || ui_mode != kUiModePlay) {
        state.in_menu_or_map = true;
        state.stacked_3d_active = false;
        return state;
    }

    const uint32_t table = ph::freecam::camera_table(in.europe_rom);
    const uint32_t mgr = peek(ph::freecam::kCameraManager);
    if (mgr == 0) {
        state.in_menu_or_map = true;
        state.stacked_3d_active = false;
        return state;
    }
    const uint32_t table_entry = peek(table + (ui_mode & 0x3Fu));
    const uint32_t cam_slot = ((table_entry & 1u) != 0u) ? 8u : 4u;
    const uint32_t cam_ptr = peek(mgr + cam_slot);
    if (cam_ptr == 0) {
        state.in_menu_or_map = true;
        state.stacked_3d_active = false;
        return state;
    }

    // Active gameplay with dual-screen 3D rendering detected (boss fights, sailing vistas).
    state.in_menu_or_map = false;
    state.stacked_3d_active = in.display_capture_dual_3d;
    state.merge_scale = 1.85f;
    state.merge_y_offset = 0.0f;
    return state;
}

}  // namespace ph::connected_camera
