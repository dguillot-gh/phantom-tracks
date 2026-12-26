// Spoiler log JSON + plain-text formatting and cross-platform file output.
#include "rando_spoiler.hpp"

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>

namespace ntr::remaster::rando {
namespace {

std::string json_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 8);
    for (char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:   out.push_back(c); break;
        }
    }
    return out;
}

std::string sanitize_filename(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_') {
            out.push_back(c);
        } else {
            out.push_back('_');
        }
    }
    return out.empty() ? "seed" : out;
}

const char* game_short_name(hooks::GameId g) {
    if (g == hooks::GameId::PhantomHourglass) return "ph";
    if (g == hooks::GameId::SpiritTracks) return "st";
    return "unknown";
}

const char* game_display_name(hooks::GameId g) {
    if (g == hooks::GameId::PhantomHourglass) return "The Legend of Zelda: Phantom Hourglass";
    if (g == hooks::GameId::SpiritTracks) return "The Legend of Zelda: Spirit Tracks";
    return "Unknown Game";
}

}  // namespace

std::string format_spoiler_json(const GeneratedSeed& seed) {
    std::ostringstream os;
    os << "{\n";
    os << "  \"game\": \"" << game_short_name(seed.game) << "\",\n";
    os << "  \"seed\": \"" << json_escape(seed.seed_string) << "\",\n";
    os << "  \"hash\": \"" << json_escape(seed.seed_hash) << "\",\n";
    os << "  \"solvable\": " << (seed.solvable ? "true" : "false") << ",\n";
    os << "  \"max_sphere\": " << seed.max_sphere << ",\n";
    os << "  \"settings\": {\n";
    os << "    \"preset\": \"" << preset_name(seed.config.preset) << "\",\n";
    os << "    \"keysanity\": " << (seed.config.keysanity ? "true" : "false") << ",\n";
    os << "    \"fast_intro\": " << (seed.config.fast_intro ? "true" : "false") << ",\n";
    os << "    \"anti_softlock\": " << (seed.config.anti_softlock ? "true" : "false") << ",\n";
    os << "    \"shuffle_entrances\": " << (seed.config.shuffle_entrances ? "true" : "false") << ",\n";
    os << "    \"shuffle_bosses\": " << (seed.config.shuffle_bosses ? "true" : "false") << "\n";
    os << "  },\n";
    os << "  \"placements\": [\n";
    for (size_t i = 0; i < seed.placements.size(); ++i) {
        const auto& p = seed.placements[i];
        os << "    {\n";
        os << "      \"location_id\": \"" << json_escape(p.location_id) << "\",\n";
        os << "      \"location_name\": \"" << json_escape(p.location_name) << "\",\n";
        os << "      \"region\": \"" << json_escape(p.region) << "\",\n";
        os << "      \"pool\": \"" << json_escape(p.pool) << "\",\n";
        os << "      \"item_id\": \"" << hooks::item_id_name(p.item_id) << "\",\n";
        os << "      \"item_name\": \"" << json_escape(p.item_name) << "\",\n";
        os << "      \"category\": \"" << json_escape(p.item_category) << "\",\n";
        os << "      \"sphere\": " << p.sphere << "\n";
        os << "    }" << (i + 1 < seed.placements.size() ? "," : "") << "\n";
    }
    os << "  ]\n";
    os << "}\n";
    return os.str();
}

