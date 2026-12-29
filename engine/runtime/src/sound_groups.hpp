// Which slider a sound channel belongs to: the game's sound driver says which of its players plays for the channel, and
// the player's sequence is a song's own file ("SSEQ") or one of an archive of sound effects ("SSAR"). What a game does
// apart from that is in its SoundRules (runtime.hpp). Reads the console's memory only.
//
// The driver has 16 players and hands them out as sounds start; the 32 that a game's list of songs knows are something
// else, so a song is told by its file.
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "audio_gain.hpp"
#include "ntr/runtime.hpp"
#include "sound_driver.hpp"

namespace ntr {

class SoundGroups {
public:
    // `ram`: main memory, a power of two in size. `rom`: the game's, for the songs its rules name.
    SoundGroups(std::span<const uint8_t> ram, const uint8_t* wram, uint32_t wram_size, std::span<const uint8_t> rom,
                const SoundRules& rules);

    struct Sound {
        SoundGroup group = SoundGroup::Unknown;
        int player = -1;          // the driver's (-1: a stream, or nobody's)
        bool song = false;
        int number = -1;          // the song's or the archive's (looked up for names() only)
        int entry = -1;           // the effect's in its archive
        bool operator==(const Sound&) const = default;
    };
    // The channel's, as it starts to sound. Unknown: the driver is not there (yet).
    Sound of(uint32_t channel) const { return look(channel, false); }
    // The same with the numbers of every song and effect (NTR_SOUND_TRACE: slow).
    Sound names(uint32_t channel) const { return look(channel, true); }

private:
    struct Song {  // enough of its file to know it by
        std::array<uint8_t, 64> head{};
        SoundGroup group = SoundGroup::Unknown;
        int number = -1;
    };
    struct Effects {  // an archive of them: its data's place and size, and where each starts
        uint32_t size = 0, data = 0;
        int number = -1;
        std::vector<uint32_t> starts;
    };
    Sound look(uint32_t channel, bool numbers) const;
    int entry_at(const Effects& a, uint32_t sequence, uint32_t position) const;
    uint32_t word(uint32_t at) const;

    std::span<const uint8_t> ram_;
    mutable SoundDriver driver_;
    SoundRules rules_;
    std::vector<Song> effects_, songs_;  // the songs that count as effects; all
    std::vector<Effects> archives_;      // all of them
};

}  // namespace ntr
