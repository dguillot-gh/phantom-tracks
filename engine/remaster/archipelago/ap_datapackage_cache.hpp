// Disk-cached Archipelago DataPackage store keyed by (game_name, checksum).
// Avoids re-downloading large item/location name tables on reconnects.
#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>

namespace ntr::ap {

struct GameDataPackage {
    std::string game_name;
    std::string checksum;
    std::unordered_map<int64_t, std::string> item_id_to_name;
    std::unordered_map<int64_t, std::string> location_id_to_name;
};

class APDataPackageCache {
public:
    explicit APDataPackageCache(std::string cache_dir = "");

    void set_cache_dir(std::string cache_dir);
    const std::string& cache_dir() const { return cache_dir_; }

    // Loads a cached package matching game_name and checksum, if present on disk.
    bool load(const std::string& game_name, const std::string& checksum, GameDataPackage& out) const;

    // Stores a raw DataPackage JSON payload (the `data` object from DataPackage packet)
    // and caches each game entry to disk.
    bool ingest_datapackage_json(const std::string& datapackage_json,
                                 const std::unordered_map<std::string, std::string>& checksums);

    // Resolves item/location names across all loaded in-memory packages.
    std::string item_name(const std::string& game_name, int64_t item_id) const;
    std::string location_name(const std::string& game_name, int64_t location_id) const;

    bool has_game(const std::string& game_name, const std::string& checksum) const;

private:
    std::string cache_file_path(const std::string& game_name, const std::string& checksum) const;
    static std::string sanitize_filename(const std::string& s);

    std::string cache_dir_;
    std::unordered_map<std::string, GameDataPackage> loaded_;
};

}  // namespace ntr::ap
