#include "boss_manifest.hpp"

#include <cctype>
#include <cstdlib>
#include <fstream>
#include <set>
#include <sstream>
#include <unordered_map>

namespace ntr::remaster::boss_rush {

const char* boss_game_code(BossGame game) {
    return game == BossGame::SpiritTracks ? "st" : "ph";
}

const char* victory_kind_name(VictoryKind kind) {
    switch (kind) {
        case VictoryKind::BossHpZero: return "boss_hp_zero";
        case VictoryKind::DeathFlag: return "death_flag";
        case VictoryKind::HeartContainerSpawn: return "heart_container_spawn";
        case VictoryKind::PhaseTransition: return "phase_transition";
    }
    return "boss_hp_zero";
}

const char* difficulty_preset_name(DifficultyPreset preset) {
    switch (preset) {
        case DifficultyPreset::Standard: return "Standard";
        case DifficultyPreset::ThreeHeartHero: return "3-Heart Hero";
        case DifficultyPreset::GlassCannon: return "Glass Cannon";
        case DifficultyPreset::CurrentSaveLoadout: return "Current Save Loadout";
        case DifficultyPreset::Custom: return "Custom";
    }
    return "Standard";
}

const char* boss_rush_mode_name(BossRushMode mode) {
    switch (mode) {
        case BossRushMode::FullPhGauntlet: return "Full PH Gauntlet";
        case BossRushMode::FullStGauntlet: return "Full ST Gauntlet";
        case BossRushMode::Practice: return "Practice Mode";
    }
    return "Full PH Gauntlet";
}

const char* heal_policy_name(HealPolicy policy) {
    switch (policy) {
        case HealPolicy::Full: return "Full";
        case HealPolicy::Half: return "Half";
        case HealPolicy::None: return "None";
    }
    return "Full";
}

const char* boss_order_name(BossOrder order) {
    return order == BossOrder::Shuffled ? "Shuffled" : "Canonical";
}

bool parse_boss_game(const std::string& text, BossGame& out) {
    if (text == "ph" || text == "PH") {
        out = BossGame::PhantomHourglass;
        return true;
    }
    if (text == "st" || text == "ST") {
        out = BossGame::SpiritTracks;
        return true;
    }
    return false;
}

bool parse_victory_kind(const std::string& text, VictoryKind& out) {
    if (text == "boss_hp_zero") {
        out = VictoryKind::BossHpZero;
        return true;
    }
    if (text == "death_flag") {
        out = VictoryKind::DeathFlag;
        return true;
    }
    if (text == "heart_container_spawn") {
        out = VictoryKind::HeartContainerSpawn;
        return true;
    }
    if (text == "phase_transition") {
        out = VictoryKind::PhaseTransition;
        return true;
    }
    return false;
}

BossRushConfig BossRushConfig::for_preset(BossRushMode mode, DifficultyPreset preset) {
    BossRushConfig cfg;
    cfg.mode = mode;
    cfg.preset = preset;
    cfg.skip_intro_cutscenes = true;
    cfg.order = BossOrder::Canonical;
    cfg.show_hud_overlay = true;
    switch (preset) {
        case DifficultyPreset::Standard:
            cfg.starting_hearts = 4;
            cfg.incoming_damage_mult = 1.0f;
            cfg.sword_damage_mult = 1.0f;
            cfg.heal_between = HealPolicy::Full;
            cfg.potion_count = 1;
            cfg.auto_supplement_required = true;
            break;
        case DifficultyPreset::ThreeHeartHero:
            cfg.starting_hearts = 3;
            cfg.incoming_damage_mult = 1.0f;
            cfg.sword_damage_mult = 1.0f;
            cfg.heal_between = HealPolicy::Full;
            cfg.potion_count = 0;
            cfg.auto_supplement_required = true;
            break;
        case DifficultyPreset::GlassCannon:
            cfg.starting_hearts = 3;
            cfg.incoming_damage_mult = 4.0f;
            cfg.sword_damage_mult = 1.5f;
            cfg.heal_between = HealPolicy::None;
            cfg.potion_count = 0;
            cfg.auto_supplement_required = true;
            break;
        case DifficultyPreset::CurrentSaveLoadout:
            cfg.starting_hearts = 4;
            cfg.incoming_damage_mult = 1.0f;
            cfg.sword_damage_mult = 1.0f;
            cfg.heal_between = HealPolicy::None;
            cfg.potion_count = 0;
            cfg.auto_supplement_required = true;
            break;
        case DifficultyPreset::Custom:
            cfg.starting_hearts = 8;
            cfg.incoming_damage_mult = 1.0f;
            cfg.sword_damage_mult = 1.0f;
            cfg.heal_between = HealPolicy::Half;
            cfg.potion_count = 1;
            cfg.auto_supplement_required = true;
            break;
    }
    return cfg;
}

namespace {

struct JsonValue {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool bool_val = false;
    double num_val = 0.0;
    std::string str_val;
    std::vector<JsonValue> arr_val;
    std::unordered_map<std::string, JsonValue> obj_val;

