// Other music than the game's (engine/remaster/audio/music) on this runtime: watches the sound driver, plays the files of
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

#include "audio_remaster_types.h"
#include "music/made_music.h"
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
    void request(const pt::remaster::audio::AudioRemasterConfig& config);
    bool on() const { return on_; }
    // The enhanced songs that are made, and how many there will be. From any thread.
    int made() const { return made_; }
    int to_make() const { return to_make_; }

    // A sound channel is about to start a note.
    void key_on(uint32_t channel);
    // Once a frame, on the game's thread, before mix().
    void end_frame(bool mono);  // mono: the game is known to play its mono mode
    // Adds the frame's music to its sound (music_gain_q16: SoundGroup::Music ramp in Q16, 65536 = 100%).
    void mix(float* out, uint32_t frames, uint32_t channels, uint32_t rate, uint32_t music_gain_q16 = 65536u);
    void mix(int16_t* out, uint32_t frames, uint32_t music_gain_q16 = 65536u);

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
    void making();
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
    bool changed_ = false;
    pt::remaster::audio::MusicChoice wanted_{}, open_{};
    std::string folder_, made_folder_, opened_;
    std::shared_ptr<const pt::remaster::audio::MusicPack> ready_;  // (under lock_)
    std::thread opener_;

    std::unique_ptr<pt::remaster::audio::MadeMusic> maker_;
    std::atomic<int> made_{0}, to_make_{0};
    bool told_ = false;

    std::array<std::string, SoundDriver::kPlayers> traced_;
};

}  // namespace ntr
