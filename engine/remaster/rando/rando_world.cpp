// Minimal zero-dependency JSON parser for PH/ST world definitions and Boolean logic evaluator.
#include "rando_world.hpp"

#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <variant>

namespace ntr::remaster::rando {
namespace {

// ---- Lightweight JSON DOM ----
struct JsonValue;
using JsonArray = std::vector<JsonValue>;
using JsonObject = std::unordered_map<std::string, JsonValue>;

struct JsonValue {
    std::variant<std::nullptr_t, bool, int64_t, double, std::string, JsonArray, JsonObject> data{nullptr};

    bool is_object() const { return std::holds_alternative<JsonObject>(data); }
    bool is_array() const { return std::holds_alternative<JsonArray>(data); }
    bool is_string() const { return std::holds_alternative<std::string>(data); }
    bool is_bool() const { return std::holds_alternative<bool>(data); }
    bool is_int() const { return std::holds_alternative<int64_t>(data); }

    const JsonObject& as_object() const { return std::get<JsonObject>(data); }
    const JsonArray& as_array() const { return std::get<JsonArray>(data); }
    const std::string& as_string() const { return std::get<std::string>(data); }
    bool as_bool() const { return std::get<bool>(data); }
    int64_t as_int() const {
        if (std::holds_alternative<int64_t>(data)) return std::get<int64_t>(data);
        if (std::holds_alternative<double>(data)) return static_cast<int64_t>(std::get<double>(data));
        return 0;
    }

    const JsonValue* get(const std::string& key) const {
        if (!is_object()) return nullptr;
        const auto& obj = as_object();
        const auto it = obj.find(key);
        return it == obj.end() ? nullptr : &it->second;
    }
};

class JsonParser {
public:
    explicit JsonParser(const std::string& src) : src_(src) {}

    bool parse(JsonValue& out, std::string* err) {
        skip_ws();
        if (!parse_value(out)) {
            if (err) *err = err_.empty() ? "invalid JSON syntax" : err_;
            return false;
        }
        skip_ws();
        if (pos_ != src_.size()) {
            if (err) *err = "trailing characters after JSON root";
            return false;
        }
        return true;
    }

private:
    void skip_ws() {
        while (pos_ < src_.size() && std::isspace(static_cast<unsigned char>(src_[pos_]))) ++pos_;
    }

    bool consume(char c) {
        skip_ws();
        if (pos_ < src_.size() && src_[pos_] == c) {
            ++pos_;
            return true;
        }
        return false;
    }

    bool parse_value(JsonValue& out) {
        skip_ws();
        if (pos_ >= src_.size()) return fail("unexpected end of JSON");
        const char c = src_[pos_];
        if (c == '{') return parse_object(out);
        if (c == '[') return parse_array(out);
        if (c == '"') {
            std::string s;
            if (!parse_string(s)) return false;
            out.data = std::move(s);
            return true;
        }
        if (c == 't' && src_.compare(pos_, 4, "true") == 0) {
            pos_ += 4;
            out.data = true;
            return true;
        }
        if (c == 'f' && src_.compare(pos_, 5, "false") == 0) {
            pos_ += 5;
            out.data = false;
            return true;
        }
        if (c == 'n' && src_.compare(pos_, 4, "null") == 0) {
            pos_ += 4;
            out.data = nullptr;
            return true;
        }
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) return parse_number(out);
        return fail("unexpected token in JSON");
    }

    bool parse_object(JsonValue& out) {
        if (!consume('{')) return false;
        JsonObject obj;
        skip_ws();
        if (consume('}')) {
            out.data = std::move(obj);
            return true;
        }
        while (true) {
            skip_ws();
            std::string key;
            if (!parse_string(key)) return false;
            if (!consume(':')) return fail("expected ':' in JSON object");
            JsonValue val;
            if (!parse_value(val)) return false;
            obj.emplace(std::move(key), std::move(val));
            skip_ws();
            if (consume('}')) break;
            if (!consume(',')) return fail("expected ',' or '}' in JSON object");
        }
        out.data = std::move(obj);
        return true;
    }

