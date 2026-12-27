#include "ap_world_map.hpp"

#include "ap_json.hpp"

#include <algorithm>
#include <fstream>
#include <sstream>

namespace ntr::ap {

bool APWorldMap::load_from_file(const std::string& path, std::string* err_out) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        if (err_out) *err_out = "Unable to open APWorld map file: " + path;
        return false;
    }
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return load_from_json(oss.str(), err_out);
}

bool APWorldMap::load_from_json(const std::string& json_text, std::string* err_out) {
    JsonValue root;
    if (!json_parse(json_text, root, err_out)) return false;
    if (!root.is_object()) {
        if (err_out) *err_out = "APWorld map root must be a JSON object";
        return false;
    }

    ap_game_name_.clear();
    apworld_id_.clear();
    goal_flag_.clear();
    poptracker_ = {};
    locations_.clear();
    items_.clear();
    loc_by_ap_id_.clear();
    loc_by_rando_id_.clear();
    item_by_ap_id_.clear();
    item_by_rando_id_.clear();
    progressive_tiers_.clear();

    if (const auto* v = root.find("ap_game_name")) ap_game_name_ = v->as_string();
    if (const auto* v = root.find("apworld_id")) apworld_id_ = v->as_string();
    if (const auto* v = root.find("goal_flag")) goal_flag_ = v->as_string();

    if (const auto* pt = root.find("poptracker"); pt && pt->is_object()) {
        if (const auto* v = pt->find("pack_id")) poptracker_.pack_id = v->as_string();
        if (const auto* v = pt->find("checked_locations_key")) {
            poptracker_.checked_locations_key = v->as_string();
        }
        if (const auto* v = pt->find("current_stage_key")) {
            poptracker_.current_stage_key = v->as_string();
        }
        if (const auto* v = pt->find("items_key")) poptracker_.items_key = v->as_string();
    }

    if (const auto* locs = root.find("locations"); locs && locs->is_array()) {
        for (const auto& entry : locs->arr_val) {
            if (!entry.is_object()) continue;
            MappedLocation ml;
            if (const auto* v = entry.find("ap_id")) ml.ap_id = v->as_int();
            if (const auto* v = entry.find("rando_id")) ml.rando_id = v->as_string();
            if (const auto* v = entry.find("name")) ml.name = v->as_string();
            if (const auto* v = entry.find("region")) ml.region = v->as_string();
            if (const auto* v = entry.find("is_goal")) ml.is_goal = v->as_bool();
            if (ml.ap_id == 0 || ml.rando_id.empty()) continue;
            const size_t idx = locations_.size();
            loc_by_ap_id_[ml.ap_id] = idx;
            loc_by_rando_id_[ml.rando_id] = idx;
            locations_.push_back(std::move(ml));
        }
    }

    if (const auto* items = root.find("items"); items && items->is_array()) {
        for (const auto& entry : items->arr_val) {
            if (!entry.is_object()) continue;
            MappedItem mi;
            if (const auto* v = entry.find("ap_id")) mi.ap_id = v->as_int();
            if (const auto* v = entry.find("rando_id")) mi.rando_id = v->as_string();
            if (const auto* v = entry.find("name")) mi.name = v->as_string();
            if (const auto* v = entry.find("kind")) mi.kind = v->as_string();
            if (const auto* v = entry.find("max_tier")) mi.max_tier = static_cast<int32_t>(v->as_int(1));
            if (mi.ap_id == 0 || mi.rando_id.empty()) continue;
            const size_t idx = items_.size();
            item_by_ap_id_[mi.ap_id] = idx;
            item_by_rando_id_[mi.rando_id] = idx;
            items_.push_back(std::move(mi));
        }
    }

    if (apworld_id_.empty()) {
        if (err_out) *err_out = "APWorld map missing required 'apworld_id'";
        return false;
    }
    return true;
}

const MappedLocation* APWorldMap::find_location_by_ap_id(int64_t ap_id) const {
    auto it = loc_by_ap_id_.find(ap_id);
    return it == loc_by_ap_id_.end() ? nullptr : &locations_[it->second];
}

const MappedLocation* APWorldMap::find_location_by_rando_id(const std::string& rando_id) const {
    auto it = loc_by_rando_id_.find(rando_id);
    return it == loc_by_rando_id_.end() ? nullptr : &locations_[it->second];
}

const MappedItem* APWorldMap::find_item_by_ap_id(int64_t ap_id) const {
    auto it = item_by_ap_id_.find(ap_id);
    return it == item_by_ap_id_.end() ? nullptr : &items_[it->second];
}

const MappedItem* APWorldMap::find_item_by_rando_id(const std::string& rando_id) const {
    auto it = item_by_rando_id_.find(rando_id);
    return it == item_by_rando_id_.end() ? nullptr : &items_[it->second];
}

int32_t APWorldMap::advance_progressive_tier(const std::string& rando_id) {
    const auto* item = find_item_by_rando_id(rando_id);
    int32_t& tier = progressive_tiers_[rando_id];
    const int32_t max_tier = item ? std::max(1, item->max_tier) : 99;
    tier = std::min(tier + 1, max_tier);
    return tier;
}

int32_t APWorldMap::current_progressive_tier(const std::string& rando_id) const {
    auto it = progressive_tiers_.find(rando_id);
    return it == progressive_tiers_.end() ? 0 : it->second;
}

void APWorldMap::set_progressive_tier(const std::string& rando_id, int32_t tier) {
    const auto* item = find_item_by_rando_id(rando_id);
    const int32_t max_tier = item ? std::max(1, item->max_tier) : 99;
    progressive_tiers_[rando_id] = std::clamp(tier, 0, max_tier);
}

void APWorldMap::set_progressive_tiers(const std::unordered_map<std::string, int32_t>& tiers) {
    progressive_tiers_.clear();
    for (const auto& [k, v] : tiers) {
        set_progressive_tier(k, v);
    }
}

void APWorldMap::reset_progressive_tiers() {
    progressive_tiers_.clear();
}

}  // namespace ntr::ap
