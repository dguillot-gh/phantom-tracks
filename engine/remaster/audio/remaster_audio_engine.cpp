// SPDX-License-Identifier: GPL-3.0-or-later
#include "remaster_audio_engine.h"

namespace pt::remaster::audio {

void RemasterAudioEngine::configure(const AudioRemasterConfig& config) {
    flush();
    if (channelCountForLayout(config.layout) != channelCountForLayout(mixer_.config().layout) ||
        config.outputSampleRate != mixer_.config().outputSampleRate || !config.active())
        made_.clear(), remainder_ = 0;
    mixer_.configure(config);
}

void RemasterAudioEngine::setSource(const IAudioSource* source) {
    flush();
    mixer_.attachSource(source);
}

void RemasterAudioEngine::reset() {
    ticks_ = 0;
    made_.clear();
    mixer_.reset();
}

void RemasterAudioEngine::flush() {
    if (!ticks_) return;
    const uint32_t ticks = ticks_;
    ticks_ = 0;
    if (!active()) return;
    const uint64_t time = remainder_ + uint64_t(ticks) * kDsCyclesPerTick * mixer_.config().outputSampleRate;
    const uint32_t frames = uint32_t(time / kDsArm7ClockHz);
    remainder_ = time % kDsArm7ClockHz;
    if (!frames) return;
    const size_t at = made_.size();
    made_.resize(at + size_t(frames) * channelCountForLayout(mixer_.config().layout));
    mixer_.renderFrames(made_.data() + at, frames);
}

const std::vector<float>& RemasterAudioEngine::take() {
    flush();
    taken_.swap(made_);
    made_.clear();
    return taken_;
}

}  // namespace pt::remaster::audio
