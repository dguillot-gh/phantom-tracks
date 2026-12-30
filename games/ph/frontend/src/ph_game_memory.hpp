#pragma once

#include "ph_release.hpp"

#include <cstdint>

namespace ph::game_memory {

// The minigames' objects (ph_minigame_records.hpp): where the pointer to each is, and its class.
struct Minigames {
    uint32_t goron, goron_class, goron_targets;  // ov052; the clock is after the pointer, and the targets left
    uint32_t cannon, cannon_class;               // ov009; the score is after the pointer
    uint32_t range, range_class;                 // ov042
    uint32_t trainer_class, trainer_states;      // ov027; the trainer is among the actors
};

// Game state in DTCM and the title overlay's class address. Zero means unverified.
struct Addresses {
    uint32_t game_mode, touch_mode, messages;
    uint32_t game_screen, room, title_object, title_class;
    int32_t temple_sand;  // the sand left in the Temple of the Ocean King, from AdventureFlags
    Minigames minigames;
};

inline constexpr Addresses kUsa = {0x027E0618, 0x027E077C, 0x027E0C68, 0x027E0708, 0x027E09A4, 0x027E0E20, 0x021897D8, 0x2D4CC,
    {0x02197BA0, 0x02197908, 0x02197BD0, 0x0211F544, 0x0211F364, 0x0218CC80, 0x0218C7C8, 0x02179C88, 0x02179B44}};
inline constexpr Addresses kEurope = {0x027E0618, 0x027E077C, 0x027E0C68, 0x027E0708, 0x027E09A4, 0x027E0E20, 0x02189858, 0x2D4CC,
    {0x02197C40, 0x021979A8, 0x02197C70, 0x0211F5C4, 0x0211F3E4, 0x0218CD20, 0x0218C868, 0x02179D28, 0x02179BE4}};
inline constexpr Addresses kKorea = {0x027E0614, 0x027E0778, 0x027E0C64, 0x027E0704, 0x027E09A0, 0x027E0E20, 0x0218AE78, 0x2D58C,
    {0x021992C0, 0x02199028, 0x021992F4, 0x021205DC, 0x021203E4, 0x0218E360, 0x0218DEA8, 0x0217B128, 0x0217AFE4}};

constexpr Addresses for_release(Release release) {
    switch (release) {
    case Release::Usa: return kUsa;
    case Release::Europe: return kEurope;
    case Release::Korea: return kKorea;
    default: return {};
    }
}

// Keep these checks independent of the list of bootable ROMs.
constexpr bool has_western_layout(Release release) {
    return release == Release::Usa || release == Release::Europe;
}

template <class Peek>
bool title_up(const Addresses& a, Peek peek) {
    if (!a.title_object || !a.title_class) return false;
    const uint32_t t = peek(a.title_object);
    return t >= 0x02000000u && t < 0x02400000u && peek(t) == a.title_class && (peek(t + 0x14) & 0xFFu) != 0;
}

// The script's loadto record has only been identified on AZEE.
constexpr uint32_t load_record(Release release) {
    return release == Release::Usa ? 0x021B2E54u : 0;
}

template <class Peek, class Poke>
bool apply_load_to(Release release, uint32_t seen, const int (&where)[3], Peek peek, Poke poke) {
    const uint32_t record = load_record(release);
    if (!record) return false;
    const uint32_t course = peek(record);
    if (course == seen || course >= 71 || peek(record + 12) != 0xFFFFFFFEu) return false;
    poke(record, uint32_t(where[0]));
    poke(record + 4, uint32_t(where[1]));
    poke(record + 12, uint32_t(where[2]));
    return true;
}

}  // namespace ph::game_memory
