// SPDX-License-Identifier: GPL-3.0-or-later
#include "rom_songs.h"

#include <algorithm>

#include "sound_archive.h"

namespace pt::remaster::audio {
uint64_t songHash(Bytes file) {
    uint64_t h = 1469598103934665603ull;
    for (const uint8_t v : file) h = (h ^ v) * 1099511628211ull;
    return h;
}

std::unordered_map<uint64_t, RomSong> romSongs(Bytes rom) {
    std::unordered_map<uint64_t, RomSong> out;
    const SoundArchive archive(rom);
    for (uint32_t n = 0; n < archive.count(SoundArchive::Sequence); n++) {
        const Bytes file = archive.file(SoundArchive::Sequence, n);
        if (file.size() < 0x1C || readLittle(file, 0, 4) != 0x51455353) continue;  // "SSEQ"
        RomSong& song = out[songHash(partOf(file, 0, readLittle(file, 8, 4)))];
        song.numbers.push_back(n);
        song.volume = std::max(song.volume, uint8_t(std::min(readLittle(archive.record(SoundArchive::Sequence, n), 6, 1), 127u)));
    }
    return out;
}

}  // namespace pt::remaster::audio
