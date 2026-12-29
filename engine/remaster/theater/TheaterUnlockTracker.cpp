#include "TheaterUnlockTracker.h"

#include <cctype>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace ntr::remaster::theater {

namespace fs = std::filesystem;

namespace {

std::string json_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x", static_cast<unsigned>(c));
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    return out;
}

class StrictUnlockJsonParser {
public:
    explicit StrictUnlockJsonParser(const std::string& src) : src_(src) {}

    bool parse(bool& unlock_all_out, std::set<std::string>& ids_out, std::string* err) {
        skip_ws();
        if (!consume('{')) {
            if (err) *err = "theater_unlocks.json root must be a JSON object";
            return false;
        }
        bool seen_unlock_all = false;
        bool seen_unlocked = false;
        skip_ws();
        if (!consume('}')) {
            for (;;) {
                skip_ws();
                std::string key;
                if (!parse_string(key, err)) return false;
                skip_ws();
                if (!consume(':')) {
                    if (err) *err = "expected ':' after key '" + key + "'";
                    return false;
                }
                skip_ws();
                if (key == "unlock_all") {
                    if (!parse_bool(unlock_all_out, err)) return false;
                    seen_unlock_all = true;
                } else if (key == "unlocked") {
                    if (!parse_string_array(ids_out, err)) return false;
                    seen_unlocked = true;
                } else {
                    if (!skip_value(err)) return false;
                }
                skip_ws();
                if (consume('}')) break;
                if (!consume(',')) {
                    if (err) *err = "expected ',' or '}' in theater_unlocks.json object";
                    return false;
                }
            }
        }
        skip_ws();
        if (pos_ != src_.size()) {
            if (err) *err = "unexpected trailing characters in theater_unlocks.json";
            return false;
        }
        if (!seen_unlock_all && !seen_unlocked) {
            if (err) *err = "theater_unlocks.json missing expected keys ('unlock_all' or 'unlocked')";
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

    bool parse_bool(bool& out, std::string* err) {
        if (src_.compare(pos_, 4, "true") == 0) {
            pos_ += 4;
            out = true;
            return true;
        }
        if (src_.compare(pos_, 5, "false") == 0) {
            pos_ += 5;
            out = false;
            return true;
        }
        if (err) *err = "expected boolean value";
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
                    if (err) *err = "unterminated escape in string";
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
                    default:
                        if (err) *err = "invalid escape character";
                        return false;
                }
            } else {
                out.push_back(c);
            }
        }
        if (err) *err = "unterminated string";
        return false;
    }

    bool parse_string_array(std::set<std::string>& out, std::string* err) {
        if (!consume('[')) {
            if (err) *err = "expected '[' for 'unlocked' array";
            return false;
        }
        skip_ws();
        if (consume(']')) return true;
        for (;;) {
            skip_ws();
            std::string item;
            if (!parse_string(item, err)) return false;
            if (!item.empty()) out.insert(std::move(item));
            skip_ws();
            if (consume(']')) return true;
            if (!consume(',')) {
                if (err) *err = "expected ',' or ']' in 'unlocked' array";
                return false;
            }
        }
    }

    bool skip_value(std::string* err) {
        skip_ws();
        if (pos_ >= src_.size()) {
            if (err) *err = "unexpected end of JSON";
            return false;
        }
        const char c = src_[pos_];
        if (c == '"') {
            std::string dummy;
            return parse_string(dummy, err);
        }
        if (c == 't' || c == 'f') {
            bool b = false;
            return parse_bool(b, err);
        }
        if (c == 'n' && src_.compare(pos_, 4, "null") == 0) {
            pos_ += 4;
            return true;
        }
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
            while (pos_ < src_.size() &&
                   (std::isdigit(static_cast<unsigned char>(src_[pos_])) ||
                    src_[pos_] == '-' || src_[pos_] == '+' || src_[pos_] == '.' ||
                    src_[pos_] == 'e' || src_[pos_] == 'E')) {
                pos_++;
            }
            return true;
        }
        if (c == '[') {
            pos_++;
            skip_ws();
            if (consume(']')) return true;
            for (;;) {
                if (!skip_value(err)) return false;
                skip_ws();
                if (consume(']')) return true;
                if (!consume(',')) {
                    if (err) *err = "malformed array";
                    return false;
                }
            }
        }
        if (c == '{') {
            pos_++;
            skip_ws();
            if (consume('}')) return true;
            for (;;) {
                skip_ws();
                std::string k;
                if (!parse_string(k, err)) return false;
                skip_ws();
                if (!consume(':')) {
                    if (err) *err = "malformed object";
                    return false;
                }
                if (!skip_value(err)) return false;
                skip_ws();
                if (consume('}')) return true;
                if (!consume(',')) {
                    if (err) *err = "malformed object";
                    return false;
                }
            }
        }
        if (err) *err = "invalid JSON value";
        return false;
    }

    const std::string& src_;
    size_t pos_ = 0;
};

}  // namespace

