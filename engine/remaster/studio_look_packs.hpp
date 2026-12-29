#pragma once

#include "studio_shader_validator.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace remaster {

inline constexpr std::size_t kMaxStudioPacks      = 16;
inline constexpr std::size_t kMaxStudioIdChars    = 31;
inline constexpr std::size_t kMaxStudioNameChars  = 32;
inline constexpr int         kMaxStudioJsonDepth  = 5;
inline constexpr int         kStudioLookApiVersion = 1;

struct StudioLookMeta {
    std::string id;                // Folder name: [a-z0-9][a-z0-9-]{0,30}
    std::string name;              // Sanitized display name (max 32 chars)
    std::string author;            // Optional sanitized author (max 32 chars)
    std::string version;           // Optional version string (max 16 chars)
    int         api_version       = kStudioLookApiVersion;
    float       default_intensity = 1.0f;  // [0.0, 1.0]
    bool        needs_depth       = false; // Declared capability flag
};

struct StudioLookPack {
    StudioLookMeta meta;
    std::filesystem::path dir_path;
    std::string common_glsl;
    std::string post_frag;
    std::uint64_t content_hash = 0;  // Used by rescan-on-open to avoid redundant recompiles
};

using StudioLogFn = std::function<void(std::string_view)>;

// Validates folder id: lowercase letters, digits, hyphens, 1..31 chars, starts with [a-z0-9].
bool is_valid_studio_look_id(std::string_view id) noexcept;

// Parses `look.json` strictly with max nesting depth 5 (no external JSON library needed).
// Rejects unknown/oversized payloads, non-1 api_version, out-of-range intensity, or nesting > 5.
std::optional<StudioLookMeta> parse_studio_look_json(std::string_view json_text,
                                                     std::string_view folder_id,
                                                     std::string* out_error = nullptr);

// Scans `<looks_dir>` for Studio shader pack subdirectories (`<looks_dir>/<id>/`).
// Coexists cleanly with Part A flat `.look` files in the same `<looks_dir>` folder.
// Rejects symlinks, non-regular files, oversized files (> 16 KiB/file, > 64 KiB/pack),
// and caps at kMaxStudioPacks (16). Bad packs are skipped with one log line and never throw.
std::vector<StudioLookPack> scan_studio_looks_directory(const std::filesystem::path& looks_dir,
                                                        const StudioLogFn& log_warn = nullptr);

}  // namespace remaster
