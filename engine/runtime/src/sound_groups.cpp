#include "sound_groups.hpp"

#include <algorithm>
#include <cstring>

#include "../../remaster/audio/music/sound_archive.h"

namespace ntr {

namespace audio = pt::remaster::audio;

namespace {
constexpr uint32_t kSongHeader = 0x1C;  // of a song's file, before its commands
constexpr uint32_t kSong = 0x51455353, kEffects = 0x52415353;  // "SSEQ", "SSAR"
constexpr audio::SoundArchive::Kind kEffectArchive = audio::SoundArchive::Kind(1);
}  // namespace

SoundGroups::SoundGroups(std::span<const uint8_t> ram, const uint8_t* wram, uint32_t wram_size,
                         std::span<const uint8_t> rom, const SoundRules& rules)
    : ram_(ram), driver_(wram, wram_size), rules_(rules) {
    if (rom.size() < 0x200) return;
    const audio::SoundArchive archive(rom);
    const auto has = [](const std::vector<uint16_t>& list, uint32_t n) {
        return std::find(list.begin(), list.end(), n) != list.end();
    };
    for (uint32_t n = 0; n < archive.count(audio::SoundArchive::Sequence); n++) {
        const auto file = archive.file(audio::SoundArchive::Sequence, n);
        if (file.size() < kSongHeader) continue;
        Song s;
        std::copy_n(file.begin(), std::min(file.size(), s.head.size()), s.head.begin());
        s.number = int(n);
        const uint32_t player = audio::readLittle(archive.record(audio::SoundArchive::Sequence, n), 9, 1);
        const bool effect = (player < 32 && (rules.effect_players >> player & 1)) || has(rules.effect_songs, n);
        s.group = effect && !has(rules.music_songs, n) ? SoundGroup::SoundEffects : SoundGroup::Music;
        if (s.group == SoundGroup::SoundEffects) effects_.push_back(s);
        songs_.push_back(s);
    }
    for (uint32_t n = 0; n < archive.count(kEffectArchive); n++) {
        const auto file = archive.file(kEffectArchive, n);
        if (file.size() < 0x20) continue;
        Effects a;
        a.size = audio::readLittle(file, 8, 4), a.data = audio::readLittle(file, 0x18, 4), a.number = int(n);
        for (uint32_t i = 0, all = std::min(audio::readLittle(file, 0x1C, 4), 0x10000u); i < all; i++)
            a.starts.push_back(audio::readLittle(file, 0x20 + size_t(i) * 12, 4));  // (~0: no sound has this number)
        archives_.push_back(std::move(a));
    }
}

uint32_t SoundGroups::word(uint32_t at) const {
    uint32_t v = 0;
    at &= uint32_t(ram_.size()) - 1;
    if (at + 4 <= ram_.size()) std::memcpy(&v, ram_.data() + at, 4);
    return v;
}

// The effect whose commands are at `position`: the last that starts before it. Several numbers may share their commands.
int SoundGroups::entry_at(const Effects& a, uint32_t sequence, uint32_t position) const {
    const uint32_t at = position - sequence;
    int best = -1;
    for (size_t i = 0; i < a.starts.size(); i++)
        if (a.starts[i] <= at && (best < 0 || a.starts[i] > a.starts[size_t(best)])) best = int(i);
    return best;
}

SoundGroups::Sound SoundGroups::look(uint32_t channel, bool numbers) const {
    Sound s;
    if (ram_.empty() || !driver_.find()) return s;
    const int track = driver_.channel_track(channel);
    // Not one of the driver's own: the game streams a recording through it. In both games those are songs.
    if (track < 0) return s.group = SoundGroup::Music, s.song = true, s;
    for (uint32_t i = 0; i < SoundDriver::kPlayers; i++) {
        const SoundDriver::Player p = driver_.player(i);
        if (!(p.tracks >> track & 1)) continue;
        s.player = int(i);
        const uint32_t file = p.sequence - kSongHeader, at = file & (uint32_t(ram_.size()) - 1);
        if (word(file) == kSong && at + 64 <= ram_.size()) {
            s.song = true;
            s.group = SoundGroup::Music;
            for (const Song& n : numbers ? songs_ : effects_) {
                const size_t size = std::min<size_t>(n.head[8] | n.head[9] << 8, n.head.size());
                if (std::memcmp(n.head.data(), ram_.data() + at, size)) continue;
                s.group = n.group, s.number = n.number;
                break;
            }
            return s;
        }
        s.group = SoundGroup::SoundEffects;
        const uint32_t position = driver_.track_position(uint32_t(track));
        for (const Effects& a : archives_) {
            if (!numbers && a.number != rules_.beep_archive) continue;
            if (word(p.sequence - a.data) != kEffects || word(p.sequence - a.data + 8) != a.size) continue;
            s.number = a.number, s.entry = entry_at(a, p.sequence, position);
            if (a.number == rules_.beep_archive &&
                std::find(rules_.beeps.begin(), rules_.beeps.end(), s.entry) != rules_.beeps.end())
                s.group = SoundGroup::LowHealthBeep;
            break;
        }
        return s;
    }
    return s;  // (a track no player has: its song was just stopped)
}

}  // namespace ntr
