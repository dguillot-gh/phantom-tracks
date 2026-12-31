// Deterministic PRNG and assumed-fill reachability solver implementation.
#include "rando_seed_generator.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <unordered_map>

#include "rando_world.hpp"

namespace ntr::remaster::rando {
namespace {

// Deterministic SplitMix64 (public domain, Sebastiano Vigna).
class SplitMix64 {
public:
    explicit SplitMix64(uint64_t seed) : state_(seed) {}
    uint64_t next() {
        uint64_t z = (state_ += 0x9E3779B97F4A7C15ULL);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31);
    }

private:
    uint64_t state_;
};

// Deterministic Xoshiro256++ (public domain, Blackman & Vigna).
class Xoshiro256PP {
public:
    explicit Xoshiro256PP(uint64_t seed) {
        SplitMix64 sm(seed);
        for (uint64_t& s : s_) s = sm.next();
    }

    uint64_t next() {
        const uint64_t result = rotl(s_[0] + s_[3], 23) + s_[0];
        const uint64_t t = s_[1] << 17;
        s_[2] ^= s_[0];
        s_[3] ^= s_[1];
        s_[1] ^= s_[2];
        s_[0] ^= s_[3];
        s_[2] ^= t;
        s_[3] = rotl(s_[3], 45);
        return result;
    }

    size_t uniform(size_t bound) {
        if (bound <= 1) return 0;
        // Rejection sampling for unbiased cross-platform uniform distribution.
        const uint64_t limit = (UINT64_MAX / bound) * bound;
        uint64_t r = next();
        while (r >= limit) r = next();
        return static_cast<size_t>(r % bound);
    }

    template <typename T>
    void shuffle(std::vector<T>& v) {
        for (size_t i = v.size(); i > 1; --i) {
            const size_t j = uniform(i);
            std::swap(v[i - 1], v[j]);
        }
    }

private:
    static uint64_t rotl(uint64_t x, int k) { return (x << k) | (x >> (64 - k)); }
    std::array<uint64_t, 4> s_{};
};

// FNV-1a 64-bit hash for stable string -> uint64_t hashing across platforms.
uint64_t fnv1a_64(const std::string& s, uint64_t basis = 14695981039346656037ULL) {
    uint64_t h = basis;
    for (unsigned char c : s) {
        h ^= uint64_t(c);
        h *= 1099511628211ULL;
    }
    return h;
}

struct ItemInstance {
    hooks::ItemId id = hooks::ItemId::None;
    std::string id_name;
    std::string display_name;
    std::string category;
};

bool is_progression_category(const std::string& cat) {
    return cat == "progression" || cat == "chart";
}

// Forward-collects all items reachable given `assumed_items` plus already-placed items in `placed`.
std::unordered_map<std::string, int> collect_reachable_items(
    const WorldDefinition& world, const std::vector<int>& loc_to_item_idx, const std::vector<ItemInstance>& pool,
    const std::vector<int>& assumed_item_indices) {
    std::unordered_map<std::string, int> owned;
    for (int idx : assumed_item_indices) {
        owned[pool[size_t(idx)].id_name] += 1;
    }

    std::vector<bool> collected(world.locations.size(), false);
    bool progress = true;
    while (progress) {
        progress = false;
        for (size_t i = 0; i < world.locations.size(); ++i) {
            if (collected[i]) continue;
            if (!evaluate_logic(world.locations[i].logic, owned)) continue;
            collected[i] = true;
            const int item_idx = loc_to_item_idx[i];
            if (item_idx >= 0) {
                owned[pool[size_t(item_idx)].id_name] += 1;
                progress = true;
            }
        }
    }
    return owned;
}

}  // namespace

std::string generate_random_seed_string(uint64_t entropy) {
    static constexpr char kAlphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";  // 32 unambiguous chars
    SplitMix64 rng(entropy ^ 0x517CC1B727220A95ULL);
    std::string out(8, 'A');
    for (size_t i = 0; i < out.size(); ++i) {
        out[i] = kAlphabet[rng.next() & 31u];
    }
    return out;
}

