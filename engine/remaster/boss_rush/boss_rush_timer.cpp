#include "boss_rush_timer.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <atomic>
#include <chrono>
#include <ctime>
#include <sstream>
#include <thread>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace ntr::remaster::boss_rush {

namespace {

std::string mode_key(BossRushMode mode) {
    switch (mode) {
        case BossRushMode::FullPhGauntlet: return "full_ph_gauntlet";
        case BossRushMode::FullStGauntlet: return "full_st_gauntlet";
        case BossRushMode::Practice: return "practice";
    }
    return "full_ph_gauntlet";
}

std::string preset_key(DifficultyPreset preset) {
    switch (preset) {
        case DifficultyPreset::Easy: return "easy";
        case DifficultyPreset::Normal: return "normal";
        case DifficultyPreset::Hard: return "hard";
        case DifficultyPreset::Marathon: return "marathon";
        case DifficultyPreset::Custom: return "custom";
    }
    return "normal";
}

std::string json_escape(const std::string& s) {
    std::string out = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') {
            out.push_back('\\');
            out.push_back(c);
        } else if (c == '\n') {
            out += "\\n";
        } else if (c == '\r') {
            out += "\\r";
        } else if (c == '\t') {
            out += "\\t";
        } else if (static_cast<unsigned char>(c) < 0x20) {
            out.push_back(' ');
        } else {
            out.push_back(c);
        }
    }
    out.push_back('"');
    return out;
}

bool parse_json_string(const std::string& s, size_t& pos, std::string& out) {
    while (pos < s.size() && std::isspace(static_cast<unsigned char>(s[pos]))) pos++;
    if (pos >= s.size() || s[pos] != '"') return false;
    pos++;
    out.clear();
    while (pos < s.size()) {
        const char c = s[pos++];
        if (c == '"') return true;
        if (c == '\\' && pos < s.size()) {
            const char e = s[pos++];
            switch (e) {
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                default: out.push_back(e); break;
            }
        } else {
            out.push_back(c);
        }
    }
    return false;
}

bool parse_json_u64(const std::string& s, size_t& pos, uint64_t& out) {
    while (pos < s.size() && std::isspace(static_cast<unsigned char>(s[pos]))) pos++;
    const char* start = s.c_str() + pos;
    char* end = nullptr;
    const unsigned long long val = std::strtoull(start, &end, 10);
    if (end == start) return false;
    pos = static_cast<size_t>(end - s.c_str());
    out = static_cast<uint64_t>(val);
    return true;
}

bool expect_char(const std::string& s, size_t& pos, char ch) {
    while (pos < s.size() && std::isspace(static_cast<unsigned char>(s[pos]))) pos++;
    if (pos < s.size() && s[pos] == ch) {
        pos++;
        return true;
    }
    return false;
}

bool parse_u64_map(const std::string& s, size_t& pos, std::unordered_map<std::string, uint64_t>& out) {
    if (!expect_char(s, pos, '{')) return false;
    out.clear();
    if (expect_char(s, pos, '}')) return true;
    while (true) {
        std::string k;
        uint64_t v = 0;
        if (!parse_json_string(s, pos, k)) return false;
        if (!expect_char(s, pos, ':')) return false;
        if (!parse_json_u64(s, pos, v)) return false;
        out[k] = v;
        if (expect_char(s, pos, '}')) return true;
        if (!expect_char(s, pos, ',')) return false;
    }
}

}  // namespace

std::string BossRushRecordStore::make_category_key(BossGame game, BossRushMode mode, DifficultyPreset preset,
                                                   const std::string& practice_boss_id, BossOrder order) {
    std::string key = std::string(boss_game_code(game)) + "|" + mode_key(mode) + "|" + preset_key(preset);
    if (mode == BossRushMode::Practice && !practice_boss_id.empty()) {
        key += "|" + practice_boss_id;
    } else if (order == BossOrder::Shuffled) {
        key += "|shuffled";
    }
    return key;
}

