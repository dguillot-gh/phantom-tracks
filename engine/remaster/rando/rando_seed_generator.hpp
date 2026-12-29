// Deterministic C++20 PRNG (SplitMix64 + Xoshiro256++) and assumed-fill / forward-fill reachability solver.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "rando_types.hpp"

namespace ntr::remaster::rando {

// Generates a deterministic 8-character unambiguous alphanumeric seed string from an entropy value.
std::string generate_random_seed_string(uint64_t entropy);

// Computes a deterministic 64-bit hash of (seed_string, game, settings) and returns its 8-hex-char badge.
uint64_t compute_seed_hash64(const std::string& seed_string, hooks::GameId game, const RandoConfig& cfg);
std::string format_seed_hash_badge(uint64_t hash64);

class RandoSeedGenerator {
public:
    // Generates a 100% beatable deterministic seed placement table.
    // Applies any enabled IRandoMutator extensions prior to placement.
    static GeneratedSeed generate(const WorldDefinition& base_world, const RandoConfig& config,
                                  const std::vector<const IRandoMutator*>& mutators = {});

    // Verifies forward sphere-by-sphere reachability of a GeneratedSeed against the world's goal_rule.
    // Populates each placement's sphere index and returns true iff the goal is reachable.
    static bool verify_solvable(const WorldDefinition& world, GeneratedSeed& seed);
};

}  // namespace ntr::remaster::rando
