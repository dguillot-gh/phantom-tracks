// SPDX-License-Identifier: GPL-3.0-or-later
#include "rom_songs.h"

#include <algorithm>

namespace pt::remaster::audio {
namespace {
using Bytes = std::span<const uint8_t>;

uint32_t get(Bytes b, size_t at, uint32_t bytes) {
    if (at > b.size() || b.size() - at < bytes) return 0;
    uint32_t v = 0;
    for (uint32_t i = 0; i < bytes; i++) v |= uint32_t(b[at + i]) << (8 * i);
    return v;
}
Bytes part(Bytes b, size_t at, size_t size) {
    return at > b.size() || size > b.size() - at ? Bytes{} : b.subspan(at, size);
}
}  // namespace

uint64_t songHash(Bytes file) {
    uint64_t h = 1469598103934665603ull;
    for (const uint8_t v : file) h = (h ^ v) * 1099511628211ull;
    return h;
}

std::unordered_map<uint64_t, RomSong> romSongs(Bytes rom) {
    std::unordered_map<uint64_t, RomSong> out;
    const Bytes table = part(rom, get(rom, 0x48, 4), get(rom, 0x4C, 4));
    Bytes sdat;
    for (size_t i = 0; i + 8 <= table.size() && sdat.empty(); i += 8) {
        const uint32_t a = get(table, i, 4), b = get(table, i + 4, 4);
        if (b > a && b - a >= 0x40 && get(rom, a, 4) == 0x54414453) sdat = part(rom, a, b - a);  // "SDAT"
    }
    const Bytes info = part(sdat, get(sdat, 0x18, 4), get(sdat, 0x1C, 4));
    const Bytes files = part(sdat, get(sdat, 0x20, 4), get(sdat, 0x24, 4));
    const size_t list = get(info, 8, 4);
    if (!list) return out;
    const uint32_t count = std::min(get(info, list, 4), 0x10000u);
    for (uint32_t n = 0; n < count; n++) {
        const uint32_t record = get(info, list + 4 + size_t(n) * 4, 4);
        if (!record) continue;
        const size_t entry = 12 + size_t(get(info, record, 2)) * 16;
        const Bytes file = part(sdat, get(files, entry, 4), get(files, entry + 4, 4));
        if (file.size() < 0x1C || get(file, 0, 4) != 0x51455353) continue;  // "SSEQ"
        RomSong& song = out[songHash(part(file, 0, get(file, 8, 4)))];
        song.numbers.push_back(n);
        song.volume = std::max(song.volume, uint8_t(std::min(get(info, record + 6, 1), 127u)));
    }
    return out;
}

}  // namespace pt::remaster::audio