const CategoryRecord* BossRushRecordStore::find(const std::string& category_key) const {
    auto it = records_.find(category_key);
    return it == records_.end() ? nullptr : &it->second;
}

CategoryRecord& BossRushRecordStore::get_or_create(const std::string& category_key) {
    auto& rec = records_[category_key];
    rec.category_key = category_key;
    return rec;
}

bool BossRushRecordStore::commit_run(const std::string& category_key, uint64_t total_frames, int damage_qh,
                                     const std::vector<BossSplitResult>& splits, bool ranked) {
    if (!ranked) return false;
    CategoryRecord& rec = get_or_create(category_key);

    // Update best-ever segments regardless of overall PB.
    for (const auto& sp : splits) {
        auto it = rec.best_segments.find(sp.boss_id);
        if (it == rec.best_segments.end() || sp.segment_frames < it->second) {
            rec.best_segments[sp.boss_id] = sp.segment_frames;
        }
    }

    const bool is_new_pb = !rec.has_pb || total_frames < rec.pb_total_frames;
    if (is_new_pb) {
        rec.has_pb = true;
        rec.pb_total_frames = total_frames;
        rec.pb_damage_quarter_hearts = damage_qh;
        rec.pb_cumulative_splits.clear();
        for (const auto& sp : splits) {
            rec.pb_cumulative_splits[sp.boss_id] = sp.cumulative_frames;
        }
    }
    return is_new_pb;
}

