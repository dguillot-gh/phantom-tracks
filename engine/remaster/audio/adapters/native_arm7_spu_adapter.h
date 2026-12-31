// SPDX-License-Identifier: GPL-3.0-or-later
// The sound source while the recompiled ARM7 runs: it takes the sound driver's register writes straight from the
// recompiled code, keeps the channels' time itself and answers register reads, with nothing of melonDS.
// (Today's runtime still passes the same writes on to melonDS, which times and captures sound for the game.)
#pragma once

#include "../spu_register_file.h"

namespace pt::remaster::audio {

// The ARM7's RAM as flat memory: main RAM (mirrored), the shared WRAM it has now, and its own WRAM.
struct Arm7Memory {
    const uint8_t* main = nullptr;
    uint32_t mainMask = 0;
    const uint8_t* sharedWram = nullptr;  // null: none of it is the ARM7's (its own WRAM shows there)
    uint32_t sharedMask = 0;
    const uint8_t* wram = nullptr;
    uint32_t wramMask = 0;
};
size_t readArm7Memory(const Arm7Memory& memory, uint32_t addr, void* dst, size_t size);

class NativeArm7SpuAdapter final : public SpuRegisterFile {
public:
    using SpuRegisterFile::SpuRegisterFile;
};

}  // namespace pt::remaster::audio