    const JsonValue* get(const std::string& key) const {
        if (type != Type::Object) return nullptr;
        auto it = obj_val.find(key);
        return it == obj_val.end() ? nullptr : &it->second;
    }
};

class JsonParser {
public:
    explicit JsonParser(const std::string& s) : s_(s) {}

    bool parse(JsonValue& out, std::string& err) {
        skip_ws();
        if (!parse_value(out, err)) return false;
        skip_ws();
        if (pos_ != s_.size()) {
            err = "unexpected trailing content at byte " + std::to_string(pos_);
            return false;
        }
        return true;
    }

private:
    const std::string& s_;
    size_t pos_ = 0;

    void skip_ws() {
        while (pos_ < s_.size() && std::isspace(static_cast<unsigned char>(s_[pos_]))) pos_++;
    }

    bool match(char c) {
        skip_ws();
        if (pos_ < s_.size() && s_[pos_] == c) {
            pos_++;
            return true;
        }
        return false;
    }

    bool parse_value(JsonValue& out, std::string& err) {
        skip_ws();
        if (pos_ >= s_.size()) {
            err = "unexpected end of JSON input";
            return false;
        }
        const char c = s_[pos_];
        if (c == '{') return parse_object(out, err);
        if (c == '[') return parse_array(out, err);
        if (c == '"') {
            out.type = JsonValue::Type::String;
            return parse_string(out.str_val, err);
        }
        if (c == 't' && s_.compare(pos_, 4, "true") == 0) {
            pos_ += 4;
            out.type = JsonValue::Type::Bool;
            out.bool_val = true;
            return true;
        }
        if (c == 'f' && s_.compare(pos_, 5, "false") == 0) {
            pos_ += 5;
            out.type = JsonValue::Type::Bool;
            out.bool_val = false;
            return true;
        }
        if (c == 'n' && s_.compare(pos_, 4, "null") == 0) {
            pos_ += 4;
            out.type = JsonValue::Type::Null;
            return true;
        }
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
            return parse_number(out, err);
        }
        err = "unexpected character in JSON at byte " + std::to_string(pos_);
        return false;
    }

