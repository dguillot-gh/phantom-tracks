// SPDX-License-Identifier: GPL-3.0-or-later
// A game's song (an SSEQ file) read from its first note to the end of its loop, as the console's sound driver would play
// it: the notes with all that shapes them, the tempo, the loop, and where in the file each moment is.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "sound_archive.h"

namespace pt::remaster::audio {

struct SongNote {
    int32_t tick = 0, length = 0;
    uint8_t track = 0, key = 0, velocity = 0;
    uint16_t program = 0;
    std::array<int16_t, 4> envelope{-1, -1, -1, -1};  // attack, decay, sustain, release; -1: the instrument's
    uint8_t depth = 0, speed = 16, range = 1, shape = 0;  // the wobble (shape 0: of its pitch)
    uint16_t delay = 0;
};
// A track's state from a tick on. It holds for the notes that sound then, too: songs swell and bend held notes.
struct TrackState {
    int32_t tick = 0;
    uint8_t volume = 127, expression = 127, pan = 64;
    float bend = 0;  // semitones
};
struct SongVolume {
    int32_t tick = 0;
    uint8_t volume = 127;
};

class SongNotes {
public:
    // False: broken, or it uses something this does not play right (`why`).
    bool read(Bytes sequence);
    const char* why = "";

    std::vector<SongNote> notes;  // in the order of time, up to `end`
    std::array<std::vector<TrackState>, 16> states;  // each track's, the first at tick 0
    std::vector<SongVolume> volumes;                 // the whole song's
    bool loops = false;
    int32_t loopStart = 0, end = 0;  // ticks; from `end` it goes on at loopStart

    double seconds(double tick) const;

    // Where the song is while its tracks' next commands are at `positions` (offsets from the sequence's commands), each
    // `waits` ticks away; -1: not known. (A game may start a song in the middle, or a save state be loaded there.)
    double secondsAt(const std::array<uint32_t, 16>& positions, const std::array<int32_t, 16>& waits, uint32_t tracks) const;

private:
    struct Tempo {
        int32_t tick;
        double seconds;
        uint16_t beats;
    };
    struct Mark {
        uint32_t offset;
        int32_t tick;  // when the command there runs
        uint8_t track;
    };
    std::vector<Tempo> tempos_;
    std::vector<Mark> marks_;  // sorted by track and offset
};

}  // namespace pt::remaster::audio
