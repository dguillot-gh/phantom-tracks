#include "boss_rush_hud.hpp"

#include <algorithm>
#include <cstdio>

namespace ntr::remaster::boss_rush {

namespace {

std::string format_hearts_qh(int quarter_hearts) {
    const int whole = quarter_hearts / 4;
    const int rem = quarter_hearts % 4;
    char buf[32];
    if (rem == 0) {
        std::snprintf(buf, sizeof(buf), "%d", whole);
    } else if (rem == 2) {
        std::snprintf(buf, sizeof(buf), "%d.5", whole);
    } else if (rem == 1) {
        std::snprintf(buf, sizeof(buf), "%d.25", whole);
    } else {
        std::snprintf(buf, sizeof(buf), "%d.75", whole);
    }
    return buf;
}

}  // namespace

HudRect compute_hud_rect(float viewport_w, float viewport_h, bool dual_screen, HudCorner corner, float ui_scale) {
    const float safe_vw = std::max(1.0f, viewport_w);
    const float safe_vh = std::max(1.0f, viewport_h);
    const float scale = std::max(0.75f, ui_scale);
    const float margin = std::min(12.0f * scale, std::min(safe_vw, safe_vh) * 0.04f);
    const float avail_w = std::max(1.0f, safe_vw - 2.0f * margin);
    const float desired_w = 256.0f * scale;
    const float cap_w = (safe_vw < safe_vh) ? avail_w * 0.62f
                                            : (dual_screen ? safe_vw * 0.34f : safe_vw * 0.38f);
    const float max_w = std::min(avail_w, std::max(std::min(desired_w, avail_w), cap_w));
    const float w = std::min(desired_w, max_w);

    const float max_h = std::max(1.0f, safe_vh * 0.45f);
    const float min_h = std::min(96.0f, max_h);
    const float h = std::clamp((dual_screen ? 128.0f : 148.0f) * scale, min_h, max_h);

    // TopRight sits below the top-center bar and the in-game top-right item button safe zone
    // (the DS top-right item button extends down to ~29% of screen height in 4:3 and 16:10 windows).
    const float item_button_bottom = safe_vh * 0.31f;
    const float top_safe = (corner == HudCorner::TopRight)
                               ? std::min(safe_vh - h - margin,
                                          std::max(margin, std::max(74.0f * scale, item_button_bottom)))
                               : margin;

    float x = margin;
    float y = std::max(margin, top_safe);
    if (corner == HudCorner::TopRight || corner == HudCorner::BottomRight) {
        x = std::max(margin, safe_vw - w - margin);
    }
    if (corner == HudCorner::BottomLeft || corner == HudCorner::BottomRight) {
        y = std::max(margin, safe_vh - h - margin);
    }
    if (x + w > safe_vw) x = std::max(0.0f, safe_vw - w);
    if (y + h > safe_vh) y = std::max(0.0f, safe_vh - h);
    return {x, y, w, h};
}

SplitHudViewModel build_hud_view_model(const BossRushSession& session, const BossRushTimer& timer,
                                       size_t max_visible_rows) {
    SplitHudViewModel vm;
    if (!session.config().show_hud_overlay || session.state() == BossRushState::Idle ||
        session.state() == BossRushState::Aborted) {
        vm.visible = false;
        return vm;
    }

    vm.visible = true;
    vm.title = difficulty_preset_name(session.config().preset);
    const auto& list = session.playlist();
    const size_t total = list.size();
    const size_t idx = session.current_index();
    vm.progress_text = std::to_string(std::min(idx + 1, total)) + "/" + std::to_string(total);
    vm.igt_text = BossRushTimer::format_igt(timer.total_frames(), timer.tick_hz());
    vm.segment_text = BossRushTimer::format_igt(timer.current_segment_frames(), timer.tick_hz());
    vm.damage_text = format_hearts_qh(session.damage_taken_quarter_hearts()) + " hearts";
    vm.ranked = session.is_ranked();
    vm.paused = session.is_paused();

    if (session.state() == BossRushState::PlayerDead) {
        vm.show_death_prompt = true;
        if (session.config().mode == BossRushMode::Practice) {
            vm.death_actions = {"Try again", "Exit to your save"};
        } else {
            vm.death_actions = {"Start over", "Exit to your save"};
        }
    }

    if (total == 0) return vm;
    const auto& splits = timer.splits();
    const size_t keep = std::max<size_t>(1, max_visible_rows);
    size_t start = 0;
    if (total > keep && idx >= keep - 1) {
        start = std::min(idx - (keep - 2), total - keep);
    }
    const size_t end = std::min(total, start + keep);

    for (size_t i = start; i < end; ++i) {
        SplitHudRow row;
        row.boss_id = list[i].boss_id;
        row.boss_name = list[i].name;
        row.is_current = (i == idx && session.state() != BossRushState::GauntletComplete);
        if (i < splits.size()) {
            const auto& sp = splits[i];
            row.is_cleared = true;
            row.time_text = BossRushTimer::format_igt(sp.cumulative_frames, timer.tick_hz());
            row.has_delta = sp.has_pb_delta;
            row.is_ahead = sp.has_pb_delta && sp.delta_vs_pb_frames <= 0;
            row.is_gold = sp.is_gold_split;
            if (sp.has_pb_delta) {
                row.delta_text = BossRushTimer::format_delta(sp.delta_vs_pb_frames, timer.tick_hz());
            }
        } else if (row.is_current) {
            row.time_text = vm.segment_text;
        } else {
            row.time_text = "--:--.--";
        }
        vm.rows.push_back(std::move(row));
    }

    return vm;
}

RunSummaryCard build_summary_card(const BossRushSession& session, const BossRushTimer& timer, bool is_new_pb) {
    RunSummaryCard card;
    card.title = is_new_pb ? "Boss Rush Complete - NEW PB!" : "Boss Rush Complete";
    card.mode_label = boss_rush_mode_name(session.config().mode);
    card.preset_label = difficulty_preset_name(session.config().preset);
    card.total_igt_text = BossRushTimer::format_igt(timer.total_frames(), timer.tick_hz());
    card.damage_hearts_text = format_hearts_qh(session.damage_taken_quarter_hearts());
    card.is_new_pb = is_new_pb;
    card.ranked = session.is_ranked();

    const auto& list = session.playlist();
    const auto& splits = timer.splits();
    for (size_t i = 0; i < splits.size(); ++i) {
        SplitHudRow row;
        row.boss_id = splits[i].boss_id;
        row.boss_name = (i < list.size()) ? list[i].name : splits[i].boss_id;
        row.time_text = BossRushTimer::format_igt(splits[i].segment_frames, timer.tick_hz());
        row.has_delta = splits[i].has_pb_delta;
        row.is_ahead = splits[i].has_pb_delta && splits[i].delta_vs_pb_frames <= 0;
        row.is_gold = splits[i].is_gold_split;
        row.is_cleared = true;
        if (splits[i].has_pb_delta) {
            row.delta_text = BossRushTimer::format_delta(splits[i].delta_vs_pb_frames, timer.tick_hz());
        }
        card.splits.push_back(std::move(row));
    }
    return card;
}

}  // namespace ntr::remaster::boss_rush