namespace {

void write_category_map(std::ostream& f, const std::unordered_map<std::string, CategoryRecord>& map) {
    size_t cat_idx = 0;
    for (const auto& [key, rec] : map) {
        f << "    " << json_escape(key) << ": {\n";
        f << "      \"has_pb\": " << (rec.has_pb ? "true" : "false") << ",\n";
        f << "      \"pb_total_frames\": " << rec.pb_total_frames << ",\n";
        f << "      \"pb_damage_qh\": " << rec.pb_damage_quarter_hearts << ",\n";

        f << "      \"pb_splits\": {";
        size_t i = 0;
        for (const auto& [bid, fr] : rec.pb_cumulative_splits) {
            f << json_escape(bid) << ": " << fr;
            if (++i < rec.pb_cumulative_splits.size()) f << ", ";
        }
        f << "},\n";

        f << "      \"best_segments\": {";
        i = 0;
        for (const auto& [bid, fr] : rec.best_segments) {
            f << json_escape(bid) << ": " << fr;
            if (++i < rec.best_segments.size()) f << ", ";
        }
        f << "}\n";

        f << "    }";
        if (++cat_idx < map.size()) f << ",";
        f << "\n";
    }
}

bool parse_category_map(const std::string& s, size_t& pos,
                        std::unordered_map<std::string, CategoryRecord>& out,
                        std::string& error_out) {
    if (!expect_char(s, pos, '{')) {
        error_out = "expected object for categories";
        return false;
    }
    out.clear();
    if (expect_char(s, pos, '}')) return true;
    while (true) {
        std::string cat_key;
        if (!parse_json_string(s, pos, cat_key)) {
            error_out = "invalid category key";
            return false;
        }
        if (!expect_char(s, pos, ':') || !expect_char(s, pos, '{')) {
            error_out = "expected category object";
            return false;
        }
        CategoryRecord rec;
        rec.category_key = cat_key;
        if (!expect_char(s, pos, '}')) {
            while (true) {
                std::string field;
                if (!parse_json_string(s, pos, field) || !expect_char(s, pos, ':')) {
                    error_out = "invalid field in category";
                    return false;
                }
                if (field == "has_pb") {
                    while (pos < s.size() && std::isspace(static_cast<unsigned char>(s[pos]))) pos++;
                    if (s.compare(pos, 4, "true") == 0) {
                        rec.has_pb = true;
                        pos += 4;
                    } else if (s.compare(pos, 5, "false") == 0) {
                        rec.has_pb = false;
                        pos += 5;
                    } else {
                        error_out = "invalid bool for has_pb";
                        return false;
                    }
                } else if (field == "pb_total_frames") {
                    if (!parse_json_u64(s, pos, rec.pb_total_frames)) return false;
                } else if (field == "pb_damage_qh") {
                    uint64_t dq = 0;
                    if (!parse_json_u64(s, pos, dq)) return false;
                    rec.pb_damage_quarter_hearts = static_cast<int>(dq);
                } else if (field == "pb_splits") {
                    if (!parse_u64_map(s, pos, rec.pb_cumulative_splits)) return false;
                } else if (field == "best_segments") {
                    if (!parse_u64_map(s, pos, rec.best_segments)) return false;
                } else {
                    error_out = "unknown field in category: " + field;
                    return false;
                }
                if (expect_char(s, pos, '}')) break;
                if (!expect_char(s, pos, ',')) return false;
            }
        }
        out[cat_key] = std::move(rec);
        if (expect_char(s, pos, '}')) break;
        if (!expect_char(s, pos, ',')) return false;
    }
    return true;
}

bool write_file_atomic(const std::filesystem::path& path, const std::string& content, std::string& error_out) {
    if (path.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
    }
    static std::atomic<uint64_t> tmp_seq{0};
    const uint64_t seq = tmp_seq.fetch_add(1, std::memory_order_relaxed);
    const std::filesystem::path tmp = path.string() + ".tmp." + std::to_string(seq);
    {
        std::ofstream f(tmp, std::ios::trunc | std::ios::binary);
        if (!f) {
            error_out = "failed to open temp file: " + tmp.string();
            return false;
        }
        f.write(content.data(), static_cast<std::streamsize>(content.size()));
        f.flush();
        if (!f.good()) {
            error_out = "failed to write temp file: " + tmp.string();
            std::error_code rm_ec;
            std::filesystem::remove(tmp, rm_ec);
            return false;
        }
    }
    // Never remove the old file before the new one is safely in place.
    // On Windows another process (e.g. antivirus/indexer) may briefly hold the target; retry a few times.
    constexpr int kMaxAttempts = 10;
    constexpr auto kRetryWait = std::chrono::milliseconds(15);
    std::string last_err;
    for (int attempt = 0; attempt < kMaxAttempts; ++attempt) {
#if defined(_WIN32)
        if (MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) != 0) {
            return true;
        }
        last_err = "win32 error " + std::to_string(GetLastError());
#else
        std::error_code ec;
        std::filesystem::rename(tmp, path, ec);
        if (!ec) {
            return true;
        }
        last_err = ec.message();
#endif
        if (attempt + 1 < kMaxAttempts) {
            std::this_thread::sleep_for(kRetryWait);
        }
    }
    std::error_code rm_ec;
    std::filesystem::remove(tmp, rm_ec);
    error_out = "failed to rename temp file to " + path.string() + ": " + last_err;
    return false;
}

}  // namespace

bool BossRushRecordStore::save_to_file(const std::filesystem::path& path, std::string& error_out) const {
    std::ostringstream f;
    f << "{\n  \"schema_version\": " << kCurrentSchemaVersion << ",\n  \"categories\": {\n";
    write_category_map(f, records_);
    f << "  }";
    if (!legacy_v1_records_.empty()) {
        f << ",\n  \"legacy_v1_categories\": {\n";
        write_category_map(f, legacy_v1_records_);
        f << "  }";
    }
    f << "\n}\n";
    return write_file_atomic(path, f.str(), error_out);
}

