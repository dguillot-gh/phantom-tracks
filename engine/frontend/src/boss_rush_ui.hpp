// Custom player-facing Boss Rush UI for Phantom Tracks (PC & handheld OpenGL / GLES).
// Styled in the engine's "chart and rail" theme (ink navy panels, brass trim, sea cyan for PH,
// signal green for ST) using GlPresenter primitives with full gamepad, keyboard, and mouse support.
#pragma once

#include <SDL3/SDL.h>

#include <cstdint>
#include <string>
#include <vector>

#include "boss_rush_hud.hpp"
#include "boss_rush_menu.hpp"
#include "boss_rush_types.hpp"
#include "gl_present.hpp"

namespace ntr::boss_rush_host {
class BossRushHost;
}

namespace ntr::boss_rush_ui {

enum class Screen : uint8_t {
    None,           // No modal open (live split HUD still renders while a run is active)
    Hub,            // Pre-run Boss Rush Hub (mode, preset, boss roster, best times, Begin button)
    NextBossModal,  // Between-boss victory card (Next boss / End run)
    DeathModal,     // Legacy enum value retained for ABI compatibility; defeat uses Summary
    Summary,        // End-of-run results card (shown after final boss win and after death)
};

enum class UiAction : uint8_t {
    None,
    Closed,
    StartedRun,
    NextBoss,
    RetryBoss,
    RetryGauntlet,
    ExitToSave,
};

struct HitZone {
    ntr::Rect rect{};
    int kind = 0;   // internal tag
    int index = 0;  // row / button / boss index
};

class BossRushUi {
public:
    void open_hub(ntr::boss_rush_host::BossRushHost& host);
    void open_next_boss_modal();
    void open_death_modal();
    void open_summary(const remaster::boss_rush::RunSummaryCard& card);
    void close();

    Screen screen() const { return screen_; }
    bool blocks_gameplay() const { return screen_ != Screen::None; }

    // Syncs modal state with host transitions (opens Summary on both win and defeat,
    // and NextBossModal between gauntlet bosses). Call once per frame on the UI/main thread.
    void sync_with_host(ntr::boss_rush_host::BossRushHost& host);

    // Keyboard / gamepad input (mapped to SDL_Scancode as in menu.hpp).
    UiAction handle_key(SDL_Scancode key, ntr::boss_rush_host::BossRushHost& host);
    // Mouse / touch click in window pixels.
    UiAction handle_click(float x, float y, ntr::boss_rush_host::BossRushHost& host);

    // Draws either the active modal (Hub / NextBossModal / Summary) or the live HUD / ready curtain.
    void draw(GlPresenter& gl, const ntr::boss_rush_host::BossRushHost& host, float win_w, float win_h,
              bool dual_screen, uint64_t now_ms);

    // Where the minimap is drawn (empty: not shown): the panel of times keeps off it. For the thread that draws.
    void set_minimap(const ntr::Rect& r) { minimap_ = r; }

    // The panel of times is not drawn (the game's pause screen is up, and the panel would cover its buttons). The run
    // and its clock go on as they were, and the bar at the top stays. For the thread that draws.
    void set_times_hidden(bool hidden) { times_hidden_ = hidden; }

    // Computes a deterministic S / A / B / C rank from damage taken (quarter-hearts) and ranked status.
    static const char* compute_rank(int damage_qh, bool ranked);

private:
    ntr::Rect minimap_{};
    bool times_hidden_ = false;
    void draw_hub(GlPresenter& gl, const ntr::boss_rush_host::BossRushHost& host, float win_w, float win_h,
                  float u, uint32_t accent, uint64_t now_ms);
    void draw_live_hud(GlPresenter& gl, const ntr::boss_rush_host::BossRushHost& host, float win_w, float win_h,
                       float u, uint32_t accent, bool dual_screen);
    void draw_next_boss_modal(GlPresenter& gl, const ntr::boss_rush_host::BossRushHost& host, float win_w,
                              float win_h, float u, uint32_t accent);
    void draw_death_modal(GlPresenter& gl, const ntr::boss_rush_host::BossRushHost& host, float win_w, float win_h,
                          float u, uint32_t accent);
    void draw_summary(GlPresenter& gl, const ntr::boss_rush_host::BossRushHost& host, float win_w, float win_h,
                      float u, uint32_t accent, uint64_t now_ms);

    UiAction activate_hub_focus(ntr::boss_rush_host::BossRushHost& host);
    void step_hub_focus(int dir, ntr::boss_rush_host::BossRushHost& host);
    UiAction activate_next_boss_button(int idx, ntr::boss_rush_host::BossRushHost& host);
    UiAction activate_death_button(int idx, ntr::boss_rush_host::BossRushHost& host);
    UiAction activate_summary_button(int idx, ntr::boss_rush_host::BossRushHost& host);

    Screen screen_ = Screen::None;
    int hub_focus_ = 0;        // 0..N-1 config rows, N = Launch button
    int next_boss_focus_ = 0;  // 0 = Next boss, 1 = End run
    int death_focus_ = 0;      // 0..1
    int summary_focus_ = 0;    // 0 = Start over / Try again, 1 = Exit to your save
    int summary_scroll_ = 0;
    int summary_max_rows_ = 6;
    remaster::boss_rush::RunSummaryCard last_summary_{};
    bool next_boss_modal_shown_for_current_clear_ = false;
    bool death_modal_shown_for_current_death_ = false;
    bool summary_shown_for_current_finish_ = false;
    std::string status_error_;
    std::vector<HitZone> hits_;
};

}  // namespace ntr::boss_rush_ui
