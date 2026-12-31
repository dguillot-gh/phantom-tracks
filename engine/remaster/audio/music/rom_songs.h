// SPDX-License-Identifier: GPL-3.0-or-later
// The songs in a DS game's sound archive (SDAT), and which of them a piece of the console's memory is.
#pragma once

#include <cstdint>
#include <span>
#include <unordered_map>
#include <vector>

namespace pt::remaster::audio {

// One sequence. Games list some of them under several numbers (the same notes, at other volumes).
struct RomSong {
    std::vector<uint32_t> numbers;  // in the archive's list, ascending
    uint8_t volume = 0;             // the loudest one any of the numbers asks for (0..127)
};

uint64_t songHash(std::span<const uint8_t> file);  // of a whole SSEQ file

// By songHash.
std::unordered_map<uint64_t, RomSong> romSongs(std::span<const uint8_t> rom);

}  // namespace pt::remaster::audio
