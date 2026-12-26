#include "boss_rush_timer.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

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
        case DifficultyPreset::Standard: return "standard";
        case DifficultyPreset::ThreeHeartHero: return "three_heart_hero";
        case DifficultyPreset::GlassCannon: return "glass_cannon";
        case DifficultyPreset::CurrentSaveLoadout: return "current_save_loadout";
        case DifficultyPreset::Custom: return "custom";
    }
    return "standard";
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

bool BossRushRecordStore::save_to_file(const std::filesystem::path& path, std::string& error_out) const {
    if (path.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
    }
    std::ofstream f(path, std::ios::trunc | std::ios::binary);
    if (!f) {
        error_out = "failed to write records file: " + path.string();
        return false;
    }

    f << "{\n  \"schema_version\": 1,\n  \"categories\": {\n";
    size_t cat_idx = 0;
    for (const auto& [key, rec] : records_) {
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
        if (++cat_idx < records_.size()) f << ",";
        f << "\n";
    }
    f << "  }\n}\n";
    return f.good();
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
        } else if (top_key == "categories") {
            if (!expect_char(s, pos, '{')) {
                error_out = "expected object for categories";
                return false;
            }
            if (!expect_char(s, pos, '}')) {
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
                    records_[cat_key] = std::move(rec);
                    if (expect_char(s, pos, '}')) break;
                    if (!expect_char(s, pos, ',')) return false;
                }
            }
        } else {
            error_out = "unknown top-level key in records JSON: " + top_key;
            return false;
        }
        if (expect_char(s, pos, '}')) break;
        if (!expect_char(s, pos, ',')) return false;
    }
    return true;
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

BossSplitResult BossRushTimer::split_boss(const std::string& boss_id) {
    BossSplitResult res;
    res.boss_id = boss_id;
    res.segment_frames = current_segment_frames_;
    res.cumulative_frames = total_frames_;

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
