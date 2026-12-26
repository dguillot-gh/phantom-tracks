#include "CutsceneManifest.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

namespace ntr::remaster::theater {

namespace {

// Minimal recursive-descent JSON value/parser with zero external dependencies.
struct JsonVal {
    enum class Kind { Null, Bool, Number, String, Array, Object };
    Kind kind = Kind::Null;
    bool b = false;
    double n = 0.0;
    std::string s;
    std::vector<JsonVal> arr;
    std::map<std::string, JsonVal> obj;

    const JsonVal* get(const char* key) const {
        if (kind != Kind::Object) return nullptr;
        auto it = obj.find(key);
        return it == obj.end() ? nullptr : &it->second;
    }
};

class JsonParser {
public:
    explicit JsonParser(const std::string& src) : src_(src) {}

    bool parse(JsonVal& out, std::string* err) {
        skip_ws();
        if (!parse_value(out, err)) return false;
        skip_ws();
        if (pos_ != src_.size()) {
            if (err) *err = "unexpected trailing characters at offset " + std::to_string(pos_);
            return false;
        }
        return true;
    }

private:
    void skip_ws() {
        while (pos_ < src_.size() && std::isspace(static_cast<unsigned char>(src_[pos_]))) pos_++;
    }

    bool consume(char c) {
        if (pos_ < src_.size() && src_[pos_] == c) {
            pos_++;
            return true;
        }
        return false;
    }

    bool parse_value(JsonVal& out, std::string* err) {
        skip_ws();
        if (pos_ >= src_.size()) {
            if (err) *err = "unexpected end of JSON";
            return false;
        }
        const char ch = src_[pos_];
        if (ch == '{') return parse_object(out, err);
        if (ch == '[') return parse_array(out, err);
        if (ch == '"') {
            out.kind = JsonVal::Kind::String;
            return parse_string(out.s, err);
        }
        if (ch == 't' && src_.compare(pos_, 4, "true") == 0) {
            pos_ += 4;
            out.kind = JsonVal::Kind::Bool;
            out.b = true;
            return true;
        }
        if (ch == 'f' && src_.compare(pos_, 5, "false") == 0) {
            pos_ += 5;
            out.kind = JsonVal::Kind::Bool;
            out.b = false;
            return true;
        }
        if (ch == 'n' && src_.compare(pos_, 4, "null") == 0) {
            pos_ += 4;
            out.kind = JsonVal::Kind::Null;
            return true;
        }
        if (ch == '-' || std::isdigit(static_cast<unsigned char>(ch))) {
            return parse_number(out, err);
        }
        if (err) *err = std::string("unexpected token '") + ch + "' at offset " + std::to_string(pos_);
        return false;
    }

    bool parse_string(std::string& out, std::string* err) {
        if (!consume('"')) {
            if (err) *err = "expected '\"'";
            return false;
        }
        out.clear();
        while (pos_ < src_.size()) {
            const char c = src_[pos_++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos_ >= src_.size()) {
                    if (err) *err = "unterminated escape sequence";
                    return false;
                }
                const char e = src_[pos_++];
                switch (e) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        if (pos_ + 4 > src_.size()) {
                            if (err) *err = "truncated \\u escape";
                            return false;
                        }
                        unsigned cp = 0;
                        for (int i = 0; i < 4; i++) {
                            const char h = src_[pos_++];
                            cp <<= 4;
                            if (h >= '0' && h <= '9') cp |= static_cast<unsigned>(h - '0');
                            else if (h >= 'a' && h <= 'f') cp |= static_cast<unsigned>(h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') cp |= static_cast<unsigned>(h - 'A' + 10);
                            else {
                                if (err) *err = "invalid hex digit in \\u escape";
                                return false;
                            }
                        }
                        if (cp < 0x80) {
                            out.push_back(static_cast<char>(cp));
                        } else if (cp < 0x800) {
                            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
                            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                        } else {
                            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
                            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
                        }
                        break;
                    }
                    default: out.push_back(e); break;
                }
            } else {
                out.push_back(c);
            }
        }
        if (err) *err = "unterminated string";
        return false;
    }

