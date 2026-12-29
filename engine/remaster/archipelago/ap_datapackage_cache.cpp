#include "ap_datapackage_cache.hpp"

#include "ap_json.hpp"

#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace ntr::ap {

namespace fs = std::filesystem;

namespace {

bool parse_game_entry(const std::string& game_name, const JsonValue& obj, GameDataPackage& out) {
    if (!obj.is_object()) return false;
    out = {};
    out.game_name = game_name;
    if (const auto* cs = obj.find("checksum"); cs && cs->is_string()) {
        out.checksum = cs->as_string();
    }
    if (const auto* items = obj.find("item_name_to_id"); items && items->is_object()) {
        for (const auto& [name, id_val] : items->obj_val) {
            if (id_val.is_int()) out.item_id_to_name[id_val.as_int()] = name;
        }
    }
    if (const auto* locs = obj.find("location_name_to_id"); locs && locs->is_object()) {
        for (const auto& [name, id_val] : locs->obj_val) {
            if (id_val.is_int()) out.location_id_to_name[id_val.as_int()] = name;
        }
    }
    return true;
}

bool write_text_atomic(const fs::path& path, const std::string& content) {
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    fs::path tmp = path;
    tmp += ".tmp";
    {
        std::ofstream ofs(tmp, std::ios::binary | std::ios::trunc);
        if (!ofs) return false;
        ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
        if (!ofs.good()) return false;
    }
    fs::rename(tmp, path, ec);
    if (ec) {
        fs::remove(tmp, ec);
        return false;
    }
    return true;
}

}  // namespace

APDataPackageCache::APDataPackageCache(std::string cache_dir)
    : cache_dir_(std::move(cache_dir)) {}

void APDataPackageCache::set_cache_dir(std::string cache_dir) {
    cache_dir_ = std::move(cache_dir);
}

std::string APDataPackageCache::sanitize_filename(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('_');
        }
    }
    return out;
}

std::string APDataPackageCache::cache_file_path(const std::string& game_name,
                                                const std::string& checksum) const {
    if (cache_dir_.empty()) return {};
    fs::path p(cache_dir_);
    p /= sanitize_filename(game_name) + "_" + sanitize_filename(checksum) + ".json";
    return p.string();
}

bool APDataPackageCache::load(const std::string& game_name,
                              const std::string& checksum,
                              GameDataPackage& out) const {
    auto it = loaded_.find(game_name);
    if (it != loaded_.end() && (checksum.empty() || it->second.checksum == checksum)) {
        out = it->second;
        return true;
    }
    if (cache_dir_.empty() || checksum.empty()) return false;
    const std::string path = cache_file_path(game_name, checksum);
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return false;
    std::ostringstream oss;
    oss << ifs.rdbuf();
    JsonValue val;
    if (!json_parse(oss.str(), val)) return false;
    if (!parse_game_entry(game_name, val, out)) return false;
    if (out.checksum.empty()) out.checksum = checksum;
    return true;
}

bool APDataPackageCache::ingest_datapackage_json(
    const std::string& datapackage_json,
    const std::unordered_map<std::string, std::string>& checksums) {
    JsonValue root;
    if (!json_parse(datapackage_json, root) || !root.is_object()) return false;
    const JsonValue* games = root.find("games");
    if (!games || !games->is_object()) return false;

    bool any_saved = false;
    for (const auto& [game_name, entry] : games->obj_val) {
        GameDataPackage pkg;
        if (!parse_game_entry(game_name, entry, pkg)) continue;
        if (pkg.checksum.empty()) {
            auto cit = checksums.find(game_name);
            if (cit != checksums.end()) pkg.checksum = cit->second;
        }
        if (!cache_dir_.empty() && !pkg.checksum.empty()) {
            write_text_atomic(cache_file_path(game_name, pkg.checksum), json_stringify(entry));
        }
        loaded_[game_name] = std::move(pkg);
        any_saved = true;
    }
    return any_saved;
}

std::string APDataPackageCache::item_name(const std::string& game_name, int64_t item_id) const {
    auto it = loaded_.find(game_name);
    if (it == loaded_.end()) return {};
    auto iit = it->second.item_id_to_name.find(item_id);
    return iit == it->second.item_id_to_name.end() ? std::string{} : iit->second;
}

std::string APDataPackageCache::location_name(const std::string& game_name,
                                              int64_t location_id) const {
    auto it = loaded_.find(game_name);
    if (it == loaded_.end()) return {};
    auto lit = it->second.location_id_to_name.find(location_id);
    return lit == it->second.location_id_to_name.end() ? std::string{} : lit->second;
}

bool APDataPackageCache::has_game(const std::string& game_name, const std::string& checksum) const {
    GameDataPackage tmp;
    return load(game_name, checksum, tmp);
}

}  // namespace ntr::ap
