// JSON world definition loader and Boolean reachability logic evaluator.
#pragma once

#include <string>
#include <unordered_map>

#include "rando_types.hpp"

namespace ntr::remaster::rando {

// Parses a world definition from a JSON string (schema_version 1).
bool load_world_from_json_string(const std::string& json_text, WorldDefinition& out, std::string* error = nullptr);

// Loads a world definition from disk (e.g. "data/rando/ph_world.json").
bool load_world_from_file(const std::string& path, WorldDefinition& out, std::string* error = nullptr);

// Built-in default world definition for PH or ST (used when external JSON files are not bundled on disk).
WorldDefinition load_builtin_world(hooks::GameId game);

// Evaluates a Boolean logic expression against the player's current owned item counts.
// Supports: "true", "false", item_id tokens, "has(item_id, N)", "&&", "||", "!", and parentheses "(...)".
bool evaluate_logic(const std::string& expr, const std::unordered_map<std::string, int>& owned_counts);

}  // namespace ntr::remaster::rando
