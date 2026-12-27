// Data-driven APWorld bridge mapping Archipelago location/item IDs to Phantom Tracks
// RandoLocationId/RandoItemId strings, loaded from JSON without requiring recompilation.
#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace ntr::ap {

struct MappedLocation {
    int64_t ap_id = 0;
    std::string rando_id;
    std::string name;
    std::string region;
    bool is_goal = false;
};

struct MappedItem {
    int64_t ap_id = 0;
    std::string rando_id;
    std::string name;
    std::string kind;    // "unique", "progressive", "consumable", "trap", "filler"
    int32_t max_tier = 1;
};

struct PopTrackerKeys {
    std::string pack_id;
    std::string checked_locations_key;
    std::string current_stage_key;
    std::string items_key;
};

class APWorldMap {
public:
    bool load_from_file(const std::string& path, std::string* err_out = nullptr);
    bool load_from_json(const std::string& json_text, std::string* err_out = nullptr);

    const std::string& ap_game_name() const { return ap_game_name_; }
    const std::string& apworld_id() const { return apworld_id_; }
    const std::string& goal_flag() const { return goal_flag_; }
    const PopTrackerKeys& poptracker_keys() const { return poptracker_; }

    const MappedLocation* find_location_by_ap_id(int64_t ap_id) const;
    const MappedLocation* find_location_by_rando_id(const std::string& rando_id) const;
    const MappedItem* find_item_by_ap_id(int64_t ap_id) const;
    const MappedItem* find_item_by_rando_id(const std::string& rando_id) const;

    size_t location_count() const { return locations_.size(); }
    size_t item_count() const { return items_.size(); }

    // Tracks progressive item tier granted so far (1-based tier returned).
    int32_t advance_progressive_tier(const std::string& rando_id);
    int32_t current_progressive_tier(const std::string& rando_id) const;
    void set_progressive_tier(const std::string& rando_id, int32_t tier);
    const std::unordered_map<std::string, int32_t>& progressive_tiers() const { return progressive_tiers_; }
    void set_progressive_tiers(const std::unordered_map<std::string, int32_t>& tiers);
    void reset_progressive_tiers();

private:
    std::string ap_game_name_;
    std::string apworld_id_;
    std::string goal_flag_;
    PopTrackerKeys poptracker_;

    std::vector<MappedLocation> locations_;
    std::vector<MappedItem> items_;
    std::unordered_map<int64_t, size_t> loc_by_ap_id_;
    std::unordered_map<std::string, size_t> loc_by_rando_id_;
    std::unordered_map<int64_t, size_t> item_by_ap_id_;
    std::unordered_map<std::string, size_t> item_by_rando_id_;
    std::unordered_map<std::string, int32_t> progressive_tiers_;
};

}  // namespace ntr::ap
