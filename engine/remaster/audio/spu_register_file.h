// SPDX-License-Identifier: GPL-3.0-or-later
// The DS's sound registers and channel timing: what a sound driver writes, and what it reads back (a one-shot sample
// that has ended clears its start bit). Makes no sound itself. Both adapters are built on it.
#pragma once

#include <array>
#include <cstdint>
#include <functional>

#include "iaudio_source.h"

namespace pt::remaster::audio {

// Reads the ARM7's memory: (address, destination, bytes) -> bytes copied.
using ReadRamFn = std::function<size_t(uint32_t, void*, size_t)>;

class SpuRegisterFile : public IAudioSource, public ISpuRegisterSink {
public:
    static constexpr uint32_t kBase = 0x04000400;
    static constexpr uint32_t kEnd = 0x04000520;
    static bool contains(uint32_t addr) { return addr >= kBase && addr < kEnd; }

    explicit SpuRegisterFile(ReadRamFn readRam) : readRam_(std::move(readRam)) {}

    void writeMmio8(uint32_t addr, uint8_t value) override { write(addr, value, 0xFFu); }
    void writeMmio16(uint32_t addr, uint16_t value) override { write(addr & ~1u, value, 0xFFFFu); }
    void writeMmio32(uint32_t addr, uint32_t value) override { write(addr & ~3u, value, 0xFFFFFFFFu); }
    uint8_t readMmio8(uint32_t addr) const override { return uint8_t(readMmio32(addr) >> ((addr & 3) * 8)); }
    uint16_t readMmio16(uint32_t addr) const override { return uint16_t(readMmio32(addr) >> ((addr & 2) * 8)); }
    uint32_t readMmio32(uint32_t addr) const override;

    // One output sample of the console: the channels' timers and positions go on.
    void tick();

    void setHostGains(float master, const std::array<float, kDsSpuChannelCount>& channels) {
        state_.hostGain = master, state_.hostChannelGain = channels;
    }
    void setMuted(bool muted) { state_.muted = muted; }
    void setSilenced(uint32_t channels) { state_.silenced = channels; }

    // Takes everything over from another copy of the registers (a loaded state, the other ARM7): every voice goes on
    // from that copy's positions.
    void adopt(const SpuMasterState& from);

    const SpuMasterState& spuState() const override { return state_; }
    size_t readGuestRam(uint32_t addr, void* dst, size_t size) const override {
        return readRam_ ? readRam_(addr, dst, size) : 0;
    }
    uint64_t channelKeyOnGeneration(uint32_t ch) const override { return ch < kDsSpuChannelCount ? generation_[ch] : 0; }

protected:
    SpuMasterState state_{};

private:
    void write(uint32_t addr, uint32_t value, uint32_t mask);
    void writeWord(uint32_t addr, uint32_t value);

    ReadRamFn readRam_;
    std::array<uint64_t, kDsSpuChannelCount> generation_{};
    std::array<bool, kDsSpuChannelCount> timerPending_{};
};

}  // namespace pt::remaster::audio
