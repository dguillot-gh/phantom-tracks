// Custom player-facing Boss Rush UI implementation (boss_rush_ui.hpp).
#include "boss_rush_ui.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "boss_rush_host.hpp"
#include "boss_rush_timer.hpp"
#include "ui_text.hpp"

namespace ntr::boss_rush_ui {

namespace {

// Matches engine/frontend/src/menu_detail.hpp ("chart and rail" palette).
constexpr uint32_t kScrim      = 0xA8000000u;
constexpr uint32_t kPanel      = 0xF6121A22u;
constexpr uint32_t kHudBg      = 0xDC0B1219u;
constexpr uint32_t kCardBg     = 0xFF0B1219u;
constexpr uint32_t kSubBg      = 0xFF16222Eu;
constexpr uint32_t kSelection  = 0xFF24405Au;
constexpr uint32_t kChip       = 0xFF070D13u;
constexpr uint32_t kEdge       = 0xFF2E4356u;
constexpr uint32_t kText       = 0xFFEDF2F5u;
constexpr uint32_t kMuted      = 0xFFA9B8C4u;
constexpr uint32_t kBrass      = 0xFFE8B84Bu;
constexpr uint32_t kGold       = 0xFFFFD85Au;
constexpr uint32_t kInk        = 0xFF161106u;
constexpr uint32_t kSea        = 0xFF5BC8D6u;
constexpr uint32_t kSignal     = 0xFF8FD07Au;
constexpr uint32_t kAhead      = 0xFF5CE09Au;
constexpr uint32_t kBehind     = 0xFFFF8A7Au;
constexpr uint32_t kDanger     = 0xFFFF6B5Bu;
constexpr uint32_t kDisabled   = 0xFF5F7080u;

enum HitKind : int {
    kHitHubRow = 1,
    kHitHubRowLeft = 2,
    kHitHubRowRight = 3,
    kHitHubBossCard = 4,
    kHitHubLaunch = 5,
    kHitHubClose = 6,
    kHitDeathBtn = 7,
    kHitSummaryBtn = 8,
    kHitNextBossBtn = 9,
    kHitSummaryScrollUp = 10,
    kHitSummaryScrollDown = 11,
};

float unit_for(float w, float h) {
    return std::clamp(std::min(w / 1280.0f, h / 720.0f), 0.72f, 2.4f);
}

bool contains(const ntr::Rect& r, float x, float y) {
    return x >= r.x && x <= r.x + r.w && y >= r.y && y <= r.y + r.h;
}

uint32_t accent_for(remaster::boss_rush::BossGame game) {
    return game == remaster::boss_rush::BossGame::SpiritTracks ? kSignal : kSea;
}

void draw_pill(GlPresenter& gl, const ntr::Rect& r, float radius, uint32_t fill, uint32_t border,
               const std::string& label, float px, uint32_t text_col) {
    gl.round_rect(r, radius, fill);
    if (border != 0) gl.round_rect(r, radius, border, 1.5f);
    gl.ui_text(r.x + r.w * 0.5f, r.y + r.h * 0.5f, px, label, text_col, 1);
}

std::string preset_blurb(remaster::boss_rush::DifficultyPreset p) {
    switch (p) {
        case remaster::boss_rush::DifficultyPreset::Easy:
            return "10 hearts, 1 potion for the whole run, hearts filled up between bosses.";
        case remaster::boss_rush::DifficultyPreset::Normal:
            return "6 hearts, 0 potions, hearts filled up between bosses.";
        case remaster::boss_rush::DifficultyPreset::Hard:
            return "3 hearts, 0 potions, hearts filled up between bosses.";
        case remaster::boss_rush::DifficultyPreset::Marathon:
            return "8 hearts, 0 potions, hearts carry over between bosses.";
        case remaster::boss_rush::DifficultyPreset::Custom:
            return "3-16 hearts, 0-2 potions, your choice of healing. Recorded in history, not best times.";
    }
    return "";
}

}  // namespace

const char* BossRushUi::compute_rank(int damage_qh, bool ranked) {
    if (!ranked) return "U";
    if (damage_qh == 0) return "S";
    if (damage_qh <= 8) return "A";
    if (damage_qh <= 24) return "B";
    return "C";
}

void BossRushUi::open_hub(ntr::boss_rush_host::BossRushHost& host) {
    screen_ = Screen::Hub;
    hub_focus_ = 0;
    status_error_.clear();
    host.set_host_paused(true);
}

void BossRushUi::open_next_boss_modal() {
    screen_ = Screen::NextBossModal;
    next_boss_focus_ = 0;
    status_error_.clear();
}

void BossRushUi::open_death_modal() {
    screen_ = Screen::DeathModal;
    death_focus_ = 0;
    status_error_.clear();
}

void BossRushUi::open_summary(const remaster::boss_rush::RunSummaryCard& card) {
    last_summary_ = card;
    summary_focus_ = 0;
    summary_scroll_ = 0;
    screen_ = Screen::Summary;
}

void BossRushUi::close() {
    screen_ = Screen::None;
    hits_.clear();
    status_error_.clear();
}

void BossRushUi::sync_with_host(ntr::boss_rush_host::BossRushHost& host) {
    const auto phase = host.phase();
    if (phase == ntr::boss_rush_host::RunPhase::NextBossModal) {
        if (!next_boss_modal_shown_for_current_clear_) {
            next_boss_modal_shown_for_current_clear_ = true;
            open_next_boss_modal();
        }
    } else {
        next_boss_modal_shown_for_current_clear_ = false;
    }

    // Both winning the final boss and dying open the unified Results screen.
    if (phase == ntr::boss_rush_host::RunPhase::SummaryScreen ||
        phase == ntr::boss_rush_host::RunPhase::PlayerDeadModal) {
        if (!summary_shown_for_current_finish_) {
            summary_shown_for_current_finish_ = true;
            open_summary(host.summary_card());
        }
    } else {
        summary_shown_for_current_finish_ = false;
    }
    death_modal_shown_for_current_death_ = (phase == ntr::boss_rush_host::RunPhase::PlayerDeadModal);
}

void BossRushUi::step_hub_focus(int dir, ntr::boss_rush_host::BossRushHost& host) {
    auto& menu = host.coordinator().menu();
    const auto rows = menu.rows();
    if (hub_focus_ < 0 || hub_focus_ >= int(rows.size())) return;
    const std::string& key = rows[size_t(hub_focus_)].key;
    if (key == "boss_rush.mode") menu.cycle_mode(dir);
    else if (key == "boss_rush.preset") menu.cycle_preset(dir);
    else if (key == "boss_rush.practice_boss") menu.cycle_practice_boss(dir);
    else if (key == "boss_rush.order") menu.cycle_order();
    else if (key == "boss_rush.skip_intros") menu.toggle_skip_intros();
    else if (key == "boss_rush.hud") menu.toggle_hud_overlay();
    else if (key == "boss_rush.hearts") menu.adjust_starting_hearts(dir);
    else if (key == "boss_rush.heal_between") menu.cycle_heal_policy(dir);
    else if (key == "boss_rush.potions") menu.adjust_potion_count(dir);
}

UiAction BossRushUi::activate_hub_focus(ntr::boss_rush_host::BossRushHost& host) {
    const auto rows = host.coordinator().menu().rows();
    if (hub_focus_ == int(rows.size())) {
        std::string err;
        const auto cfg = host.coordinator().menu().build_config();
        if (!host.start_run(cfg, err)) {
            status_error_ = err;
            return UiAction::None;
        }
        close();
        return UiAction::StartedRun;
    }
    step_hub_focus(1, host);
    return UiAction::None;
}

UiAction BossRushUi::activate_next_boss_button(int idx, ntr::boss_rush_host::BossRushHost& host) {
    if (idx == 0) {
        host.advance_to_next_boss();
        close();
        return UiAction::NextBoss;
    }
    host.stop_run("player ended run");
    close();
    return UiAction::ExitToSave;
}

UiAction BossRushUi::activate_death_button(int idx, ntr::boss_rush_host::BossRushHost& host) {
    const bool is_practice = host.active_config().mode == remaster::boss_rush::BossRushMode::Practice;
    if (idx == 0) {
        if (is_practice) {
            host.retry_current_boss();
            close();
            return UiAction::RetryBoss;
        }
        host.retry_gauntlet();
        close();
        return UiAction::RetryGauntlet;
    }
    host.stop_run("player exited after defeat");
    close();
    return UiAction::ExitToSave;
}

UiAction BossRushUi::activate_summary_button(int idx, ntr::boss_rush_host::BossRushHost& host) {
    const bool is_practice = host.active_config().mode == remaster::boss_rush::BossRushMode::Practice;
    if (idx == 0) {
        if (is_practice) {
            host.retry_current_boss();
            close();
            return UiAction::RetryBoss;
        }
        host.retry_gauntlet();
        close();
        return UiAction::RetryGauntlet;
    }
    if (host.phase() == ntr::boss_rush_host::RunPhase::SummaryScreen) {
        host.finish_summary_and_leave();
    } else {
        host.stop_run("player exited after defeat");
    }
    close();
    return UiAction::ExitToSave;
}

UiAction BossRushUi::handle_key(SDL_Scancode key, ntr::boss_rush_host::BossRushHost& host) {
    if (screen_ == Screen::None) return UiAction::None;

    if (screen_ == Screen::Hub) {
        const int row_count = int(host.coordinator().menu().rows().size());
        const int max_idx = row_count;  // last item is Launch button
        if (key == SDL_SCANCODE_UP || key == SDL_SCANCODE_W) {
            hub_focus_ = (hub_focus_ <= 0) ? max_idx : hub_focus_ - 1;
            return UiAction::None;
        }
        if (key == SDL_SCANCODE_DOWN || key == SDL_SCANCODE_S) {
            hub_focus_ = (hub_focus_ >= max_idx) ? 0 : hub_focus_ + 1;
            return UiAction::None;
        }
        if (key == SDL_SCANCODE_LEFT || key == SDL_SCANCODE_A) {
            step_hub_focus(-1, host);
            return UiAction::None;
        }
        if (key == SDL_SCANCODE_RIGHT || key == SDL_SCANCODE_D) {
            step_hub_focus(1, host);
            return UiAction::None;
        }
        if (key == SDL_SCANCODE_RETURN || key == SDL_SCANCODE_SPACE) {
            return activate_hub_focus(host);
        }
        if (key == SDL_SCANCODE_ESCAPE || key == SDL_SCANCODE_BACKSPACE) {
            host.set_host_paused(false);
            close();
            return UiAction::Closed;
        }
        return UiAction::None;
    }

    if (screen_ == Screen::NextBossModal) {
        if (key == SDL_SCANCODE_UP || key == SDL_SCANCODE_W || key == SDL_SCANCODE_DOWN || key == SDL_SCANCODE_S ||
            key == SDL_SCANCODE_LEFT || key == SDL_SCANCODE_A || key == SDL_SCANCODE_RIGHT || key == SDL_SCANCODE_D) {
            next_boss_focus_ = 1 - next_boss_focus_;
        } else if (key == SDL_SCANCODE_RETURN || key == SDL_SCANCODE_SPACE) {
            return activate_next_boss_button(next_boss_focus_, host);
        } else if (key == SDL_SCANCODE_ESCAPE) {
            return activate_next_boss_button(1, host);
        }
        return UiAction::None;
    }

    if (screen_ == Screen::DeathModal) {
        const int btn_count = 2;
        if (key == SDL_SCANCODE_UP || key == SDL_SCANCODE_W) {
            death_focus_ = (death_focus_ <= 0) ? btn_count - 1 : death_focus_ - 1;
        } else if (key == SDL_SCANCODE_DOWN || key == SDL_SCANCODE_S) {
            death_focus_ = (death_focus_ + 1) % btn_count;
        } else if (key == SDL_SCANCODE_RETURN || key == SDL_SCANCODE_SPACE) {
            return activate_death_button(death_focus_, host);
        } else if (key == SDL_SCANCODE_ESCAPE) {
            return activate_death_button(btn_count - 1, host);
        }
        return UiAction::None;
    }

    if (screen_ == Screen::Summary) {
        const int max_scroll = std::max(0, int(last_summary_.splits.size()) - std::max(1, summary_max_rows_));
        if (key == SDL_SCANCODE_LEFT || key == SDL_SCANCODE_RIGHT || key == SDL_SCANCODE_A || key == SDL_SCANCODE_D) {
            summary_focus_ = 1 - summary_focus_;
        } else if (key == SDL_SCANCODE_UP || key == SDL_SCANCODE_W) {
            summary_scroll_ = std::max(0, summary_scroll_ - 1);
        } else if (key == SDL_SCANCODE_DOWN || key == SDL_SCANCODE_S) {
            summary_scroll_ = std::min(max_scroll, summary_scroll_ + 1);
        } else if (key == SDL_SCANCODE_RETURN || key == SDL_SCANCODE_SPACE) {
            return activate_summary_button(summary_focus_, host);
        } else if (key == SDL_SCANCODE_ESCAPE) {
            return activate_summary_button(1, host);
        }
    }
    return UiAction::None;
}

UiAction BossRushUi::handle_click(float x, float y, ntr::boss_rush_host::BossRushHost& host) {
    if (screen_ == Screen::None) return UiAction::None;
    for (const auto& hz : hits_) {
        if (!contains(hz.rect, x, y)) continue;
        switch (hz.kind) {
            case kHitHubRow:
                hub_focus_ = hz.index;
                return UiAction::None;
            case kHitHubRowLeft:
                hub_focus_ = hz.index;
                step_hub_focus(-1, host);
                return UiAction::None;
            case kHitHubRowRight:
                hub_focus_ = hz.index;
                step_hub_focus(1, host);
                return UiAction::None;
            case kHitHubBossCard: {
                auto& menu = host.coordinator().menu();
                // Switch to Practice Mode and jump straight to the clicked boss.
                while (menu.config().mode != remaster::boss_rush::BossRushMode::Practice) {
                    menu.cycle_mode(1);
                }
                const int cur = int(menu.practice_boss_index());
                if (hz.index != cur) {
                    menu.cycle_practice_boss(hz.index - cur);
                }
                return UiAction::None;
            }
            case kHitHubLaunch:
                hub_focus_ = int(host.coordinator().menu().rows().size());
                return activate_hub_focus(host);
            case kHitHubClose:
                host.set_host_paused(false);
                close();
                return UiAction::Closed;
            case kHitNextBossBtn:
                return activate_next_boss_button(hz.index, host);
            case kHitDeathBtn:
                return activate_death_button(hz.index, host);
            case kHitSummaryBtn:
                return activate_summary_button(hz.index, host);
            case kHitSummaryScrollUp:
                summary_scroll_ = std::max(0, summary_scroll_ - 1);
                return UiAction::None;
            case kHitSummaryScrollDown: {
                const int max_scroll = std::max(0, int(last_summary_.splits.size()) - std::max(1, summary_max_rows_));
                summary_scroll_ = std::min(max_scroll, summary_scroll_ + 1);
                return UiAction::None;
            }
            default:
                break;
        }
    }
    return UiAction::None;
}

void BossRushUi::draw(GlPresenter& gl, const ntr::boss_rush_host::BossRushHost& host, float win_w, float win_h,
                      bool dual_screen, uint64_t now_ms) {
    const float u = unit_for(win_w, win_h);
    const uint32_t accent = accent_for(host.game());
    hits_.clear();

    if (screen_ == Screen::Hub) {
        draw_hub(gl, host, win_w, win_h, u, accent, now_ms);
        return;
    }
    if (host.is_active()) {
        draw_live_hud(gl, host, win_w, win_h, u, accent, dual_screen);
    }
    if (screen_ == Screen::NextBossModal) {
        draw_next_boss_modal(gl, host, win_w, win_h, u, accent);
    } else if (screen_ == Screen::DeathModal) {
        draw_death_modal(gl, host, win_w, win_h, u, accent);
    } else if (screen_ == Screen::Summary) {
        draw_summary(gl, host, win_w, win_h, u, accent, now_ms);
    }
}

void BossRushUi::draw_hub(GlPresenter& gl, const ntr::boss_rush_host::BossRushHost& host, float win_w, float win_h,
                          float u, uint32_t accent, uint64_t /*now_ms*/) {
    gl.fill({0, 0, win_w, win_h}, kScrim);

    const float pw = std::min(win_w - 48 * u, 980 * u);
    const float ph = std::min(win_h - 48 * u, 600 * u);
    const ntr::Rect panel{(win_w - pw) * 0.5f, (win_h - ph) * 0.5f, pw, ph};
    gl.soft_shadow(panel, 18 * u, 0xAA000000u);
    gl.round_rect(panel, 14 * u, kPanel);
    gl.round_rect(panel, 14 * u, kBrass, 2 * u);

    // Header bar
    const ntr::Rect head{panel.x + 24 * u, panel.y + 18 * u, panel.w - 48 * u, 48 * u};
    const bool is_st = host.game() == remaster::boss_rush::BossGame::SpiritTracks;
    gl.ui_text(head.x, head.y + 16 * u, 24 * u,
               is_st ? "BOSS RUSH  •  SPIRIT TRACKS  •  ALPHA" : "BOSS RUSH  •  PHANTOM HOURGLASS  •  ALPHA", kBrass, 0);
    gl.ui_text(head.x, head.y + 38 * u, 13 * u,
               "Sandboxed runs — your main save is never modified. RetroAchievements Hardcore pauses automatically.",
               kMuted, 0);

    const ntr::Rect close_btn{head.x + head.w - 86 * u, head.y + 4 * u, 86 * u, 30 * u};
    draw_pill(gl, close_btn, 7 * u, kChip, kEdge, "ESC  Back", 13 * u, kMuted);
    hits_.push_back({close_btn, kHitHubClose, 0});

    // Two-column body: Left = configuration rows, Right = Boss Roster & Best Time card
    const float body_y = head.y + 56 * u;
    const float body_h = panel.h - 140 * u;
    const float left_w = panel.w * 0.50f - 28 * u;
    const float right_w = panel.w - left_w - 64 * u;
    const ntr::Rect left{panel.x + 24 * u, body_y, left_w, body_h};
    const ntr::Rect right{left.x + left.w + 16 * u, body_y, right_w, body_h};

    gl.round_rect(left, 10 * u, kCardBg);
    gl.round_rect(left, 10 * u, kEdge, 1 * u);
    gl.round_rect(right, 10 * u, kCardBg);
    gl.round_rect(right, 10 * u, kEdge, 1 * u);

    // Left column: Menu rows
    const auto rows = host.coordinator().menu().rows();
    const float row_h = 38 * u;
    float ry = left.y + 12 * u;
    for (size_t i = 0; i < rows.size(); ++i) {
        if (ry + row_h > left.y + left.h - 8 * u) break;
        const ntr::Rect rr{left.x + 10 * u, ry, left.w - 20 * u, row_h - 4 * u};
        const bool focused = (int(i) == hub_focus_);
        gl.round_rect(rr, 7 * u, focused ? kSelection : kSubBg);
        if (focused) gl.round_rect(rr, 7 * u, accent, 1.5f * u);
        gl.ui_text(rr.x + 14 * u, rr.y + rr.h * 0.5f, 15 * u, rows[i].label,
                   rows[i].enabled ? kText : kDisabled, 0);

        const float chip_w = std::min(190 * u, rr.w * 0.46f);
        const ntr::Rect chip{rr.x + rr.w - chip_w - 8 * u, rr.y + 4 * u, chip_w, rr.h - 8 * u};
        draw_pill(gl, chip, 6 * u, kChip, focused ? kBrass : kEdge, "<  " + rows[i].value_text + "  >", 14 * u,
                  focused ? kBrass : accent);

        hits_.push_back({rr, kHitHubRow, int(i)});
        hits_.push_back({{chip.x, chip.y, chip.w * 0.35f, chip.h}, kHitHubRowLeft, int(i)});
        hits_.push_back({{chip.x + chip.w * 0.65f, chip.y, chip.w * 0.35f, chip.h}, kHitHubRowRight, int(i)});
        ry += row_h;
    }

    // Right column: Level description + Best Time + Boss Roster
    const auto cfg = host.coordinator().menu().build_config();
    const std::string cat_key = remaster::boss_rush::BossRushRecordStore::make_category_key(
        host.game(), cfg.mode, cfg.preset, cfg.practice_boss_id, cfg.order);
    const auto* rec = host.coordinator().records().find(cat_key);

    float cy = right.y + 16 * u;
    gl.ui_text(right.x + 16 * u, cy, 14 * u, "LEVEL & BEST TIME", kBrass, 0);
    cy += 22 * u;
    gl.ui_text(right.x + 16 * u, cy, 13 * u, preset_blurb(cfg.preset), kMuted, 0);
    cy += 26 * u;

    // Best time banner
    const ntr::Rect pb_box{right.x + 14 * u, cy, right.w - 28 * u, 42 * u};
    gl.round_rect(pb_box, 8 * u, kSubBg);
    gl.round_rect(pb_box, 8 * u, rec && rec->has_pb ? kBrass : kEdge, 1.2f * u);
    if (rec && rec->has_pb) {
        const std::string pb_t = remaster::boss_rush::BossRushTimer::format_igt(rec->pb_total_frames);
        char pb_line[128];
        std::snprintf(pb_line, sizeof pb_line, "Best  %s   •   Hearts lost %.2f", pb_t.c_str(),
                      double(rec->pb_damage_quarter_hearts) / 4.0);
        gl.ui_text(pb_box.x + 14 * u, pb_box.y + pb_box.h * 0.5f, 15 * u, pb_line, kGold, 0);
    } else {
        gl.ui_text(pb_box.x + 14 * u, pb_box.y + pb_box.h * 0.5f, 14 * u,
                   "No best time yet for this level", kMuted, 0);
    }
    cy += 54 * u;

    // Last Attempt card (shows which boss the player reached and died on last time)
    const auto last_att = host.last_attempt();
    if (last_att.valid) {
        const ntr::Rect la_box{right.x + 14 * u, cy, right.w - 28 * u, 30 * u};
        gl.round_rect(la_box, 7 * u, kSubBg);
        gl.round_rect(la_box, 7 * u, last_att.won ? kAhead : kDanger, 1.0f * u);
        gl.ui_text(la_box.x + 12 * u, la_box.y + la_box.h * 0.5f, 12 * u,
                   last_att.summary_line(), last_att.won ? kAhead : kBehind, 0);
        cy += 38 * u;
    }

    // Boss Roster list (clickable to jump straight into Practice Mode)
    gl.ui_text(right.x + 16 * u, cy, 13 * u, "BOSS ROSTER  (click any boss to Practice)", accent, 0);
    cy += 18 * u;

    const auto& bosses = host.coordinator().manifest().bosses;
    const int cols = 2;
    const float gap = 8 * u;
    const float card_w = (right.w - 28 * u - gap) * 0.5f;
    const float card_h = 34 * u;
    for (size_t i = 0; i < bosses.size(); ++i) {
        const int row_i = int(i) / cols;
        const int col_i = int(i) % cols;
        const float bx = right.x + 14 * u + float(col_i) * (card_w + gap);
        const float by = cy + float(row_i) * (card_h + 6 * u);
        if (by + card_h > right.y + right.h - 10 * u) break;

        const bool selected_practice =
            (cfg.mode == remaster::boss_rush::BossRushMode::Practice && cfg.practice_boss_id == bosses[i].boss_id);
        const ntr::Rect card{bx, by, card_w, card_h};
        gl.round_rect(card, 6 * u, selected_practice ? kSelection : kSubBg);
        gl.round_rect(card, 6 * u, selected_practice ? kBrass : kEdge, 1 * u);

        char title[96];
        std::snprintf(title, sizeof title, "%d. %s", bosses[i].order, bosses[i].name.c_str());
        gl.ui_text(card.x + 10 * u, card.y + card.h * 0.5f, 13 * u, title,
                   selected_practice ? kBrass : kText, 0);

        if (rec) {
            if (auto it = rec->best_segments.find(bosses[i].boss_id); it != rec->best_segments.end()) {
                gl.ui_text(card.x + card.w - 8 * u, card.y + card.h * 0.5f, 12 * u,
                           remaster::boss_rush::BossRushTimer::format_igt(it->second), kGold, 2);
            }
        }
        hits_.push_back({card, kHitHubBossCard, int(i)});
    }

    // Footer: Error line + Launch button
    const float foot_y = panel.y + panel.h - 56 * u;
    if (!status_error_.empty()) {
        gl.ui_text(panel.x + 24 * u, foot_y + 18 * u, 14 * u, "Error: " + status_error_, kDanger, 0);
    } else {
        gl.ui_text(panel.x + 24 * u, foot_y + 18 * u, 13 * u,
                   "Up/Down: Select   Left/Right: Change   Enter/A: Start   Esc/B: Back", kMuted, 0);
    }

    const bool launch_focused = (hub_focus_ == int(rows.size()));
    const ntr::Rect launch_btn{panel.x + panel.w - 244 * u, foot_y, 220 * u, 40 * u};
    const std::string launch_label =
        (cfg.mode == remaster::boss_rush::BossRushMode::Practice) ? "START BOSS FIGHT" : "START BOSS RUSH";
    draw_pill(gl, launch_btn, 9 * u, launch_focused ? kBrass : accent, launch_focused ? kText : kBrass,
              launch_label, 16 * u, kInk);
    hits_.push_back({launch_btn, kHitHubLaunch, 0});
}

void BossRushUi::draw_live_hud(GlPresenter& gl, const ntr::boss_rush_host::BossRushHost& host, float win_w,
                               float win_h, float u, uint32_t accent, bool dual_screen) {
    // Plain dark loading curtain during same-course bounce reload so the intermediate
    // stop never flashes on screen.
    if (host.show_ready_curtain()) {
        gl.fill({0, 0, win_w, win_h}, kCardBg);
        const std::string boss_name = host.current_boss_name();
        const std::string msg = boss_name.empty() ? "Get ready" : ("Get ready: " + boss_name);
        gl.ui_text(win_w * 0.5f, win_h * 0.5f, 24 * u, msg, kText, 1);
        return;
    }

    const auto hud_rect = remaster::boss_rush::compute_hud_rect(win_w, win_h, dual_screen,
                                                                remaster::boss_rush::HudCorner::TopRight, u);
    const auto vm = host.live_hud_view(4);
    const std::string banner = host.status_banner();

    // Top-center Boss Rush Mode header bar (replaces "DEV SANDBOX SAVE" while Boss Rush is active):
    // Shows [BOSS RUSH ALPHA] badge + "Boss Rush - <Boss Name> - <Timer>".
    {
        const std::string mode_tag = "BOSS RUSH ALPHA";
        const std::string center_text = host.top_bar_text();
        const float tag_w = ui_text_width(11 * u, mode_tag) + 18 * u;
        const float txt_w = ui_text_width(14 * u, center_text) + 24 * u;
        const float total_w = std::min(win_w - 24 * u, tag_w + txt_w + 14 * u);
        const float bar_h = 28 * u;
        const ntr::Rect bar{(win_w - total_w) * 0.5f, 6 * u, total_w, bar_h};
        gl.soft_shadow(bar, 8 * u, 0x88000000u);
        gl.round_rect(bar, 7 * u, kHudBg);
        gl.round_rect(bar, 7 * u, kBrass, 1.5f * u);
        const ntr::Rect badge_r{bar.x + 4 * u, bar.y + 4 * u, tag_w, bar_h - 8 * u};
        draw_pill(gl, badge_r, 5 * u, kBrass, 0, mode_tag, 11 * u, kInk);
        gl.ui_text(badge_r.x + badge_r.w + 12 * u, bar.y + bar_h * 0.5f, 14 * u, center_text, kText, 0);
    }

    // Secondary status pill (e.g. "Choose your save file" / "Go back to Blaaz").
    if (!banner.empty()) {
        const float bw = std::clamp(ui_text_width(14 * u, banner) + 32 * u, 210 * u, win_w * 0.72f);
        const ntr::Rect b{(win_w - bw) * 0.5f, 40 * u, bw, 28 * u};
        gl.soft_shadow(b, 6 * u, 0x80000000u);
        draw_pill(gl, b, 7 * u, kHudBg, accent, banner, 14 * u, kText);
    }

    if (!vm.visible || times_hidden_) return;

    const float row_h = 22 * u;
    const float card_h = 74 * u + float(vm.rows.size()) * row_h + 10 * u;
    const float box_h = std::min(card_h, std::max(1.0f, win_h - hud_rect.y - 8 * u));
    const auto clear = remaster::boss_rush::keep_hud_clear({hud_rect.x, hud_rect.y, hud_rect.w, box_h},
                                                           {minimap_.x, minimap_.y, minimap_.w, minimap_.h}, win_w, win_h, 8 * u);
    const ntr::Rect box{clear.x, clear.y, clear.w, clear.h};
    gl.soft_shadow(box, 10 * u, 0x88000000u);
    gl.round_rect(box, 10 * u, kHudBg);
    gl.round_rect(box, 10 * u, vm.paused ? kMuted : accent, 1.5f * u);

    float y = box.y + 18 * u;
    // Title + progress
    gl.ui_text(box.x + 12 * u, y, 13 * u, vm.title, accent, 0);
    gl.ui_text(box.x + box.w - 12 * u, y, 13 * u, vm.progress_text, kBrass, 2);
    y += 26 * u;

    // Big live timer + damage
    gl.ui_text(box.x + 12 * u, y, 22 * u, vm.igt_text, vm.paused ? kMuted : kText, 0);
    gl.ui_text(box.x + box.w - 12 * u, y, 13 * u,
               vm.paused ? "PAUSED" : (vm.ranked ? vm.damage_text : "UNRANKED"),
               vm.paused ? kMuted : (vm.ranked ? kMuted : kBehind), 2);
    y += 22 * u;

    // Divider line
    gl.fill({box.x + 10 * u, y, box.w - 20 * u, 1 * u}, kEdge);
    y += 14 * u;

    // Boss time rows: cleared bosses show fight time + cumulative ahead/behind delta
    // (green '-' / red '+'); running boss shows fight time + live '+' when behind
    // or best run's target time while still ahead. No dashes/zeros when no best run.
    for (const auto& r : vm.rows) {
        if (r.is_current) {
            gl.round_rect({box.x + 6 * u, y - 10 * u, box.w - 12 * u, 20 * u}, 4 * u, kSelection);
        }
        const uint32_t name_col = r.is_current ? kBrass : (r.is_cleared ? kMuted : kText);
        gl.ui_text(box.x + 14 * u, y, 13 * u, r.boss_name, name_col, 0);

        const float right_x = box.x + box.w - 12 * u;
        if (r.has_delta && !r.delta_text.empty()) {
            const uint32_t d_col = r.is_ahead ? kAhead : kBehind;
            const float dw = gl.ui_text(right_x, y, 12 * u, r.delta_text, d_col, 2);
            if (!r.time_text.empty()) {
                gl.ui_text(right_x - dw - 8 * u, y, 12 * u, r.time_text, kText, 2);
            }
        } else if (r.is_current && !r.target_text.empty()) {
            const float tw = gl.ui_text(right_x, y, 12 * u, r.target_text, kMuted, 2);
            if (!r.time_text.empty()) {
                gl.ui_text(right_x - tw - 8 * u, y, 12 * u, r.time_text, kText, 2);
            }
        } else if (!r.time_text.empty()) {
            gl.ui_text(right_x, y, 12 * u, r.time_text, r.is_current ? kText : kMuted, 2);
        }
        y += row_h;
    }
}

void BossRushUi::draw_next_boss_modal(GlPresenter& gl, const ntr::boss_rush_host::BossRushHost& host, float win_w,
                                      float win_h, float u, uint32_t accent) {
    gl.fill({0, 0, win_w, win_h}, kScrim);

    const auto card = host.next_boss_card();
    const bool has_run_line = !card.run_delta_line.empty();
    const float pw = std::min(win_w - 48 * u, 500 * u);
    const float stats_h = has_run_line ? 118 * u : 92 * u;
    const float ph = (has_run_line ? 338.0f : 312.0f) * u;
    const ntr::Rect panel{(win_w - pw) * 0.5f, (win_h - ph) * 0.5f, pw, ph};
    gl.soft_shadow(panel, 18 * u, 0xBB000000u);
    gl.round_rect(panel, 14 * u, kPanel);
    gl.round_rect(panel, 14 * u, accent, 2 * u);

    const std::string heading = card.defeated_boss_name.empty() ? "Boss defeated" : (card.defeated_boss_name + " defeated");
    gl.ui_text(panel.x + panel.w * 0.5f, panel.y + 34 * u, 22 * u, heading, kBrass, 1);

    const ntr::Rect stats{panel.x + 24 * u, panel.y + 62 * u, panel.w - 48 * u, stats_h};
    gl.round_rect(stats, 10 * u, kCardBg);
    gl.round_rect(stats, 10 * u, kEdge, 1 * u);

    if (!card.this_fight_line.empty()) {
        const uint32_t fight_col = card.has_fight_delta ? (card.fight_is_ahead ? kAhead : kBehind) : kText;
        gl.ui_text(stats.x + 16 * u, stats.y + 22 * u, 14 * u, card.this_fight_line, fight_col, 0);
    } else {
        gl.ui_text(stats.x + 16 * u, stats.y + 22 * u, 13 * u, "Fight time", kMuted, 0);
        gl.ui_text(stats.x + stats.w - 16 * u, stats.y + 22 * u, 15 * u, card.fight_time_text, kText, 2);
    }

    gl.ui_text(stats.x + 16 * u, stats.y + 48 * u, 13 * u, "Total time", kMuted, 0);
    gl.ui_text(stats.x + stats.w - 16 * u, stats.y + 48 * u, 15 * u, card.total_time_text, kBrass, 2);

    gl.ui_text(stats.x + 16 * u, stats.y + 74 * u, 13 * u, "Hearts left", kMuted, 0);
    gl.ui_text(stats.x + stats.w - 16 * u, stats.y + 74 * u, 15 * u, card.hearts_left_text, kText, 2);

    if (has_run_line) {
        const uint32_t run_col = card.run_is_ahead ? kAhead : kBehind;
        gl.ui_text(stats.x + 16 * u, stats.y + 100 * u, 13 * u, card.run_delta_line, run_col, 0);
    }

    const float next_y = stats.y + stats.h + 24 * u;
    gl.ui_text(panel.x + panel.w * 0.5f, next_y, 15 * u,
               "Next: " + card.next_boss_name, accent, 1);

    const ntr::Rect next_btn{panel.x + 32 * u, next_y + 26 * u, panel.w - 64 * u, 40 * u};
    const ntr::Rect end_btn{panel.x + 32 * u, next_y + 76 * u, panel.w - 64 * u, 40 * u};
    draw_pill(gl, next_btn, 8 * u, next_boss_focus_ == 0 ? kBrass : kSubBg,
              next_boss_focus_ == 0 ? kText : kEdge, "Next boss", 15 * u,
              next_boss_focus_ == 0 ? kInk : kText);
    draw_pill(gl, end_btn, 8 * u, next_boss_focus_ == 1 ? kDanger : kSubBg,
              next_boss_focus_ == 1 ? kText : kEdge, "End run", 15 * u,
              next_boss_focus_ == 1 ? kInk : kText);
    hits_.push_back({next_btn, kHitNextBossBtn, 0});
    hits_.push_back({end_btn, kHitNextBossBtn, 1});
}

void BossRushUi::draw_death_modal(GlPresenter& gl, const ntr::boss_rush_host::BossRushHost& host, float win_w,
                                  float win_h, float u, uint32_t accent) {
    // Defeat now uses the unified Results screen.
    draw_summary(gl, host, win_w, win_h, u, accent, 0);
}

void BossRushUi::draw_summary(GlPresenter& gl, const ntr::boss_rush_host::BossRushHost& /*host*/, float win_w,
                              float win_h, float u, uint32_t accent, uint64_t /*now_ms*/) {
    gl.fill({0, 0, win_w, win_h}, kScrim);

    const float pw = std::min(win_w - 48 * u, 760 * u);
    const float ph = std::min(win_h - 48 * u, 590 * u);  // (a whole run's ten rows)
    const ntr::Rect panel{(win_w - pw) * 0.5f, (win_h - ph) * 0.5f, pw, ph};
    gl.soft_shadow(panel, 20 * u, 0xBB000000u);
    gl.round_rect(panel, 14 * u, kPanel);
    gl.round_rect(panel, 14 * u, last_summary_.won ? kBrass : kDanger, 2 * u);

    // Header: Win or defeat title + subtitle (level, hearts, boss order) + optional "New best time!" badge.
    gl.ui_text(panel.x + 28 * u, panel.y + 34 * u, 23 * u, last_summary_.title,
               last_summary_.won ? kText : kDanger, 0);
    const std::string sub = !last_summary_.subtitle.empty()
                                ? last_summary_.subtitle
                                : (last_summary_.mode_label + "  •  " + last_summary_.preset_label);
    gl.ui_text(panel.x + 28 * u, panel.y + 62 * u, 13 * u, sub, kMuted, 0);

    if (last_summary_.won && last_summary_.is_new_pb) {
        const std::string badge = "New best time!";
        const float bw = ui_text_width(13 * u, badge) + 26 * u;
        const ntr::Rect pb_pill{panel.x + panel.w - bw - 24 * u, panel.y + 22 * u, bw, 30 * u};
        draw_pill(gl, pb_pill, 15 * u, kGold, kText, badge, 13 * u, kInk);
    }

    // Hero KPI strip: Total time, difference to best run (when available), total hearts lost.
    const ntr::Rect kpi{panel.x + 24 * u, panel.y + 88 * u, panel.w - 48 * u, 56 * u};
    gl.round_rect(kpi, 10 * u, kCardBg);
    gl.round_rect(kpi, 10 * u, kEdge, 1 * u);

    gl.ui_text(kpi.x + 20 * u, kpi.y + 18 * u, 12 * u, "TIME", kMuted, 0);
    gl.ui_text(kpi.x + 20 * u, kpi.y + 39 * u, 22 * u, last_summary_.total_igt_text, kBrass, 0);

    if (last_summary_.has_total_delta && !last_summary_.total_delta_text.empty()) {
        const float col2_x = kpi.x + kpi.w * 0.38f;
        gl.ui_text(col2_x, kpi.y + 18 * u, 12 * u, "VS BEST", kMuted, 0);
        gl.ui_text(col2_x, kpi.y + 39 * u, 20 * u, last_summary_.total_delta_text,
                   last_summary_.total_is_ahead ? kAhead : kBehind, 0);
    }

    const float col3_x = kpi.x + kpi.w * (last_summary_.has_total_delta ? 0.68f : 0.55f);
    gl.ui_text(col3_x, kpi.y + 18 * u, 12 * u, "HEARTS LOST", kMuted, 0);
    gl.ui_text(col3_x, kpi.y + 39 * u, 20 * u, last_summary_.damage_hearts_text + " hearts", kText, 0);

    // Per-boss breakdown table (scrollable by keyboard, controller, mouse, and touch).
    const ntr::Rect tbl{panel.x + 24 * u, kpi.y + kpi.h + 14 * u, panel.w - 48 * u, panel.h - 234 * u};
    gl.round_rect(tbl, 10 * u, kCardBg);
    gl.round_rect(tbl, 10 * u, kEdge, 1 * u);

    const float col_time_x = tbl.x + tbl.w - 220 * u;
    const float col_diff_x = tbl.x + tbl.w - 118 * u;
    const float col_hearts_x = tbl.x + tbl.w - 18 * u;

    float sy = tbl.y + 20 * u;
    gl.ui_text(tbl.x + 16 * u, sy, 12 * u, "BOSS", kMuted, 0);
    gl.ui_text(col_time_x, sy, 12 * u, "TIME", kMuted, 2);
    gl.ui_text(col_diff_x, sy, 12 * u, "VS BEST", kMuted, 2);
    gl.ui_text(col_hearts_x, sy, 12 * u, "HEARTS LOST", kMuted, 2);
    sy += 14 * u;
    gl.fill({tbl.x + 12 * u, sy, tbl.w - 24 * u, 1 * u}, kEdge);
    sy += 20 * u;

    const int total_rows = int(last_summary_.splits.size());
    int max_rows = std::max(1, int((tbl.h - 48 * u) / (30 * u)));
    if (total_rows > max_rows) max_rows = std::max(1, int((tbl.h - 74 * u) / (30 * u)));  // (Up and Down below them)
    summary_max_rows_ = max_rows;
    const int max_scroll = std::max(0, total_rows - max_rows);
    summary_scroll_ = std::clamp(summary_scroll_, 0, max_scroll);
    const int start = summary_scroll_;

    for (int i = start; i < total_rows && i < start + max_rows; ++i) {
        const auto& s = last_summary_.splits[size_t(i)];
        if ((i - start) % 2 == 1) {
            gl.fill({tbl.x + 8 * u, sy - 13 * u, tbl.w - 16 * u, 28 * u}, 0x4416222Eu);
        }
        gl.ui_text(tbl.x + 16 * u, sy, 14 * u, s.boss_name, s.is_lost ? kDanger : kText, 0);
        gl.ui_text(col_time_x, sy, 14 * u, s.time_text, s.is_lost ? kMuted : kText, 2);
        if (s.is_lost) {
            gl.ui_text(col_diff_x, sy, 13 * u, "Lost", kDanger, 2);
        } else if (s.has_delta && !s.delta_text.empty()) {
            const uint32_t d_col = s.is_ahead ? kAhead : kBehind;
            gl.ui_text(col_diff_x, sy, 14 * u, s.delta_text, d_col, 2);
        }
        gl.ui_text(col_hearts_x, sy, 13 * u, s.hearts_lost_text,
                   s.hearts_lost_qh > 0 ? kBehind : kMuted, 2);
        sy += 30 * u;
    }

    // Touch / mouse scroll buttons when the boss list exceeds the visible window.
    if (max_scroll > 0) {
        const float sb_w = 56 * u;
        const float sb_h = 22 * u;
        const float sb_y = tbl.y + tbl.h - sb_h - 6 * u;
        const ntr::Rect up_btn{tbl.x + tbl.w - sb_w * 2.0f - 18 * u, sb_y, sb_w, sb_h};
        const ntr::Rect dn_btn{tbl.x + tbl.w - sb_w - 10 * u, sb_y, sb_w, sb_h};
        draw_pill(gl, up_btn, 5 * u, kSubBg, summary_scroll_ > 0 ? accent : kEdge, "Up", 11 * u,
                  summary_scroll_ > 0 ? kText : kDisabled);
        draw_pill(gl, dn_btn, 5 * u, kSubBg, summary_scroll_ < max_scroll ? accent : kEdge, "Down", 11 * u,
                  summary_scroll_ < max_scroll ? kText : kDisabled);
        if (summary_scroll_ > 0) hits_.push_back({up_btn, kHitSummaryScrollUp, 0});
        if (summary_scroll_ < max_scroll) hits_.push_back({dn_btn, kHitSummaryScrollDown, 0});
    }

    // Bottom action buttons ("Start over" / "Try again" and "Exit to your save")
    const float by = panel.y + panel.h - 56 * u;
    const float bw = 210 * u;
    const ntr::Rect again_btn{panel.x + panel.w * 0.5f - bw - 10 * u, by, bw, 40 * u};
    const ntr::Rect exit_btn{panel.x + panel.w * 0.5f + 10 * u, by, bw, 40 * u};
    const std::string retry_lbl = last_summary_.retry_label.empty() ? "Start over" : last_summary_.retry_label;
    const std::string exit_lbl = last_summary_.exit_label.empty() ? "Exit to your save" : last_summary_.exit_label;
    draw_pill(gl, again_btn, 8 * u, summary_focus_ == 0 ? kBrass : kSubBg,
              summary_focus_ == 0 ? kText : kEdge, retry_lbl, 15 * u, summary_focus_ == 0 ? kInk : kText);
    draw_pill(gl, exit_btn, 8 * u, summary_focus_ == 1 ? accent : kSubBg,
              summary_focus_ == 1 ? kText : kEdge, exit_lbl, 15 * u, summary_focus_ == 1 ? kInk : kText);
    hits_.push_back({again_btn, kHitSummaryBtn, 0});
    hits_.push_back({exit_btn, kHitSummaryBtn, 1});
}

}  // namespace ntr::boss_rush_ui
