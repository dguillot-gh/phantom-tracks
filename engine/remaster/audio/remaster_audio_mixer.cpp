// SPDX-License-Identifier: GPL-3.0-or-later
#include "remaster_audio_mixer.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "samples/sample_library.h"

namespace pt::remaster::audio {
namespace {

constexpr double kPi = 3.14159265358979323846;

constexpr int8_t kAdpcmIndexStep[8] = {-1, -1, -1, -1, 2, 4, 6, 8};
constexpr uint16_t kAdpcmStep[89] = {
    7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,    23,    25,    28,
    31,    34,    37,    41,    45,    50,    55,    60,    66,    73,    80,    88,    97,    107,   118,
    130,   143,   157,   173,   190,   209,   230,   253,   279,   307,   337,   371,   408,   449,   494,
    544,   598,   658,   724,   796,   876,   963,   1060,  1166,  1282,  1411,  1552,  1707,  1878,  2066,
    2272,  2499,  2749,  3024,  3327,  3660,  4026,  4428,  4871,  5358,  5894,  6484,  7132,  7845,  8630,
    9493,  10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};

bool playable(const SpuChannelState& s, uint32_t channel) {
    if (s.format() == SpuSampleFormat::PsgOrNoise) return channel >= 8;
    return s.loopStart + s.length >= 4;  // (the console does not play shorter ones)
}

// 16-tap Blackman-windowed sinc, one row per position between two samples.
template <size_t Phases, size_t Taps>
const std::array<std::array<float, Taps>, Phases>& sincTable() {
    static const auto table = [] {
        std::array<std::array<float, Taps>, Phases> t{};
        for (size_t p = 0; p < Phases; p++) {
            double sum = 0;
            for (size_t k = 0; k < Taps; k++) {
                const double x = double(k) - double(Taps / 2 - 1) - double(p) / Phases;  // distance to the wanted point
                const double w = x / (Taps / 2);
                const double window = std::fabs(w) >= 1 ? 0 : 0.42 + 0.5 * std::cos(kPi * w) + 0.08 * std::cos(2 * kPi * w);
                const double v = (std::fabs(x) < 1e-9 ? 1.0 : std::sin(kPi * x) / (kPi * x)) * window;
                t[p][k] = float(v), sum += v;
            }
            for (float& v : t[p]) v = float(v / sum);
        }
        return t;
    }();
    return table;
}

float onePoleFor(double hz, uint32_t rate) { return float(1.0 - std::exp(-2 * kPi * hz / rate)); }

}  // namespace

// ---- sample data ----

uint8_t ChannelDecoder::byteAt(const IAudioSource& source, uint32_t start, uint32_t offset) {
    const uint32_t base = offset & ~uint32_t(cache_.size() - 1);
    if (base != cacheAt_) {
        const size_t got = source.readGuestRam(start + base, cache_.data(), cache_.size());
        std::fill(cache_.begin() + std::ptrdiff_t(got), cache_.end(), uint8_t(0));
        cacheAt_ = base;
    }
    return cache_[offset - base];
}

void ChannelDecoder::adpcmNibble(uint32_t nibble) {
    const int32_t step = kAdpcmStep[adpcmIndex_];
    int32_t diff = step >> 3;
    if (nibble & 1) diff += step >> 2;
    if (nibble & 2) diff += step >> 1;
    if (nibble & 4) diff += step;
    adpcmValue_ = nibble & 8 ? std::max(adpcmValue_ - diff, -0x7FFF) : std::min(adpcmValue_ + diff, 0x7FFF);
    adpcmIndex_ = std::clamp(adpcmIndex_ + kAdpcmIndexStep[nibble & 7], 0, 88);
}

int32_t ChannelDecoder::start(const IAudioSource& source, uint32_t channel, int32_t position) {
    *this = {};
    const SpuChannelState& hw = source.spuState().channels[channel];
    switch (hw.format()) {
        case SpuSampleFormat::PsgOrNoise: position_ = position - 1; break;
        case SpuSampleFormat::ImaAdpcm:  // (each sample builds on the one before: from the header on)
            position_ = -3;
            while (position_ < position && !ended_) next(source, channel);
            return held_;
        default: position_ = int64_t(position) - 1; break;
    }
    if (position < 0) return position_ = position, 0;
    return next(source, channel);
}

int32_t ChannelDecoder::next(const IAudioSource& source, uint32_t channel) {
    if (ended_) return 0;
    const SpuChannelState& hw = source.spuState().channels[channel];
    const SpuSampleFormat format = hw.format();
    position_++;

    if (format == SpuSampleFormat::PsgOrNoise) {
        if (channel >= 14) {
            const bool low = noise_ & 1;
            noise_ = uint16_t(low ? (noise_ >> 1) ^ 0x6000 : noise_ >> 1);
            return held_ = low ? -0x7FFF : 0x7FFF;
        }
        const uint32_t duty = hw.psgDuty();  // (7: always low)
        return held_ = duty != 7 && uint32_t(position_ & 7) >= 7 - duty ? 0x7FFF : -0x7FFF;
    }
    if (position_ < 0) return 0;

    const int64_t perWord = format == SpuSampleFormat::Pcm8 ? 4 : format == SpuSampleFormat::Pcm16 ? 2 : 8;
    const int64_t loop = hw.loopStart * perWord, end = loop + int64_t(hw.length) * perWord;
    const uint32_t repeat = uint32_t(hw.loopMode());
    bool looped = false;
    if (position_ >= end) {
        if (repeat & 1) {
            position_ = loop, looped = true;
            cacheAt_ = ~0u;  // (a buffer the game keeps refilling)
        } else if (repeat & 2) {
            ended_ = true;
            return held_ = 0;
        }
    }
    const uint32_t at = uint32_t(position_);
    if (format == SpuSampleFormat::Pcm8) return held_ = int32_t(int8_t(byteAt(source, hw.sourceAddr, at))) * 256;
    if (format == SpuSampleFormat::Pcm16) {
        const uint32_t lo = byteAt(source, hw.sourceAddr, at * 2);
        return held_ = int16_t(lo | (uint32_t(byteAt(source, hw.sourceAddr, at * 2 + 1)) << 8));
    }
    if (looped) {
        adpcmValue_ = adpcmLoopValue_, adpcmIndex_ = adpcmLoopIndex_;
        return held_ = adpcmValue_;
    }
    if (position_ < 8) {
        if (position_ == 0) {
            uint32_t header = 0;
            for (uint32_t i = 0; i < 4; i++) header |= uint32_t(byteAt(source, hw.sourceAddr, i)) << (i * 8);
            adpcmValue_ = adpcmLoopValue_ = int16_t(header);
            adpcmIndex_ = adpcmLoopIndex_ = std::min(int32_t((header >> 16) & 0x7F), 88);
        }
        return held_;
    }
    adpcmNibble((byteAt(source, hw.sourceAddr, at / 2) >> ((at & 1) * 4)) & 0xF);
    if (position_ == loop) adpcmLoopValue_ = adpcmValue_, adpcmLoopIndex_ = adpcmIndex_;
    return held_ = adpcmValue_;
}

// ---- the mixer ----

float RemasterAudioMixer::cubicHermite(float ym1, float y0, float y1, float y2, float t) {
    const float c1 = 0.5f * (y1 - ym1);
    const float c2 = ym1 - 2.5f * y0 + 2.0f * y1 - 0.5f * y2;
    const float c3 = 0.5f * (y2 - ym1) + 1.5f * (y0 - y1);
    return ((c3 * t + c2) * t + c1) * t + y0;
}

float RemasterAudioMixer::softLimit(float x) {
    constexpr float knee = 0.9f, room = 1.0f - knee;
    const float a = std::fabs(x);
    return a <= knee ? x : std::copysign(knee + room * std::tanh((a - knee) / room), x);
}

void RemasterAudioMixer::attachSource(const IAudioSource* source) {
    source_ = source;
    for (Voice& v : voices_) stopVoice(v), v.generation = 0;
}

void RemasterAudioMixer::reset() {
    voices_ = {};
    residue_ = {};
    recorded_ = Recorded::No;
    earDelay_ = {};
    earShadow_ = {};
    rearShade_ = {};
    lfe_.z1 = lfe_.z2 = 0;
    for (auto& side : echoes_)
        for (Echo& e : side) std::fill(e.line.begin(), e.line.end(), 0.0f), e.damp = 0;
}

void RemasterAudioMixer::configure(const AudioRemasterConfig& config) {
    const bool fresh = config.active() && (!config_.active() || config.layout != config_.layout ||
                                           config.outputSampleRate != config_.outputSampleRate);
    config_ = config;
    if (!config.active()) return;
    const uint32_t rate = config.outputSampleRate;
    buses_ = config.layout == ChannelLayout::HrtfBinaural ? 6 : channelCountForLayout(config.layout);
    glide_ = config.interpolation == InterpolationMode::Nearest ? 1.0f : onePoleFor(160, rate);

    // The far ear hears a sound 60 degrees to the side later, by the path around the head (Woodworth), and duller.
    constexpr double kHeadRadius = 0.0875, kSpeedOfSound = 343, kAngle = kPi / 3;
    earDelayFrames_ = uint32_t(std::lround(kHeadRadius / kSpeedOfSound * (kAngle + std::sin(kAngle)) * rate));
    earShadowA_ = onePoleFor(1500, rate);
    rearShadeA_ = onePoleFor(4500, rate);

    const double w = 2 * kPi * config.lfeCrossoverHz / rate, alpha = std::sin(w) * std::sqrt(0.5), a0 = 1 + alpha;
    lfe_.b0 = lfe_.b2 = float((1 - std::cos(w)) / 2 / a0);
    lfe_.b1 = 2 * lfe_.b0;
    lfe_.a1 = float(-2 * std::cos(w) / a0), lfe_.a2 = float((1 - alpha) / a0);

    if (!fresh) return;
    constexpr double kEchoMs[2][3] = {{29.7, 37.1, 41.1}, {31.3, 35.3, 43.7}};
    for (int side = 0; side < 2; side++)
        for (int i = 0; i < 3; i++)
            echoes_[side][i].line.assign(size_t(kEchoMs[side][i] * rate / 1000), 0.0f), echoes_[side][i].at = 0;
    reset();
}

void RemasterAudioMixer::stopVoice(Voice& v) {
    if (v.on)
        for (uint32_t b = 0; b < buses_; b++) residue_[b] += v.last * v.gains[b];
    v.on = false;
    v.last = 0;
}

void RemasterAudioMixer::startVoice(uint32_t channel) {
    Voice& v = voices_[channel];
    const SpuChannelState& hw = source_->spuState().channels[channel];
    v.on = true;
    v.last = 0;
    v.index = v.decoded = 0;
    v.fraction = hw.startFraction;
    v.end = INT64_MAX;
    v.ring.fill(float(v.decoder.start(*source_, channel, hw.startPosition)) / 32768.0f);
    if (v.decoder.ended()) v.end = 0;
    v.better = samples_ ? samples_->find(*source_, hw) : nullptr;
    if (hw.format() != SpuSampleFormat::PsgOrNoise) notes++, betterNotes += v.better != nullptr;
    v.origin = int64_t(hw.startPosition) - (hw.format() == SpuSampleFormat::ImaAdpcm ? 8 : 0);
    v.gains = busGains(channel);
}

void RemasterAudioMixer::decodeTo(uint32_t channel, int64_t index) {
    Voice& v = voices_[channel];
    while (v.decoded < index) {
        const int32_t s = v.decoder.next(*source_, channel);
        v.decoded++;
        v.ring[size_t(v.decoded) & (kRing - 1)] = float(s) / 32768.0f;
        if (v.decoder.ended() && v.end == INT64_MAX) v.end = v.decoded;
    }
}

float RemasterAudioMixer::interpolate(uint32_t channel, int64_t i, double fraction) {
    const Voice& v = voices_[channel];
    const float t = float(fraction);
    switch (config_.interpolation) {
        case InterpolationMode::Nearest: decodeTo(channel, i); return at(v, i);
        case InterpolationMode::Linear: decodeTo(channel, i + 1); return at(v, i) + (at(v, i + 1) - at(v, i)) * t;
        case InterpolationMode::CubicHermite:
            decodeTo(channel, i + 2);
            return cubicHermite(at(v, i - 1), at(v, i), at(v, i + 1), at(v, i + 2), t);
        case InterpolationMode::WindowedSinc: break;
    }
    decodeTo(channel, i + kSincTaps / 2);
    const auto& row = sincTable<kSincPhases, kSincTaps>()[std::min<size_t>(size_t(fraction * kSincPhases), kSincPhases - 1)];
    float sum = 0;
    for (uint32_t k = 0; k < kSincTaps; k++) sum += row[k] * at(v, i + int64_t(k) - (kSincTaps / 2 - 1));
    return sum;
}

void RemasterAudioMixer::setSamples(std::shared_ptr<const SampleLibrary> samples) {
    for (Voice& v : voices_) v.better = nullptr;
    samples_ = std::move(samples);
}

float RemasterAudioMixer::betterAt(const Voice& v, double place) {
    const BetterSample& b = *v.better;
    const double x = place * b.ratio, whole = std::floor(x);
    const auto value = [&](int64_t i) {
        if (i < 0) return 0.0f;
        if (b.looped && i >= b.loopEnd) i = b.loopStart + (i - b.loopStart) % (b.loopEnd - b.loopStart);
        return i < int64_t(b.pcm.size()) ? float(b.pcm[size_t(i)]) / 32768.0f : 0.0f;
    };
    const int64_t i = int64_t(whole);
    return b.level * cubicHermite(value(i - 1), value(i), value(i + 1), value(i + 2), float(x - whole));
}

// Pulses and noise are steps, not curves: the exact average of the steps over one output frame. Moves the voice on.
float RemasterAudioMixer::heldAverage(uint32_t channel, double step) {
    Voice& v = voices_[channel];
    double left = step, sum = 0;
    while (true) {
        decodeTo(channel, v.index);
        const double here = std::min(left, 1.0 - v.fraction);
        sum += here * at(v, v.index);
        left -= here;
        v.fraction += here;
        if (v.fraction >= 1.0 - 1e-12) v.fraction = 0, v.index++;
        if (left <= 1e-12) break;
    }
    return float(sum / step);
}

RemasterAudioMixer::Placement RemasterAudioMixer::place(const SpuChannelState& hw, const AudioRemasterConfig& config,
                                                        const SpatialListener3D& ear, const SpatialEmitter3D& e) {
    Placement p;
    p.right = float(hw.pan()) / 128.0f;
    p.left = 1.0f - p.right;
    if (!config.enableSpatial3dSfx || !e.active) return p;

    const Vec3f d{e.position.x - ear.position.x, e.position.y - ear.position.y, e.position.z - ear.position.z};
    const float distance = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    const float nearest = std::max(0.001f, e.minDistance);
    const float reach = std::clamp(distance, nearest, std::max(nearest, e.maxDistance));
    p.gain = nearest / (nearest + std::max(0.0f, e.rolloff) * (reach - nearest));

    const Vec3f &f = ear.forward, &u = ear.up;
    const Vec3f r{f.y * u.z - f.z * u.y, f.z * u.x - f.x * u.z, f.x * u.y - f.y * u.x};  // the listener's right
    const float lengthR = std::sqrt(r.x * r.x + r.y * r.y + r.z * r.z);
    const float lengthF = std::sqrt(f.x * f.x + f.y * f.y + f.z * f.z);
    if (distance < 1e-4f || lengthR < 1e-6f || lengthF < 1e-6f) return p;
    const float side = std::clamp((d.x * r.x + d.y * r.y + d.z * r.z) / (distance * lengthR), -1.0f, 1.0f);
    const float ahead = std::clamp((d.x * f.x + d.y * f.y + d.z * f.z) / (distance * lengthF), -1.0f, 1.0f);
    p.right = 0.5f + 0.5f * side;
    p.left = 1.0f - p.right;
    p.rear = 0.5f - 0.5f * ahead;
    return p;
}

std::array<float, 8> RemasterAudioMixer::speakerGains(const Placement& p, const AudioRemasterConfig& config, bool lfe) {
    std::array<float, 8> g{};
    const float power = p.left * p.left + p.right * p.right;
    if (config.layout != ChannelLayout::Surround51 && config.layout != ChannelLayout::Surround71) {
        g[0] = p.left * p.gain, g[1] = p.right * p.gain;
        return g;
    }
    const float rear = std::max(p.rear, config.surroundMusicWidth * 0.45f);
    const float front = 1.0f - p.rear;
    g[0] = p.left * front, g[1] = p.right * front;
    g[4] = p.left * rear, g[5] = p.right * rear;
    if (config.layout == ChannelLayout::Surround71) {
        const float side = std::sqrt(front * rear);
        g[6] = p.left * side, g[7] = p.right * side;
    }
    float sum = 0;
    for (float v : g) sum += v * v;
    const float scale = sum > 0 ? std::sqrt(power / sum) * p.gain : 0.0f;
    for (float& v : g) v *= scale;
    g[3] = lfe ? 0.5f * p.gain : 0.0f;
    return g;
}

RemasterAudioMixer::Gains RemasterAudioMixer::busGains(uint32_t channel) const {
    const SpuMasterState& spu = source_->spuState();
    const SpuChannelState& hw = spu.channels[channel];
    const SpatialEmitter3D& e = emitters_[channel];
    Placement p = place(hw, config_, listener_, e);
    if (recorded_ > Recorded::Unknown) {
        if (channel == 1 || channel == 3) return {};
        const float l = p.left, r = p.right;
        if (recorded_ == Recorded::Mono) {
            p.left = p.right = (l + r) / 2;
        } else if (recorded_ == Recorded::Wide && config_.layout == ChannelLayout::Stereo) {
            p.left = 2 * l - r, p.right = 2 * r - l;
        } else if (recorded_ == Recorded::Wide) {
            // (what it inverts on the far side is a trick for two speakers in front)
            p.left = std::max(0.0f, 2 * l - r), p.right = std::max(0.0f, 2 * r - l);
        }
        const auto level = [&](uint32_t ch) {
            const SpuChannelState& c = spu.channels[ch];
            return float(c.volume()) / 128.0f / float(1u << c.volumeDivShift());
        };
        p.left *= level(1) * float(128 - spu.channels[1].pan()) / 128.0f;
        p.right *= level(3) * float(spu.channels[3].pan()) / 128.0f;
    } else {
        if (!spu.reachesLeft(channel)) p.left = 0;
        if (!spu.reachesRight(channel)) p.right = 0;
    }
    Gains g{};
    if (config_.layout == ChannelLayout::HrtfBinaural) {
        // What both ears share stays dry, so centred sounds keep their colour; only the rest is a side.
        const float both = std::min(p.left, p.right);
        const float parts[3] = {both, p.left - both, p.right - both};
        for (int i = 0; i < 3; i++) g[i] = parts[i] * (1 - p.rear) * p.gain, g[i + 3] = parts[i] * p.rear * p.gain;
    } else {
        g = speakerGains(p, config_, config_.enableSpatial3dSfx && e.active && e.isLfeHeavy);
    }
    const float level = spu.muted || (spu.silenced >> channel & 1) ? 0.0f
                                  : float(hw.volume()) / 128.0f / float(1u << hw.volumeDivShift()) *
                                        float(spu.masterVolume()) / 128.0f * spu.hostGain * spu.hostChannelGain[channel];
    for (float& v : g) v *= level;
    return g;
}

bool RemasterAudioMixer::followNote(uint32_t channel) {
    Voice& v = voices_[channel];
    const SpuChannelState& hw = source_->spuState().channels[channel];
    const uint64_t generation = source_->channelKeyOnGeneration(channel);
    if (!hw.keyed) {
        stopVoice(v);
        v.generation = generation;
        return false;
    }
    if (!playable(hw, channel)) return stopVoice(v), false;
    if (generation != v.generation) {
        stopVoice(v);
        v.generation = generation;
        startVoice(channel);
    }
    return v.on;
}

void RemasterAudioMixer::readAhead() {
    if (!source_ || !source_->spuState().masterEnable()) return;
    for (uint32_t ch = 0; ch < kDsSpuChannelCount; ch++) {
        const SpuChannelState& hw = source_->spuState().channels[ch];
        if (!followNote(ch) || hw.format() == SpuSampleFormat::PsgOrNoise) continue;
        // The console holds the 16 bytes it plays and the 16 after them.
        const int64_t per = hw.format() == SpuSampleFormat::Pcm8 ? 16 : hw.format() == SpuSampleFormat::Pcm16 ? 8 : 32;
        const int64_t played = std::max<int64_t>(0, hw.startPosition + hw.advanced + 1);
        const int64_t held = per * (played / per + 2) - 1 - hw.startPosition;
        decodeTo(ch, std::min(held, voices_[ch].index + int64_t(kRing - kSincTaps)));
    }
    if (!playsRecording()) {
        recorded_ = Recorded::No;
        return;
    }
    if (recorded_ == Recorded::No)
        recorded_ = Recorded::Unknown, mixedCount_ = studied_ = misses_ = 0, misfit_ = {}, playedPower_ = 0;
    studyRecording();
}

// The left speaker plays channel 1 only, the right one channel 3, and they play what the two capture units record.
bool RemasterAudioMixer::playsRecording() const {
    const SpuMasterState& spu = source_->spuState();
    if ((spu.soundCnt & 0x3F00) != 0x3900) return false;
    for (uint32_t i = 0; i < 2; i++) {
        const SpuChannelState& hw = spu.channels[1 + i * 2];
        const SpuCaptureState& rec = spu.capture[i];
        const uint32_t words = hw.loopStart + hw.length;
        if (!hw.isRunning() || hw.format() != SpuSampleFormat::Pcm16 || hw.loopMode() != SpuLoopMode::LoopInfinite ||
            hw.loopStart != 0 || words * 2 * hw.timerPeriod() / kDsTimerPerTick + 8 > kHistory)
            return false;
        if ((rec.cnt & 0x8E) != 0x80 || rec.destAddr != hw.sourceAddr || (rec.length && rec.length != words)) return false;
    }
    return true;
}

bool RemasterAudioMixer::consoleSample(uint32_t channel, float& out) const {
    const SpuChannelState& hw = source_->spuState().channels[channel];
    if (!hw.isRunning() || (source_->spuState().silenced >> channel & 1)) return false;
    if (hw.format() != SpuSampleFormat::PsgOrNoise) return sampleNow(channel, out);
    if (channel < 8 || channel >= 14 || hw.position < 0) return false;
    out = hw.psgDuty() != 7 && uint32_t(hw.position & 7) >= 7 - hw.psgDuty() ? 1.0f : -1.0f;
    return true;
}

// What was mixed one buffer ago, against what is played now.
void RemasterAudioMixer::studyRecording() {
    const SpuMasterState& spu = source_->spuState();
    float left = 0, right = 0, played[2] = {};
    for (uint32_t ch = 0; ch < kDsSpuChannelCount; ch++) {
        float s = 0;
        if (!consoleSample(ch, s)) continue;
        if (ch == 1 || ch == 3) {
            played[ch / 2] = s;
            continue;
        }
        const SpuChannelState& hw = spu.channels[ch];
        s *= float(hw.volume()) / 128.0f / float(1u << hw.volumeDivShift());
        left += s * float(128 - hw.pan()) / 128.0f, right += s * float(hw.pan()) / 128.0f;
    }
    mixed_[0][mixedAt_] = left, mixed_[1][mixedAt_] = right;
    const SpuChannelState& one = spu.channels[1];
    const uint32_t delay = one.length * 2 * one.timerPeriod() / kDsTimerPerTick + 2;
    const uint32_t then = (mixedAt_ + kHistory - delay) % kHistory;
    mixedAt_ = (mixedAt_ + 1) % kHistory;
    if (mixedCount_ <= delay + 64) {
        mixedCount_++;
        return;
    }
    const auto clip = [](float x) { return std::clamp(x, -1.0f, 1.0f); };
    const float l = mixed_[0][then], r = mixed_[1][then];
    const float guess[3][2] = {{l, r}, {clip(2 * l - r), clip(2 * r - l)}, {(l + r) / 2, (l + r) / 2}};
    for (int i = 0; i < 3; i++)
        for (int side = 0; side < 2; side++) misfit_[i] += (played[side] - guess[i][side]) * (played[side] - guess[i][side]);
    playedPower_ += played[0] * played[0] + played[1] * played[1];
    if (++studied_ < kStudy) return;
    const int best = int(std::min_element(misfit_.begin(), misfit_.end()) - misfit_.begin());
    if (playedPower_ > 1e-6 * kStudy) {  // (silence says nothing)
        if (misfit_[best] < 0.2 * playedPower_)
            recorded_ = Recorded(int(Recorded::Plain) + best), misses_ = 0;
        else if (++misses_ >= 5)
            recorded_ = Recorded::Unknown;
    }
    studied_ = 0, misfit_ = {}, playedPower_ = 0;
}

bool RemasterAudioMixer::sampleNow(uint32_t channel, float& out) const {
    const Voice& v = voices_[channel];
    const int64_t now = source_->spuState().channels[channel].advanced;
    if (!v.on || now > v.decoded || now + int64_t(kRing) <= v.decoded) return false;
    out = at(v, now);
    return true;
}

void RemasterAudioMixer::renderVoice(uint32_t channel, uint32_t frames) {
    if (!followNote(channel)) return;
    Voice& v = voices_[channel];
    const SpuChannelState& hw = source_->spuState().channels[channel];
    const Gains target = busGains(channel);
    const double step = hw.sampleRateHz() / config_.outputSampleRate;
    const bool held = hw.format() == SpuSampleFormat::PsgOrNoise && config_.interpolation != InterpolationMode::Nearest;
    // Sample data faster than the output: the average of points between two frames, against aliasing.
    const double density = step * (v.better ? v.better->ratio : 1.0);
    const uint32_t points = config_.interpolation == InterpolationMode::Nearest && !v.better
                                ? 1
                                : std::clamp(uint32_t(std::ceil(density - 1e-9)), 1u, 32u);
    for (uint32_t f = 0; f < frames; f++) {
        if (v.index >= v.end) {
            v.last = 0;
            return stopVoice(v);
        }
        float s = 0;
        if (held) {
            s = heldAverage(channel, step);
        } else {
            for (uint32_t k = 0; k < points; k++) {
                s += v.better ? betterAt(v, double(v.origin + v.index) + v.fraction)
                              : interpolate(channel, v.index, v.fraction);
                v.fraction += step / points;
                const double whole = std::floor(v.fraction);
                v.index += int64_t(whole), v.fraction -= whole;
            }
            s /= float(points);
        }
        v.last = s;
        for (uint32_t b = 0; b < buses_; b++) {
            v.gains[b] += (target[b] - v.gains[b]) * glide_;
            bus_[b][f] += s * v.gains[b];
        }
    }
}

bool RemasterAudioMixer::renderFrames(float* out, uint32_t frameCount) {
    if (!config_.active()) return false;
    const uint32_t channels = channelCountForLayout(config_.layout);
    while (frameCount) {
        const uint32_t n = std::min(frameCount, kBlock);
        renderBlock(out, n);
        out += size_t(n) * channels, frameCount -= n;
    }
    return true;
}

void RemasterAudioMixer::renderBlock(float* out, uint32_t frames) {
    for (uint32_t b = 0; b < buses_; b++) std::fill_n(bus_[b].begin(), frames, 0.0f);
    // (switched off, the console's channels stand still)
    if (source_ && source_->spuState().masterEnable())
        for (uint32_t ch = 0; ch < kDsSpuChannelCount; ch++) renderVoice(ch, frames);
    for (uint32_t b = 0; b < buses_; b++) {
        if (residue_[b] == 0) continue;
        for (uint32_t f = 0; f < frames; f++) residue_[b] -= residue_[b] * glide_, bus_[b][f] += residue_[b];
        if (std::fabs(residue_[b]) < 1e-6f) residue_[b] = 0;
    }

    const uint32_t channels = channelCountForLayout(config_.layout);
    if (config_.layout == ChannelLayout::HrtfBinaural) headphones(out, frames);
    else if (channels > 2) surround(out, frames);
    else
        for (uint32_t f = 0; f < frames; f++) out[f * 2] = bus_[0][f], out[f * 2 + 1] = bus_[1][f];
    for (size_t i = 0; i < size_t(frames) * channels; i++) out[i] = softLimit(out[i]);
}

// Buses: centre, left, right, and the same three behind the listener. A side sound reaches the far ear too, a little
// later, quieter and duller; one from behind is duller in both. (Height is not modelled.)
void RemasterAudioMixer::headphones(float* out, uint32_t frames) {
    for (uint32_t f = 0; f < frames; f++) {
        float part[3];
        for (int i = 0; i < 3; i++) part[i] = bus_[i][f] + rearShade_[i].run(bus_[i + 3][f], rearShadeA_);
        float far[2];
        for (int ear = 0; ear < 2; ear++) {
            earDelay_[ear][earAt_] = part[2 - ear];  // (the left ear hears the right side, and the other way round)
            const float late = earDelay_[ear][(earAt_ + kMaxDelay - earDelayFrames_) % kMaxDelay];
            far[ear] = 0.55f * earShadow_[ear].run(late, earShadowA_);
        }
        earAt_ = (earAt_ + 1) % kMaxDelay;
        out[f * 2] = part[0] + part[1] + far[0];
        out[f * 2 + 1] = part[0] + part[2] + far[1];
    }
}

float RemasterAudioMixer::echo(std::array<Echo, 3>& lines, float in) {
    float sum = 0;
    for (Echo& e : lines) {
        const float y = e.line[e.at];
        e.damp += 0.4f * (y - e.damp);
        e.line[e.at] = in + 0.6f * e.damp;
        if (++e.at == e.line.size()) e.at = 0;
        sum += y;
    }
    return sum / 3.0f;
}

void RemasterAudioMixer::surround(float* out, uint32_t frames) {
    const uint32_t channels = channelCountForLayout(config_.layout);
    for (uint32_t f = 0; f < frames; f++, out += channels) {
        for (uint32_t c = 0; c < channels; c++) out[c] = bus_[c][f];
        out[3] = lfe_.run(out[3]);
        if (config_.surroundReverbMix > 0) {
            out[4] += config_.surroundReverbMix * echo(echoes_[0], bus_[0][f]);
            out[5] += config_.surroundReverbMix * echo(echoes_[1], bus_[1][f]);
        }
    }
}

}  // namespace pt::remaster::audio
