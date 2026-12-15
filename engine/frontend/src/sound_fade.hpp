// No clicks when the game stops and goes on (the menu's pause): its last sound runs out to nothing, and the first one
// after comes in from nothing. Done on the samples themselves -- SDL's stream gain is applied when the device takes the
// sound, so a ramp of it falls on whatever happens to be waiting. 16-bit stereo, 48 kHz.
// Ported from Vizpok/phantom-hourglass-recomp (pc-improvements: frontend/src/sound_fade.hpp).
// Header only, standard library only (engine/tests/test_sound_fade.cpp).
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace ntr {

// Linear ramps over interleaved stereo samples: a tail out from the last sample played, and a fade in after a restart.
// A "frame" here is one stereo pair.
class SoundFade {
public:
    static constexpr int kOut = 480, kIn = 960;  // frames: 10 ms out, 20 ms in

    // The samples just handed to the stream: the last of them is where the tail starts.
    void played(const int16_t* samples, size_t frames) {
        if (frames) last_[0] = samples[frames * 2 - 2], last_[1] = samples[frames * 2 - 1];
    }
    // To put after them when the game stops: from the last sample down to nothing.
    std::vector<int16_t> tail() {
        std::vector<int16_t> out(size_t(kOut) * 2);
        for (int i = 0; i < kOut; i++)
            for (int c = 0; c < 2; c++)
                out[size_t(i) * 2 + size_t(c)] = int16_t(int(last_[c]) * (kOut - 1 - i) / kOut);
        last_[0] = last_[1] = 0;
        return out;
    }
    // The game goes on: the next kIn frames come in from nothing.
    void restart() { in_ = kIn; }
    bool fading_in() const { return in_ > 0; }
    // `samples` as they are to be played.
    void apply(std::vector<int16_t>& samples) {
        for (size_t i = 0; i + 1 < samples.size() && in_ > 0; i += 2, in_--)
            for (size_t c = 0; c < 2; c++) samples[i + c] = int16_t(int(samples[i + c]) * (kIn - in_) / kIn);
    }

private:
    int16_t last_[2] = {0, 0};
    int in_ = 0;
};

}  // namespace ntr
