// SPDX-License-Identifier: GPL-3.0-or-later
// Enhanced audio: the shared types (settings, speaker layouts, the DS sound registers, 3D positions).
#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace pt::remaster::audio {

constexpr uint32_t kDsSpuChannelCount = 16;
constexpr uint32_t kDsArm7ClockHz = 33513982;
constexpr uint32_t kDsCyclesPerTick = 1024;  // one output sample of the DS: 32728.5 Hz
constexpr uint32_t kDsTimerPerTick = 512;    // the channels' timers run at half the clock

enum class ChannelLayout : uint8_t {
    Classic32k = 0,    // the console's own mix: the enhanced mixer is not used at all
    Stereo = 1,        // FL FR
    HrtfBinaural = 2,  // two channels for headphones
    Surround51 = 3,    // FL FR FC LFE RL RR
    Surround71 = 4,    // FL FR FC LFE RL RR SL SR
};

enum class InterpolationMode : uint8_t { Nearest = 0, Linear = 1, CubicHermite = 2, WindowedSinc = 3 };
enum class SpuSampleFormat : uint8_t { Pcm8 = 0, Pcm16 = 1, ImaAdpcm = 2, PsgOrNoise = 3 };
enum class SpuLoopMode : uint8_t { Manual = 0, LoopInfinite = 1, OneShot = 2, Reserved = 3 };

// Enhanced: richer versions, made on this device from the player's ROM. Own: the player's files.
enum class MusicChoice : uint8_t { Original = 0, Enhanced = 1, Own = 2 };
constexpr int kMusicChoices = 3;

struct AudioRemasterConfig {
    bool enhanced = false;
    uint32_t outputSampleRate = 48000;  // 48000 or 96000
    ChannelLayout layout = ChannelLayout::Stereo;
    InterpolationMode interpolation = InterpolationMode::CubicHermite;
    bool enableSpatial3dSfx = false;    // use the emitters' positions (nothing sets them yet)
    float surroundMusicWidth = 0.30f;   // 0 = front speakers only
    float surroundReverbMix = 0.25f;    // ambience in the rear speakers
    float lfeCrossoverHz = 120.0f;
    bool betterSamples = true;          // the ROM's own samples with the octaves they lack (samples/sample_library.h)
    std::string packDirectory;          // a folder of WAV files to play instead of the ROM's samples ("": none)
    // Other songs than the game's (music/README.md). Works with the enhanced mixer on or off.
    MusicChoice music = MusicChoice::Original;
    std::string musicDirectory;      // the player's files ("": the program's own place for them)
    std::string madeMusicDirectory;  // the made ones (not a setting: the program's own place)

    // Off, or "classic": the sound is melonDS's own, untouched.
    bool active() const { return enhanced && layout != ChannelLayout::Classic32k; }
    bool operator==(const AudioRemasterConfig&) const = default;
};

// settings.ini: takes one key (audio_*). False if it is not one of these.
bool readAudioSetting(AudioRemasterConfig& config, std::string_view key, std::string_view value);
// The lines for settings.ini, each with its end of line.
std::string writeAudioSettings(const AudioRemasterConfig& config);

// The one choice the menus show: 0 Off, 1 Stereo, 2 Headphones, 3 5.1, 4 7.1.
constexpr int kAudioModes = 5;
inline int audioMode(const AudioRemasterConfig& c) { return c.active() ? int(c.layout) : 0; }
inline void setAudioMode(AudioRemasterConfig& c, int mode) {
    c.enhanced = mode > 0 && mode < kAudioModes;
    if (c.enhanced) c.layout = ChannelLayout(mode);
}
// ...and the second one: 0 48 kHz, 1 96 kHz.
inline int audioQuality(const AudioRemasterConfig& c) { return c.outputSampleRate >= 96000 ? 1 : 0; }
inline void setAudioQuality(AudioRemasterConfig& c, int quality) { c.outputSampleRate = quality > 0 ? 96000 : 48000; }

// One of the 16 channels: its registers, and where in its sample the console is.
struct SpuChannelState {
    uint32_t cnt = 0;         // SOUNDxCNT
    uint32_t sourceAddr = 0;  // SOUNDxSAD
    uint16_t timer = 0;       // SOUNDxTMR
    uint16_t loopStart = 0;   // SOUNDxPNT, 32-bit words from sourceAddr (the ADPCM header counts)
    uint32_t length = 0;      // SOUNDxLEN, words after loopStart