    bool parse_number(JsonVal& out, std::string* err) {
        const char* start = src_.c_str() + pos_;
        char* end = nullptr;
        out.n = std::strtod(start, &end);
        if (end == start) {
            if (err) *err = "invalid number at offset " + std::to_string(pos_);
            return false;
        }
        pos_ = static_cast<size_t>(end - src_.c_str());
        out.kind = JsonVal::Kind::Number;
        return true;
    }

    bool parse_array(JsonVal& out, std::string* err) {
        consume('[');
        out.kind = JsonVal::Kind::Array;
        skip_ws();
        if (consume(']')) return true;
        for (;;) {
            JsonVal elem;
            if (!parse_value(elem, err)) return false;
            out.arr.push_back(std::move(elem));
            skip_ws();
            if (consume(']')) return true;
            if (!consume(',')) {
                if (err) *err = "expected ',' or ']' in array";
                return false;
            }
        }
    }

    bool parse_object(JsonVal& out, std::string* err) {
        consume('{');
        out.kind = JsonVal::Kind::Object;
        skip_ws();
        if (consume('}')) return true;
        for (;;) {
            skip_ws();
            std::string key;
            if (!parse_string(key, err)) return false;
            skip_ws();
            if (!consume(':')) {
                if (err) *err = "expected ':' after object key";
                return false;
            }
            JsonVal val;
            if (!parse_value(val, err)) return false;
            out.obj[std::move(key)] = std::move(val);
            skip_ws();
            if (consume('}')) return true;
            if (!consume(',')) {
                if (err) *err = "expected ',' or '}' in object";
                return false;
            }
        }
    }

    const std::string& src_;
    size_t pos_ = 0;
};

bool parse_game_id(const std::string& s, hooks::GameId& out) {
    if (s == "ph") {
        out = hooks::GameId::PhantomHourglass;
        return true;
    }
    if (s == "st") {
        out = hooks::GameId::SpiritTracks;
        return true;
    }
    return false;
}

bool parse_playback_mode(const std::string& s, PlaybackMode& out) {
    if (s == "NATIVE_WARP_FLAG") {
        out = PlaybackMode::NativeWarpFlag;
        return true;
    }
    if (s == "SANDBOX_SNAPSHOT") {
        out = PlaybackMode::SandboxSnapshot;
        return true;
    }
    return false;
}

bool parse_end_type(const std::string& s, EndConditionType& out) {
    if (s == "CUTSCENE_FLAG_CLEAR") {
        out = EndConditionType::CutsceneFlagClear;
        return true;
    }
    if (s == "PLAYER_CONTROL") {
        out = EndConditionType::PlayerControl;
        return true;
    }
    if (s == "SCENE_TRANSITION") {
        out = EndConditionType::SceneTransition;
        return true;
    }
    return false;
}

}  // namespace

const char* playback_mode_name(PlaybackMode mode) {
    return mode == PlaybackMode::NativeWarpFlag ? "NATIVE_WARP_FLAG" : "SANDBOX_SNAPSHOT";
}

const char* end_condition_type_name(EndConditionType type) {
    switch (type) {
        case EndConditionType::CutsceneFlagClear: return "CUTSCENE_FLAG_CLEAR";
        case EndConditionType::PlayerControl: return "PLAYER_CONTROL";
        case EndConditionType::SceneTransition: return "SCENE_TRANSITION";
    }
    return "PLAYER_CONTROL";
}

const CutsceneEntry* CutsceneManifest::find_by_id(const std::string& id) const {
    for (const auto& entry : cutscenes) {
        if (entry.id == id) return &entry;
    }
    return nullptr;
}

std::vector<std::string> CutsceneManifest::chapters() const {
    std::vector<std::string> result;
    for (const auto& entry : cutscenes) {
        if (std::find(result.begin(), result.end(), entry.chapter) == result.end()) {
            result.push_back(entry.chapter);
        }
    }
    return result;
}