bool BossRushRecordStore::load_from_file(const std::filesystem::path& path, std::string& error_out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        error_out = "failed to open records file: " + path.string();
        return false;
    }
    std::ostringstream ss;
    ss << f.rdbuf();
    const std::string s = ss.str();

    size_t pos = 0;
    if (!expect_char(s, pos, '{')) {
        error_out = "invalid records JSON root";
        return false;
    }

    records_.clear();
    legacy_v1_records_.clear();
    loaded_schema_version_ = 1;
    std::unordered_map<std::string, CategoryRecord> parsed_categories;
    std::unordered_map<std::string, CategoryRecord> parsed_legacy;

    if (expect_char(s, pos, '}')) return true;

    while (true) {
        std::string top_key;
        if (!parse_json_string(s, pos, top_key)) {
            error_out = "invalid top-level key in records JSON";
            return false;
        }
        if (!expect_char(s, pos, ':')) {
            error_out = "expected ':' in records JSON";
            return false;
        }
        if (top_key == "schema_version") {
            uint64_t ver = 0;
            if (!parse_json_u64(s, pos, ver)) {
                error_out = "invalid schema_version in records JSON";
                return false;
            }
            loaded_schema_version_ = ver;
        } else if (top_key == "categories") {
            if (!parse_category_map(s, pos, parsed_categories, error_out)) return false;
        } else if (top_key == "legacy_v1_categories") {
            if (!parse_category_map(s, pos, parsed_legacy, error_out)) return false;
        } else {
            error_out = "unknown top-level key in records JSON: " + top_key;
            return false;
        }
        if (expect_char(s, pos, '}')) break;
        if (!expect_char(s, pos, ',')) return false;
    }

    if (loaded_schema_version_ < kCurrentSchemaVersion) {
        // Keep v1 records apart so they never count as v2 best times.
        legacy_v1_records_ = std::move(parsed_categories);
        records_.clear();
    } else {
        records_ = std::move(parsed_categories);
        legacy_v1_records_ = std::move(parsed_legacy);
    }
    return true;
}

std::string AttemptHistoryEntry::format_short_line() const {
    const uint64_t total_ms = BossRushTimer::frames_to_ms(total_frames);
    const uint64_t secs = (total_ms / 1000) % 60;
    const uint64_t mins = total_ms / 60000;
    char tbuf[32];
    std::snprintf(tbuf, sizeof tbuf, "%llu:%02llu",
                  static_cast<unsigned long long>(mins), static_cast<unsigned long long>(secs));
    const std::string boss_label = boss_reached_name.empty() ? boss_reached_id : boss_reached_name;
    const std::string progress =
        total_bosses > 0 ? ("(" + std::to_string(boss_reached_index) + " of " + std::to_string(total_bosses) + ")")
                         : "";
    if (result == "won") {
        if (mode == BossRushMode::Practice) {
            return "Won " + boss_label + ", " + tbuf;
        }
        return "Won " + progress + ", " + tbuf;
    }
    std::string verb = "Stopped at ";
    if (result == "died") verb = "Died at ";
    else if (result == "left") verb = "Left at ";
    if (mode == BossRushMode::Practice) {
        return verb + boss_label + ", " + tbuf;
    }
    return verb + boss_label + " " + progress + ", " + tbuf;
}

std::filesystem::path AttemptHistoryStore::history_path(const std::filesystem::path& data_dir, BossGame game) {
    return data_dir / ("boss_rush_history_" + std::string(boss_game_code(game)) + ".json");
}

std::string AttemptHistoryStore::current_utc_timestamp() {
    const std::time_t now = std::time(nullptr);
    std::tm tm_utc{};
#if defined(_WIN32)
    gmtime_s(&tm_utc, &now);
#else
    gmtime_r(&now, &tm_utc);
#endif
    char buf[32];
    std::snprintf(buf, sizeof buf, "%04d-%02d-%02dT%02d:%02d:%02dZ",
                  tm_utc.tm_year + 1900, tm_utc.tm_mon + 1, tm_utc.tm_mday,
                  tm_utc.tm_hour, tm_utc.tm_min, tm_utc.tm_sec);
    return buf;
}

