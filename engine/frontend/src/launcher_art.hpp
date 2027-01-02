// The launcher's "Side by side" pictures, read from the player's own ROM: a story painting and the logo of each game.
// Shared by the PC launcher (pc_launcher_art.cpp) and the phone's (android_launcher_art.cpp, in libntrmusic.so).
//
// Nothing of a game is in this repository: only where its pictures are in the ROM. They are enlarged once, with waifu2x's
// small network (upscale(), res/waifu2x), and kept as PNGs in the game's own data folder, named by the ROM they are
// from, so another ROM makes them again. A ROM without them gives none, and the launcher shows its own drawn scene.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <vector>

#include "rom_art.hpp"

namespace ntr::launcher_art {

// Another look of the same pictures (the network, the logo's edge, the sizes): the kept files are made again.
inline constexpr int kVersion = 1;
inline constexpr const char* kFolder = "launcher_art";  // in the game's data folder

struct Painting {
    const char* file;         // without .ntft (the picture) and .ntfp (its colours)
    float focus_x, focus_y;   // what stays in view when the side is narrower / lower than the painting (0..1)
    float zoom;
    bool logo_top;            // the logo goes at the top: at the foot it would cover something
};
std::span<const Painting> paintings(const std::string& game);  // "ph" or "st"; none for anything else
// The painting for this opening of the launcher, from the last one's number (-1: none yet): each in its turn.
int next_turn(const std::string& game, int last);

struct Art {
    RomPicture painting, logo;
    bool empty() const { return painting.empty() || logo.empty(); }
};
// The painting and the logo as the ROM has them (256x192, and the logo on a clear 256x128). False if either is missing.
bool read(const std::filesystem::path& rom, const std::string& game, int painting, Art& out);

// How a long job is done: on how many threads, what each of them does first (its priority), when to give up.
struct Work {
    int threads = 1;
    std::function<void()> on_thread;
    std::function<bool()> cancelled;
};
// Twice the size, by waifu2x's upconv_7 (its alpha is the nearest pixel's). False when cancelled.
bool upscale(const RomPicture& in, RomPicture& out, const Work& work);
// The logo at twice its size with a light edge around "THE LEGEND OF" and a soft shadow, cropped. `fine`: enlarged by the
// network, else plainly (at once). The same size either way. Empty when cancelled.
RomPicture finish_logo(const RomPicture& logo, const std::string& game, bool fine, const Work& work);

// The kept files' name for this ROM: its path, size and time, and kVersion. "" without a ROM.
std::string cache_key(const std::filesystem::path& rom);
std::filesystem::path cache_file(const std::filesystem::path& game_dir, const std::string& key, const std::string& what);

// Gets `count` of a game's paintings ready, from `first` on. `first` is the one on show (publish: the plain picture at
// once, then the enlarged one; only the enlarged one if it is kept already), the others are kept for the next openings.
// False: no art (our own scene stays), or cancelled. Files of another ROM or version are deleted.
bool make(const std::string& game, const std::filesystem::path& rom, const std::filesystem::path& game_dir, int first,
          int count, const Work& work, const std::function<void(const Art&, bool fine)>& publish);
void remove(const std::filesystem::path& game_dir);

}  // namespace ntr::launcher_art
