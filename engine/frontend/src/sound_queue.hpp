// The sound on its way to the output: about 100 ms at most waits there, and a queue that ran dry starts again with a
// small reserve.
//
// The game makes one frame's sound per frame. After a hitch (a room loading) the queue is empty, and with nothing in
// reserve every small delay from then on is another gap: a crackle that goes on long after the hitch. So the first
// sound after a dry queue is put behind a little silence: one short gap instead of many.
//
// A slow spell is another matter: frames that take too long for a second or so (a house loading on a slow machine)
// make less sound than is played, and the reserve alone would be one gap after another. So the queue is elastic: a slow
// frame's sound is made a little longer when little is waiting (a few milliseconds of it are heard twice), and a
// little shorter when much is, as the game catches up. Both join where the wave fits itself best. Sound that keeps up is
// never touched.
//
// The enhanced output (game_audio.hpp) goes through the same queue, as floats, at 48 or 96 kHz, in 2, 6 or 8 channels.
#pragma once

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <type_traits>
#include <vector>

#include "perf_log.hpp"

namespace ntr::sound_queue {

constexpr int kBytesPerFrame = 4;                         // 16-bit stereo at 48 kHz: what all sizes here are in
constexpr int kManyBytes = 48000 * kBytesPerFrame / 10;   // 100 ms: more than this is a delay the player hears
constexpr int kMostBytes = 2 * kManyBytes;                // more than this is thrown away
constexpr int kReserveBytes = 48000 * kBytesPerFrame / 25;  // 40 ms

// The bytes of silence to put before new sound when `queued` bytes are still waiting.
constexpr int reserve(int queued) { return queued <= 0 ? kReserveBytes : 0; }
// Whether new sound is thrown away: the output has fallen behind (rather that than lag).
constexpr bool full(int queued) { return queued > kMostBytes; }

constexpr int kLowBytes = 48000 * kBytesPerFrame / 1000 * 30;    // 30 ms: little is waiting
constexpr int kSlowBytes = 48000 * kBytesPerFrame / 1000 * 65;   // 65 ms: little, when the frame was a slow one
constexpr double kSlowFrame = 0.022, kHitch = 0.050, kFrame = 1.0 / 60;  // seconds
constexpr int kJoin = 128;                                       // the cross-fade, in sample frames (2.7 ms)
constexpr int kLeastLag = 160, kMostLag = 520;                   // what is heard twice, or left out (3 to 11 ms)

// How many times new sound is made longer, `since` seconds after the last (0: it keeps up; or a hitch left the
// queue dry, and the reserve sees to that).
constexpr int longer(int queued, double since) {
    if (queued >= (since > kSlowFrame ? kSlowBytes : kLowBytes)) return 0;
    if (queued <= 0 && (since <= kSlowFrame || since > kHitch)) return 0;
    return std::clamp(int(since / kFrame), 1, 3);
}
constexpr bool shorter(int queued) { return queued > kManyBytes; }

// The distance at which the sound around `at` fits itself best, `way` = -1 earlier or 1 later. `scale`: 2 at 96 kHz.
template <class Sample>
int best_lag(const std::vector<Sample>& s, size_t at, int way, int channels = 2, int scale = 1) {
    const auto mono = [&](size_t i) {
        float sum = 0;
        for (int c = 0; c < channels; c++) sum += float(s[i * size_t(channels) + size_t(c)]);
        return sum;
    };
    constexpr float kTiny = std::is_floating_point_v<Sample> ? 1e-9f : 1.0f;  // (silence fits silence)
    int lag = kLeastLag * scale;
    float best = -2.0f;
    for (int l = kLeastLag * scale; l <= kMostLag * scale; l += 2 * scale) {
        float ab = 0, aa = kTiny, bb = kTiny;
        for (size_t i = 0; i < size_t(kJoin * scale); i += size_t(2 * scale)) {
            const float a = mono(at + i), b = mono(size_t(ptrdiff_t(at + i) + way * l));
            ab += a * b, aa += a * a, bb += b * b;
        }
        // (of lags that fit alike, the longest)
        if (const float fit = ab / std::sqrt(aa * bb); fit >= best - 0.01f) best = std::max(best, fit), lag = l;
    }
    return lag;
}

// Sound made longer or shorter by one lag: from `at` it goes on from an earlier or a later place in it, with a
// cross-fade. Its first and last samples stay, so it joins its neighbors.
template <class Sample>
void change(std::vector<Sample>& s, bool make_longer, int channels = 2, int scale = 1) {
    const size_t wide = size_t(channels), join = size_t(kJoin * scale), frames = s.size() / wide;
    if (frames < size_t(kMostLag * scale) + join) return;
    const size_t at = make_longer ? frames - join : 0;
    const size_t from = make_longer ? at - size_t(best_lag(s, at, -1, channels, scale))
                                    : size_t(best_lag(s, at, 1, channels, scale));
    std::vector<Sample> out(s.begin(), s.begin() + ptrdiff_t(at * wide));
    for (size_t i = 0; i < join * wide; i++) {
        const float k = (float(i / wide) + 0.5f) / float(join);
        const float mixed = float(s[at * wide + i]) * (1.0f - k) + float(s[from * wide + i]) * k;
        if constexpr (std::is_floating_point_v<Sample>) out.push_back(mixed);
        else out.push_back(Sample(std::lround(mixed)));
    }
    out.insert(out.end(), s.begin() + ptrdiff_t((from + join) * wide), s.end());
    s.swap(out);
}

template <class Sample>
void put(SDL_AudioStream* stream, const Sample* samples, size_t frames, int channels = 2, int rate = 48000) {
    const int frame_bytes = channels * int(sizeof(Sample));
    // (as if it were 16-bit stereo at 48 kHz; what little there is never counts as nothing)
    const int waiting = SDL_GetAudioStreamQueued(stream);
    const int queued = waiting <= 0 ? 0 : std::max(1, int(int64_t(waiting) * 48000 * kBytesPerFrame / (int64_t(rate) * frame_bytes)));
    perf::audio(double(queued) * 1000.0 / (48000.0 * kBytesPerFrame), full(queued));
    if (full(queued)) return;
    if (const int silence = reserve(queued)) {
        const std::vector<Sample> none(size_t(int64_t(silence) / kBytesPerFrame * rate / 48000) * size_t(channels));
        SDL_PutAudioStreamData(stream, none.data(), int(none.size() * sizeof(Sample)));
    }
    static uint64_t last = 0;  // (the game's thread only)
    const uint64_t now = SDL_GetTicksNS();
    const int times = longer(queued, last ? double(now - last) / 1e9 : 0.0);
    last = now;
    if (times || shorter(queued)) {
        std::vector<Sample> sound(samples, samples + frames * size_t(channels));
        for (int i = 0; i < std::max(times, 1); i++) change(sound, times > 0, channels, std::max(1, rate / 48000));
        SDL_PutAudioStreamData(stream, sound.data(), int(sound.size() * sizeof(Sample)));
        return;
    }
    SDL_PutAudioStreamData(stream, samples, int(frames) * frame_bytes);
}

}  // namespace ntr::sound_queue