bool TheaterUnlockTracker::is_unlocked(const std::string& cutscene_id) const {
    return unlock_all_ || unlocked_ids_.count(cutscene_id) > 0;
}

bool TheaterUnlockTracker::unlock(const std::string& cutscene_id) {
    if (cutscene_id.empty()) return false;
    return unlocked_ids_.insert(cutscene_id).second;
}

std::string TheaterUnlockTracker::display_title(const CutsceneEntry& entry) const {
    if (is_unlocked(entry.id)) {
        return entry.title;
    }
    if (entry.spoiler_tier >= 2) {
        return "??? (" + entry.chapter + ")";
    }
    return "Locked Scene (" + entry.chapter + ")";
}

bool TheaterUnlockTracker::observe(const hooks::CutsceneProbe& probe,
                                   const CutsceneManifest& manifest,
                                   const hooks::IGameStateAdapter& adapter) {
    if (probe.course_id == last_course_id_ &&
        probe.cutscene_id == last_cutscene_id_ &&
        probe.in_cutscene == last_in_cutscene_) {
        return false;
    }
    last_course_id_ = probe.course_id;
    last_cutscene_id_ = probe.cutscene_id;
    last_in_cutscene_ = probe.in_cutscene;

    bool newly_unlocked = false;
    for (const auto& entry : manifest.cutscenes) {
        if (unlocked_ids_.count(entry.id) > 0) continue;
        // Prefer exact flag match or exact (course + cutscene_id) match; only fall back to
        // course-only match when an entry has no unlock_flag (avoids unlocking unrelated scenes
        // sharing the same island/dungeon course).
        const bool flag_match = (entry.unlock_flag != 0 && adapter.ReadFlag(entry.unlock_flag));
        const bool exact_scene_match =
            probe.in_cutscene && entry.warp_request.course_id == probe.course_id &&
            (entry.unlock_flag == 0 || probe.cutscene_id == entry.unlock_flag);
        if (flag_match || exact_scene_match) {
            unlocked_ids_.insert(entry.id);
            newly_unlocked = true;
        }
    }
    return newly_unlocked;
}

void TheaterUnlockTracker::reset_observer_cache() {
    last_course_id_ = -9999;
    last_cutscene_id_ = 0xFFFFFFFFu;
    last_in_cutscene_ = false;
}

std::string TheaterUnlockTracker::to_json() const {
    std::ostringstream out;
    out << "{\n"
        << "  \"unlock_all\": " << (unlock_all_ ? "true" : "false") << ",\n"
        << "  \"unlocked\": [";
    bool first = true;
    for (const auto& id : unlocked_ids_) {
        if (!first) out << ", ";
        first = false;
        out << "\"" << json_escape(id) << "\"";
    }
    out << "]\n}\n";
    return out.str();
}

bool TheaterUnlockTracker::from_json(const std::string& json_text, std::string* error) {
    bool next_unlock_all = false;
    std::set<std::string> next_ids;
    StrictUnlockJsonParser parser(json_text);
    if (!parser.parse(next_unlock_all, next_ids, error)) {
        return false;
    }
    unlock_all_ = next_unlock_all;
    unlocked_ids_ = std::move(next_ids);
    return true;
}

bool TheaterUnlockTracker::load_file(const fs::path& path, std::string* error) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        if (error) *error = "failed to open unlock file: " + path.generic_string();
        return false;
    }
    std::stringstream ss;
    ss << in.rdbuf();
    return from_json(ss.str(), error);
}

bool TheaterUnlockTracker::save_file(const fs::path& path, std::string* error) const {
    std::error_code ec;
    const fs::path parent = path.parent_path();
    if (!parent.empty()) fs::create_directories(parent, ec);

    fs::path tmp = path;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) {
            if (error) *error = "failed to write unlock file: " + tmp.generic_string();
            return false;
        }
        out << to_json();
        out.flush();
        if (!out) {
            if (error) *error = "failed to flush unlock file: " + tmp.generic_string();
            return false;
        }
    }
    fs::rename(tmp, path, ec);
    if (ec) {
        fs::remove(path, ec);
        ec.clear();
        fs::rename(tmp, path, ec);
        if (ec) {
            if (error) *error = "failed to commit unlock file: " + ec.message();
            return false;
        }
    }
    return true;
}

}  // namespace ntr::remaster::theater
