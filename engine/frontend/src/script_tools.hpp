// What a scripted test run (--input-script) and a debugging session can write out, the same in both games.
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "ntr/runtime.hpp"

namespace ntr::tools {

// The script's `ramdump FILE`: main RAM (4 MB from 0x02000000), then DTCM (16 KB from 0x027E0000: the game's managers)
// and ITCM (32 KB from 0x01FF8000: its fast code). It holds the game's own code: never to be shared or committed.
inline bool dump_ram(Runtime& rt, const std::string& path) {
    std::FILE* out = std::fopen(path.c_str(), "wb");
    if (!out) return false;
    std::vector<uint32_t> ram(0x100000 + 0x1000 + 0x2000);
    for (uint32_t k = 0; k < ram.size(); k++)
        ram[k] = rt.peek32(k < 0x100000   ? 0x02000000u + k * 4
                           : k < 0x101000 ? 0x027E0000u + (k - 0x100000) * 4
                                          : 0x01FF8000u + (k - 0x101000) * 4);
    const bool ok = std::fwrite(ram.data(), 4, ram.size(), out) == ram.size();
    return std::fclose(out) == 0 && ok;
}

// NTR_AUDIO_DUMP=file.raw: the game's sound as it comes (16-bit stereo, 48 kHz) from the start of the run, so a
// scripted test can check a sound by its frame.
inline void dump_audio(const int16_t* samples, size_t frames) {
    static std::FILE* const out = [] {
        const char* p = std::getenv("NTR_AUDIO_DUMP");
        return p && *p ? std::fopen(p, "wb") : nullptr;
    }();
    if (out) std::fwrite(samples, sizeof(int16_t) * 2, frames, out), std::fflush(out);
}

}  // namespace ntr::tools
