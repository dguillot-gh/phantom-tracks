// Spirit Tracks' sounds that its files alone do not sort for the volume sliders (SoundRules, runtime.hpp).
#pragma once

#include "ntr/runtime.hpp"

namespace st {

inline ntr::SoundRules sound_rules() {
    ntr::SoundRules r;
    // 2: the short tunes (something found, solved or won). 3, 5, 8, 11, 15: the Spirit Flute's songs and what the world
    // itself plays.
    r.effect_players = 1u << 2 | 1u << 3 | 1u << 5 | 1u << 8 | 1u << 11 | 1u << 15;
    // The duets on the Spirit Flute: the player has to hear them to play along, also with Music at 0.
    r.effect_songs = {118, 119, 120, 121, 122, 123, 124, 125, 126, 127, 128, 129, 130};
    r.beep_archive = 0;
    r.beeps = {106, 107};  // (107 with less than a heart left)
    return r;
}

}  // namespace st
