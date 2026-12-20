// The train's cannon aimed for the player (the Cannon aim setting, off at first), and its view turned as far as the
// right stick is pushed. Europe, revision 0 only: both are done in the game's own code (st_cannon.cpp), whose addresses
// are known for that release alone; elsewhere the cannon is a tap on the view and the stick holds a touch at the
// screen's edge (st_train.hpp).
//
// The cannon (once the train has it): the game asks each frame whether a car carries a weapon (0x020E7E34) and only then
// looks for a tap on the picture (0x020E01C0, st_train_cannon). There the hook picks what the cannon can hit - the
// actors and map objects the game's own aim (0x020E0224) takes, in its range and within kAimRadius of the middle of the
// picture (the player still aims, by turning the view) - nearest the middle, shows it to the frontend (target_*: a sight
// drawn on it; with none, a fainter one on the middle), and the right trigger fires at it through the game's own fire
// (0x020E6F78, the cannonball made by the cars), as a tap on it would; with nothing in reach, as a tap on the middle.
#pragma once

#include <atomic>
#include <cstdint>

namespace st::train {

bool cannon_supported();  // the release played has the addresses
bool cannon_ready();      // the cannon could fire in the last frames (st_train_cannon ran)

// The frontend -> the hooks.
inline std::atomic<bool> cannon_aim{false};    // the setting, while driving
inline std::atomic<bool> fire{false};          // a shot asked for
inline std::atomic<int> view_x{0}, view_y{0};  // the view's turn asked for, -1000..1000 (y down); 0, 0: none
inline std::atomic<int> view_extra{0};         // the wide pixels each side (targets out there too; set_wide_extra)
// The hooks -> the frontend.
inline std::atomic<uint64_t> cannon_frame{0};  // the frame (st::pad_frame) it could last fire
// A target is marked, at target_x, target_y: DS pixels on the touch screen (x can be out of 0..255 by the wide ones).
inline std::atomic<bool> target_on{false};
inline std::atomic<int> target_x{0}, target_y{0};
// The aim's zone: a target is taken only this far from the middle of the picture (128, 96), DS pixels.
inline constexpr int kAimRadius = 28;
// The cannon's part set (the train's look, which its sight follows): 0 lord (the Spirit Train), 1 wood, 2 iron, 3 bone,
// 4 euro, 5 fest, 6 cute, 7 gold (the game's own names, Train/cann/<name>); -1 not known.
inline std::atomic<int> cannon_kind{-1};

}  // namespace st::train