    bool parse_array(JsonValue& out) {
        if (!consume('[')) return false;
        JsonArray arr;
        skip_ws();
        if (consume(']')) {
            out.data = std::move(arr);
            return true;
        }
        while (true) {
            JsonValue val;
            if (!parse_value(val)) return false;
            arr.push_back(std::move(val));
            skip_ws();
            if (consume(']')) break;
            if (!consume(',')) return fail("expected ',' or ']' in JSON array");
        }
        out.data = std::move(arr);
        return true;
    }

    bool parse_string(std::string& out) {
        skip_ws();
        if (pos_ >= src_.size() || src_[pos_] != '"') return fail("expected '\"'");
        ++pos_;
        out.clear();
        while (pos_ < src_.size()) {
            const char c = src_[pos_++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos_ >= src_.size()) return fail("unterminated escape sequence");
                const char esc = src_[pos_++];
                switch (esc) {
                    case '"':  out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/':  out.push_back('/'); break;
                    case 'b':  out.push_back('\b'); break;
                    case 'f':  out.push_back('\f'); break;
                    case 'n':  out.push_back('\n'); break;
                    case 'r':  out.push_back('\r'); break;
                    case 't':  out.push_back('\t'); break;
                    default:   out.push_back(esc); break;
                }
            } else {
                out.push_back(c);
            }
        }
        return fail("unterminated string");
    }

    bool parse_number(JsonValue& out) {
        const size_t start = pos_;
        if (src_[pos_] == '-') ++pos_;
        while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) ++pos_;
        bool is_float = false;
        if (pos_ < src_.size() && src_[pos_] == '.') {
            is_float = true;
            ++pos_;
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) ++pos_;
        }
        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            is_float = true;
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) ++pos_;
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) ++pos_;
        }
        const std::string token = src_.substr(start, pos_ - start);
        if (is_float) {
            out.data = std::strtod(token.c_str(), nullptr);
        } else {
            out.data = static_cast<int64_t>(std::strtoll(token.c_str(), nullptr, 10));
        }
        return true;
    }

    bool fail(const char* msg) {
        if (err_.empty()) err_ = msg;
        return false;
    }

    const std::string& src_;
    size_t pos_ = 0;
    std::string err_;
};

std::string get_str(const JsonValue& obj, const char* key, const std::string& def = "") {
    const JsonValue* v = obj.get(key);
    return (v && v->is_string()) ? v->as_string() : def;
}

int get_int(const JsonValue& obj, const char* key, int def = 0) {
    const JsonValue* v = obj.get(key);
    return (v && v->is_int()) ? static_cast<int>(v->as_int()) : def;
}

bool get_bool(const JsonValue& obj, const char* key, bool def = false) {
    const JsonValue* v = obj.get(key);
    return (v && v->is_bool()) ? v->as_bool() : def;
}

// ---- Recursive-descent Boolean Logic Evaluator ----
class LogicEvaluator {
public:
    LogicEvaluator(const std::string& expr, const std::unordered_map<std::string, int>& owned)
        : expr_(expr), owned_(owned) {}

    bool eval() {
        skip_ws();
        if (pos_ >= expr_.size()) return true;
        return parse_or();
    }

private:
    void skip_ws() {
        while (pos_ < expr_.size() && std::isspace(static_cast<unsigned char>(expr_[pos_]))) ++pos_;
    }

    bool parse_or() {
        bool lhs = parse_and();
        while (true) {
            skip_ws();
            if (pos_ + 1 < expr_.size() && expr_[pos_] == '|' && expr_[pos_ + 1] == '|') {
                pos_ += 2;
                const bool rhs = parse_and();
                lhs = lhs || rhs;
            } else {
                break;
            }
        }
        return lhs;
    }

    bool parse_and() {
        bool lhs = parse_unary();
        while (true) {
            skip_ws();
            if (pos_ + 1 < expr_.size() && expr_[pos_] == '&' && expr_[pos_ + 1] == '&') {
                pos_ += 2;
                const bool rhs = parse_unary();
                lhs = lhs && rhs;
            } else {
                break;
            }
        }
        return lhs;
    }

    bool parse_unary() {
        skip_ws();
        if (pos_ < expr_.size() && expr_[pos_] == '!') {
            ++pos_;
            return !parse_unary();
        }
        return parse_primary();
    }

