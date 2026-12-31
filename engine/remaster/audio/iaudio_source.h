// SPDX-License-Identifier: GPL-3.0-or-later
// Enhanced audio: what the mixer reads from the console, and what a sound driver writes to.
#pragma once

#include <cstddef>
#include <cstdint>

#include "audio_remaster_types.h"

namespace pt::remaster::audio {

// All of this is used on the emulator's thread only: the mixer renders there, between the console's own steps, so
// the registers and the sample data it reads are the ones of that moment. Only finished sound leaves the thread.
class IAudioSource {
public:
    virtual ~IAudioSource() = default;
    virtual const SpuMasterState& spuState() const = 0;
    // Copies from the ARM7's memory; the bytes copied (less than asked for: outside its RAM).
    virtual size_t readGuestRam(uint32_t guestAddr, void* dst, size_t sizeBytes) const = 0;
    // Changes when a channel starts a note, or goes on somewhere else (a loaded state). The mixer then starts its
    // voice at the channel's `startPosition`.
    virtual uint64_t channelKeyOnGeneration(uint32_t channelIndex) const = 0;
};

// The sound registers (0x04000400-0x0400051F) as the ARM7's program sees them.
class ISpuRegisterSink {
public:
    virtual ~ISpuRegisterSink() = default;
    virtual void writeMmio8(uint32_t addr, uint8_t value) = 0;
    virtual void writeMmio16(uint32_t addr, uint16_t value) = 0;
    virtual void writeMmio32(uint32_t addr, uint32_t value) = 0;
    virtual uint8_t readMmio8(uint32_t addr) const = 0;
    virtual uint16_t readMmio16(uint32_t addr) const = 0;
    virtual uint32_t readMmio32(uint32_t addr) const = 0;
};

}  // namespace pt::remaster::audio