uint64_t compute_seed_hash64(const std::string& seed_string, hooks::GameId game, const RandoConfig& cfg) {
    uint64_t h = fnv1a_64(seed_string);
    h = fnv1a_64(game == hooks::GameId::SpiritTracks ? ":st:" : ":ph:", h);
    h ^= (uint64_t(static_cast<int>(cfg.preset)) << 1);
    h ^= (uint64_t(cfg.keysanity ? 1 : 0) << 8);
    h ^= (uint64_t(cfg.fast_intro ? 1 : 0) << 9);
    h ^= (uint64_t(cfg.shuffle_entrances ? 1 : 0) << 10);
    h ^= (uint64_t(cfg.shuffle_bosses ? 1 : 0) << 11);
    SplitMix64 mixer(h);
    return mixer.next();
}

std::string format_seed_hash_badge(uint64_t hash64) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%08X", static_cast<unsigned>(hash64 & 0xFFFFFFFFu));
    return std::string(buf);
}

bool RandoSeedGenerator::verify_solvable(const WorldDefinition& world, GeneratedSeed& seed) {
    std::unordered_map<std::string, int> owned;
    std::vector<bool> visited(world.locations.size(), false);
    std::unordered_map<std::string, size_t> loc_index;
    for (size_t i = 0; i < world.locations.size(); ++i) {
        loc_index[world.locations[i].id] = i;
    }
    std::unordered_map<std::string, size_t> placement_index;
    for (size_t i = 0; i < seed.placements.size(); ++i) {
        seed.placements[i].sphere = -1;
        placement_index[seed.placements[i].location_id] = i;
    }

    int sphere = 0;
    int max_sphere = 0;
    while (true) {
        std::vector<size_t> newly_reachable;
        for (size_t i = 0; i < world.locations.size(); ++i) {
            if (visited[i]) continue;
            if (evaluate_logic(world.locations[i].logic, owned)) {
                newly_reachable.push_back(i);
            }
        }
        if (newly_reachable.empty()) break;

        for (size_t idx : newly_reachable) {
            visited[idx] = true;
            const auto pit = placement_index.find(world.locations[idx].id);
            if (pit != placement_index.end()) {
                seed.placements[pit->second].sphere = sphere;
                const hooks::ItemId item_id = seed.placements[pit->second].item_id;
                owned[hooks::item_id_name(item_id)] += 1;
            }
        }
        max_sphere = sphere;
        ++sphere;
    }

    seed.max_sphere = max_sphere;
    seed.solvable = evaluate_logic(world.goal_rule, owned);
    return seed.solvable;
}