namespace {

BossRushMode parse_mode_str(const std::string& v, BossGame game) {
    if (v == "practice") return BossRushMode::Practice;
    if (v == "full_st_gauntlet") return BossRushMode::FullStGauntlet;
    if (v == "full_ph_gauntlet") return BossRushMode::FullPhGauntlet;
    return game == BossGame::SpiritTracks ? BossRushMode::FullStGauntlet : BossRushMode::FullPhGauntlet;
}

DifficultyPreset parse_preset_str(const std::string& v) {
    if (v == "easy") return DifficultyPreset::Easy;
    if (v == "hard") return DifficultyPreset::Hard;
    if (v == "marathon") return DifficultyPreset::Marathon;
    if (v == "custom") return DifficultyPreset::Custom;
    return DifficultyPreset::Normal;
}

bool parse_history_entries(const std::string& s, std::vector<AttemptHistoryEntry>& out, std::string& error_out) {
    size_t pos = 0;
    if (!expect_char(s, pos, '{')) {
        error_out = "invalid history JSON root";
        return false;
    }
    out.clear();
    if (expect_char(s, pos, '}')) return true;
    while (true) {
        std::string top_key;
        if (!parse_json_string(s, pos, top_key) || !expect_char(s, pos, ':')) {
            error_out = "invalid top-level key in history JSON";
            return false;
        }
        if (top_key == "schema_version") {
            uint64_t ver = 0;
            if (!parse_json_u64(s, pos, ver)) {
                error_out = "invalid schema_version in history JSON";
                return false;
            }
        } else if (top_key == "attempts") {
            if (!expect_char(s, pos, '[')) {
                error_out = "expected array for attempts";
                return false;
            }
            if (!expect_char(s, pos, ']')) {
                while (true) {
                    if (!expect_char(s, pos, '{')) {
                        error_out = "expected attempt object";
                        return false;
                    }
                    AttemptHistoryEntry e;
                    std::string mode_str;
                    if (!expect_char(s, pos, '}')) {
                        while (true) {
                            std::string field;
                            if (!parse_json_string(s, pos, field) || !expect_char(s, pos, ':')) {
                                error_out = "invalid field in attempt";
                                return false;
                            }
                            if (field == "timestamp_utc") {
                                if (!parse_json_string(s, pos, e.timestamp_utc)) return false;
                            } else if (field == "game") {
                                std::string g;
                                if (!parse_json_string(s, pos, g)) return false;
                                e.game = (g == "st") ? BossGame::SpiritTracks : BossGame::PhantomHourglass;
                            } else if (field == "mode") {
                                if (!parse_json_string(s, pos, mode_str)) return false;
                            } else if (field == "difficulty") {
                                std::string d;
                                if (!parse_json_string(s, pos, d)) return false;
                                e.preset = parse_preset_str(d);
                            } else if (field == "starting_hearts") {
                                uint64_t v = 0;
                                if (!parse_json_u64(s, pos, v)) return false;
                                e.starting_hearts = int(v);
                            } else if (field == "order") {
                                std::string o;
                                if (!parse_json_string(s, pos, o)) return false;
                                e.order = (o == "shuffled") ? BossOrder::Shuffled : BossOrder::Canonical;
                            } else if (field == "boss_reached_index") {
                                uint64_t v = 0;
                                if (!parse_json_u64(s, pos, v)) return false;
                                e.boss_reached_index = int(v);
                            } else if (field == "total_bosses") {
                                uint64_t v = 0;
                                if (!parse_json_u64(s, pos, v)) return false;
                                e.total_bosses = int(v);
                            } else if (field == "boss_reached_id") {
                                if (!parse_json_string(s, pos, e.boss_reached_id)) return false;
                            } else if (field == "boss_reached_name") {
                                if (!parse_json_string(s, pos, e.boss_reached_name)) return false;
                            } else if (field == "result") {
                                if (!parse_json_string(s, pos, e.result)) return false;
                            } else if (field == "total_frames") {
                                if (!parse_json_u64(s, pos, e.total_frames)) return false;
                            } else if (field == "damage_taken_qh") {
                                uint64_t v = 0;
                                if (!parse_json_u64(s, pos, v)) return false;
                                e.damage_taken_qh = int(v);
                            } else if (field == "boss_splits") {
                                if (!expect_char(s, pos, '[')) return false;
                                if (!expect_char(s, pos, ']')) {
                                    while (true) {
                                        if (!expect_char(s, pos, '{')) return false;
                                        AttemptSplitEntry sp;
                                        if (!expect_char(s, pos, '}')) {
                                            while (true) {
                                                std::string sf;
                                                if (!parse_json_string(s, pos, sf) || !expect_char(s, pos, ':')) return false;
                                                if (sf == "boss_id") {
                                                    if (!parse_json_string(s, pos, sp.boss_id)) return false;
                                                } else if (sf == "frames") {
                                                    if (!parse_json_u64(s, pos, sp.segment_frames)) return false;
                                                } else if (sf == "damage_taken_qh") {
                                                    uint64_t dq = 0;
                                                    if (!parse_json_u64(s, pos, dq)) return false;
                                                    sp.damage_taken_qh = int(dq);
                                                } else {
                                                    return false;
                                                }
                                                if (expect_char(s, pos, '}')) break;
                                                if (!expect_char(s, pos, ',')) return false;
                                            }
                                        }
                                        e.boss_splits.push_back(std::move(sp));
                                        if (expect_char(s, pos, ']')) break;
                                        if (!expect_char(s, pos, ',')) return false;
                                    }
                                }
                            } else {
                                error_out = "unknown field in attempt: " + field;
                                return false;
                            }
                            if (expect_char(s, pos, '}')) break;
                            if (!expect_char(s, pos, ',')) return false;
                        }
                    }
                    e.mode = parse_mode_str(mode_str, e.game);
                    out.push_back(std::move(e));
                    if (expect_char(s, pos, ']')) break;
                    if (!expect_char(s, pos, ',')) return false;
                }
            }
        } else {
            error_out = "unknown top-level key in history JSON: " + top_key;
            return false;
        }
        if (expect_char(s, pos, '}')) break;
        if (!expect_char(s, pos, ',')) return false;
    }
    return true;
}

}  // namespace

