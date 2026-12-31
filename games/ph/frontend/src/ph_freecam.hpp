// The free camera (the "Free camera" setting, off by default): on land the right stick turns the camera round the
// point it looks at (by Link) and moves it between a lower, closer view and a higher, farther one.
//
// The camera's update (overlay 0 0x02087040, an "after" hook in hooks.txt) runs its active controller, which places
// the camera (+0x260), the point it looks at (+0x26C) and its matrix (+0x1C: rows of right, up, back; the fourth row
// is the position in camera space, -axis . pos). After it, the position is swung round the look-at point and the
// matrix rebuilt the same way, so the game's own culling follows. The player's angle is kept; out of
// plain play (the sea, the pause screen, the game's screens) it eases back to the game's own view and in again after.
//
// The directions on the screen: the game makes them the world's by adding the camera's own angle (+0x226), which its
// controllers keep from frame to frame, so it is not changed here. The turn is added where that angle is read instead:
// the stylus's way from Link (0x020B7BA4, an "at" hook: a finger, the mouse, the analog stick with Button actions off),
// a touch on someone or something (0x0202B8E0, A's tap too) and Button actions (ph_pad_hooks.cpp camera_angle). So up is
// always away from the camera as the player sees it. An item's aim (0x020B0D88) the game takes from the screen as it is,
// so it is turned here too.
//
// The position is the game's own again whenever its camera code runs (ph_freecam_restore): its controllers start from
// where the camera is, and would add the turn to itself.
//
// Ported from LinkFarore's PH-PC-Recomp (commit 4797c2a): runtime/src/assist.c hle_camera_update, free_cam_frame and
// camera(). Its addresses are the USA release's (AZEE): the camera manager 0x027E0F64 and the touch-screen mode
// 0x027E077C (both in DTCM, the same on Europe). The reference reads the per-mode table at 0x02056BE4, but that is the
// Europe release's address (the decomp's `data_02056be4`, byte[64]): its relocs.txt has the USA code load the table
// from 0x02056BA0 (68 places) and never from 0x02056BE4, which on USA is 0x44 past the table's end. So USA uses
// 0x02056BA0. Europe uses its own.
//
// Where it may turn (Limits): the islands' outdoor maps hold up from every side, so there the camera goes all the way
// round, lower and closer, higher and farther. Everywhere else (the temples, the boss rooms, the Ghost Ship, the ships'
// cabins) the rooms are built for the DS's own angle only: turned past about 45 degrees, or lowered toward the walls,
// the view shows the void past a room's edge and the backs of walls the game never made. There it turns 45 degrees
// either way and only rises from the game's height; the player's angle eases back inside when Link goes in.
//
// Pure here: the game's memory through `peek` (tests/test_freecam.cpp); the hook and its state are in ph_freecam.cpp. The
// orbit and the easing are the engine's (engine/frontend/src/free_camera.hpp), shared with Spirit Tracks.
#pragma once

#include "ph_game_memory.hpp"

#include "ph_release.hpp"

#include <cstdint>
#include <functional>

#include "free_camera.hpp"

namespace ph::freecam {

using Peek = std::function<uint32_t(uint32_t)>;

constexpr uint32_t kCameraManager = 0x027E0F64;  // -> +4 the field's camera, +8 the other one
constexpr uint32_t kCameraCtrl = 0x160;          // in a camera: the controller working it
// Per touch-screen mode, a byte; bit 0: the camera at +8 (decomp `data_02056be4`, byte[64], main RAM, so it moves).
constexpr uint32_t kCameraTableUsa = 0x02056BA0;     // AZEE
constexpr uint32_t kCameraTableEurope = 0x02056BE4;  // AZEP
constexpr uint32_t kCameraTableKorea = 0x02057868;   // AZEK (the same 64 bytes, loaded by the same code)
inline uint32_t g_camera_table = kCameraTableUsa;  // this release's (set_release, ph_hooks.cpp)
constexpr uint32_t kItemCtrl = 13;          // the camera's controller (+0x160) while an item is held ready

constexpr uint32_t camera_table(Release release) {
    if (release == Release::Usa) return kCameraTableUsa;
    if (release == Release::Europe) return kCameraTableEurope;
    if (release == Release::Korea) return kCameraTableKorea;
    return 0;
}
// The touch screen's mode (1 in play), in the release whose table that is.
constexpr uint32_t ui_mode_of(uint32_t table) {
    return table == kCameraTableKorea ? game_memory::kKorea.touch_mode : game_memory::kUsa.touch_mode;
}
inline void set_release(Release release) { g_camera_table = camera_table(release); }

// The camera the game projects the field through (0: none), as the reference's camera().
uint32_t active_camera(const Peek& peek, uint32_t table = g_camera_table);

using ntr::freecam::FreeCam;
using ntr::freecam::Limits;
using ntr::freecam::game_angle;
using ntr::freecam::kStickDead;
using ntr::freecam::orbit;
using ntr::freecam::stick_dead_zone;
using ntr::freecam::turn_stick;

constexpr float kIndoorYaw = 45 * 0.0174533f;
constexpr Limits kOutdoors{};
constexpr Limits kIndoors{kIndoorYaw, 0.0f};
// For a course by its internal name (ph_warp.hpp's course_name; nullptr: none): the islands' (isle_*) are outdoors.
inline Limits limits_for(const char* course) {
    const bool isle = course && course[0] == 'i' && course[1] == 's' && course[2] == 'l' && course[3] == 'e' &&
                      course[4] == '_';
    return isle ? kOutdoors : kIndoors;
}

namespace detail {
using ntr::freecam::detail::in_ram;
using ntr::freecam::detail::q12;
using ntr::freecam::detail::to_q12;
inline uint32_t byte_at(const Peek& peek, uint32_t a) { return (peek(a & ~3u) >> (8 * (a & 3))) & 0xFF; }
}  // namespace detail

inline uint32_t active_camera(const Peek& peek, uint32_t table) {
    if (!table) return 0;
    const uint32_t m = peek(kCameraManager);
    if (!detail::in_ram(m)) return 0;
    const uint32_t mode = peek(ui_mode_of(table));
    if (mode >= 64) return 0;  // (the table has 64 modes)
    const uint32_t cam = peek(m + ((detail::byte_at(peek, table + mode) & 1) ? 8 : 4));
    return detail::in_ram(cam) ? cam : 0;
}

// The one the hook applies (game thread).
FreeCam& state();
// The setting, for the hook (game thread; main.cpp, each frame).
void set_enabled(bool on);
bool enabled();
// The turn the game's view has now (radians; 0: the game's own view): what the hook last put on the active camera.
float applied_yaw();

}  // namespace ph::freecam
