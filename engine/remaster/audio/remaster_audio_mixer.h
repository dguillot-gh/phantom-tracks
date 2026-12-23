// SPDX-License-Identifier: GPL-3.0-or-later
// Enhanced audio: plays the DS's 16 channels in 32-bit float at the output's own rate, for two speakers, headphones,
// 5.1 or 7.1. Levels, panning and note timing are the console's; only the resampling and the speakers differ.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "iaudio_source.h"

namespace pt::remaster::audio {

// Reads one channel's sample data the way the console steps through it, one sample per next().
struct BetterSample;
class SampleLibrary;

class ChannelDecoder {
public:
    // Goes to `position` (SpuChannelState::startPosition); returns the sample the console holds there.
    int32_t start(const IAudioSource& source, uint32_t channel, int32_t position);
    int32_t next(const IAudioSource& source, uint32_t channel);
    bool ended() const { return ended_; }

private:
    uint8_t byteAt(const IAudioSource& source, uint32_t start, uint32_t offset);
    void adpcmNibble(uint32_t nibble);

    int64_t position_ = 0;
    int32_t held_ = 0;
    bool ended_ = false;
    uint16_t noise_ = 0x7FFF;
    int32_t adpcmValue_ = 0, adpcmIndex_ = 0, adpcmLoopValue_ = 0, adpcmLoopIndex_ = 0;
    std::array<uint8_t, 16> cache_{};  // (16 bytes at a time, as the console reads)
    uint32_t cacheAt_ = ~0u;
};

class RemasterAudioMixer {
public:
    void configure(const AudioRemasterConfig& config);
    const AudioRemasterConfig& config() const { return config_; }
    void attachSource(const IAudioSource* source);
    // Forgets every voice and echo (the next render starts each playing channel where its source says).
    void reset();

    // Better versions of the samples, for the notes that start from now on (null: none).
    void setSamples(std::shared_ptr<const SampleLibrary> samples);

    uint64_t notes = 0, betterNotes = 0;  // sample notes started, and those with a better sample (for tests and logs)

    void updateListener(const SpatialListener3D& listener) { listener_ = listener; }
    void setChannelEmitter(uint32_t channel, const SpatialEmitter3D& emitter) {
        if (channel < kDsSpuChannelCount) emitters_[channel] = emitter;
    }
    void clearChannelEmitter(uint32_t channel) {
        if (channel < kDsSpuChannelCount) emitters_[channel].active = false;
    }

    // Once a console sample: reads the sample data the console has read by now. It has to be at that moment, not when
    // the sound is rendered: games play buffers that are filled again as they play, and both games' echo is one the
    // sound chip itself records into, right behind the channel that plays it.
    void readAhead();
    // Tests: the sample (-1..1) the console's channel is at now. False: this voice does not have it.
    bool sampleNow(uint32_t channel, float& out) const;

    // Both games, at sea and on the train, play nothing but a recording: the sound chip records its mix into two
    // buffers, the game widens them there (left = 2 left - right), and channels 1 and 3 play the result. This mixer
    // then plays its own mix, widened the same way, instead of that 16-bit copy. What the game does to the
    // recording is found by comparing (readAhead); for anything but the known ways the recording itself is played.
    enum class Recorded : uint8_t { No, Unknown, Plain, Wide, Mono };
    Recorded recorded() const { return recorded_; }

    // `frameCount` interleaved frames of channelCountForLayout(config().layout) floats, at config().outputSampleRate.
    // False, with `out` and every voice untouched, when the config is not active().
    bool renderFrames(float* out, uint32_t frameCount);

    static float cubicHermite(float ym1, float y0, float y1, float y2, float t);
    // Leaves everything up to 0.9 as it is and bends what is above it under 1.
    static float softLimit(float x);

