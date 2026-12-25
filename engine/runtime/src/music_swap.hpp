// The player's own music (engine/remaster/audio/music) on this runtime: watches the sound driver, plays the files of
// the pack in place of the game's songs, and keeps the sound chip from playing the originals. The driver itself runs on
// exactly as before, so the game notices nothing. While it is off, nothing here runs.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "music/music_player.h"
#include "sound_driver.hpp"

namespace melonDS {
class NDS;
}

namespace ntr {

class MusicSwap {
public:
    explicit MusicSwap(melonDS::NDS& nds);
    ~MusicSwap();

    // From any thread; used from the next frame on. The folder is read on a thread of its own.
    void request(bool on, const std::string& folder);
    bool on() const { return on_; }

    // A sound channel is about to start a note.
    void key_on(uint32_t channel);
    // Once a frame, on the game's thread, before mix().
    void end_frame();
    // Adds the frame's music to its sound.
    void mix(float* out, uint32_t frames, uint32_t channels, uint32_t rate);
    void mix(int16_t* out, uint32_t frames);

    // Save states: what plays and where in it, in words; empty: nothing. load() with none: files start again.
    std::vector<uint32_t> save() const;
    void load(const std::vector<uint32_t>& words);

private:
    struct Song {
        uint32_t sequence = 0;  // where it is in the console's memory
        uint64_t mark = 0;      // tells whether something else has been put there
        uint64_t hash = 0;      // 0: it has no file
    };
    uint64_t song_at(uint32_t player, uint32_t sequence);
    void silence(uint32_t channel, bool also_free);
    void open(const std::string& folder);
    void stop();
    void trace();

    melonDS::NDS& nds_;
    SoundDriver driver_;
    pt::remaster::audio::MusicPlayer player_;
    bool on_ = false, found_ = false, trace_ = false;
    std::array<Song, SoundDriver::kPlayers> songs_{};
    std::array<uint32_t, SoundDriver::kPlayers> tracks_{};  // each player's, a frame ago
    std::array<uint64_t, SoundDriver::kPlayers> played_{};
    std::vector<float> mixed_;

    std::mutex lock_;
    bool changed_ = false, wanted_ = false;
    std::string folder_, opened_;
    std::shared_ptr<const pt::remaster::audio::MusicPack> ready_;  // (under lock_)
    std::thread opener_;

    std::array<std::string, SoundDriver::kPlayers> traced_;
};

}  // namespace ntr
