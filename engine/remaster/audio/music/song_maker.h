// SPDX-License-Identifier: GPL-3.0-or-later
// Makes richer versions of a game's songs on the player's own device, out of the player's own ROM: the game's own notes
// and samples with more players on each part, strings under the held notes, a harp's shine on the plucked ones, and a
// hall around it all. Nothing made here may be passed on: it is the game's music.
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "sound_archive.h"

namespace pt::remaster::audio {

// Counted up when the songs would come out differently: files of another version are made again.
constexpr uint32_t kSongMakerVersion = 2;

struct SongToMake {
    uint32_t number = 0;
    uint64_t song = 0;   // songHash
    double seconds = 0;  // about, of the file
};
// The songs worth making: music, not jingles; each once.
std::vector<SongToMake> songsToMake(Bytes rom, const std::atomic<bool>* stop = nullptr);

// The names of the files one gets.
std::vector<std::string> songFiles(Bytes rom, uint32_t number);

// Makes one: "023.wav" in the folder, with "023+0.4.5.9.10.wav" beside it where the game fades those tracks alone.
// False: not made (`error`; empty when `stop` was set). Files appear only when they are whole.
bool makeSong(Bytes rom, uint32_t number, const std::filesystem::path& folder, std::string& error,
              const std::atomic<bool>* stop = nullptr);

}  // namespace pt::remaster::audio
