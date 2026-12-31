// The sheet of our own drawings that "HD text and menus" shows in place of some of the game's 2D sprites
// (ntr/hd_art.hpp), built into the program (cmake/HdArt.cmake) from engine/frontend/res/hd_art_<game>.png and .txt.
#pragma once
#include <filesystem>

namespace ntr {
struct HdArtSheet;
// Reads the sheet and gives it to the renderer; nothing on a failure (the sprites keep the DS's pixels then). `folder`: where a
// hd_art.png with its hd_art.txt is used instead, if there is one.
void load_hd_art(const std::filesystem::path& folder);
// The sheet read, or nullptr.
const HdArtSheet* hd_art();
}  // namespace ntr
