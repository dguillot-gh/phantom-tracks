// Spirit Tracks's free camera (the "Free camera" setting, off by default; the orbit and the easing are the engine's,
// engine/frontend/src/free_camera.hpp, as Phantom Hourglass's). On foot, the right stick turns the camera round the
// point it looks at and moves it between a lower, closer view and a higher, farther one.
//
// The camera (USA, BKIE; the class zeldaret/st calls UnkStruct_027e09bc_0C) is put in the 3D engine once a frame by
// overlay 0 0x02076674 (r0: the camera; called only through 0x02078660): its position (+0x34), the point it looks at
// (+0x40) and its up (+0x4C) go to NNS_G3dGlb's look-at (0x027E0448 ..), its view matrix (+0x58, 4x3 Q12: rows of
// right, up, back, then the position in camera space) to NNS_G3dGlb's camera (0x027E0254), and the projection is
// loaded. Its yaw, which Link's movement adds the stick's way to, is *(camera + 0x230) + 6 (0x02078678).
//
// Before that function the position and the matrix are swung (st_freecam_apply_before), and after it they are put back
// (st_freecam_apply_after): the picture is drawn from the turned view, while the game's own camera code, its
// controllers and its touch-to-world reckoning go on with its own. The stick's way is turned by the same angle
// (stick_turn: st_stick.cpp, st_pad.cpp), so up is away from the camera as the player sees it.
//
// Only the camera Link's own movement uses (noted each field update: note_play_camera) is turned; a cutscene's, the
// train's and the other screen's are left as the game frames them. USA only for now (its hooks are in bkie/hooks.txt).
//
// Not done yet (to see in play): a stylus or mouse touch on the field is read through the game's own view, not the
// turned one; actors the game left out (its view planes are its own camera's) can be missing at the picture's edges.
#pragma once

#include <cstdint>

#include "free_camera.hpp"

namespace st::freecam {

// The camera's fields (BKIE).
constexpr uint32_t kPos = 0x34;     // VecFx32: where it is
constexpr uint32_t kTarget = 0x40;  // VecFx32: the point it looks at
constexpr uint32_t kMatrix = 0x58;  // MtxFx43: its view matrix

// The one the hooks apply (game thread).
ntr::freecam::FreeCam& state();
// The setting, for the hooks (main.cpp, each frame); on a release with the hooks only.
void set_enabled(bool on);
bool enabled();
// The camera Link's movement saw (st_pad.cpp, each field update); 0 to forget it (a state load).
void note_play_camera(uint32_t camera);
uint32_t play_camera();
// The turn on the picture now (radians; 0: the game's own view).
float applied_yaw();
// What to add to `camera`'s yaw (game angle units, 0x10000 a turn) for the stick's way: the turn when it is the turned
// camera, else 0.
uint32_t stick_turn(uint32_t camera);

}  // namespace st::freecam
