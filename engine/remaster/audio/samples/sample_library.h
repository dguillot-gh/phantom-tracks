// SPDX-License-Identifier: GPL-3.0-or-later
// Enhanced audio: better versions of the games' own instrument and effect samples. They are made on the player's
// device from the player's own ROM (the upper octaves the DS's small samples leave out, from their own overtones), or
// read from a folder of WAV files. The game goes on choosing the sample, its pitch, its volume and when it stops.
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "../iaudio_source.h"

namespace pt::remaster::audio {

struct BetterSample {
    std::vector<int16_t> pcm;
    float level = 1;                     // what pcm is to be multiplied by
    double ratio = 1;                    // of its samples to one of the original's
    bool looped = false;
    uint32_t loopStart = 0, loopEnd = 0;  // in pcm; it goes back from loopEnd to loopStart
};

// One sample of the ROM's sound archive.
struct RomSample {
    uint32_t archive = 0, number = 0;  // which wave archive, and which sample in it
    uint8_t format = 0;                // as SpuSampleFormat
    bool looped = false;
    uint32_t rate = 0, loopStart = 0, length = 0;  // Hz; words, as in SOUNDxPNT and SOUNDxLEN
    std::span<const uint8_t> data;     // (in the ROM)

    std::vector<float> decode() const;
    uint32_t loopSample() const;       // where decode()'s loop starts
};

// Every sample of the first sound archive in a DS ROM. Empty when there is none or it is damaged.
std::vector<RomSample> romSamples(std::span<const uint8_t> rom);

// The sample with one or two octaves added on top (nothing to add: an empty one).
BetterSample addOvertones(const RomSample& sample);

// A mono or stereo (then mixed to one) 8, 16, 24 or 32-bit WAV, its loop from the "smpl" chunk, else the original's.
bool readSampleWav(const std::filesystem::path& file, const RomSample& original, BetterSample& out, std::string& error);

class SampleLibrary {
public:
    struct Options {
        bool overtones = false;
        std::filesystem::path pack;  // <archive>/<number>.wav, e.g. 0/0123.wav; before the overtones
    };
    // Takes seconds: not on the game's thread. Null when `stop` became true.
    static std::shared_ptr<const SampleLibrary> make(std::span<const uint8_t> rom, const Options& options,
                                                     const std::atomic<bool>& stop);

    // The better version of what a channel starts to play; null: none.
    const BetterSample* find(const IAudioSource& source, const SpuChannelState& channel) const;

    size_t fromPack = 0, made = 0, bytes = 0;
    std::vector<std::string> problems;  // files of the pack that cannot be used

private:
    std::unordered_map<uint64_t, BetterSample> samples_;
};

}  // namespace pt::remaster::audio
