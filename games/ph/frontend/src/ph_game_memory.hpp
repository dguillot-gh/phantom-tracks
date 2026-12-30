#pragma once

#include "ph_release.hpp"

#include <cstdint>

namespace ph::game_memory {

// Game state in DTCM and the title overlay's class address. Zero means unverified.
struct Addresses {
    uint32_t game_mode, touch_mode, messages;
    uint32_t game_screen, room, title_object, title_class;
};

inline constexpr Addresses kUsa = {0x027E0618, 0x027E077C, 0x027E0C68, 0x027E0708, 0x027E09A4, 0x027E0E20, 0x021897D8};
inline constexpr Addresses kEurope = {0x027E0618, 0x027E077C, 0x027E0C68, 0x027E0708, 0x027E09A4, 0x027E0E20, 0x02189858};
inline constexpr Addresses kKorea = {0x027E0614, 0x027E0778, 0x027E0C64, 0x027E0704, 0x027E09A0, 0x027E0E20, 0x0218AE78};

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