    bool parse_string(std::string& out, std::string& err) {
        if (pos_ >= s_.size() || s_[pos_] != '"') {
            err = "expected '\"' at byte " + std::to_string(pos_);
            return false;
        }
        pos_++;
        out.clear();
        while (pos_ < s_.size()) {
            const char c = s_[pos_++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos_ >= s_.size()) {
                    err = "unterminated escape sequence";
                    return false;
                }
                const char e = s_[pos_++];
                switch (e) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    default: out.push_back(e); break;
                }
            } else {
                out.push_back(c);
            }
        }
        err = "unterminated string literal";
        return false;
    }

    bool parse_number(JsonValue& out, std::string& err) {
        const char* start = s_.c_str() + pos_;
        char* end = nullptr;
        const double val = std::strtod(start, &end);
        if (end == start) {
            err = "invalid number at byte " + std::to_string(pos_);
            return false;
        }
        pos_ = static_cast<size_t>(end - s_.c_str());
        out.type = JsonValue::Type::Number;
        out.num_val = val;
        return true;
    }

    bool parse_array(JsonValue& out, std::string& err) {
        pos_++;  // skip '['
        out.type = JsonValue::Type::Array;
        out.arr_val.clear();
        skip_ws();
        if (pos_ < s_.size() && s_[pos_] == ']') {
            pos_++;
            return true;
        }
        while (true) {
            JsonValue elem;
            if (!parse_value(elem, err)) return false;
            out.arr_val.push_back(std::move(elem));
            skip_ws();
            if (match(']')) return true;
            if (!match(',')) {
                err = "expected ',' or ']' in array at byte " + std::to_string(pos_);
                return false;
            }
        }
    }

    bool parse_object(JsonValue& out, std::string& err) {
        pos_++;  // skip '{'
        out.type = JsonValue::Type::Object;
        out.obj_val.clear();
        skip_ws();
        if (pos_ < s_.size() && s_[pos_] == '}') {
            pos_++;
            return true;
        }
        while (true) {
            skip_ws();
            std::string key;
            if (!parse_string(key, err)) return false;
            if (!match(':')) {
                err = "expected ':' after key at byte " + std::to_string(pos_);
                return false;
            }
            JsonValue val;
            if (!parse_value(val, err)) return false;
            out.obj_val[std::move(key)] = std::move(val);
            skip_ws();
            if (match('}')) return true;
            if (!match(',')) {
                err = "expected ',' or '}' in object at byte " + std::to_string(pos_);
                return false;
            }
        }
    }
};

bool read_req_string(const JsonValue& obj, const char* key, std::string& out, std::string& err) {
    const JsonValue* v = obj.get(key);
    if (!v || v->type != JsonValue::Type::String) {
        err = std::string("missing or non-string field '") + key + "'";
        return false;
    }
    out = v->str_val;
    return true;
}

bool read_opt_string(const JsonValue& obj, const char* key, std::string& out, std::string& err) {
    const JsonValue* v = obj.get(key);
    if (!v) return true;
    if (v->type != JsonValue::Type::String) {
        err = std::string("field '") + key + "' must be a string";
        return false;
    }
    out = v->str_val;
    return true;
}

bool read_req_int(const JsonValue& obj, const char* key, int& out, std::string& err) {
    const JsonValue* v = obj.get(key);
    if (!v || v->type != JsonValue::Type::Number) {
        err = std::string("missing or non-numeric field '") + key + "'";
        return false;
    }
    out = static_cast<int>(v->num_val);
    return true;
}

bool read_opt_int(const JsonValue& obj, const char* key, int& out, std::string& err) {
    const JsonValue* v = obj.get(key);
    if (!v) return true;
    if (v->type != JsonValue::Type::Number) {
        err = std::string("field '") + key + "' must be numeric";
        return false;
    }
    out = static_cast<int>(v->num_val);
    return true;
}

bool read_opt_bool(const JsonValue& obj, const char* key, bool& out, std::string& err) {
    const JsonValue* v = obj.get(key);
    if (!v) return true;
    if (v->type != JsonValue::Type::Bool) {
        err = std::string("field '") + key + "' must be a boolean";
        return false;
    }
    out = v->bool_val;
    return true;
}

bool read_string_array(const JsonValue& obj, const char* key, std::vector<std::string>& out, bool required,
                       std::string& err) {
    const JsonValue* v = obj.get(key);
    if (!v) {
        if (required) {
            err = std::string("missing required array field '") + key + "'";
            return false;
        }
        return true;
    }
    if (v->type != JsonValue::Type::Array) {
        err = std::string("field '") + key + "' must be an array";
        return false;
    }
    out.clear();
    for (const auto& item : v->arr_val) {
        if (item.type != JsonValue::Type::String) {
            err = std::string("array field '") + key + "' must contain strings";
            return false;
        }
        out.push_back(item.str_val);
    }
    return true;
}

}  // namespace

