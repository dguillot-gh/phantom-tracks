// Unobtrusive live split HUD overlay and end-of-run summary card view-models.
// Pure C++20: layout-aware for single-screen and dual-screen rendering on desktop and Android.
#pragma once

#include <string>
#include <vector>

#include "boss_rush_session.hpp"
#include "boss_rush_timer.hpp"

namespace ntr::remaster::boss_rush {

enum class HudCorner : uint8_t {
    TopLeft,
    TopRight,
    BottomLeft,
    BottomRight,
};

struct HudRect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
};

struct SplitHudRow {
    std::string boss_id;
    std::string boss_name;
    std::string time_text;
    std::string delta_text;
    std::string target_text;      // best run's fight time for current boss while still ahead
    std::string hearts_lost_text; // hearts lost on this boss (e.g. "0", "1.5")
    int hearts_lost_qh = 0;
    bool has_delta = false;
    bool is_ahead = false;
    bool is_gold = false;
    bool is_current = false;
    bool is_cleared = false;
    bool is_lost = false;         // true for the boss that defeated the player
};

struct SplitHudViewModel {
    bool visible = false;
    std::string title;
    std::string progress_text;
    std::string igt_text;
    std::string segment_text;
    std::string damage_text;
    bool ranked = true;
    bool paused = false;
    bool show_death_prompt = false;
    std::vector<std::string> death_actions;
    std::vector<SplitHudRow> rows;
};

struct RunSummaryCard {
    std::string title;
    std::string subtitle;
    std::string mode_label;
    std::string preset_label;
    std::string total_igt_text;
    std::string total_delta_text;
    bool has_total_delta = false;
    bool total_is_ahead = false;
    std::string damage_hearts_text;
    std::string retry_label = "Start over";
    std::string exit_label = "Exit to your save";
    bool won = true;
    bool is_new_pb = false;
    bool ranked = true;
    std::vector<SplitHudRow> splits;
};

// Computes a clean corner rectangle that stays safe on single-screen and dual-screen layouts.
HudRect compute_hud_rect(float viewport_w, float viewport_h, bool dual_screen, HudCorner corner, float ui_scale = 1.0f);

// The panel moved off something else drawn there (the minimap, wherever the player put it): under it, else beside it.
HudRect keep_hud_clear(HudRect panel, const HudRect& other, float viewport_w, float viewport_h, float margin);

// Builds the live corner split overlay view-model for the current frame.
SplitHudViewModel build_hud_view_model(const BossRushSession& session, const BossRushTimer& timer,
                                       size_t max_visible_rows = 5);

// Builds the end-of-run summary card with PB badge and per-boss breakdown.
RunSummaryCard build_summary_card(const BossRushSession& session, const BossRushTimer& timer, bool is_new_pb);

}  // namespace ntr::remaster::boss_rush
