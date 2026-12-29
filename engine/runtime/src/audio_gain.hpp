// The volume sliders (host only: neither the console's state nor what its sound capture records changes): one for all
// sound and one for each group of channels, moved without clicks.
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>

namespace ntr {

enum class SoundGroup : std::uint8_t { Unknown, Music, SoundEffects, LowHealthBeep };

inline std::int32_t scale_audio_sample(std::int32_t sample, std::uint32_t gain_q16) {
    if (gain_q16 == 65536u) return sample;
    return static_cast<std::int32_t>((static_cast<std::int64_t>(sample) * gain_q16) / 65536);
}

class AudioGainRamp {
public:
    static constexpr int kRampTicks = 328;  // ~10 ms at the DS 32.768 kHz SPU mix rate
    struct Snapshot { std::uint32_t current, target, from; int position; };

    void set_target(int percent) {
        const std::uint32_t next = static_cast<std::uint32_t>(std::clamp(percent, 0, 100)) * 65536u / 100u;
        if (next == target_q16_) return;
        from_q16_ = current_q16_;
        target_q16_ = next;
        position_ = 0;
    }

    std::uint32_t advance() {
        if (position_ < kRampTicks) {
            ++position_;
            const std::int64_t delta = static_cast<std::int64_t>(target_q16_) - from_q16_;
            current_q16_ = static_cast<std::uint32_t>(static_cast<std::int64_t>(from_q16_) +
                                                       delta * position_ / kRampTicks);
        }
        return current_q16_;
    }

    std::uint32_t current_q16() const { return current_q16_; }
    std::uint32_t target_q16() const { return target_q16_; }
    std::uint32_t from_q16() const { return from_q16_; }
    int position() const { return position_; }
    Snapshot snapshot() const { return {current_q16_, target_q16_, from_q16_, position_}; }
    void restore(std::uint32_t current, std::uint32_t target, std::uint32_t from, int position) {
        current_q16_ = current;
        target_q16_ = target;
        from_q16_ = from;
        position_ = std::clamp(position, 0, kRampTicks);
    }

private:
    std::uint32_t current_q16_ = 65536u, target_q16_ = 65536u, from_q16_ = 65536u;
    int position_ = kRampTicks;
};

// Percent, 0 to 100 each; 100 is the DS's own level.
struct AudioGains {
    int master = 100, music = 100, effects = 100, beep = 100;
    bool operator==(const AudioGains&) const = default;
};

// From the sliders (any thread) to the mixing of each sample (the emulator's thread).
class AudioGainController {
public:
    void set_gains(const AudioGains& g) {
        const int v[4] = {g.master, g.music, g.effects, g.beep};
        for (size_t i = 0; i < 4; i++) wanted_[i].store(std::clamp(v[i], 0, 100), std::memory_order_relaxed);
    }
    // The game starts with the sliders where they are: no fade.
    void start(const AudioGains& g) {
        set_gains(g);
        for (size_t i = 0; i < 4; i++) {
            ramps_[i].set_target(wanted_[i].load());
            ramps_[i].restore(ramps_[i].target_q16(), ramps_[i].target_q16(), ramps_[i].target_q16(), AudioGainRamp::kRampTicks);
        }
    }

    void set_group(int channel, SoundGroup group) {
        if (channel >= 0 && channel < 16) groups_[size_t(channel)] = group;
    }
    SoundGroup group(int channel) const {
        return channel >= 0 && channel < 16 ? groups_[size_t(channel)] : SoundGroup::Unknown;
    }

    // One sample further. `per_channel`: some group is not at 100 %, and `channels` has every channel's gain.
    void tick(std::uint32_t& master, bool& per_channel, std::uint32_t channels[16]) {
        for (size_t i = 0; i < 4; i++) {
            ramps_[i].set_target(wanted_[i].load(std::memory_order_relaxed));
            ramps_[i].advance();
        }
        master = ramps_[0].current_q16();
        per_channel = false;
        for (size_t i = 1; i < 4; i++) per_channel = per_channel || ramps_[i].current_q16() != 65536u;
        if (!per_channel) return;
        for (size_t ch = 0; ch < 16; ch++) channels[ch] = gain(groups_[ch]);
    }

    // A group's gain now, without the master's (for music that does not come from the console's sound chip, too).
    std::uint32_t gain(SoundGroup g) const {
        return g == SoundGroup::Unknown ? 65536u : ramps_[size_t(g)].current_q16();
    }
    std::uint32_t master() const { return ramps_[0].current_q16(); }

private:
    std::array<std::atomic<int>, 4> wanted_{100, 100, 100, 100};
    std::array<AudioGainRamp, 4> ramps_;  // master, then the groups in SoundGroup's order
    std::array<SoundGroup, 16> groups_{};
};

}  // namespace ntr
