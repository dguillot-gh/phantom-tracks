// Shared Remastered HUD state, gameplay gating, and non-destructive DS 2D culling rules (Phase 4).
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#pragma once

#include <cstdint>

#include "i_hud_compositor_hook.hpp"

namespace ntr::remaster {

enum class HudMode : uint8_t {
    Classic    = 0,  // Default: raw DS 2D rendering, 0.0 ms overhead
    Remastered = 1,  // Native HUD overlay + safe BG/OAM culling during active gameplay
};

struct GameplayContext {
    bool in_active_gameplay = false;
    bool title_screen = false;
    bool pause_or_inventory = false;
    bool chart_or_map = false;
    bool touch_puzzle = false;
    bool dialogue = false;
    bool cutscene = false;

    constexpr bool blocks_hud_suppression() const noexcept {
        return !in_active_gameplay || title_screen || pause_or_inventory ||
               chart_or_map || touch_puzzle || dialogue || cutscene;
    }
};

struct GameHudState {
    int32_t hp = 0;
    int32_t max_hp = 0;
    int32_t rupees = 0;
    uint32_t equipped_item_id = 0;
    GameplayContext context{};
    bool suppress_ds_hud = false;  // True ONLY when active gameplay allows safe DS HUD suppression

    constexpr bool shouldSuppress(HudMode mode) const noexcept {
        return mode == HudMode::Remastered &&
               context.in_active_gameplay &&
               !context.blocks_hud_suppression() &&
               suppress_ds_hud;
    }
};

// DS Engine A HUD corner bounding boxes (256x192 DS coordinates).
struct HudCornerRect {
    int x0 = 0;
    int y0 = 0;
    int x1 = 0;
    int y1 = 0;

    constexpr bool contains(int x, int y) const noexcept {
        return x >= x0 && x < x1 && y >= y0 && y < y1;
    }
};

inline constexpr HudCornerRect kCornerTopLeftHeartsRupees{0, 0, 96, 48};
inline constexpr HudCornerRect kCornerTopRightItem{184, 0, 256, 56};
inline constexpr HudCornerRect kCornerBottomRightMenu{184, 144, 256, 192};

inline constexpr bool is_in_hud_corner(int x, int y) noexcept {
    return kCornerTopLeftHeartsRupees.contains(x, y) ||
           kCornerTopRightItem.contains(x, y) ||
           kCornerBottomRightMenu.contains(x, y);
}

// Non-destructive OAM sprite cull check:
// ONLY cull Engine A sprites when obj_priority <= 1 AND inside a HUD corner bound.
inline constexpr bool should_cull_oam_sprite(HudMode mode,
                                             const GameHudState& state,
                                             int engine,
                                             int obj_priority,
                                             int x,
                                             int y) noexcept {
    if (!state.shouldSuppress(mode) || engine != 0) {
        return false;
    }
    return obj_priority <= 1 && is_in_hud_corner(x, y);
}

// Builds a safe HudCullRule for IHudCompositorHook.
// HARD SAFETY RULE: BG0 (3D) bit 0 is ALWAYS kept 0 (never culled).
inline constexpr HudCullRule build_safe_hud_cull_rule(HudMode mode,
                                                      const GameHudState& state,
                                                      uint8_t requested_hud_bg_mask = 0x02u) noexcept {
    HudCullRule rule{};
    if (!state.shouldSuppress(mode)) {
        rule.enabled = false;
        return rule;
    }
    rule.enabled = true;
    rule.engine = 0;  // Engine A only
    // Never mask bit 0 (BG0 = 3D)! Only allow BG1..BG3.
    rule.cull_bg_mask = static_cast<uint8_t>(requested_hud_bg_mask & 0x0Eu);
    rule.cull_sprites = true;
    rule.max_obj_priority = 1;     // (as should_cull_oam_sprite: world sprites stay)
    rule.hud_corners_only = true;
    rule.x0 = 0;
    rule.y0 = 0;
    rule.x1 = 256;
    rule.y1 = 192;
    return rule;
}

inline void apply_hud_cull_hook(IHudCompositorHook& hook,
                                HudMode mode,
                                const GameHudState& state,
                                uint8_t requested_hud_bg_mask = 0x02u) {
    if (!state.shouldSuppress(mode)) {
        hook.clearCullRules();
        return;
    }
    hook.setCullRule(build_safe_hud_cull_rule(mode, state, requested_hud_bg_mask));
}

}  // namespace ntr::remaster
