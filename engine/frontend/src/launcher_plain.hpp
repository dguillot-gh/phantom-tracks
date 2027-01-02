// What the launcher shows for a game while there is nothing of its own to show (no ROM yet): a plain picture and the
// game's name, drawn here in code. Nothing in them is from a game. Shared by the PC launcher (pc_launcher.cpp) and the
// phone's (android_launcher_art.cpp).
#pragma once

#include <string>

#include "rom_art.hpp"

namespace ntr::launcher_plain {

// Where the picture's middle is, for art_rect() (launcher_ux_logic.hpp).
inline constexpr float kFocusX = .5f, kFocusY = .32f;

// 4:3, as the games' paintings: a compass over the sea ("ph"), a wheel over the rails ("st").
RomPicture scene(const std::string& game);
// The game's name with a soft shadow, on clear, cropped.
RomPicture name(const std::string& game);

}  // namespace ntr::launcher_plain
