// The picker's music: each game's title theme, made from the player's own ROM. The sequence, its instruments and its
// samples are read from the ROM's sound archive (SDAT) and played into a WAV on the card, once per ROM; nothing of it is
// in this program. No console calls here, so the tests run it on a PC.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace gateway {

inline constexpr int kMusicRate = 32000;  // of the WAV, stereo, 16 bit

struct Song {
    std::vector<int16_t> samples;  // left, right
    size_t loop_start = 0;         // in frames; the end goes back to here
    size_t frames() const { return samples.size() / 2; }
};

// What was played, for the tests and for telling the sequences apart.
struct NoteEvent {
    double seconds;
    int track, key, velocity;
};

using Progress = std::function<bool(float)>;  // 0..1; false stops it

// Plays sequence `number` of the first sound archive in the DS ROM. The song is played until it has gone round its loop
// once more, so the loop's start already holds what rings on from its end. false with `error` when it cannot.
bool render_sequence(const std::filesystem::path& rom, int number, Song& out, std::string& error,
                     const Progress& progress = {}, std::vector<NoteEvent>* notes = nullptr);

// One short sound from a sequence archive (where the games keep their effects), in memory only: sounds under a
// second are kept, the quiet tail is cut, and nothing is normalised or written down. false with `error` when it cannot.
bool render_archive_sequence(const std::filesystem::path& rom, int archive, int entry, Song& out, std::string& error,
                             std::vector<NoteEvent>* notes = nullptr);

// One short sequence that ends (a jingle, not a track), in memory only: played until it has rung
// out, the quiet tail cut, and anything still going at four and a half seconds faded out there,
// so a launch is never held hostage. Unlike render_sequence a sound under a second is kept and
// no loop is looked for. false with `error` when it cannot.
bool render_short_sequence(const std::filesystem::path& rom, int number, Song& out, std::string& error);

// A 16 bit WAV with its loop in a "smpl" chunk, written to a .part file and then put in place. `tag` (which ROM, which
// version of this code) is kept in the file: read_wav gives it back.
bool write_wav(const std::filesystem::path& path, const Song& song, const std::string& tag, std::string& error);

struct WavInfo {
    std::string tag;
    long data = 0;  // where the samples start in the file
    uint32_t frames = 0, loop_start = 0, rate = 0;
    uint16_t channels = 0;
};
// Any 16 bit WAV, one channel or two: the player's own may be anything else, which is false.
bool read_wav(const std::filesystem::path& path, WavInfo& info);

}  // namespace gateway