    // Position as the console counts it: samples from sourceAddr, below 0 in the start delay. ADPCM: 0..7 is the header.
    int32_t position = 0;
    uint32_t timerCount = 0;  // the timer's present value, `timer`..0xFFFF

    // For the mixer, which plays the time since the last register write after these registers have gone on:
    bool keyed = false;         // the driver started it and has not stopped it (a one-shot that ended is still keyed)
    int32_t startPosition = 0;  // `position` when channelKeyOnGeneration last changed,
    float startFraction = 0;    // and how far to the next sample it was
    int64_t advanced = 0;       // samples since then (it does not go back at a loop)

    bool isRunning() const { return (cnt >> 31) != 0; }
    uint32_t volume() const { return full(cnt & 0x7F); }
    uint32_t volumeDivShift() const { return kDivShift[(cnt >> 8) & 3]; }
    uint32_t pan() const { return full((cnt >> 16) & 0x7F); }  // 0 = left, 64 = centre, 128 = right
    uint32_t psgDuty() const { return (cnt >> 24) & 7; }
    SpuLoopMode loopMode() const { return SpuLoopMode((cnt >> 27) & 3); }
    SpuSampleFormat format() const { return SpuSampleFormat((cnt >> 29) & 3); }
    uint32_t timerPeriod() const { return 0x10000u - timer; }
    double sampleRateHz() const { return kDsArm7ClockHz * 0.5 / timerPeriod(); }

    static uint32_t full(uint32_t v) { return v == 127 ? 128 : v; }  // (the DS counts 127 as 128)

private:
    static constexpr uint32_t kDivShift[4] = {0, 1, 2, 4};
};

struct SpuCaptureState {
    uint8_t cnt = 0;
    uint32_t destAddr = 0;
    uint16_t length = 0;
};

struct SpuMasterState {
    uint16_t soundCnt = 0;
    uint16_t soundBias = 0;
    bool muted = false;  // POWCNT2: the sound chip's output is off
    std::array<SpuChannelState, kDsSpuChannelCount> channels{};
    std::array<SpuCaptureState, 2> capture{};

    // The player's own volume settings, not the console's.
    float hostGain = 1.0f;
    std::array<float, kDsSpuChannelCount> hostChannelGain = filled();
    uint32_t silenced = 0;  // one bit a channel: the sound chip leaves it out (own music plays instead)

    bool masterEnable() const { return (soundCnt & 0x8000) != 0; }
    uint32_t masterVolume() const { return SpuChannelState::full(soundCnt & 0x7F); }
    // SOUNDCNT bits 8-13: what each side plays, and whether channels 1 and 3 are in the mixer.
    bool reachesLeft(uint32_t ch) const { return reaches(ch, (soundCnt >> 8) & 3); }
    bool reachesRight(uint32_t ch) const { return reaches(ch, (soundCnt >> 10) & 3); }

private:
    static std::array<float, kDsSpuChannelCount> filled() {
        std::array<float, kDsSpuChannelCount> a;
        a.fill(1.0f);
        return a;
    }
    bool reaches(uint32_t ch, uint32_t source) const {
        if (source == 0) return !(ch == 1 && (soundCnt & 0x1000)) && !(ch == 3 && (soundCnt & 0x2000));
        return (ch == 1 && (source & 1)) || (ch == 3 && (source & 2));
    }
};

struct Vec3f {
    float x = 0, y = 0, z = 0;
};

struct SpatialListener3D {
    Vec3f position{};
    Vec3f forward{0, 0, -1};
    Vec3f up{0, 1, 0};
};

// Where a channel's sound is in the 3D world.
struct SpatialEmitter3D {
    bool active = false;
    Vec3f position{};
    float minDistance = 2.0f;
    float maxDistance = 45.0f;
    float rolloff = 1.0f;     // 0: no extra fading with distance (the games fade their sounds themselves)
    bool isLfeHeavy = false;  // cannons, stomps, the train's rumble: also to the subwoofer
};

inline uint32_t channelCountForLayout(ChannelLayout layout) {
    return layout == ChannelLayout::Surround71 ? 8 : layout == ChannelLayout::Surround51 ? 6 : 2;
}

// The layout to use on a device with this many speakers.
inline ChannelLayout layoutForDevice(ChannelLayout wanted, uint32_t deviceChannels) {
    if (wanted == ChannelLayout::Surround71 && deviceChannels < 8) wanted = ChannelLayout::Surround51;
    if (wanted == ChannelLayout::Surround51 && deviceChannels < 6) wanted = ChannelLayout::Stereo;
    return wanted;
}

}  // namespace pt::remaster::audio
