#pragma once

#include "color_grade.hpp"

#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace remaster {

// Hard limits for untrusted look files (item 6).
inline constexpr std::size_t kMaxLookFileBytes = 4096;
inline constexpr std::size_t kMaxLookFiles     = 64;
inline constexpr std::size_t kMaxLookNameChars = 32;
inline constexpr int         kLookFileVersion  = 1;

struct UserLook {
    std::string filename;       // Basename only (no directory components)
    std::string display_name;   // Sanitized, length-capped player-visible name
    ColorGradeParams params;
};

using LookLogFn = std::function<void(std::string_view)>;

// Sanitizes a user-supplied look name: strips control characters and path separators,
// collapses leading/trailing whitespace, and truncates to kMaxLookNameChars.
std::string sanitize_look_name(std::string_view raw);

// Builds a safe filename stem (ASCII [A-Za-z0-9_-], max 32 chars) from a look name.
std::string make_safe_look_filename(std::string_view display_name);

// Serializes a look to the version-1 plain-text format.
std::string serialize_look_text(std::string_view display_name, const ColorGradeParams& params);

// Parses untrusted look-file text strictly:
// - Rejects text larger than kMaxLookFileBytes
// - Accepts only known keys (version, name, exposure, contrast, highlights,
//   shadows, saturation, hue_shift, warmth)
// - Rejects unknown keys, duplicate keys, non-finite numbers, out-of-range numbers,
//   and unsupported versions
// - Strips paths/control chars and caps name length
// On failure, returns std::nullopt and writes a concise error reason to `out_error`.
std::optional<UserLook> parse_look_text(std::string_view text,
                                        std::string_view source_filename,
                                        std::string* out_error = nullptr);

// Scans `<looks_dir>` for regular `.look` or `.txt` files (ignoring symlinks and
// subdirectories), enforcing kMaxLookFiles and kMaxLookFileBytes.
// Bad files are skipped with a single line passed to `log_warn` and never throw.
// Results are sorted case-insensitively by display_name, then filename.
std::vector<UserLook> scan_looks_directory(const std::filesystem::path& looks_dir,
                                           const LookLogFn& log_warn = nullptr);

// Writes a look file into `<looks_dir>` (creating the directory if needed).
// Returns the written file path on success, or std::nullopt on failure.
std::optional<std::filesystem::path> save_look_file(const std::filesystem::path& looks_dir,
                                                    std::string_view display_name,
                                                    const ColorGradeParams& params,
                                                    const LookLogFn& log_warn = nullptr);

}  // namespace remaster
