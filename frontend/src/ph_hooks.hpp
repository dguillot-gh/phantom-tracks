// Phantom Hourglass's own code that the recompiled game calls: the hooks of frontend/config/<code>/hooks.txt.
#pragma once

#include <cstdint>
#include <string>

namespace ntr {
class Runtime;
}

namespace ph {

// Scene classification for Pure Single-Screen Mode (zero-stall guest RAM inspection).
enum class SceneKind : uint8_t { Field = 0, OpeningOrTitle = 1, FileSelect = 2, Dual3D = 3 };
struct SceneInfo {
    SceneKind kind = SceneKind::Field;
    bool msg_halted = false;
    bool map_ui = false;
    bool title_obj = false;
};
SceneInfo query_scene(const ntr::Runtime& rt);

// Picks the addresses for the release with this game code ("AZEE": USA, "AZEP": Europe). False for any other.
bool select_release(const std::string& game_code);

// A hook of hooks.txt by name, for the game module; null if there is none of that name.
void* find_hook(const char* name);

// Widescreen (a test): the 3D drawn `extra` DS pixels wider on each side (0: 4:3). Set with the runtime's
// VideoSettings::wide_extra (the GPU and Compute renderers).
void set_wide_extra(int extra);

// Pure Single-Screen Mode: set the live window/viewport aspect ratio dynamically (width / height) for exact Hor+
// projection scaling (no hardcoded 16:9). Pass pure_single_screen = false to restore normal behavior.
void set_pure_single_screen(bool enabled, float aspect);

}  // namespace ph
