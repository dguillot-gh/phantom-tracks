// The game's sound to the speakers (both games, PC and Android): the DS's own mix as 16-bit stereo at 48 kHz, or
// enhanced audio (engine/remaster/audio) as floats at 48 or 96 kHz in 2, 6 or 8 channels.
#pragma once

#include <SDL3/SDL.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <mutex>
#include <string>

#include "../../remaster/audio/audio_remaster_types.h"
#include "perf_log.hpp"
#include "sound_queue.hpp"

namespace ntr {

class GameAudio {
public:
    using Config = pt::remaster::audio::AudioRemasterConfig;

    GameAudio() = default;
    GameAudio(const GameAudio&) = delete;
    GameAudio& operator=(const GameAudio&) = delete;
    ~GameAudio() {
        close();
        if (record_) std::fclose(record_);
    }

    void open() {
        std::lock_guard<std::mutex> lock(mutex_);
        open_with(2);
        if (!stream_) std::fprintf(stderr, "audio: %s (playing without sound)\n", SDL_GetError());
    }
    void close() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (stream_) SDL_DestroyAudioStream(stream_);
        stream_ = nullptr;
    }
    void pause() {
        std::lock_guard<std::mutex> lock(mutex_);
        paused_ = true;
        if (stream_) SDL_PauseAudioStreamDevice(stream_);
    }
    void resume() {
        std::lock_guard<std::mutex> lock(mutex_);
        paused_ = false;
        if (stream_) SDL_ResumeAudioStreamDevice(stream_);
    }

    // Where the player's own music is when the settings name no folder, and where the made songs go.
    void set_music_folders(const std::filesystem::path& own, const std::filesystem::path& made) {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto a = own.u8string(), b = made.u8string();
        music_folder_.assign(a.begin(), a.end()), made_folder_.assign(b.begin(), b.end());
    }

    // What to ask the runtime for: the player's choice, with no more speakers than the device has.
    Config fit(Config c) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (c.musicDirectory.empty()) c.musicDirectory = music_folder_;
        c.madeMusicDirectory = made_folder_;
        if (!stream_ || !c.active()) return c;
        const uint32_t wanted = pt::remaster::audio::channelCountForLayout(c.layout);
        if (wanted <= 2) return c;
        SDL_AudioSpec device{};
        int frames = 0;
        if (!SDL_GetAudioDeviceFormat(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &device, &frames)) device.channels = 2;
        c.layout = pt::remaster::audio::layoutForDevice(c.layout, uint32_t(device.channels));
        const int use = int(pt::remaster::audio::channelCountForLayout(c.layout));
        if (use < int(wanted))
            std::fprintf(stderr, "audio: the sound device has %d channels: %d used, not %u\n", device.channels, use, wanted);
        // (it was opened for stereo: some systems then give no more than that)
        SDL_AudioSpec out{};
        if (use > 2 && SDL_GetAudioStreamFormat(stream_, nullptr, &out) && out.channels < use) {
            SDL_DestroyAudioStream(stream_);
            open_with(use);
            if (!stream_) open_with(2);
        }
        return c;
    }

    void classic(const int16_t* samples, size_t frames) { put({SDL_AUDIO_S16, 2, 48000}, samples, frames); }
    void enhanced(const float* samples, size_t frames, int rate, int channels) {
        put({SDL_AUDIO_F32, channels, rate}, samples, frames);
    }

    // How much sound waits to be played, in seconds; under 0 when that is not known (no sound, or the format just changed).
    double waiting() {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!stream_ || settling_ > 0) return -1.0;
        return double(SDL_GetAudioStreamQueued(stream_)) / (double(format_.freq) * SDL_AUDIO_FRAMESIZE(format_));
    }
    // The sound a little faster or slower (1 = as made), for a game that keeps in step with the display.
    void set_speed(double speed) {
        std::lock_guard<std::mutex> lock(mutex_);
        speed_ = float(speed);
        if (stream_) SDL_SetAudioStreamFrequencyRatio(stream_, speed_);
    }

private:
    void open_with(int channels) {
        format_ = {SDL_AUDIO_S16, channels, 48000};
        stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &format_, nullptr, nullptr);
        if (stream_ && speed_ != 1.0f) SDL_SetAudioStreamFrequencyRatio(stream_, speed_);
        if (stream_ && !paused_) SDL_ResumeAudioStreamDevice(stream_);
    }

    void put(const SDL_AudioSpec& f, const void* samples, size_t frames) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (record_) std::fwrite(samples, SDL_AUDIO_FRAMESIZE(f), frames, record_);
        if (!stream_) return;
        if (f.format != format_.format || f.channels != format_.channels || f.freq != format_.freq) {
            if (!SDL_SetAudioStreamFormat(stream_, &f, nullptr)) {
                std::fprintf(stderr, "audio: %s\n", SDL_GetError());
                return;
            }
            format_ = f;
            settling_ = 8;
        }
        const int frame_bytes = SDL_AUDIO_FRAMESIZE(f);
        if (settling_ <= 0 && f.format == SDL_AUDIO_S16 && f.channels == 2 && f.freq == 48000) {
            // Classic / MusicSwap path: reuse fix/sound-after-hitch queue directly (40 ms reserve on dry, 100 ms cap).
            ntr::sound_queue::put(stream_, static_cast<const int16_t*>(samples), frames);
            return;
        }
        const int limit = f.freq * frame_bytes / 10;
        const int reserve_bytes = f.freq * frame_bytes / 25;
        // Keep at most ~100 ms queued: if the output falls behind (a hitch), drop rather than lag. (Just after a
        // change of format the queue still holds the old one's bytes, so its size says nothing.)
        if (settling_ > 0) {
            settling_--;
        } else {
            const int queued = SDL_GetAudioStreamQueued(stream_);
            perf::audio(double(queued) * 1000.0 / (double(f.freq) * frame_bytes), queued > limit);
            if (queued > limit) return;
            if (queued <= 0) {
                static const uint8_t kSilence[96000 * 8 * sizeof(float) / 25] = {};
                if (reserve_bytes <= int(sizeof(kSilence))) SDL_PutAudioStreamData(stream_, kSilence, reserve_bytes);
            }
        }
        SDL_PutAudioStreamData(stream_, samples, int(frames) * frame_bytes);
    }

    std::mutex mutex_;
    SDL_AudioStream* stream_ = nullptr;
    SDL_AudioSpec format_{SDL_AUDIO_S16, 2, 48000};
    int settling_ = 0;
    float speed_ = 1.0f;
    // NTR_SOUND_FILE=<file> (tests): every sample the game makes, raw, also what a busy PC's output would drop.
    std::FILE* record_ = std::getenv("NTR_SOUND_FILE") ? std::fopen(std::getenv("NTR_SOUND_FILE"), "wb") : nullptr;
    std::string music_folder_, made_folder_;
    bool paused_ = false;
};

}  // namespace ntr
