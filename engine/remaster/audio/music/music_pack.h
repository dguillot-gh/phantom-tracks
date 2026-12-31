// SPDX-License-Identifier: GPL-3.0-or-later
// The player's own music: a folder of WAV files played instead of the game's songs.
//
// A file is named after the song's number in the game's sound archive, with anything after it: "33.wav",
// "033 Sailing.wav". The number can be any of those the game has for the song. It loops where its "smpl" chunk says
// (most editors write one), or as music.txt in the same folder says, else from its end to its start:
//
//   # song  loop=<first sample>-<sample after the last> | loop=no   volume=<percent>
//   volume=80              (a line without a number: every song)
//   33 loop=96000-4896000 volume=70
//
// A game may silence some of a song's tracks and let the rest play on: a slowing train loses its melody. For that a
// song can have more files, each for some tracks: "23+0.4.5.9.10 melody.wav" goes with those, "23.wav" with the others.
#pragma once

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "song_notes.h"

namespace pt::remaster::audio {

// A WAV file (8, 16, 24 or 32 bits, 32-bit float, or IMA ADPCM), read a piece at a time as 16-bit stereo.
class WavReader {
public:
    WavReader() = default;
    ~WavReader();
    WavReader(const WavReader&) = delete;
    WavReader& operator=(const WavReader&) = delete;

    bool open(const std::filesystem::path& file, std::string& error);
    // Fills `count` frames of two samples from frame `at`; what is not there becomes silence.
    void read(int64_t at, int16_t* out, size_t count);

    uint32_t rate = 0;
    int64_t frames = 0;
    int64_t loopStart = -1, loopEnd = -1;  // from its "smpl" chunk; -1: none
    float wider = 0;                       // of a file made here (WavMark)

private:
    void unpack(int64_t at, int16_t* out, size_t count);
    std::FILE* file_ = nullptr;
    int64_t data_ = 0, at_ = -1;  // at_: the frame the file is at; packed: the block in unpacked_
    uint32_t channels_ = 0, bytes_ = 0, block_ = 0;
    bool real_ = false, packed_ = false;
    std::vector<uint8_t> buffer_;
    std::vector<int16_t> unpacked_;
};

constexpr uint32_t kSongFiles = 4;  // at most, for one song

struct PackSong {
    std::filesystem::path file;
    uint32_t number = 0;
    uint8_t volume = 127;  // the song's own in the game: at this one the file is played as it is
    float gain = 1;
    float wider = 0;       // decibels more while the game's surround effect is on
    uint32_t rate = 48000;
    int64_t frames = 0;
    bool loops = true;
    int64_t loopStart = 0, loopEnd = 0;  // loopEnd: the sample after the last
    uint32_t tracks = 0xFFFF;            // the tracks of the song it stands for, one bit each
    std::vector<std::shared_ptr<const PackSong>> layers;  // the song's other files, if it has more than one
    std::shared_ptr<const SongNotes> notes;  // of a file made here: they tell where the game is in the song
    std::vector<int16_t> head;           // the first half second, in memory: a song starts at once

    // Where in the file the song is after `at` samples; -1: over.
    int64_t place(int64_t at) const {
        if (at < loopEnd) return at;
        return loops ? loopStart + (at - loopStart) % (loopEnd - loopStart) : -1;
    }
};

struct MusicPack {
    std::unordered_map<uint64_t, std::shared_ptr<const PackSong>> songs;  // by songHash
    std::vector<std::string> problems;

    static std::shared_ptr<const MusicPack> open(const std::filesystem::path& folder, std::span<const uint8_t> rom,
                                                 int64_t only = -1);  // (the number of one song, for just that)
};

}  // namespace pt::remaster::audio
