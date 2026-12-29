// Spoiler log formatter (JSON + plain-text) and cross-platform app data path helper.
#pragma once

#include <string>

#include "rando_types.hpp"

namespace ntr::remaster::rando {

// Formats a deterministic JSON spoiler log string.
std::string format_spoiler_json(const GeneratedSeed& seed);

// Formats a human-readable plain-text spoiler log string (sphere playthrough + region breakdown).
std::string format_spoiler_text(const GeneratedSeed& seed);

// Returns the cross-platform spoiler output directory inside the user's app data directory
// (Windows, Linux, or Android internal/SAF storage). Creates "<app_data_dir>/randomizer/spoilers".
std::string resolve_spoiler_dir(const std::string& app_data_dir);

// Writes both <prefix>.txt and <prefix>.json spoiler logs to `dir`.
// Returns true on success and populates `out_txt_path` / `out_json_path`.
bool write_spoiler_logs(const GeneratedSeed& seed, const std::string& dir, std::string* out_txt_path = nullptr,
                        std::string* out_json_path = nullptr);

}  // namespace ntr::remaster::rando
