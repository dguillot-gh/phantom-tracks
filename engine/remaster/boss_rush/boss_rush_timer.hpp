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

    const std::unordered_map<std::string, CategoryRecord>& records() const { return records_; }

private:
    std::unordered_map<std::string, CategoryRecord> records_;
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
    BossSplitResult split_boss(const std::string& boss_id);

    // Starts a fresh segment without clearing the run (used on Practice retry).
    void restart_current_segment();

    uint64_t total_frames() const { return total_frames_; }
    uint64_t current_segment_frames() const { return current_segment_frames_; }
    const std::vector<BossSplitResult>& splits() const { return splits_; }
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
