// SPDX-License-Identifier: GPL-3.0-or-later
// Plays files of a music pack while the game's sound driver plays the songs they stand for. The driver has 16 players;
// a file starts, stops, pauses and fades with its player, so everything the game does to its music happens to the file.
#pragma once

#include <array>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "music_pack.h"

namespace pt::remaster::audio {

// What one player of the driver is doing.
struct DriverPlayer {
    uint64_t song = 0;  // songHash; 0: nothing that has a file
    bool paused = false;
    bool ended = false;  // (with song 0) the song had come to its own end; the game did not stop it
    float decibels = 0;  // the game's volume for it, with its fades
    uint64_t microseconds = 0;  // where in it the game is, if it does not start now
    uint32_t live = 0xFFFF;           // the song's tracks that still play, one bit each...
    std::array<float, 16> tracks{};  // ...and each one's own volume, in decibels too
    bool wide = false;               // the game's surround effect is on (PackSong::wider)
};

class MusicPlayer {
public:
    static constexpr uint32_t kPlayers = 16;

    MusicPlayer() = default;
    ~MusicPlayer();
    MusicPlayer(const MusicPlayer&) = delete;
    MusicPlayer& operator=(const MusicPlayer&) = delete;

    // Null: silence, and the reading thread ends.
    void setPack(std::shared_ptr<const MusicPack> pack);
    // The same songs, and more: what plays goes on.
    void addTo(std::shared_ptr<const MusicPack> pack) { pack_ = std::move(pack); }
    const MusicPack* pack() const { return pack_.get(); }

    // Once a frame, before render().
    void update(const std::array<DriverPlayer, kPlayers>& players);
    // Adds `frames` of the music to the first two of `channels` interleaved floats. Never waits for the disk.
    void render(float* out, uint32_t frames, uint32_t channels, uint32_t rate, float volume);
    bool playing() const;

    // For save states: what plays, and where in it. restore() takes effect in the next update().
    struct Place {
        uint32_t player = 0;
        uint64_t song = 0;
        uint64_t microseconds = 0;
    };
    std::vector<Place> places() const;
    void restore(std::vector<Place> places);

    uint64_t missed = 0;  // samples that were not read in time (for tests and logs)

private:
    static constexpr int64_t kRing = 1 << 17, kPiece = 1 << 13;  // samples: 2.7 s at 48 kHz

    // One file being read. The thread fills the ring ahead of `at`.
    struct Stream {
        std::shared_ptr<const PackSong> song;
        std::mutex lock;
        std::vector<int16_t> ring;
        int64_t from = 0, to = 0;  // the ring holds [from, to)
        int64_t at = 0;            // the first one still needed
        bool closed = false;
        WavReader wav;  // (the thread's)
        bool opened = false, failed = false;
    };
    struct Voice {
        std::shared_ptr<Stream> stream;
        uint64_t hash = 0;
        int64_t at = 0;
        double fraction = 0;
        float gain = 0, target = 0;
        bool paused = false, stopping = false, tail = false;
    };

    void start(Voice& v, uint64_t hash, std::shared_ptr<const PackSong> song, uint64_t microseconds);
    void drop(Voice& v);
    bool mix(Voice& v, float* out, uint32_t frames, uint32_t channels, uint32_t rate, float volume);
    void work();
    void stopThread();
    static bool fill(Stream& s);

    std::shared_ptr<const MusicPack> pack_;
    std::array<Voice, kPlayers * kSongFiles> voices_;  // (each player's song, and its other files)
    std::vector<Voice> leaving_;  // stopped ones, fading out or ringing out
    std::vector<Place> restored_;
    bool restoring_ = false;
    std::vector<int16_t> piece_;

    std::thread thread_;
    std::mutex lock_;
    std::condition_variable wake_;
    std::vector<std::shared_ptr<Stream>> streams_;  // (under lock_)
    bool quit_ = false, poked_ = false;
};

}  // namespace pt::remaster::audio
