// The sound on its way to the output: at most ~100 ms waits there, and a queue that ran dry starts again with a small
// reserve.
//
// The game makes one frame's sound per frame. After a hitch (a room loading) the queue is empty, and with nothing in
// reserve every small delay from then on is another gap: a crackle that goes on long after the hitch. So the first
// sound after a dry queue is put behind a little silence: one short gap instead of many.
#pragma once

#include <SDL3/SDL.h>

#include <cstdint>

#include "perf_log.hpp"

namespace ntr::sound_queue {

constexpr int kBytesPerFrame = 4;                         // 16-bit stereo
constexpr int kMostBytes = 48000 * kBytesPerFrame / 10;   // 100 ms: more than this is a delay the player hears
constexpr int kReserveBytes = 48000 * kBytesPerFrame / 25;  // 40 ms

// The bytes of silence to put before new sound when `queued` bytes are still waiting.
constexpr int reserve(int queued) { return queued <= 0 ? kReserveBytes : 0; }
// Whether new sound is thrown away: the output has fallen behind (rather that than lag).
constexpr bool full(int queued) { return queued > kMostBytes; }

inline void put(SDL_AudioStream* stream, const int16_t* samples, size_t frames) {
    const int queued = SDL_GetAudioStreamQueued(stream);
    perf::audio(double(queued) * 1000.0 / (48000.0 * kBytesPerFrame), full(queued));
    if (full(queued)) return;
    if (const int silence = reserve(queued)) {
        static const uint8_t kSilence[kReserveBytes] = {};
        SDL_PutAudioStreamData(stream, kSilence, silence);
    }
    SDL_PutAudioStreamData(stream, samples, int(frames) * kBytesPerFrame);
}

}  // namespace ntr::sound_queue