bool parse_boss_manifest_json(const std::string& json_text, BossManifest& out, std::string& error_out) {
    JsonValue root;
    JsonParser parser(json_text);
    if (!parser.parse(root, error_out)) return false;
    if (root.type != JsonValue::Type::Object) {
        error_out = "manifest root must be a JSON object";
        return false;
    }

    BossManifest manifest;
    if (!read_req_int(root, "schema_version", manifest.schema_version, error_out)) return false;
    std::string game_str;
    if (!read_req_string(root, "game", game_str, error_out)) return false;
    if (!parse_boss_game(game_str, manifest.game)) {
        error_out = "unknown manifest game '" + game_str + "'";
        return false;
    }
    if (!read_opt_string(root, "title", manifest.title, error_out)) return false;

    const JsonValue* bosses_val = root.get("bosses");
    if (!bosses_val || bosses_val->type != JsonValue::Type::Array) {
        error_out = "missing or non-array field 'bosses'";
        return false;
    }

    for (size_t i = 0; i < bosses_val->arr_val.size(); ++i) {
        const JsonValue& bv = bosses_val->arr_val[i];
        if (bv.type != JsonValue::Type::Object) {
            error_out = "boss entry " + std::to_string(i) + " must be an object";
            return false;
        }
        BossManifestEntry entry;
        if (!read_req_string(bv, "boss_id", entry.boss_id, error_out)) return false;
        if (!read_req_string(bv, "name", entry.name, error_out)) return false;
        if (!read_opt_string(bv, "dungeon", entry.dungeon, error_out)) return false;
        std::string entry_game;
        if (!read_req_string(bv, "game", entry_game, error_out)) return false;
        if (!parse_boss_game(entry_game, entry.game)) {
            error_out = "unknown boss game '" + entry_game + "' for " + entry.boss_id;
            return false;
        }
        if (!read_req_int(bv, "order", entry.order, error_out)) return false;
        if (!read_req_int(bv, "recommended_hearts", entry.recommended_hearts, error_out)) return false;

        if (!read_string_array(bv, "required_items", entry.required_items, true, error_out)) return false;
        if (!read_string_array(bv, "optional_items", entry.optional_items, false, error_out)) return false;
        if (!read_string_array(bv, "intro_cutscene_skip_flags", entry.intro_cutscene_skip_flags, false, error_out)) {
            return false;
        }

        const JsonValue* warp = bv.get("warp_request");
        if (!warp || warp->type != JsonValue::Type::Object) {
            error_out = "missing 'warp_request' for " + entry.boss_id;
            return false;
        }
        if (!read_opt_string(*warp, "scene", entry.warp_request.scene, error_out)) return false;
        if (!read_opt_int(*warp, "room", entry.warp_request.room, error_out)) return false;
        if (!read_opt_int(*warp, "entrance", entry.warp_request.entrance, error_out)) return false;
        if (!read_opt_string(*warp, "sandbox_snapshot", entry.warp_request.sandbox_snapshot, error_out)) return false;

        const JsonValue* vic = bv.get("victory_condition");
        if (!vic || vic->type != JsonValue::Type::Object) {
            error_out = "missing 'victory_condition' for " + entry.boss_id;
            return false;
        }
        std::string kind_str;
        if (!read_req_string(*vic, "kind", kind_str, error_out)) return false;
        if (!parse_victory_kind(kind_str, entry.victory_condition.kind)) {
            error_out = "unknown victory kind '" + kind_str + "' for " + entry.boss_id;
            return false;
        }
        if (!read_opt_string(*vic, "flag_key", entry.victory_condition.flag_key, error_out)) return false;
        if (!read_opt_int(*vic, "target_phase", entry.victory_condition.target_phase, error_out)) return false;

        const JsonValue* reset = bv.get("arena_reset_state");
        if (!reset || reset->type != JsonValue::Type::Object) {
            error_out = "missing 'arena_reset_state' for " + entry.boss_id;
            return false;
        }
        if (!read_opt_bool(*reset, "reset_entities", entry.arena_reset_state.reset_entities, error_out)) return false;
        if (!read_opt_bool(*reset, "refill_arena_ammo", entry.arena_reset_state.refill_arena_ammo, error_out)) return false;
        if (!read_opt_string(*reset, "companion_state", entry.arena_reset_state.companion_state, error_out)) return false;
        if (!read_opt_string(*reset, "vehicle_mode", entry.arena_reset_state.vehicle_mode, error_out)) return false;
        if (!read_opt_string(*reset, "notes", entry.arena_reset_state.notes, error_out)) return false;

        manifest.bosses.push_back(std::move(entry));
    }

    out = std::move(manifest);
    return true;
}

