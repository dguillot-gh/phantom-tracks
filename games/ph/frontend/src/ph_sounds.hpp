// Phantom Hourglass's sounds that its files alone do not sort for the volume sliders (SoundRules, runtime.hpp).
#pragma once

#include "ntr/runtime.hpp"

namespace ph {

inline ntr::SoundRules sound_rules() {
    ntr::SoundRules r;
    r.effect_players = 1u << 1;   // the short tunes: something found, solved or won
    r.music_songs = {207, 210};   // (on their player, but songs that go on)
    r.beep_archive = 0;
    r.beeps = {38, 39};           // (39, twice as often, with fewer hearts left)
    return r;
}

}  // namespace ph