    bool parse_primary() {
        skip_ws();
        if (pos_ < expr_.size() && expr_[pos_] == '(') {
            ++pos_;
            const bool val = parse_or();
            skip_ws();
            if (pos_ < expr_.size() && expr_[pos_] == ')') ++pos_;
            return val;
        }
        const std::string ident = parse_ident();
        if (ident.empty()) return false;
        if (ident == "true") return true;
        if (ident == "false") return false;
        if (ident == "has") {
            skip_ws();
            if (pos_ < expr_.size() && expr_[pos_] == '(') {
                ++pos_;
                skip_ws();
                const std::string item = parse_ident();
                skip_ws();
                int req = 1;
                if (pos_ < expr_.size() && expr_[pos_] == ',') {
                    ++pos_;
                    skip_ws();
                    req = parse_number();
                }
                skip_ws();
                if (pos_ < expr_.size() && expr_[pos_] == ')') ++pos_;
                const auto it = owned_.find(item);
                return it != owned_.end() && it->second >= req;
            }
        }
        const auto it = owned_.find(ident);
        return it != owned_.end() && it->second > 0;
    }

    std::string parse_ident() {
        skip_ws();
        const size_t start = pos_;
        while (pos_ < expr_.size() &&
               (std::isalnum(static_cast<unsigned char>(expr_[pos_])) || expr_[pos_] == '_')) {
            ++pos_;
        }
        return expr_.substr(start, pos_ - start);
    }

    int parse_number() {
        skip_ws();
        const size_t start = pos_;
        while (pos_ < expr_.size() && std::isdigit(static_cast<unsigned char>(expr_[pos_]))) ++pos_;
        if (pos_ == start) return 1;
        return std::atoi(expr_.substr(start, pos_ - start).c_str());
    }

    const std::string& expr_;
    const std::unordered_map<std::string, int>& owned_;
    size_t pos_ = 0;
};

}  // namespace

bool load_world_from_json_string(const std::string& json_text, WorldDefinition& out, std::string* error) {
    JsonValue root;
    JsonParser parser(json_text);
    if (!parser.parse(root, error)) return false;
    if (!root.is_object()) {
        if (error) *error = "world JSON root must be an object";
        return false;
    }

    WorldDefinition w;
    const std::string game = get_str(root, "game");
    if (game == "ph") w.game = hooks::GameId::PhantomHourglass;
    else if (game == "st") w.game = hooks::GameId::SpiritTracks;
    else w.game = hooks::GameId::Unknown;

    w.schema_version = get_int(root, "schema_version", 1);
    w.goal_rule = get_str(root, "goal_rule", "true");

    if (const JsonValue* items = root.get("items"); items && items->is_array()) {
        for (const JsonValue& entry : items->as_array()) {
            if (!entry.is_object()) continue;
            WorldItemDef def;
            def.id_name = get_str(entry, "id");
            def.id = hooks::item_id_from_name(def.id_name);
            def.display_name = get_str(entry, "name", def.id_name);
            def.category = get_str(entry, "category", "filler");
            def.count = get_int(entry, "count", 1);
            if (!def.id_name.empty() && def.count > 0) {
                w.items.push_back(std::move(def));
            }
        }
    }

    if (const JsonValue* locs = root.get("locations"); locs && locs->is_array()) {
        for (const JsonValue& entry : locs->as_array()) {
            if (!entry.is_object()) continue;
            WorldLocation loc;
            loc.id = get_str(entry, "id");
            loc.name = get_str(entry, "name", loc.id);
            loc.region = get_str(entry, "region", "Unknown");
            loc.pool = get_str(entry, "pool", "chest");
            loc.map_id = get_int(entry, "map_id", -1);
            loc.room_id = get_int(entry, "room_id", -1);
            loc.vanilla_item = hooks::item_id_from_name(get_str(entry, "vanilla_item"));
            loc.flag_bank = static_cast<uint16_t>(get_int(entry, "flag_bank", 0));
            loc.flag_bit = static_cast<uint16_t>(get_int(entry, "flag_bit", 0));
            loc.addr_verified = get_bool(entry, "addr_verified", false);
            loc.logic = get_str(entry, "logic", "true");
            if (!loc.id.empty()) {
                w.locations.push_back(std::move(loc));
            }
        }
    }

    if (w.locations.empty()) {
        if (error) *error = "world definition contains no locations";
        return false;
    }

    out = std::move(w);
    return true;
}