bool AttemptHistoryStore::load_from_file(const std::filesystem::path& path, std::string& error_out,
                                         std::filesystem::path* backup_path_out) {
    entries_.clear();
    if (backup_path_out) backup_path_out->clear();
    std::error_code ec;
    if (!std::filesystem::exists(path, ec)) {
        return true;
    }
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        error_out = "failed to open history file: " + path.string();
        return false;
    }
    std::ostringstream ss;
    ss << f.rdbuf();
    f.close();
    const std::string content = ss.str();

    std::vector<AttemptHistoryEntry> parsed;
    if (!parse_history_entries(content, parsed, error_out)) {
        // Rename damaged file and keep it, then start a fresh history store.
        std::filesystem::path backup = path;
        backup.replace_filename(path.stem().string() + ".damaged.json");
        int n = 1;
        while (std::filesystem::exists(backup, ec)) {
            backup.replace_filename(path.stem().string() + ".damaged." + std::to_string(n++) + ".json");
        }
        std::filesystem::rename(path, backup, ec);
        if (!ec && backup_path_out) {
            *backup_path_out = backup;
        }
        entries_.clear();
        return true;
    }
    if (parsed.size() > kMaxEntries) {
        parsed.erase(parsed.begin(), parsed.begin() + static_cast<std::ptrdiff_t>(parsed.size() - kMaxEntries));
    }
    entries_ = std::move(parsed);
    return true;
}

