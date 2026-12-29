// Core types, configuration, world schema structures, and Phase 2 mutator interface for the standalone Randomizer.
// Zero melonDS includes: depends only on engine/remaster/hooks/.
#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "game_state_adapter.hpp"

namespace ntr::remaster::rando {

enum class RandoPreset : int {
    Standard = 0,
    Keysanity = 1,
    QuickRun = 2,
};

inline const char* preset_name(RandoPreset p) {
    switch (p) {
        case RandoPreset::Keysanity: return "Keysanity";
        case RandoPreset::QuickRun:  return "Quick Run";
        default:                     return "Standard";
    }
}

struct RandoConfig {
    bool enabled = false;                 // Always OFF by default (Classic mode = 0.0 ms overhead)
    std::string seed;                     // Empty -> auto-generated 8-char alphanumeric seed
    RandoPreset preset = RandoPreset::Standard;
    bool keysanity = false;               // Shuffle dungeon small/boss keys across the entire world
    bool fast_intro = false;              // Skip tutorial cutscenes / grant starter convenience
    bool anti_softlock = true;            // Keep item menu accessible + safe return-to-entrance guard
    // Phase 2 extension toggles (wired via IRandoMutator; default OFF in Phase 1).
    bool shuffle_entrances = false;
    bool shuffle_bosses = false;

    void apply_preset(RandoPreset p) {
        preset = p;
        switch (p) {
            case RandoPreset::Standard:
                keysanity = false;
                fast_intro = false;
                anti_softlock = true;
                break;
            case RandoPreset::Keysanity:
                keysanity = true;
                fast_intro = false;
                anti_softlock = true;
                break;
            case RandoPreset::QuickRun:
                keysanity = false;
                fast_intro = true;
                anti_softlock = true;
                break;
        }
    }
};

struct WorldLocation {
    std::string id;
    std::string name;
    std::string region;
    std::string pool;  // "chest", "boss", "npc", "shop", "salvage", "chart", "key", "stamp"
    int32_t map_id = -1;
    int32_t room_id = -1;
    hooks::ItemId vanilla_item = hooks::ItemId::None;
    uint16_t flag_bank = 0;
    uint16_t flag_bit = 0;
    bool addr_verified = false;
    std::string logic = "true";
};

struct WorldItemDef {
    hooks::ItemId id = hooks::ItemId::None;
    std::string id_name;
    std::string display_name;
    std::string category;  // "progression", "key", "chart", "upgrade", "filler"
    int count = 1;
};

struct WorldDefinition {
    hooks::GameId game = hooks::GameId::Unknown;
    int schema_version = 1;
    std::string goal_rule = "true";
    std::vector<WorldItemDef> items;
    std::vector<WorldLocation> locations;
};

struct SeedPlacement {
    std::string location_id;
    std::string location_name;
    std::string region;
    std::string pool;
    hooks::ItemId item_id = hooks::ItemId::None;
    std::string item_name;
    std::string item_category;
    int sphere = -1;
};

struct GeneratedSeed {
    hooks::GameId game = hooks::GameId::Unknown;
    std::string seed_string;
    std::string seed_hash;  // 8-char uppercase hex badge hash
    RandoConfig config;
    std::vector<SeedPlacement> placements;
    std::unordered_map<std::string, hooks::ItemId> location_to_item;
    std::unordered_map<std::string, std::string> location_to_item_name;
    bool solvable = false;
    int max_sphere = 0;
    std::string error;
};

// Phase 2 extension hook: transforms a WorldDefinition prior to item placement (e.g., Entrance/Island/Station
// shuffle or Boss/Enemy shuffle) without modifying Phase 1 solver code.
class IRandoMutator {
public:
    virtual ~IRandoMutator() = default;
    virtual const char* name() const = 0;
    virtual bool enabled_for(const RandoConfig& cfg) const = 0;
    virtual void mutate_world(WorldDefinition& world, uint64_t seed_hash) const = 0;
};

// Phase 2 stub mutators (interface-ready, no-op until Phase 2 entrance/boss tables land).
class EntranceShuffleMutator final : public IRandoMutator {
public:
    const char* name() const override { return "entrance_shuffle"; }
    bool enabled_for(const RandoConfig& cfg) const override { return cfg.shuffle_entrances; }
    void mutate_world(WorldDefinition&, uint64_t) const override {}
};

class BossShuffleMutator final : public IRandoMutator {
public:
    const char* name() const override { return "boss_shuffle"; }
    bool enabled_for(const RandoConfig& cfg) const override { return cfg.shuffle_bosses; }
    void mutate_world(WorldDefinition&, uint64_t) const override {}
};

}  // namespace ntr::remaster::rando