GeneratedSeed RandoSeedGenerator::generate(const WorldDefinition& base_world, const RandoConfig& config,
                                           const std::vector<const IRandoMutator*>& mutators) {
    GeneratedSeed result;
    result.game = base_world.game;
    result.config = config;
    result.seed_string = config.seed.empty() ? generate_random_seed_string(0xA5A5A5A512345678ULL) : config.seed;

    const uint64_t hash64 = compute_seed_hash64(result.seed_string, base_world.game, config);
    result.seed_hash = format_seed_hash_badge(hash64);

    if (base_world.locations.empty()) {
        result.error = "world has no locations";
        return result;
    }

    WorldDefinition world = base_world;
    for (const IRandoMutator* m : mutators) {
        if (m && m->enabled_for(config)) {
            m->mutate_world(world, hash64);
        }
    }

    // Build flat item pool matching location count.
    std::vector<ItemInstance> pool;
    for (const WorldItemDef& def : world.items) {
        for (int c = 0; c < def.count; ++c) {
            pool.push_back({def.id, def.id_name, def.display_name, def.category});
        }
    }
    while (pool.size() < world.locations.size()) {
        pool.push_back({hooks::ItemId::RupeeRed, "rupee_red", "Red Rupee (20)", "filler"});
    }
    if (pool.size() > world.locations.size()) {
        pool.resize(world.locations.size());
    }

    // Partition items into progression, keys (if keysanity disabled, lock to key locations), and filler/upgrades.
    std::vector<int> prog_items;
    std::vector<int> key_items;
    std::vector<int> non_prog_items;
    for (size_t i = 0; i < pool.size(); ++i) {
        if (is_progression_category(pool[i].category)) {
            prog_items.push_back(static_cast<int>(i));
        } else if (pool[i].category == "key") {
            if (config.keysanity) {
                non_prog_items.push_back(static_cast<int>(i));
            } else {
                key_items.push_back(static_cast<int>(i));
            }
        } else {
            non_prog_items.push_back(static_cast<int>(i));
        }
    }

    constexpr int kMaxAttempts = 64;
    for (int attempt = 0; attempt < kMaxAttempts; ++attempt) {
        Xoshiro256PP rng(hash64 ^ (uint64_t(attempt) * 0x9E3779B97F4A7C15ULL));
        std::vector<int> loc_to_item(world.locations.size(), -1);

        // When keysanity is OFF, place dungeon keys in key-pool locations first (vanilla dungeon key lock).
        if (!config.keysanity && !key_items.empty()) {
            std::vector<size_t> key_locs;
            for (size_t i = 0; i < world.locations.size(); ++i) {
                if (world.locations[i].pool == "key") key_locs.push_back(i);
            }
            rng.shuffle(key_locs);
            std::vector<int> keys = key_items;
            rng.shuffle(keys);
            const size_t n = std::min(key_locs.size(), keys.size());
            for (size_t i = 0; i < n; ++i) {
                loc_to_item[key_locs[i]] = keys[i];
            }
            for (size_t i = n; i < keys.size(); ++i) {
                non_prog_items.push_back(keys[i]);
            }
        }

        // Assumed-fill placement of all progression items.
        std::vector<int> remaining_prog = prog_items;
        rng.shuffle(remaining_prog);

        bool attempt_ok = true;
        while (!remaining_prog.empty()) {
            const int item_idx = remaining_prog.back();
            remaining_prog.pop_back();

            // Assume all remaining unplaced progression items are owned; collect reachable empty locations.
            const auto owned = collect_reachable_items(world, loc_to_item, pool, remaining_prog);
            std::vector<size_t> candidates;
            for (size_t i = 0; i < world.locations.size(); ++i) {
                if (loc_to_item[i] != -1) continue;
                if (evaluate_logic(world.locations[i].logic, owned)) {
                    candidates.push_back(i);
                }
            }
            if (candidates.empty()) {
                attempt_ok = false;
                break;
            }
            const size_t chosen = candidates[rng.uniform(candidates.size())];
            loc_to_item[chosen] = item_idx;
        }
        if (!attempt_ok) continue;

        // Fill all remaining empty locations with non-progression / filler items.
        std::vector<size_t> empty_locs;
        for (size_t i = 0; i < world.locations.size(); ++i) {
            if (loc_to_item[i] == -1) empty_locs.push_back(i);
        }
        std::vector<int> fill = non_prog_items;
        rng.shuffle(fill);
        for (size_t i = 0; i < empty_locs.size() && i < fill.size(); ++i) {
            loc_to_item[empty_locs[i]] = fill[i];
        }

        // Assemble candidate seed and run strict forward-reachability verification.
        GeneratedSeed candidate;
        candidate.game = world.game;
        candidate.seed_string = result.seed_string;
        candidate.seed_hash = result.seed_hash;
        candidate.config = config;
        candidate.placements.reserve(world.locations.size());
        for (size_t i = 0; i < world.locations.size(); ++i) {
            const int item_idx = loc_to_item[i];
            if (item_idx < 0) continue;
            const auto& loc = world.locations[i];
            const auto& item = pool[size_t(item_idx)];
            candidate.placements.push_back(SeedPlacement{
                loc.id, loc.name, loc.region, loc.pool, item.id, item.display_name, item.category, -1
            });
            candidate.location_to_item[loc.id] = item.id;
            candidate.location_to_item_name[loc.id] = item.display_name;
        }

        if (verify_solvable(world, candidate)) {
            return candidate;
        }
    }

    result.error = "failed to find a solvable seed placement within retry budget";
    return result;
}

}  // namespace ntr::remaster::rando