bool AttemptHistoryStore::save_to_file(const std::filesystem::path& path, std::string& error_out) const {
    std::ostringstream f;
    f << "{\n  \"schema_version\": 2,\n  \"attempts\": [\n";
    for (size_t i = 0; i < entries_.size(); ++i) {
        const auto& e = entries_[i];
        f << "    {\n";
        f << "      \"timestamp_utc\": " << json_escape(e.timestamp_utc) << ",\n";
        f << "      \"game\": " << json_escape(boss_game_code(e.game)) << ",\n";
        f << "      \"mode\": " << json_escape(mode_key(e.mode)) << ",\n";
        f << "      \"difficulty\": " << json_escape(preset_key(e.preset)) << ",\n";
        f << "      \"starting_hearts\": " << e.starting_hearts << ",\n";
        f << "      \"order\": " << json_escape(e.order == BossOrder::Shuffled ? "shuffled" : "canonical") << ",\n";
        f << "      \"boss_reached_index\": " << e.boss_reached_index << ",\n";
        f << "      \"total_bosses\": " << e.total_bosses << ",\n";
        f << "      \"boss_reached_id\": " << json_escape(e.boss_reached_id) << ",\n";
        f << "      \"boss_reached_name\": " << json_escape(e.boss_reached_name) << ",\n";
        f << "      \"result\": " << json_escape(e.result) << ",\n";
        f << "      \"total_frames\": " << e.total_frames << ",\n";
        f << "      \"damage_taken_qh\": " << e.damage_taken_qh << ",\n";
        f << "      \"boss_splits\": [";
        for (size_t j = 0; j < e.boss_splits.size(); ++j) {
            f << "{\"boss_id\": " << json_escape(e.boss_splits[j].boss_id)
              << ", \"frames\": " << e.boss_splits[j].segment_frames
              << ", \"damage_taken_qh\": " << e.boss_splits[j].damage_taken_qh << "}";
            if (j + 1 < e.boss_splits.size()) f << ", ";
        }
        f << "]\n";
        f << "    }";
        if (i + 1 < entries_.size()) f << ",";
        f << "\n";
    }
    f << "  ]\n}\n";
    return write_file_atomic(path, f.str(), error_out);
}

bool AttemptHistoryStore::append_and_save(const std::filesystem::path& path, const AttemptHistoryEntry& entry,
                                          std::string& error_out) {
    entries_.push_back(entry);
    if (entries_.size() > kMaxEntries) {
        entries_.erase(entries_.begin(), entries_.begin() + static_cast<std::ptrdiff_t>(entries_.size() - kMaxEntries));
    }
    return save_to_file(path, error_out);
}

std::vector<AttemptHistoryEntry> AttemptHistoryStore::recent(size_t max_count) const {
    std::vector<AttemptHistoryEntry> out;
    for (auto it = entries_.rbegin(); it != entries_.rend() && out.size() < max_count; ++it) {
        out.push_back(*it);
    }
    return out;
}

int AttemptHistoryStore::furthest_boss_for(const BossRushConfig& cfg, int* total_out,
                                           std::string* boss_name_out) const {
    int best_idx = 0;
    int best_total = 0;
    std::string best_name;
    for (const auto& e : entries_) {
        if (e.mode != cfg.mode || e.preset != cfg.preset || e.order != cfg.order) continue;
        if (cfg.preset == DifficultyPreset::Custom && e.starting_hearts != cfg.starting_hearts) continue;
        if (cfg.mode == BossRushMode::Practice && !cfg.practice_boss_id.empty() &&
            e.boss_reached_id != cfg.practice_boss_id) {
            continue;
        }
        if (e.boss_reached_index > best_idx) {
            best_idx = e.boss_reached_index;
            best_total = e.total_bosses;
            best_name = e.boss_reached_name;
        }
    }
    if (total_out) *total_out = best_total;
    if (boss_name_out) *boss_name_out = best_name;
    return best_idx;
}

BossRushTimer::BossRushTimer(double tick_hz) : tick_hz_(tick_hz > 0.0 ? tick_hz : kNativeDsTickHz) {}

void BossRushTimer::reset(const CategoryRecord* baseline_pb) {
    running_ = false;
    total_frames_ = 0;
    current_segment_frames_ = 0;
    splits_.clear();
    if (baseline_pb) {
        baseline_pb_ = *baseline_pb;
    } else {
        baseline_pb_.reset();
    }
}

