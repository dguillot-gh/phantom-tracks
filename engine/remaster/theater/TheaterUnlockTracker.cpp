#include "TheaterUnlockTracker.h"

#include <cctype>
#include <fstream>
#include <sstream>

namespace ntr::remaster::theater {

namespace fs = std::filesystem;

namespace {

std::string json_escape(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (char c : s) {
        if (c == '\\' || c == '"') {
            out.push_back('\\');
            out.push_back(c);
        } else {
            out.push_back(c);
        }
    }
    return out;
}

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
    if (probe.course_id == last_course_id_ && probe.cutscene_id == last_cutscene_id_) {
        return false;
    }
    last_course_id_ = probe.course_id;
    last_cutscene_id_ = probe.cutscene_id;

    bool newly_unlocked = false;
    for (const auto& entry : manifest.cutscenes) {
        if (unlocked_ids_.count(entry.id) > 0) continue;
        const bool course_match = (probe.in_cutscene && entry.warp_request.course_id == probe.course_id);
        const bool flag_match = (entry.unlock_flag != 0 && adapter.ReadFlag(entry.unlock_flag));
        if (course_match || flag_match) {
            unlocked_ids_.insert(entry.id);
            newly_unlocked = true;
        }
    }
    return newly_unlocked;
}

void TheaterUnlockTracker::reset_observer_cache() {
    last_course_id_ = -9999;
    last_cutscene_id_ = 0xFFFFFFFFu;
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
    // Parse unlock_all boolean.
    bool next_unlock_all = false;
    if (const size_t pos = json_text.find("\"unlock_all\""); pos != std::string::npos) {
        const size_t colon = json_text.find(':', pos);
        if (colon != std::string::npos) {
            size_t v = colon + 1;
            while (v < json_text.size() && std::isspace(static_cast<unsigned char>(json_text[v]))) v++;
            if (json_text.compare(v, 4, "true") == 0) next_unlock_all = true;
        }
    }

    // Parse unlocked string array.
    std::set<std::string> next_ids;
    const size_t arr_key = json_text.find("\"unlocked\"");
    if (arr_key != std::string::npos) {
        const size_t open = json_text.find('[', arr_key);
        const size_t close = open == std::string::npos ? std::string::npos : json_text.find(']', open);
        if (open == std::string::npos || close == std::string::npos) {
            if (error) *error = "malformed 'unlocked' array in theater_unlocks.json";
            return false;
        }
        size_t i = open + 1;
        while (i < close) {
            if (json_text[i] == '"') {
                std::string id;
                i++;
                while (i < close && json_text[i] != '"') {
                    if (json_text[i] == '\\' && i + 1 < close) {
                        i++;
                    }
                    id.push_back(json_text[i++]);
                }
                if (!id.empty()) next_ids.insert(std::move(id));
            }
            i++;
        }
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
