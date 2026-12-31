// SPDX-License-Identifier: GPL-3.0-or-later
// IMA ADPCM, the WAV kind with four bits a sample (3 MB a minute at 48 kHz stereo): the coding of the game's own samples
// and of the songs made here. Each block stands alone, so a file can be read from anywhere.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>

namespace pt::remaster::audio {

constexpr int16_t kAdpcmSteps[89] = {
    7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,    25,    28,
    31,    34,    37,    41,    45,    50,    55,    60,    66,    73,    80,    88,    97,    107,   118,
    130,   143,   157,   173,   190,   209,   230,   253,   279,   307,   337,   371,   408,   449,   494,
    544,   598,   658,   724,   796,   876,   963,   1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,
    2272,  2499,  2749,  3024,  3327,  3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,
    9493,  10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};

struct AdpcmState {
    int value = 0, index = 0;
    int step(uint32_t code, int lowest) {
        const int s = kAdpcmSteps[index];
        const int change = (s >> 3) + (code & 1 ? s >> 2 : 0) + (code & 2 ? s >> 1 : 0) + (code & 4 ? s : 0);
        value = code & 8 ? std::max(value - change, lowest) : std::min(value + change, 32767);
        index = std::clamp(index + ((code & 7) < 4 ? -1 : (int(code & 7) - 3) * 2), 0, 88);
        return value;
    }
};

constexpr uint32_t kAdpcmBlock = 2048;  // bytes, stereo
constexpr uint32_t adpcmFrames(uint32_t block, uint32_t channels) { return (block / channels - 4) * 2 + 1; }

struct WavMark {
    uint32_t version = 0;  // of what made the file (a "ptmk" chunk)
    bool loops = false;
    int64_t from = 0, to = 0;  // `to`: the sample after the last
    float wider = 0;           // decibels the game's surround effect adds to the original
};

// Two channels of floats, -1..1. False: not all of it could be written.
bool writeAdpcm(const std::filesystem::path& file, const float* left, const float* right, int64_t frames, uint32_t rate,
                const WavMark& mark);

// The version in a file made here; 0: something else.
uint32_t adpcmVersion(const std::filesystem::path& file);

std::FILE* openFile(const std::filesystem::path& file, bool write = false);

}  // namespace pt::remaster::audio
