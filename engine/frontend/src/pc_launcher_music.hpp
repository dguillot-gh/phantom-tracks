#pragma once
#include <SDL3/SDL.h>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>
#include "launcher_ux_logic.hpp"
namespace ntr::launcher {
// The home screen's music, per game: a track made in a background thread from
// the player's own ROM and cached as a WAV in player data (title_music.hpp),
// or the player's own 16 bit WAV. Old fades out over 0.25 s, new in over
// 0.60 s; a 300 ms settle before rendering so scrolling tracks abandons the
// ones passed, and renders cancel when the want changes. No ROM, off, or any
// failure: silence, with a status the options help can say honestly. Short
// sounds are rendered in memory only and never written down.
class Music {
public:
    enum class Status { None, Making, On, Failed };
    struct Want {
        std::string key;  // game + choice; the same key again is a no-op
        std::filesystem::path rom, cache, file;
        int track = -1;   // a sequence number, when file is empty
        bool enabled = false;
    };
    ~Music();
    void ensure(const Want& want);
    void set_volume(double gain);  // quadratic gain from launcher_ux::volume_gain
    Status status() const { return status_.load(); }
    // Before a game spawns: silence now, and no late render or jingle can
    // resurrect (the generation gate). ensure() on return starts it again.
    void stop();
    // The chosen launch jingle (launcher_ux::kLaunch*), made ahead of time
    // in memory so Play does not wait on a render; the same want again is a
    // no-op. Then, on Play/Continue: the music stops, the jingle gets a
    // short head start with the launcher still in front, and the caller
    // spawns the game while the rest rings out over it, stopping the
    // stream when the game returns. The samples are in hand before any of
    // that, which is the fix for the jingle that never sounded on PC: it
    // used to start an asynchronous render and stop() destroyed the
    // stream a moment later, before a sample was heard. True only when a
    // jingle is actually playing, so the caller knows not to stop() it.
    // Off, no ROM, zero volume, no audio device or any failure: false,
    // and no delay.
    void preload_launch(std::filesystem::path rom, std::string game, int choice);
    bool launch_jingle(std::filesystem::path rom, std::string game, int choice);
private:
    static void SDLCALL callback(void* self, SDL_AudioStream* stream, int additional, int total);
    void open_stream();
    void load(Want want, uint64_t generation);
    std::mutex lock_;
    std::string key_;
    std::vector<int16_t> samples_, shot_, launch_cache_;
    std::string launch_key_, launch_pending_;
    size_t at_ = 0, loop_ = 0, shot_at_ = 0;
    double gain_ = 0, target_ = 0, volume_ = .64, shot_gain_ = 1;
    launcher_ux::ShotGate gate_;
    std::atomic<Status> status_{Status::None};
    SDL_AudioStream* stream_ = nullptr;
};
}  // namespace ntr::launcher
