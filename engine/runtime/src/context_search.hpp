// Where a parked thread's OSContext is, for save states (savestate.cpp): the one in main RAM whose PC slot holds the
// thread's fiber token (+ 4). The token's value alone is not enough: any data of the game may hold it (a sound loaded
// in Spirit Tracks's Papuchia Village does), so the words around it must look like an OSContext too.
#pragma once

#include <cstddef>
#include <cstdint>

namespace ntr {

inline constexpr uint32_t kOsContextPcPlus4 = 0x40;  // OSContext: cpsr, r0-r12, sp, lr, the PC + 4

// `ctx`: the OSContext's words (17 of them). A thread's CPSR has the System mode and none of the bits the ARM9 leaves
// at zero; its stack pointer is a word's address in main RAM or the DTCM (nothing, for one with no stack yet).
inline bool looks_like_os_context(const uint32_t* ctx) {
    const uint32_t cpsr = ctx[0], sp = ctx[14];
    if ((cpsr & 0x1Fu) != 0x1Fu || (cpsr & 0x07FFFF00u)) return false;
    return !(sp & 3u) && (sp == 0 || (sp >= 0x01FF8000u && sp < 0x03000000u));
}

// The address of the OSContext whose PC slot holds `want`, in `words` words of main RAM (at 0x02000000); 0: none, or
// more than one (not sure which).
inline uint32_t find_os_context(const uint32_t* ram, size_t words, uint32_t want) {
    constexpr size_t slot = kOsContextPcPlus4 / 4;
    uint32_t found = 0;
    for (size_t i = slot; i < words; i++) {
        if (ram[i] != want || !looks_like_os_context(ram + i - slot)) continue;
        if (found) return 0;
        found = 0x02000000u + uint32_t((i - slot) * 4);
    }
    return found;
}

}  // namespace ntr
