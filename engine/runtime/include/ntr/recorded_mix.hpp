// The volume sliders where a game plays its own recorded mix. The sound driver's surround and mono modes (both Zelda
// games at sea and on the train) have the console record the mix into a small ring buffer, rework it there, and play
// only that: channel 1 is the left speaker, channel 3 the right one, about one buffer later. Every sound is in it
// already mixed, so a channel's volume cannot be changed any more. The recording is the game's own and stays as it is;
// here the same mix is kept a second time with the sliders in it, reworked the same way, and the difference between
// the two is added to what channels 1 and 3 play. With nothing turned down the difference is exactly 0.
// In dungeons and caves the games use the same recording for an echo, played by channels 1 and 3 into the normal mix:
// four recorded samples together, some thousand samples old, at some volume. How old and how loud is found by comparing.
// One console at a time, on the emulator's thread. Used by the patched SPU.cpp (engine/third_party/CMakeLists.txt).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ntr {

class RecordedMix {
public:
    enum class Rework : int { Plain, Wide, Mono, Echo };
    // Plain: as recorded. Wide: each side, and what it had more than the other two samples before (the SDK's surround,
    // exactly so in both games). Mono: half of both.

    // Before each sample: whether the second mix is needed. (On for a while after the last slider is back at 100 %:
    // what was mixed before that is still to be played.)
    bool wanted(bool per_channel) {
        if (per_channel) {
            if (!hold_) clear(true);
            hold_ = kRing;
        } else if (hold_) {
            hold_--;
        }
        return hold_ > 0;
    }

    // Another moment of the game (a loaded state): what the buffer holds is not known here.
    void forget() { clear(false); }

    // The console records `raw` on this side (0 left, 1 right) at `index` of its buffer; `heard` has the sliders in it.
    void record(int side, uint32_t address, uint32_t samples, uint32_t index, int32_t raw, int32_t heard) {
        Side& s = sides_[side];
        if (s.address != address || s.samples != samples || index != s.next % std::max(samples, 1u)) {
            if (s.samples) known_ = false;
            s.address = address, s.samples = samples;
            // (counted together with the other side, which is recorded at the same moments: never a round apart)
            const Side& o = sides_[side ^ 1];
            const uint64_t beside = o.samples == samples && o.next ? o.next : kRing;
            s.next = beside - beside % std::max(samples, 1u) + index;
            if (s.next > beside + samples / 2) s.next -= samples;
            else if (s.next + samples / 2 < beside) s.next += samples;
            s.first = s.next;
        }
        s.raw[s.next % kRing] = int16_t(raw), s.heard[s.next % kRing] = clip(heard);
        s.next++;
        constexpr float kKeep = 1.0f / 4096;
        raw_power_ += (float(raw) * float(raw) - raw_power_) * kKeep;
        heard_power_ += (float(heard) * float(heard) - heard_power_) * kKeep;
        if (side && searching()) search();
    }

    // Channel 1 or 3 plays `played`, sample `index` of the buffer at `address`: what to add to it.
    // `speaker`: it is all a speaker plays (else an echo, over the mix).
    int32_t correction(int side, uint32_t address, uint32_t index, int32_t played, bool speaker) {
        const Side& s = sides_[side];
        if (s.address != address || !s.samples || index >= s.samples) return not_known(speaker, played, true);
        const Side& o = sides_[side ^ 1];
        // The newest recording of this place that was in memory when the channel read it, ahead of playing it.
        const uint64_t behind = s.next + s.samples;
        if (behind < uint64_t(kAhead) + index + s.samples || s.samples + 2 * kAhead > kRing) return not_known(speaker, played, true);
        const uint64_t newest = s.next - kAhead;
        const uint64_t n = newest - (newest - index) % s.samples;
        if (n < s.first + 2 || n < o.first + 2 || n >= o.next || o.samples != s.samples) return not_known(speaker, played, true);
        int32_t as_recorded[4];
        for (int i = 0; i < 3; i++) as_recorded[i] = rework(Rework(i), s.raw, o.raw, n);
        const bool echo = echo_gain_ > 0 && n >= s.first + echo_age_ + 4;
        const float sum = echo ? four(s.raw, n - echo_age_) : 0.0f;
        as_recorded[3] = echo ? int32_t(std::lround(sum * echo_gain_)) : 0;
        study(played, as_recorded, echo, sum);
        if (n != snapped_at_[side]) snap(side, n, played), snapped_at_[side] = n;
        const bool trust = decided_ || (known_ && studied_ <= 64);
        if (mode_ == Rework::Echo && echo && trust)
            return int32_t(std::lround(four(s.heard, n - echo_age_) * echo_gain_)) - as_recorded[3];
        if (mode_ != Rework::Echo && trust) return rework(mode_, s.heard, o.heard, n) - as_recorded[int(mode_)];
        return not_known(speaker, played, mode_ == Rework::Echo && echo_gain_ > 0 && !echo);
    }

    Rework mode() const { return mode_; }
    // How far what is played is from the reworked recording, 0 to 1 of its power (for the trace).
    float misfit() const { return power_ > 0 ? error_[int(mode_)] / power_ : 0.0f; }
    uint32_t echo_age() const { return echo_age_; }
    float echo_gain() const { return echo_gain_; }
    uint32_t samples() const { return sides_[0].samples; }

