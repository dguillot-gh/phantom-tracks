// Spirit Tracks's free camera (the "Free camera" setting, off by default; the orbit and the easing are the engine's,
// engine/frontend/src/free_camera.hpp, as Phantom Hourglass's). On foot, the right stick turns the camera round the
// point it looks at and moves it between a lower, closer view and a higher, farther one.
//
// The camera (USA, BKIE; the class zeldaret/st calls UnkStruct_027e09bc_0C) is updated each frame by overlay 0
// 0x02077C24. Its controller works out a position (+0x114) and a point to look at (+0x120); those are copied, or while
// one controller hands over to another blended, into the ones it is drawn from (+0x34, +0x40). From these the game then
// makes its view matrix (+0x58) and its view planes, and works out where a touch is in the world. So the position is
// swung round the look-at point right after the copy (st_freecam_place, 0x02077E7C, where both ways meet), and all of
// that follows. The game's own position goes back in when the next update starts (st_freecam_restore): a blend goes on
// from where the camera is, and would add the turn to itself.
//
// The camera's angle, which the game adds to a way on the screen to have it in the world, is read in one place for
// that, 0x02078678: a walk by the stylus (0x020BE720), a sword slash (0x02088390), where sounds come from (0x020BC01C),
// what is before the camera (0x0205DA5C), and the stick, the D-pad and A here (st_stick.cpp, st_pad.cpp). The turn is
// added there (st_freecam_angle). The camera's controllers read the angle itself, which stays the game's.
//
// Only the camera Link's own movement uses (noted each field update: note_play_camera) is turned; a cutscene's, the
// train's and the other screen's are left as the game frames them. USA only for now (its hooks are in bkie/hooks.txt).
//
// Where it may turn (limits_for): as in Phantom Hourglass, all the way round in the open (the f_* scenes' own map, room
// 0, or none named: 255, as one arrives by train), and 45 degrees either way and not below the game's height in the
// temples, the boss rooms, the castle's halls, the houses and the train's cars, built for the DS's angle only: from
// behind, their walls would hide Link.
#pragma once

#include <cstdint>
#include <cstring>
#include <initializer_list>

#include "free_camera.hpp"

namespace st::freecam {

// The camera's fields (BKIE).
constexpr uint32_t kPos = 0x34;     // VecFx32: where it is drawn from
constexpr uint32_t kTarget = 0x40;  // VecFx32: the point it looks at
constexpr uint32_t kMode = 0x22C;   // the mode it is in, one of its own: the first follows Link in play, the others are
constexpr uint32_t kPlayMode = 0x14C;  // a scene's or a conversation's (a village's tour, someone speaking)

constexpr ntr::freecam::Limits kOutdoors{};
constexpr ntr::freecam::Limits kIndoors{45 * 0.0174533f, 0.0f};
constexpr int kDefaultRoom = 255;  // (st_warp.hpp: the scene's own first room; what arriving by train names)
// For a scene by its internal name (st_scenes.hpp; nullptr: none) and its room.
inline ntr::freecam::Limits limits_for(const char* scene, int room) {
    if (!scene || std::strncmp(scene, "f_", 2) != 0) return kIndoors;
    for (const char* car : {"f_passenger", "f_pirate", "f_trnnpc"})  // (the train's cars)
        if (!std::strcmp(scene, car)) return kIndoors;
    // (the open map in all of them but this one, which has no room 0 and starts in a hall)
    if (room == kDefaultRoom) return std::strcmp(scene, "f_kakushi4") ? kOutdoors : kIndoors;
    if (!std::strcmp(scene, "f_flame")) return room == 2 || room == 3 ? kOutdoors : kIndoors;  // (it has no room 0)
    return room == 0 ? kOutdoors : kIndoors;
}

// The one the hooks apply (game thread).
ntr::freecam::FreeCam& state();
// The setting, for the hooks (main.cpp, each frame); on a release with the hooks only.
void set_enabled(bool on);
bool enabled();
// The low camera with its wider lens, outdoors (low_camera.hpp; a trial, off by default), each frame. `cut`: another map, so at
// once and not eased.
void set_low(bool on, bool cut);
// The camera Link's movement saw (st_pad.cpp, each field update).
void note_play_camera(uint32_t camera);
uint32_t play_camera();
// Did the play camera follow Link when it was last updated? (Not in a scene's or a conversation's own view.)
bool following();
// The turn `camera`'s angle has been given (game angle units, 0x10000 a turn; 0: it is not the turned one).
uint32_t turn_of(uint32_t camera);
// Where the game's own camera stands round the point it looks at (free_camera.hpp view_yaw), at its last update.
float game_view_yaw();

}  // namespace st::freecam
