// Frame-accurate In-Game Time (IGT) timer, split delta calculator, and local PB record storage.
// Counts native game ticks only during active combat so 30 FPS and 60 FPS interpolated runs match.
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "boss_rush_types.hpp"

namespace ntr::remaster::boss_rush {

// Native Nintendo DS frame tick rate (59.826098 Hz).
inline constexpr double kNativeDsTickHz = 59.8260982880808;

struct BossSplitResult {
    std::string boss_id;
    uint64_t segment_frames = 0;
    uint64_t cumulative_frames = 0;
    bool has_pb_delta = false;
    int64_t delta_vs_pb_frames = 0;  // negative = ahead of PB, positive = behind
    bool is_gold_split = false;      // best-ever segment time for this boss
    int damage_taken_qh = 0;         // quarter-hearts lost during this fight
};

struct CategoryRecord {
    std::string category_key;
    uint64_t pb_total_frames = 0;
    bool has_pb = false;
    int pb_damage_quarter_hearts = 0;
    std::unordered_map<std::string, uint64_t> pb_cumulative_splits;
    std::unordered_map<std::string, uint64_t> best_segments;
};

class BossRushRecordStore {
public:
    static std::string make_category_key(BossGame game, BossRushMode mode, DifficultyPreset preset,
                                         const std::string& practice_boss_id = {},
                                         BossOrder order = BossOrder::Canonical);

    const CategoryRecord* find(const std::string& category_key) const;
    CategoryRecord& get_or_create(const std::string& category_key);

    // Commits a completed run if ranked. Returns true if a new PB was set.
    bool commit_run(const std::string& category_key, uint64_t total_frames, int damage_qh,
                    const std::vector<BossSplitResult>& splits, bool ranked);

    bool load_from_file(const std::filesystem::path& path, std::string& error_out);
    bool save_to_file(const std::filesystem::path& path, std::string& error_out) const;

    static constexpr uint64_t kCurrentSchemaVersion = 3;

    const std::unordered_map<std::string, CategoryRecord>& records() const { return records_; }
    const std::unordered_map<std::string, CategoryRecord>& legacy_v1_records() const { return legacy_v1_records_; }
    uint64_t loaded_schema_version() const { return loaded_schema_version_; }

private:
    uint64_t loaded_schema_version_ = kCurrentSchemaVersion;
    std::unordered_map<std::string, CategoryRecord> records_;
    std::unordered_map<std::string, CategoryRecord> legacy_v1_records_;
};

struct AttemptSplitEntry {
    std::string boss_id;
    uint64_t segment_frames = 0;
    int damage_taken_qh = 0;
};

struct AttemptHistoryEntry {
    std::string timestamp_utc;
    BossGame game = BossGame::PhantomHourglass;
    BossRushMode mode = BossRushMode::FullPhGauntlet;
    DifficultyPreset preset = DifficultyPreset::Normal;
    int starting_hearts = 6;
    BossOrder order = BossOrder::Canonical;
    int boss_reached_index = 0;  // 1-based
    int total_bosses = 0;
    std::string boss_reached_id;
    std::string boss_reached_name;
    std::string result;  // "won", "died", "left", "stopped"
    uint64_t total_frames = 0;
    int damage_taken_qh = 0;
    std::vector<AttemptSplitEntry> boss_splits;

    std::string format_short_line() const;
};

class AttemptHistoryStore {
public:
    static constexpr size_t kMaxEntries = 200;

    static std::filesystem::path history_path(const std::filesystem::path& data_dir, BossGame game);
    static std::string current_utc_timestamp();

    bool load_from_file(const std::filesystem::path& path, std::string& error_out,
                        std::filesystem::path* backup_path_out = nullptr);
    bool save_to_file(const std::filesystem::path& path, std::string& error_out) const;
    bool append_and_save(const std::filesystem::path& path, const AttemptHistoryEntry& entry, std::string& error_out);

    const std::vector<AttemptHistoryEntry>& entries() const { return entries_; }
    std::vector<AttemptHistoryEntry> recent(size_t max_count = 5) const;
    int furthest_boss_for(const BossRushConfig& cfg, int* total_out = nullptr,
                          std::string* boss_name_out = nullptr) const;

private:
    std::vector<AttemptHistoryEntry> entries_;
};

class BossRushTimer {
public:
    explicit BossRushTimer(double tick_hz = kNativeDsTickHz);

    void reset(const CategoryRecord* baseline_pb = nullptr);
    void set_running(bool running) { running_ = running; }
    bool is_running() const { return running_; }

    // Call once per native game tick during ActiveCombat.
    void tick_active_frame(uint64_t frame_count = 1);

    // Marks the current boss cleared and computes segment, cumulative, gold, and PB delta.
    BossSplitResult split_boss(const std::string& boss_id, int boss_damage_qh = 0);

    // Starts a fresh segment without clearing the run (used on Practice retry).
    void restart_current_segment();

    uint64_t total_frames() const { return total_frames_; }
    uint64_t current_segment_frames() const { return current_segment_frames_; }
    const std::vector<BossSplitResult>& splits() const { return splits_; }
    const std::optional<CategoryRecord>& baseline_pb() const { return baseline_pb_; }
    double tick_hz() const { return tick_hz_; }

    static uint64_t frames_to_ms(uint64_t frames, double tick_hz = kNativeDsTickHz);
    static int64_t signed_frames_to_ms(int64_t frames, double tick_hz = kNativeDsTickHz);
    static std::string format_igt(uint64_t frames, double tick_hz = kNativeDsTickHz);
    static std::string format_delta(int64_t delta_frames, double tick_hz = kNativeDsTickHz);

private:
    double tick_hz_ = kNativeDsTickHz;
    bool running_ = false;
    uint64_t total_frames_ = 0;
    uint64_t current_segment_frames_ = 0;
    std::vector<BossSplitResult> splits_;
    std::optional<CategoryRecord> baseline_pb_;
};

}  // namespace ntr::remaster::boss_rush
