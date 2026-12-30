// Hero Mode (optional challenge mode): double damage to Link and no recovery-heart world drops.
// Pure helpers shared by ph_hooks.cpp and unit tests.
#pragma once

#include <cstdint>

namespace ph::hero {

// ActorSpawner::Spawn four-character ID for recovery-heart pickups ('HART').
inline constexpr uint32_t kHeartActorId = 0x48415254u;

// gGameModeId (DTCM, shared by USA AZEE and Europe AZEP): 2 = Adventure.
inline constexpr uint32_t kGameModeAddr = 0x027E0618u;
inline constexpr uint32_t kGameModeAdventure = 2u;

// Doubles negative health deltas (damage) and leaves healing (>= 0) untouched.
// Clamps to int16_t range to avoid overflow.
inline constexpr int16_t scale_delta(int16_t delta, bool active) {
    if (!active || delta >= 0) return delta;
    const int32_t doubled = static_cast<int32_t>(delta) * 2;
    return doubled < -32768 ? static_cast<int16_t>(-32768) : static_cast<int16_t>(doubled);
}

inline constexpr bool suppress_spawn(uint32_t actor_id, bool active) {
    return active && actor_id == kHeartActorId;
}

}  // namespace ph::hero
