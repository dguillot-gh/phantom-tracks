// Boss roster manifest loader and schema validator.
// Pure C++20: no external JSON dependencies and no emulator headers.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "boss_rush_types.hpp"

namespace ntr::remaster::boss_rush {

struct ManifestValidationResult {
    bool ok = true;
    std::vector<std::string> errors;
};

// Parses a boss roster JSON document from text.
bool parse_boss_manifest_json(const std::string& json_text, BossManifest& out, std::string& error_out);

// Loads and parses a boss roster JSON file from disk.
bool load_boss_manifest_file(const std::filesystem::path& path, BossManifest& out, std::string& error_out);

// Validates schema invariants, unique IDs, contiguous order, and required-tool declarations.
ManifestValidationResult validate_boss_manifest(const BossManifest& manifest);

// Finds a boss entry by boss_id, or nullptr if not found.
const BossManifestEntry* find_boss_by_id(const BossManifest& manifest, const std::string& boss_id);

}  // namespace ntr::remaster::boss_rush