std::vector<const CutsceneEntry*> CutsceneManifest::entries_in_chapter(const std::string& chapter) const {
    std::vector<const CutsceneEntry*> result;
    for (const auto& entry : cutscenes) {
        if (entry.chapter == chapter) result.push_back(&entry);
    }
    return result;
}

bool load_cutscene_manifest_json(const std::string& json_text,
                                 CutsceneManifest& out,
                                 std::string* error) {
    JsonVal root;
    JsonParser parser(json_text);
    if (!parser.parse(root, error)) return false;
    if (root.kind != JsonVal::Kind::Object) {
        if (error) *error = "manifest root must be an object";
        return false;
    }

    CutsceneManifest m;
    if (const auto* sv = root.get("schema_version"); sv && sv->kind == JsonVal::Kind::Number) {
        m.schema_version = static_cast<int>(sv->n);
    }
    const auto* game_v = root.get("game");
    if (!game_v || game_v->kind != JsonVal::Kind::String || !parse_game_id(game_v->s, m.game)) {
        if (error) *error = "manifest 'game' must be 'ph' or 'st'";
        return false;
    }
    const auto* list_v = root.get("cutscenes");
    if (!list_v || list_v->kind != JsonVal::Kind::Array) {
        if (error) *error = "manifest 'cutscenes' must be an array";
        return false;
    }

    for (const auto& item : list_v->arr) {
        if (item.kind != JsonVal::Kind::Object) {
            if (error) *error = "cutscene entry must be an object";
            return false;
        }
        CutsceneEntry e;
        if (const auto* v = item.get("id"); v && v->kind == JsonVal::Kind::String) e.id = v->s;
        if (const auto* v = item.get("game"); v && v->kind == JsonVal::Kind::String) {
            if (!parse_game_id(v->s, e.game)) {
                if (error) *error = "invalid game id in entry '" + e.id + "'";
                return false;
            }
        } else {
            e.game = m.game;
        }
        if (const auto* v = item.get("title"); v && v->kind == JsonVal::Kind::String) e.title = v->s;
        if (const auto* v = item.get("chapter"); v && v->kind == JsonVal::Kind::String) e.chapter = v->s;
        if (const auto* v = item.get("spoiler_tier"); v && v->kind == JsonVal::Kind::Number) {
            e.spoiler_tier = static_cast<int>(v->n);
        }
        if (const auto* v = item.get("unlock_flag"); v && v->kind == JsonVal::Kind::Number) {
            e.unlock_flag = static_cast<uint32_t>(v->n);
        }
        if (const auto* v = item.get("playback_mode"); v && v->kind == JsonVal::Kind::String) {
            if (!parse_playback_mode(v->s, e.playback_mode)) {
                if (error) *error = "invalid playback_mode in entry '" + e.id + "'";
                return false;
            }
        }
        if (const auto* v = item.get("snapshot_file"); v && v->kind == JsonVal::Kind::String) {
            e.snapshot_file = v->s;
        }
        if (const auto* wr = item.get("warp_request"); wr && wr->kind == JsonVal::Kind::Object) {
            if (const auto* v = wr->get("course_id"); v && v->kind == JsonVal::Kind::Number)
                e.warp_request.course_id = static_cast<int32_t>(v->n);
            if (const auto* v = wr->get("map_id"); v && v->kind == JsonVal::Kind::Number)
                e.warp_request.map_id = static_cast<int32_t>(v->n);
            if (const auto* v = wr->get("entrance_id"); v && v->kind == JsonVal::Kind::Number)
                e.warp_request.entrance_id = static_cast<int32_t>(v->n);
            if (const auto* v = wr->get("fade_mode"); v && v->kind == JsonVal::Kind::Number)
                e.warp_request.fade_mode = static_cast<uint32_t>(v->n);
        }
        if (const auto* rf = item.get("required_flags"); rf && rf->kind == JsonVal::Kind::Array) {
            for (const auto& f : rf->arr) {
                if (f.kind != JsonVal::Kind::Object) continue;
                hooks::FlagPatch fp;
                if (const auto* v = f.get("flag_id"); v && v->kind == JsonVal::Kind::Number)
                    fp.flag_id = static_cast<uint32_t>(v->n);
                if (const auto* v = f.get("value"); v && v->kind == JsonVal::Kind::Bool)
                    fp.value = v->b;
                e.required_flags.push_back(fp);
            }
        }
        if (const auto* ec = item.get("end_condition"); ec && ec->kind == JsonVal::Kind::Object) {
            if (const auto* v = ec->get("type"); v && v->kind == JsonVal::Kind::String) {
                if (!parse_end_type(v->s, e.end_condition.type)) {
                    if (error) *error = "invalid end_condition.type in entry '" + e.id + "'";
                    return false;
                }
            }
            if (const auto* v = ec->get("flag_id"); v && v->kind == JsonVal::Kind::Number)
                e.end_condition.flag_id = static_cast<uint32_t>(v->n);
            if (const auto* v = ec->get("target_course_id"); v && v->kind == JsonVal::Kind::Number)
                e.end_condition.target_course_id = static_cast<int32_t>(v->n);
        }
        if (const auto* ds = item.get("dialogue_script"); ds && ds->kind == JsonVal::Kind::Object) {
            if (const auto* ch = ds->get("choices"); ch && ch->kind == JsonVal::Kind::Array) {
                for (const auto& c : ch->arr) {
                    if (c.kind == JsonVal::Kind::Number) {
                        e.dialogue_script.choices.push_back(static_cast<int32_t>(c.n));
                    }
                }
            }
        }
        m.cutscenes.push_back(std::move(e));
    }

    out = std::move(m);
    return true;
}

