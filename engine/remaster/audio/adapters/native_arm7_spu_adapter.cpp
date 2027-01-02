// SPDX-License-Identifier: GPL-3.0-or-later
#include "native_arm7_spu_adapter.h"

namespace pt::remaster::audio {

size_t readArm7Memory(const Arm7Memory& m, uint32_t addr, void* dst, size_t size) {
    uint8_t* out = static_cast<uint8_t*>(dst);
    for (size_t i = 0; i < size; i++, addr++) {
        const uint8_t* base;
        uint32_t mask;
        if (addr >> 24 == 2) base = m.main, mask = m.mainMask;
        else if (addr >> 24 != 3) return i;
        else if (addr < 0x03800000 && m.sharedWram) base = m.sharedWram, mask = m.sharedMask;
        else base = m.wram, mask = m.wramMask;
        if (!base) return i;
        out[i] = base[addr & mask];
    }
    return size;
}

}  // namespace pt::remaster::audio