    // Left and right of a channel, as the console pans it (0.5 / 0.5 in the centre) or, with an active emitter,
    // from its direction; `rear` is 0 in front of the listener and 1 behind.
    struct Placement {
        float left = 0, right = 0, rear = 0, gain = 1;
    };
    static Placement place(const SpuChannelState& hw, const AudioRemasterConfig& config,
                           const SpatialListener3D& listener, const SpatialEmitter3D& emitter);
    // Speaker gains in the order of ChannelLayout. The power of a sound is the same in every layout.
    static std::array<float, 8> speakerGains(const Placement& p, const AudioRemasterConfig& config, bool lfe);

private:
    static constexpr uint32_t kRing = 256, kSincTaps = 16, kSincPhases = 512, kBlock = 128, kMaxDelay = 128;
    using Gains = std::array<float, 8>;

    struct Voice {
        uint64_t generation = 0;
        bool on = false;
        ChannelDecoder decoder;
        const BetterSample* better = nullptr;  // played instead of what the decoder gives; the timing stays the decoder's
        int64_t origin = 0;                    // the better sample's place (in the original's samples) of index 0
        std::array<float, kRing> ring{};
        int64_t index = 0;    // the sample playing now, counted from the start
        double fraction = 0;  // and how far to the next
        int64_t decoded = 0;  // ring holds samples up to this one
        int64_t end = INT64_MAX;
        Gains gains{};
        float last = 0;
    };
    struct OnePole {
        float z = 0;
        float run(float x, float a) { return z += a * (x - z); }
    };
    struct Biquad {
        float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        float run(float x) {
            const float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };
    struct Echo {
        std::vector<float> line;
        size_t at = 0;
        float damp = 0;
    };

    void renderBlock(float* out, uint32_t frames);
    void renderVoice(uint32_t channel, uint32_t frames);
    bool followNote(uint32_t channel);  // starts or stops the voice as the channel says; true: it plays
    void startVoice(uint32_t channel);
    void stopVoice(Voice& v);
    void decodeTo(uint32_t channel, int64_t index);
    float at(const Voice& v, int64_t i) const { return v.ring[size_t(i) & (kRing - 1)]; }
    float interpolate(uint32_t channel, int64_t index, double fraction);
    static float betterAt(const Voice& v, double place);
    float heldAverage(uint32_t channel, double step);
    Gains busGains(uint32_t channel) const;
    bool playsRecording() const;
    void studyRecording();
    bool consoleSample(uint32_t channel, float& out) const;
    void headphones(float* out, uint32_t frames);
    void surround(float* out, uint32_t frames);
    float echo(std::array<Echo, 3>& lines, float in);

    AudioRemasterConfig config_{};
    const IAudioSource* source_ = nullptr;
    std::shared_ptr<const SampleLibrary> samples_;
    SpatialListener3D listener_{};
    std::array<SpatialEmitter3D, kDsSpuChannelCount> emitters_{};
    std::array<Voice, kDsSpuChannelCount> voices_{};

    Recorded recorded_ = Recorded::No;
    static constexpr uint32_t kHistory = 4096, kStudy = 3277;  // console samples; a tenth of a second
    std::array<std::array<float, kHistory>, 2> mixed_{};
    uint32_t mixedAt_ = 0, mixedCount_ = 0, studied_ = 0, misses_ = 0;
    std::array<double, 3> misfit_{};
    double playedPower_ = 0;

    uint32_t buses_ = 2;
    std::array<std::array<float, kBlock>, 8> bus_{};
    Gains residue_{};  // what cut-off voices leave, fading out instead of clicking
    float glide_ = 1;  // per frame, of the way to new gains (about 1 ms)

    // headphones
    std::array<std::array<float, kMaxDelay>, 2> earDelay_{};
    uint32_t earAt_ = 0, earDelayFrames_ = 0;
    std::array<OnePole, 2> earShadow_{};
    std::array<OnePole, 3> rearShade_{};
    float earShadowA_ = 1, rearShadeA_ = 1;

    // surround
    Biquad lfe_{};
    std::array<std::array<Echo, 3>, 2> echoes_{};
};

}  // namespace pt::remaster::audio