std::string format_spoiler_text(const GeneratedSeed& seed) {
    std::ostringstream os;
    os << "========================================================================\n";
    os << "Phantom Tracks Randomizer Spoiler Log\n";
    os << "========================================================================\n";
    os << "Game:          " << game_display_name(seed.game) << "\n";
    os << "Seed:          " << seed.seed_string << "\n";
    os << "Hash Badge:    " << seed.seed_hash << "\n";
    os << "Preset:        " << preset_name(seed.config.preset) << "\n";
    os << "Keysanity:     " << (seed.config.keysanity ? "ON" : "OFF") << "\n";
    os << "Fast Intro:    " << (seed.config.fast_intro ? "ON" : "OFF") << "\n";
    os << "Anti-Softlock: " << (seed.config.anti_softlock ? "ON" : "OFF") << "\n";
    os << "Solvable:      " << (seed.solvable ? "YES" : "NO") << " (max sphere " << seed.max_sphere << ")\n\n";

    os << "------------------------------------------------------------------------\n";
    os << "Logical Playthrough (Progression Spheres)\n";
    os << "------------------------------------------------------------------------\n";
    std::map<int, std::vector<const SeedPlacement*>> by_sphere;
    for (const auto& p : seed.placements) {
        if (p.item_category == "progression" || p.item_category == "chart") {
            by_sphere[p.sphere].push_back(&p);
        }
    }
    for (const auto& [sphere, list] : by_sphere) {
        os << "Sphere " << sphere << ":\n";
        for (const SeedPlacement* p : list) {
            os << "  - " << p->location_name << " -> " << p->item_name << "\n";
        }
    }

    os << "\n------------------------------------------------------------------------\n";
    os << "All Locations (Grouped by Region)\n";
    os << "------------------------------------------------------------------------\n";
    std::map<std::string, std::vector<const SeedPlacement*>> by_region;
    for (const auto& p : seed.placements) {
        by_region[p.region].push_back(&p);
    }
    for (const auto& [region, list] : by_region) {
        os << "[" << region << "]\n";
        for (const SeedPlacement* p : list) {
            os << "  " << p->location_name << " (" << p->pool << ") -> " << p->item_name << "\n";
        }
    }
    return os.str();
}

std::string resolve_spoiler_dir(const std::string& app_data_dir) {
    std::filesystem::path base;
    if (!app_data_dir.empty()) {
        base = std::filesystem::path(app_data_dir);
    } else {
#if defined(_WIN32)
        if (const char* appdata = std::getenv("APPDATA"); appdata && *appdata) {
            base = std::filesystem::path(appdata) / "PhantomTracks";
        } else {
            base = std::filesystem::current_path();
        }
#else
        if (const char* xdg = std::getenv("XDG_DATA_HOME"); xdg && *xdg) {
            base = std::filesystem::path(xdg) / "phantom-tracks";
        } else if (const char* home = std::getenv("HOME"); home && *home) {
            base = std::filesystem::path(home) / ".local" / "share" / "phantom-tracks";
        } else {
            base = std::filesystem::current_path();
        }
#endif
    }
    return (base / "randomizer" / "spoilers").string();
}

bool write_spoiler_logs(const GeneratedSeed& seed, const std::string& dir, std::string* out_txt_path,
                        std::string* out_json_path) {
    std::error_code ec;
    std::filesystem::path out_dir = dir.empty() ? std::filesystem::path(resolve_spoiler_dir("")) : std::filesystem::path(dir);
    std::filesystem::create_directories(out_dir, ec);
    if (ec) return false;

    const std::string stem = std::string("spoiler_") + game_short_name(seed.game) + "_" +
                             sanitize_filename(seed.seed_string) + "_" + seed.seed_hash;
    const std::filesystem::path txt_path = out_dir / (stem + ".txt");
    const std::filesystem::path json_path = out_dir / (stem + ".json");

    {
        std::ofstream txt(txt_path, std::ios::out | std::ios::binary | std::ios::trunc);
        if (!txt) return false;
        txt << format_spoiler_text(seed);
        if (!txt.good()) return false;
    }
    {
        std::ofstream js(json_path, std::ios::out | std::ios::binary | std::ios::trunc);
        if (!js) return false;
        js << format_spoiler_json(seed);
        if (!js.good()) return false;
    }

    if (out_txt_path) *out_txt_path = txt_path.string();
    if (out_json_path) *out_json_path = json_path.string();
    return true;
}

}  // namespace ntr::remaster::rando
