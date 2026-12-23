// SPDX-License-Identifier: GPL-3.0-or-later
// Enhanced audio: turns the console's time into output frames. The emulator's thread calls it: beforeWrite() ahead of
// every register write, tick() after each of the console's output samples, take() once a frame.
#pragma once

#include <vector>

#include "remaster_audio_mixer.h"

namespace pt::remaster::audio {

class RemasterAudioEngine {
public:
    void configure(const AudioRemasterConfig& config);
    bool active() const { return mixer_.config().active(); }
    const AudioRemasterConfig& config() const { return mixer_.config(); }
    // The voices go on in the new source where it says the channels are.
    void setSource(const IAudioSource* source);
    void beforeWrite() { flush(); }
    void tick() {
        if (++ticks_ >= kMaxTicks) flush();  // (soon: a game may refill a playing buffer behind the console)
    }
    void reset();
    // Everything rendered since the last call, interleaved.
    const std::vector<float>& take();
    RemasterAudioMixer& mixer() { return mixer_; }

private:
    static constexpr uint32_t kMaxTicks = 32;  // about 1 ms
    void flush();

    RemasterAudioMixer mixer_;
    uint32_t ticks_ = 0;
    uint64_t remainder_ = 0;  // of an output frame, in 1 / clock
    std::vector<float> made_, taken_;
};

}  // namespace pt::remaster::audio