bool load_world_from_file(const std::string& path, WorldDefinition& out, std::string* error) {
    std::ifstream file(path, std::ios::in | std::ios::binary);
    if (!file) {
        if (error) *error = "could not open world file: " + path;
        return false;
    }
    std::ostringstream ss;
    ss << file.rdbuf();
    return load_world_from_json_string(ss.str(), out, error);
}

WorldDefinition load_builtin_world(hooks::GameId game) {
    WorldDefinition w;
    w.game = game;
    w.schema_version = 1;

    if (game == hooks::GameId::SpiritTracks) {
        w.goal_rule = "progressive_sword && spirit_flute && rail_map_forest && rail_map_snow && rail_map_ocean && "
                      "rail_map_fire && rail_map_sand && bow_of_light && lokomo_sword && compass_of_light";
        w.items = {
            {hooks::ItemId::ProgressiveSword, "progressive_sword", "Recruit's Sword", "progression", 1},
            {hooks::ItemId::SpiritFlute, "spirit_flute", "Spirit Flute", "progression", 1},
            {hooks::ItemId::Whirlwind, "whirlwind", "Whirlwind", "progression", 1},
            {hooks::ItemId::Boomerang, "boomerang", "Boomerang", "progression", 1},
            {hooks::ItemId::Whip, "whip", "Whip", "progression", 1},
            {hooks::ItemId::Bow, "bow", "Bow", "progression", 1},
            {hooks::ItemId::Bombs, "bombs", "Bombs", "progression", 1},
            {hooks::ItemId::SandWand, "sand_wand", "Sand Wand", "progression", 1},
            {hooks::ItemId::BowOfLight, "bow_of_light", "Bow of Light", "progression", 1},
            {hooks::ItemId::LokomoSword, "lokomo_sword", "Lokomo Sword", "progression", 1},
            {hooks::ItemId::CompassOfLight, "compass_of_light", "Compass of Light", "progression", 1},
            {hooks::ItemId::TrainCannon, "train_cannon", "Train Cannon", "progression", 1},
            {hooks::ItemId::RailMapForest, "rail_map_forest", "Forest Rail Map", "chart", 1},
            {hooks::ItemId::RailMapSnow, "rail_map_snow", "Snow Rail Map", "chart", 1},
            {hooks::ItemId::RailMapOcean, "rail_map_ocean", "Ocean Rail Map", "chart", 1},
            {hooks::ItemId::RailMapFire, "rail_map_fire", "Fire Rail Map", "chart", 1},
            {hooks::ItemId::RailMapSand, "rail_map_sand", "Sand Rail Map", "chart", 1},
            {hooks::ItemId::SmallKey, "small_key", "Small Key", "key", 2},
            {hooks::ItemId::HeartContainer, "heart_container", "Heart Container", "upgrade", 2},
            {hooks::ItemId::RupeeRed, "rupee_red", "Red Rupee (20)", "filler", 2},
        };
        w.locations = {
            {"st_castle_recruit_sword", "Hyrule Castle: Russell's Sword", "Hyrule Castle", "npc", 42, 0, hooks::ItemId::ProgressiveSword, 1, 0, true, "true"},
            {"st_castle_spirit_flute", "Hyrule Castle: Zelda's Spirit Flute", "Hyrule Castle", "npc", 42, 1, hooks::ItemId::SpiritFlute, 1, 8, true, "true"},
            {"st_htown_shop_shield", "Castle Town: Shop Chest", "Hyrule Castle Town", "shop", 41, 0, hooks::ItemId::RupeeRed, 1, 1, true, "true"},
            {"st_htown_shop_bombs", "Castle Town: Shop Bomb Bag", "Hyrule Castle Town", "shop", 41, 0, hooks::ItemId::Bombs, 1, 6, true, "rail_map_forest"},
            {"st_aboda_cannon", "Aboda Village: Alfonzo's Cannon", "Aboda Village", "npc", 40, 0, hooks::ItemId::TrainCannon, 1, 12, true, "rail_map_forest"},
            {"st_tower_forest_map", "Tower of Spirits: Forest Rail Map", "Tower of Spirits", "chart", 62, 1, hooks::ItemId::RailMapForest, 1, 16, true, "progressive_sword"},
            {"st_tower_snow_map", "Tower of Spirits: Snow Rail Map", "Tower of Spirits", "chart", 62, 4, hooks::ItemId::RailMapSnow, 1, 17, true, "progressive_sword && whirlwind"},
            {"st_tower_ocean_map", "Tower of Spirits: Ocean Rail Map", "Tower of Spirits", "chart", 62, 8, hooks::ItemId::RailMapOcean, 1, 18, true, "progressive_sword && boomerang"},
            {"st_tower_fire_map", "Tower of Spirits: Fire Rail Map", "Tower of Spirits", "chart", 62, 12, hooks::ItemId::RailMapFire, 1, 19, true, "progressive_sword && whip"},
            {"st_tower_sand_map", "Tower of Spirits: Sand Rail Map", "Tower of Spirits", "chart", 62, 16, hooks::ItemId::RailMapSand, 1, 20, true, "progressive_sword && bow && bombs"},
            {"st_tower_compass", "Tower of Spirits: Compass of Light", "Tower of Spirits", "chest", 62, 20, hooks::ItemId::CompassOfLight, 1, 9, true, "progressive_sword && bow_of_light && sand_wand"},
            {"st_forest_temple_whirlwind", "Forest Temple: Whirlwind Chest", "Forest Temple", "chest", 65, 2, hooks::ItemId::Whirlwind, 1, 2, true, "rail_map_forest && progressive_sword && spirit_flute"},
            {"st_forest_temple_stagnox", "Forest Temple: Stagnox Boss Reward", "Forest Temple", "boss", 72, 0, hooks::ItemId::HeartContainer, 0, 22, false, "rail_map_forest && progressive_sword && whirlwind"},
            {"st_snow_temple_boomerang", "Snow Temple: Boomerang Chest", "Snow Temple", "chest", 66, 2, hooks::ItemId::Boomerang, 1, 3, true, "rail_map_snow && progressive_sword && spirit_flute"},
            {"st_snow_temple_fraaz", "Snow Temple: Fraaz Boss Reward", "Snow Temple", "boss", 73, 0, hooks::ItemId::HeartContainer, 0, 27, false, "rail_map_snow && progressive_sword && boomerang"},
            {"st_ocean_temple_whip", "Ocean Temple: Whip Chest", "Ocean Temple", "chest", 67, 2, hooks::ItemId::Whip, 1, 4, true, "rail_map_ocean && progressive_sword && spirit_flute && train_cannon"},
            {"st_fire_temple_bow", "Fire Temple: Bow Chest", "Fire Temple", "chest", 68, 2, hooks::ItemId::Bow, 1, 5, true, "rail_map_fire && progressive_sword && spirit_flute"},
            {"st_sand_temple_sand_wand", "Sand Temple: Sand Wand Chest", "Sand Temple", "chest", 69, 2, hooks::ItemId::SandWand, 1, 7, true, "rail_map_sand && progressive_sword && bow && bombs"},
            {"st_sand_temple_bow_of_light", "Sand Temple: Bow of Light Chest", "Sand Temple", "chest", 69, 4, hooks::ItemId::BowOfLight, 1, 10, true, "rail_map_sand && sand_wand && bow"},
            {"st_sand_temple_skeldritch", "Sand Temple: Skeldritch Boss Reward", "Sand Temple", "boss", 76, 0, hooks::ItemId::LokomoSword, 1, 11, true, "rail_map_sand && sand_wand && bow_of_light && progressive_sword"},
            {"st_forest_temple_key", "Forest Temple: Small Key", "Forest Temple", "key", 65, 3, hooks::ItemId::SmallKey, 0, 21, false, "rail_map_forest && progressive_sword"},
            {"st_snow_temple_key", "Snow Temple: Small Key", "Snow Temple", "key", 66, 3, hooks::ItemId::SmallKey, 0, 26, false, "rail_map_snow && boomerang"},
            {"st_aboda_chest_1", "Aboda Village: Tree Chest", "Aboda Village", "chest", 40, 1, hooks::ItemId::RupeeRed, 0, 51, false, "true"},
        };
        return w;
    }

    // Default: Phantom Hourglass built-in core world.
    w.game = hooks::GameId::PhantomHourglass;
    w.goal_rule = "progressive_sword && phantom_hourglass && sea_chart_sw && sea_chart_nw && sea_chart_se && "
                  "sea_chart_ne && crimsonine && azurine && aquanine && bow && grappling_hook && hammer";
    w.items = {
        {hooks::ItemId::ProgressiveSword, "progressive_sword", "Oshus's Sword", "progression", 1},
        {hooks::ItemId::PhantomHourglass, "phantom_hourglass", "Phantom Hourglass", "progression", 1},
        {hooks::ItemId::Boomerang, "boomerang", "Boomerang", "progression", 1},
        {hooks::ItemId::Shovel, "shovel", "Shovel", "progression", 1},
        {hooks::ItemId::Bombs, "bombs", "Bombs", "progression", 1},
        {hooks::ItemId::Bow, "bow", "Bow", "progression", 1},
        {hooks::ItemId::GrapplingHook, "grappling_hook", "Grappling Hook", "progression", 1},
        {hooks::ItemId::Hammer, "hammer", "Hammer", "progression", 1},
        {hooks::ItemId::Bombchus, "bombchus", "Bombchus", "progression", 1},
        {hooks::ItemId::Cannon, "cannon", "Cannon", "progression", 1},
        {hooks::ItemId::SunKey, "sun_key", "Sun Key", "progression", 1},
        {hooks::ItemId::KingsKey, "kings_key", "King's Key", "progression", 1},
        {hooks::ItemId::Crimsonine, "crimsonine", "Crimsonine", "progression", 1},
        {hooks::ItemId::Azurine, "azurine", "Azurine", "progression", 1},
        {hooks::ItemId::Aquanine, "aquanine", "Aquanine", "progression", 1},
        {hooks::ItemId::SeaChartSW, "sea_chart_sw", "SW Sea Chart", "chart", 1},
        {hooks::ItemId::SeaChartNW, "sea_chart_nw", "NW Sea Chart", "chart", 1},
        {hooks::ItemId::SeaChartSE, "sea_chart_se", "SE Sea Chart", "chart", 1},
        {hooks::ItemId::SeaChartNE, "sea_chart_ne", "NE Sea Chart", "chart", 1},
        {hooks::ItemId::SmallKey, "small_key", "Small Key", "key", 2},
        {hooks::ItemId::HeartContainer, "heart_container", "Heart Container", "upgrade", 2},
        {hooks::ItemId::RupeeRed, "rupee_red", "Red Rupee (20)", "filler", 2},
    };
    w.locations = {
        {"ph_mercay_oshus_sword", "Mercay: Oshus's Sword Chest", "Mercay Island", "chest", 11, 0, hooks::ItemId::ProgressiveSword, 1, 0, true, "true"},
        {"ph_mercay_oshus_hourglass", "Mercay: Phantom Hourglass Gift", "Mercay Island", "npc", 37, 0, hooks::ItemId::PhantomHourglass, 1, 9, true, "true"},
        {"ph_mercay_shop_shield", "Mercay: Island Shop Chest", "Mercay Island", "shop", 11, 1, hooks::ItemId::RupeeRed, 1, 1, true, "true"},
        {"ph_mercay_freedle_chest", "Mercay: Shipyard Chest", "Mercay Island", "chest", 11, 2, hooks::ItemId::RupeeRed, 0, 10, false, "true"},
        {"ph_totok_sw_chart", "TotOK: SW Sea Chart", "Temple of the Ocean King", "chart", 37, 1, hooks::ItemId::SeaChartSW, 1, 20, true, "progressive_sword"},
        {"ph_totok_nw_chart", "TotOK: NW Sea Chart", "Temple of the Ocean King", "chart", 37, 4, hooks::ItemId::SeaChartNW, 1, 21, true, "phantom_hourglass && bombs"},
        {"ph_totok_se_chart", "TotOK: SE Sea Chart", "Temple of the Ocean King", "chart", 37, 6, hooks::ItemId::SeaChartSE, 1, 22, true, "phantom_hourglass && bow && grappling_hook"},
        {"ph_totok_ne_chart", "TotOK: NE Sea Chart", "Temple of the Ocean King", "chart", 37, 9, hooks::ItemId::SeaChartNE, 1, 23, true, "phantom_hourglass && sea_chart_se && hammer"},
        {"ph_tof_boomerang_chest", "Temple of Fire: Boomerang Chest", "Temple of Fire", "chest", 28, 2, hooks::ItemId::Boomerang, 1, 2, true, "sea_chart_sw && progressive_sword"},
        {"ph_tof_blaaz_heart", "Temple of Fire: Blaaz Boss Reward", "Temple of Fire", "boss", 43, 0, hooks::ItemId::HeartContainer, 0, 32, false, "sea_chart_sw && progressive_sword && boomerang"},
        {"ph_cannon_eddo_cannon", "Cannon Island: Eddo's Cannon", "Cannon Island", "shop", 12, 0, hooks::ItemId::Cannon, 1, 10, true, "sea_chart_sw"},
        {"ph_molida_shovel_cave", "Molida Island: Shovel Cave Chest", "Molida Island", "chest", 15, 1, hooks::ItemId::Shovel, 1, 3, true, "sea_chart_sw && cannon"},
        {"ph_molida_sun_key", "Molida Island: Romanos's Sun Key", "Molida Island", "npc", 15, 2, hooks::ItemId::SunKey, 1, 13, true, "sea_chart_sw && shovel"},
        {"ph_tow_bombs_chest", "Temple of Wind: Bombs Chest", "Temple of Wind", "chest", 29, 1, hooks::ItemId::Bombs, 1, 4, true, "sea_chart_nw && shovel"},
        {"ph_tow_cyclok_heart", "Temple of Wind: Cyclok Boss Reward", "Temple of Wind", "boss", 42, 0, hooks::ItemId::HeartContainer, 0, 42, false, "sea_chart_nw && bombs"},
        {"ph_toc_bow_chest", "Temple of Courage: Bow Chest", "Temple of Courage", "chest", 30, 2, hooks::ItemId::Bow, 1, 5, true, "sea_chart_sw && sun_key && progressive_sword"},
        {"ph_goron_chu_chest", "Goron Temple: Bombchus Chest", "Goron Temple", "chest", 32, 2, hooks::ItemId::Bombchus, 1, 8, true, "sea_chart_se && shovel && bombs"},
        {"ph_goron_crimsonine", "Goron Temple: Dongorongo Crimsonine", "Goron Temple", "boss", 46, 0, hooks::ItemId::Crimsonine, 1, 16, true, "sea_chart_se && bombchus && progressive_sword"},
        {"ph_frost_hook_chest", "Temple of Ice: Grappling Hook Chest", "Temple of Ice", "chest", 31, 2, hooks::ItemId::GrapplingHook, 1, 6, true, "sea_chart_se && bow"},
        {"ph_frost_azurine", "Temple of Ice: Gleeok Azurine", "Temple of Ice", "boss", 45, 0, hooks::ItemId::Azurine, 1, 17, true, "sea_chart_se && grappling_hook && progressive_sword"},
        {"ph_dead_kings_key", "Isle of the Dead: King's Key", "Isle of the Dead", "npc", 23, 1, hooks::ItemId::KingsKey, 1, 15, true, "sea_chart_ne && shovel && grappling_hook"},
        {"ph_mutoh_hammer_chest", "Mutoh's Temple: Hammer Chest", "Mutoh's Temple", "chest", 33, 2, hooks::ItemId::Hammer, 1, 7, true, "sea_chart_ne && kings_key && bow"},
        {"ph_mutoh_aquanine", "Mutoh's Temple: Eox Aquanine", "Mutoh's Temple", "boss", 47, 0, hooks::ItemId::Aquanine, 1, 18, true, "sea_chart_ne && kings_key && hammer && progressive_sword"},
        {"ph_totok_b1_chest", "TotOK: B1 Small Key", "Temple of the Ocean King", "key", 37, 2, hooks::ItemId::SmallKey, 0, 20, false, "phantom_hourglass"},
        {"ph_tof_small_key", "Temple of Fire: Small Key", "Temple of Fire", "key", 28, 3, hooks::ItemId::SmallKey, 0, 31, false, "sea_chart_sw && progressive_sword"},
    };
    return w;
}

bool evaluate_logic(const std::string& expr, const std::unordered_map<std::string, int>& owned_counts) {
    LogicEvaluator eval(expr, owned_counts);
    return eval.eval();
}

}  // namespace ntr::remaster::rando