bool load_boss_manifest_file(const std::filesystem::path& path, BossManifest& out, std::string& error_out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        error_out = "failed to open manifest file: " + path.string();
        return false;
    }
    std::ostringstream ss;
    ss << f.rdbuf();
    return parse_boss_manifest_json(ss.str(), out, error_out);
}

ManifestValidationResult validate_boss_manifest(const BossManifest& manifest) {
    ManifestValidationResult res;
    if (manifest.schema_version != 1) {
        res.errors.push_back("unsupported schema_version: " + std::to_string(manifest.schema_version));
    }
    if (manifest.bosses.empty()) {
        res.errors.push_back("manifest contains no bosses");
    }

    std::set<std::string> seen_ids;
    std::set<int> seen_orders;
    for (const auto& b : manifest.bosses) {
        if (b.boss_id.empty()) {
            res.errors.push_back("boss entry has empty boss_id");
            continue;
        }
        if (!seen_ids.insert(b.boss_id).second) {
            res.errors.push_back("duplicate boss_id: " + b.boss_id);
        }
        if (b.name.empty()) {
            res.errors.push_back(b.boss_id + ": empty name");
        }
        if (b.game != manifest.game) {
            res.errors.push_back(b.boss_id + ": game mismatch against manifest");
        }
        if (b.order < 1 || !seen_orders.insert(b.order).second) {
            res.errors.push_back(b.boss_id + ": invalid or duplicate order " + std::to_string(b.order));
        }
        if (b.warp_request.scene.empty() && b.warp_request.sandbox_snapshot.empty()) {
            res.errors.push_back(b.boss_id + ": missing warp scene and sandbox_snapshot");
        }
        if (b.required_items.empty()) {
            res.errors.push_back(b.boss_id + ": required_items must not be empty");
        }
        if (b.recommended_hearts < 3 || b.recommended_hearts > 16) {
            res.errors.push_back(b.boss_id + ": recommended_hearts out of range [3,16]");
        }
        if (b.victory_condition.kind == VictoryKind::DeathFlag && b.victory_condition.flag_key.empty()) {
            res.errors.push_back(b.boss_id + ": death_flag victory condition requires flag_key");
        }
        if (b.victory_condition.kind == VictoryKind::PhaseTransition && b.victory_condition.target_phase < 1) {
            res.errors.push_back(b.boss_id + ": phase_transition requires target_phase >= 1");
        }
    }

    // Verify contiguous ordering 1..N when all orders are unique.
    if (seen_orders.size() == manifest.bosses.size() && !seen_orders.empty()) {
        if (*seen_orders.begin() != 1 || *seen_orders.rbegin() != static_cast<int>(manifest.bosses.size())) {
            res.errors.push_back("boss orders must be contiguous from 1 to " + std::to_string(manifest.bosses.size()));
        }
    }

    res.ok = res.errors.empty();
    return res;
}

const BossManifestEntry* find_boss_by_id(const BossManifest& manifest, const std::string& boss_id) {
    for (const auto& b : manifest.bosses) {
        if (b.boss_id == boss_id) return &b;
    }
    return nullptr;
}

}  // namespace ntr::remaster::boss_rush
