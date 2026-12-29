// SPDX-License-Identifier: GPL-3.0-or-later
// Reading a DS game's sound archive (SDAT) out of the player's ROM: its sequences, banks and samples.
#pragma once

#include <cstdint>
#include <span>

namespace pt::remaster::audio {

using Bytes = std::span<const uint8_t>;

inline uint32_t readLittle(Bytes b, size_t at, uint32_t bytes) {  // 0 past the end
    if (at > b.size() || b.size() - at < bytes) return 0;
    uint32_t v = 0;
    for (uint32_t i = 0; i < bytes; i++) v |= uint32_t(b[at + i]) << (8 * i);
    return v;
}
inline Bytes partOf(Bytes b, size_t at, size_t size) {  // empty if it is not all there
    return at > b.size() || size > b.size() - at ? Bytes{} : b.subspan(at, size);
}

class SoundArchive {
public:
    enum Kind : uint32_t { Sequence = 0, Bank = 2, WaveArchive = 3 };

    explicit SoundArchive(Bytes rom) {
        const Bytes table = partOf(rom, readLittle(rom, 0x48, 4), readLittle(rom, 0x4C, 4));
        for (size_t i = 0; i + 8 <= table.size() && all_.empty(); i += 8) {
            const uint32_t a = readLittle(table, i, 4), b = readLittle(table, i + 4, 4);
            if (b > a && b - a >= 0x40 && readLittle(rom, a, 4) == 0x54414453) all_ = partOf(rom, a, b - a);  // "SDAT"
        }
        info_ = partOf(all_, readLittle(all_, 0x18, 4), readLittle(all_, 0x1C, 4));
        files_ = partOf(all_, readLittle(all_, 0x20, 4), readLittle(all_, 0x24, 4));
    }

    uint32_t count(Kind k) const {
        const size_t list = readLittle(info_, 8 + size_t(k) * 4, 4);
        const uint32_t n = list ? readLittle(info_, list, 4) : 0;
        return n < 0x10000 ? n : 0;
    }
    // What the archive says about the nth of a kind; empty: nothing is there.
    Bytes record(Kind k, uint32_t n) const {
        const size_t list = readLittle(info_, 8 + size_t(k) * 4, 4);
        const uint32_t at = list && n < count(k) ? readLittle(info_, list + 4 + size_t(n) * 4, 4) : 0;
        return at && at < info_.size() ? info_.subspan(at) : Bytes{};
    }
    // Its file (every kind's record starts with the file's number).
    Bytes file(Kind k, uint32_t n) const {
        const Bytes r = record(k, n);
        if (r.empty()) return {};
        const size_t entry = 12 + size_t(readLittle(r, 0, 2)) * 16;
        return partOf(all_, readLittle(files_, entry, 4), readLittle(files_, entry + 4, 4));
    }

private:
    Bytes all_, info_, files_;
};

}  // namespace pt::remaster::audio