    static constexpr uint32_t kRing = 16384;  // samples kept: several buffers, a power of two
    static int32_t rework(Rework how, const int16_t* own, const int16_t* other, uint64_t n) {
        const int32_t a = own[n % kRing], b = other[n % kRing];
        if (how == Rework::Plain) return a;
        if (how == Rework::Mono) return (a + b) >> 1;
        return clip(a + own[(n - 2) % kRing] - other[(n - 2) % kRing]);
    }

private:
    // Not (yet) known what it is made of: as much quieter as the whole mix is. (An echo is in that mix itself: where
    // the console's buffer was not followed from the start, no echo rather than an old one going round.)
    int32_t not_known(bool speaker, int32_t played, bool before) const {
        // (After a slider's first move: what is played now was recorded before it.)
        if (known_ && before) return 0;
        if (!speaker && !known_) return -played;
        return raw_power_ > 1 ? int32_t(float(played) * (std::min(1.0f, std::sqrt(heard_power_ / raw_power_)) - 1.0f)) : 0;
    }

    static constexpr uint32_t kAhead = 24;    // the console reads 16 samples ahead, and records 8 at a time
    struct Side {
        uint32_t address = 0, samples = 0;
        uint64_t first = 0, next = 0;  // counted so that n % samples is the place in the buffer
        int16_t raw[kRing], heard[kRing];
    };

    static int16_t clip(int32_t v) { return int16_t(std::clamp(v, -0x8000, 0x7FFF)); }
    void clear(bool known) {
        for (Side& s : sides_) s.address = s.samples = 0, s.first = s.next = 0;
        known_ = known, decided_ = false, studied_ = 0, power_ = 0;
        std::fill(error_, error_ + 4, 0.0f);
        snapped_[0] = snapped_[1] = 0;
    }
    static float four(const int16_t* x, uint64_t n) {
        return float(x[n % kRing] + x[(n - 1) % kRing] + x[(n - 2) % kRing] + x[(n - 3) % kRing]);
    }
    void study(int32_t played, const int32_t as_recorded[4], bool echo, float sum) {
        constexpr float kKeep = 1.0f / 1024;
        power_ += (float(played) * float(played) - power_) * kKeep;
        for (int i = 0; i < 4; i++) {
            const float off = i < 3 || echo ? float(played - as_recorded[i]) : float(played) * 2;
            error_[i] += (off * off - error_[i]) * kKeep;
        }
        const int best = int(std::min_element(error_, error_ + 4) - error_);
        if (error_[best] < 0.5f * error_[int(mode_)]) mode_ = Rework(best);
        // (Silence says nothing: what was found stays.)
        if (++studied_ > 64 && power_ >= 16) decided_ = error_[int(mode_)] < 0.05f * power_;
        if (decided_ || studied_ > 2 * kRing) known_ = true;
        if (!echo) return;
        // The echo's volume, which a game may fade: the driver's steps (128 of them, for the mean of the four).
        match_[0] += (float(played) * sum - match_[0]) * kKeep, match_[1] += (sum * sum - match_[1]) * kKeep;
        if (match_[1] > 1000) echo_gain_ = step(match_[0] / match_[1]);
    }
    static float step(float gain) {
        const float steps = gain * 512, whole = std::round(steps);
        return std::fabs(steps - whole) < 0.2f ? whole / 512 : gain;
    }

    // Which recorded samples an echo is made of: a short piece of what is played, against every age, a few at a time.
    static constexpr uint32_t kSnap = 256, kOldest = 8192, kAges = 4;
    bool searching() const { return snapped_[0] == kSnap && snapped_[1] == kSnap; }
    void snap(int side, uint64_t n, int32_t played) {
        if (snapped_[side] == kSnap || (snapped_[side] == 0 && decided_)) return;
        if (snapped_[side] == 0 || n != snap_at_[side] + snapped_[side]) snapped_[side] = 0, snap_at_[side] = n;
        snap_[side][snapped_[side]++] = float(played);
        age_ = 0, best_ = 0.05f;
    }
    void search() {
        for (uint32_t k = 0; k < kAges && age_ < kOldest; k++, age_++) {
            float pp = 0, ps = 0, ss = 0;
            for (int side = 0; side < 2; side++) {
                if (snap_at_[side] < sides_[side].first + age_ + 4) return stop_search();
                for (uint32_t i = 0; i < kSnap; i++) {
                    const float p = snap_[side][i], x = four(sides_[side].raw, snap_at_[side] + i - age_);
                    pp += p * p, ps += p * x, ss += x * x;
                }
            }
            if (pp < 1000 || ss < 1000 || ps <= 0) continue;
            const float left = 1 - ps * ps / (pp * ss);
            if (left < best_) best_ = left, found_age_ = age_, found_gain_ = ps / ss;
        }
        if (age_ >= kOldest) stop_search();
    }
    void stop_search() {
        if (best_ < 0.05f) {
            echo_age_ = found_age_, echo_gain_ = step(found_gain_);
            match_[0] = found_gain_ * 1e6f, match_[1] = 1e6f;
            error_[int(Rework::Echo)] = 0, mode_ = Rework::Echo;
        }
        snapped_[0] = snapped_[1] = 0;
    }

    Side sides_[2];
    Rework mode_ = Rework::Plain;
    float error_[4] = {}, power_ = 0, raw_power_ = 0, heard_power_ = 0;
    uint32_t echo_age_ = 0, found_age_ = 0, age_ = 0;
    float echo_gain_ = 0, found_gain_ = 0, best_ = 0, match_[2] = {};
    float snap_[2][kSnap];
    uint32_t snapped_[2] = {};
    uint64_t snap_at_[2] = {}, snapped_at_[2] = {};
    uint32_t hold_ = 0;
    uint32_t studied_ = 0;
    bool decided_ = false;  // `mode_` is how it is made
    bool known_ = true;  // what the buffer held before is the console's own sound, with no slider moved yet
};

inline RecordedMix recorded_mix;

}  // namespace ntr
