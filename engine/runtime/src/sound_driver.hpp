// Reads the state of Nintendo's sound driver (the NitroSDK's, which the ARM7 runs in both games) out of the console's
// memory: which of its 16 players play which sequence, how loud, and which sound channels are theirs. Never writes.
//
// Its work area is 16 channels (0x54 bytes each), 16 players (0x24) and 32 tracks (0x40), one after the other. Where
// that is differs between the games and their releases, so it is looked for: each channel and player starts with its
// own number.
#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace ntr {

class SoundDriver {
public:
    static constexpr uint32_t kChannels = 16, kPlayers = 16, kTracks = 32, kTracksOfPlayer = 16;
    static constexpr uint32_t kChannelSize = 0x54, kPlayerSize = 0x24, kTrackSize = 0x40;
    static constexpr uint32_t kPlayersAt = kChannels * kChannelSize, kTracksAt = kPlayersAt + kPlayers * kPlayerSize;
    static constexpr uint32_t kSize = kTracksAt + kTracks * kTrackSize;
    static constexpr uint32_t kArm7Wram = 0x03800000;  // (its 64 KB, again and again up to 0x04000000)

    // `wram`: the ARM7's own 64 KB, which stays where it is.
    SoundDriver(const uint8_t* wram, uint32_t size) : wram_(wram), size_(size) {}

    // False: the driver is not (yet) there.
    bool find() {
        if (at_ >= 0 && looks_right(uint32_t(at_))) return true;
        at_ = -1;
        for (uint32_t at = 0; at + kSize <= size_; at += 4)
            if (looks_right(at)) return at_ = int32_t(at), true;
        return false;
    }

    struct Player {
        bool playing = false, paused = false;
        uint32_t sequence = 0;    // where its commands are in main memory
        int fader = 0;            // tenths of a decibel: what the game asks for, with its fades (0: as loud as it gets)
        uint32_t tracks = 0;      // one bit each
        int own = 0;              // the fader without the tracks'...
        uint32_t live = 0;        // ...and those of the song's tracks (by their numbers in it: one bit each) that play
        int16_t faders[16]{};
        uint32_t position = 0;    // the first track's next command
    };
    Player player(uint32_t n) const {
        Player p;
        const uint8_t* s = base() + kPlayersAt + n * kPlayerSize;
        if ((s[0] & 3) != 3) return p;  // (in use, and started)
        p.paused = (s[0] & 4) != 0;
        int loudest = -0x8000;
        for (uint32_t i = 0; i < kTracksOfPlayer; i++) {
            const uint32_t t = s[8 + i];
            if (t >= kTracks) continue;
            const uint8_t* track = base() + kTracksAt + t * kTrackSize;
            if (!(track[0] & 1)) continue;
            if (!p.tracks) p.sequence = word(track + 0x24), p.position = word(track + 0x28);
            p.tracks |= 1u << t;
            p.live |= 1u << i;
            p.faders[i] = half(track + 0x0A);
            loudest = std::max(loudest, int(p.faders[i]));
        }
        p.playing = p.tracks != 0;
        // A game may fade the tracks instead of the player. (Of several, the loudest: a file is all of them.)
        p.own = half(s + 6);
        p.fader = p.own + loudest;
        return p;
    }
    // Where each of the song's tracks is: its next command's offset, and the ticks until then.
    void where(uint32_t n, std::array<uint32_t, 16>& positions, std::array<int32_t, 16>& waits) const {
        const uint8_t* s = base() + kPlayersAt + n * kPlayerSize;
        for (uint32_t i = 0; i < kTracksOfPlayer; i++) {
            if (s[8 + i] >= kTracks) continue;
            const uint8_t* track = base() + kTracksAt + s[8 + i] * kTrackSize;
            positions[i] = word(track + 0x28) - word(track + 0x24), waits[i] = int32_t(word(track + 0x20));
        }
    }
    // Where a track's next command is, even after it ended.
    uint32_t track_position(uint32_t t) const { return word(base() + kTracksAt + t * kTrackSize + 0x28); }

    // The track a sound channel plays for, -1: none (it is free, or somebody else's).
    int channel_track(uint32_t channel) const {
        const uint8_t* c = base() + channel * kChannelSize;
        const uint32_t track = word(c + 0x4C);
        if (!word(c + 0x48) || (track >> 23) != (kArm7Wram >> 23)) return -1;
        const uint32_t offset = (track - uint32_t(at_) - kTracksAt) & (size_ - 1);
        return offset < kTracks * kTrackSize && offset % kTrackSize == 0 ? int(offset / kTrackSize) : -1;
    }

private:
    const uint8_t* base() const { return wram_ + at_; }
    static uint32_t word(const uint8_t* p) {
        uint32_t v;
        std::memcpy(&v, p, 4);
        return v;
    }
    static int16_t half(const uint8_t* p) {
        int16_t v;
        std::memcpy(&v, p, 2);
        return v;
    }
    bool looks_right(uint32_t at) const {
        const uint8_t* p = wram_ + at;
        for (uint32_t i = kChannels; i-- > 0;)  // (from the end: zeros, the most of what is there, fail at once)
            if (p[i * kChannelSize] != i) return false;
        for (uint32_t i = 0; i < kPlayers; i++)
            if (p[kPlayersAt + i * kPlayerSize + 1] != i) return false;
        return true;
    }

    const uint8_t* wram_;
    uint32_t size_;
    int32_t at_ = -1;
};

}  // namespace ntr
