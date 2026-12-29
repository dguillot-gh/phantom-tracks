#pragma once
#include <SDL3/SDL.h>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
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
    struct SoundTestStatus {
        bool active = false;
        bool playing = false;
        bool making_original = false;
        bool making_enhanced = false;
        bool actual_enhanced = false;
        bool failed = false;
        bool enhanced_failed = false;
        std::string note;
    };
    ~Music();
    void ensure(const Want& want);
    void set_volume(double gain);  // quadratic gain from launcher_ux::volume_gain
    Status status() const { return status_.load(); }
    // Before a game spawns: silence now, and no late render or jingle can
    // resurrect (the generation gate). ensure() on return starts it again.
    void stop();
    // Sound test playback (Original and Enhanced, seamless mid-song switch,
    // background Enhanced synthesis while Original keeps playing, loop on/off).
    bool sound_test_enhanced_ready(const std::filesystem::path& rom,
                                   const std::filesystem::path& made_dir, int track) const;
    void sound_test_play(const std::filesystem::path& rom, const std::filesystem::path& home_cache,
                         const std::filesystem::path& made_dir, int track, bool enhanced, bool loop);
    void sound_test_set_enhanced(bool enhanced);
    void sound_test_set_loop(bool loop);
    void sound_test_stop();
    SoundTestStatus sound_test_status() const;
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
    void st_load_original(std::filesystem::path rom, std::filesystem::path home_cache,
                          int track, uint64_t generation, std::shared_ptr<std::atomic<bool>> cancel);
    void st_load_enhanced(std::filesystem::path rom, std::filesystem::path made_dir,
                          int track, uint64_t generation, std::shared_ptr<std::atomic<bool>> cancel);
    mutable std::mutex lock_;
    std::string key_;
    std::vector<int16_t> samples_, shot_, launch_cache_;
    std::string launch_key_, launch_pending_;
    size_t at_ = 0, loop_ = 0, shot_at_ = 0;
    double gain_ = 0, target_ = 0, volume_ = .64, shot_gain_ = 1;
    bool loop_enabled_ = true;
    // Sound test state (protected by lock_)
    bool st_active_ = false, st_playing_ = false;
    bool st_want_enhanced_ = false, st_actual_enhanced_ = false;
    bool st_making_orig_ = false, st_making_enh_ = false;
    bool st_failed_ = false, st_enh_failed_ = false;
    std::string st_note_;
    std::filesystem::path st_rom_, st_home_cache_, st_made_dir_;
    int st_track_ = -1;
    std::vector<int16_t> st_orig_samples_, st_enh_samples_;
    size_t st_orig_loop_ = 0, st_enh_loop_ = 0;
    std::shared_ptr<std::atomic<bool>> st_cancel_;
    launcher_ux::ShotGate gate_;
    std::atomic<Status> status_{Status::None};
    SDL_AudioStream* stream_ = nullptr;
};
}  // namespace ntr::launcher