void BossRushTimer::tick_active_frame(uint64_t frame_count) {
    if (!running_) return;
    total_frames_ += frame_count;
    current_segment_frames_ += frame_count;
}

BossSplitResult BossRushTimer::split_boss(const std::string& boss_id, int boss_damage_qh) {
    BossSplitResult res;
    res.boss_id = boss_id;
    res.segment_frames = current_segment_frames_;
    res.cumulative_frames = total_frames_;
    res.damage_taken_qh = std::max(0, boss_damage_qh);

    if (baseline_pb_) {
        auto pb_it = baseline_pb_->pb_cumulative_splits.find(boss_id);
        if (pb_it != baseline_pb_->pb_cumulative_splits.end()) {
            res.has_pb_delta = true;
            res.delta_vs_pb_frames = static_cast<int64_t>(total_frames_) - static_cast<int64_t>(pb_it->second);
        }
        auto seg_it = baseline_pb_->best_segments.find(boss_id);
        if (seg_it == baseline_pb_->best_segments.end() || res.segment_frames < seg_it->second) {
            res.is_gold_split = true;
        }
    } else {
        res.is_gold_split = true;
    }

    splits_.push_back(res);
    current_segment_frames_ = 0;
    return res;
}

void BossRushTimer::restart_current_segment() {
    current_segment_frames_ = 0;
}

uint64_t BossRushTimer::frames_to_ms(uint64_t frames, double tick_hz) {
    if (tick_hz <= 0.0) tick_hz = kNativeDsTickHz;
    return static_cast<uint64_t>(std::llround((static_cast<double>(frames) * 1000.0) / tick_hz));
}

int64_t BossRushTimer::signed_frames_to_ms(int64_t frames, double tick_hz) {
    if (tick_hz <= 0.0) tick_hz = kNativeDsTickHz;
    return static_cast<int64_t>(std::llround((static_cast<double>(frames) * 1000.0) / tick_hz));
}

std::string BossRushTimer::format_igt(uint64_t frames, double tick_hz) {
    const uint64_t total_ms = frames_to_ms(frames, tick_hz);
    const uint64_t centi = (total_ms / 10) % 100;
    const uint64_t secs = (total_ms / 1000) % 60;
    const uint64_t mins = (total_ms / 60000) % 60;
    const uint64_t hours = total_ms / 3600000;
    char buf[32];
    if (hours > 0) {
        std::snprintf(buf, sizeof(buf), "%llu:%02llu:%02llu.%02llu",
                      static_cast<unsigned long long>(hours), static_cast<unsigned long long>(mins),
                      static_cast<unsigned long long>(secs), static_cast<unsigned long long>(centi));
    } else {
        std::snprintf(buf, sizeof(buf), "%02llu:%02llu.%02llu", static_cast<unsigned long long>(mins),
                      static_cast<unsigned long long>(secs), static_cast<unsigned long long>(centi));
    }
    return buf;
}

std::string BossRushTimer::format_delta(int64_t delta_frames, double tick_hz) {
    const int64_t ms = signed_frames_to_ms(delta_frames, tick_hz);
    const char sign = ms < 0 ? '-' : '+';
    const uint64_t abs_ms = static_cast<uint64_t>(ms < 0 ? -ms : ms);
    const uint64_t centi = (abs_ms / 10) % 100;
    const uint64_t secs = (abs_ms / 1000) % 60;
    const uint64_t mins = abs_ms / 60000;
    char buf[32];
    if (mins > 0) {
        std::snprintf(buf, sizeof(buf), "%c%llu:%02llu.%02llu", sign, static_cast<unsigned long long>(mins),
                      static_cast<unsigned long long>(secs), static_cast<unsigned long long>(centi));
    } else {
        std::snprintf(buf, sizeof(buf), "%c%02llu.%02llu", sign, static_cast<unsigned long long>(secs),
                      static_cast<unsigned long long>(centi));
    }
    return buf;
}

}  // namespace ntr::remaster::boss_rush