bool load_cutscene_manifest_file(const std::filesystem::path& path,
                                 CutsceneManifest& out,
                                 std::string* error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        if (error) *error = "failed to open manifest file: " + path.generic_string();
        return false;
    }
    std::stringstream ss;
    ss << in.rdbuf();
    return load_cutscene_manifest_json(ss.str(), out, error);
}

bool validate_cutscene_manifest(const CutsceneManifest& manifest,
                                std::vector<std::string>& errors) {
    errors.clear();
    if (manifest.schema_version <= 0) {
        errors.push_back("schema_version must be positive");
    }
    std::set<std::string> seen_ids;
    for (const auto& e : manifest.cutscenes) {
        if (e.id.empty()) {
            errors.push_back("cutscene entry has empty id");
        } else if (!seen_ids.insert(e.id).second) {
            errors.push_back("duplicate cutscene id: " + e.id);
        }
        if (e.game != manifest.game) {
            errors.push_back("entry '" + e.id + "' game does not match manifest game");
        }
        if (e.title.empty()) {
            errors.push_back("entry '" + e.id + "' has empty title");
        }
        if (e.chapter.empty()) {
            errors.push_back("entry '" + e.id + "' has empty chapter");
        }
        if (e.spoiler_tier < 0 || e.spoiler_tier > 3) {
            errors.push_back("entry '" + e.id + "' spoiler_tier out of range [0..3]");
        }
        if (e.warp_request.course_id < 0) {
            errors.push_back("entry '" + e.id + "' warp_request.course_id must be >= 0");
        }
        for (int32_t choice : e.dialogue_script.choices) {
            if (choice < 0) {
                errors.push_back("entry '" + e.id + "' dialogue_script contains negative choice index");
            }
        }
        if (e.end_condition.type == EndConditionType::CutsceneFlagClear &&
            e.end_condition.flag_id == 0) {
            errors.push_back("entry '" + e.id + "' CUTSCENE_FLAG_CLEAR requires flag_id > 0");
        }
        if (e.end_condition.type == EndConditionType::SceneTransition) {
            if (e.end_condition.target_course_id < 0) {
                errors.push_back("entry '" + e.id + "' SCENE_TRANSITION requires target_course_id >= 0");
            } else if (e.end_condition.target_course_id == e.warp_request.course_id) {
                errors.push_back("entry '" + e.id +
                                 "' SCENE_TRANSITION target_course_id must differ from warp_request.course_id");
            }
        }
    }
    return errors.empty();
}

}  // namespace ntr::remaster::theater
