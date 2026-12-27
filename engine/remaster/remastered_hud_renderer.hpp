// Native Remastered HUD Overlay (Phase 4).
// Renders strictly AFTER 3D + Post-FX + 2D compositing with DPI scaling and safe margins.
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#pragma once

#include <cstdint>

#include "hud_state.hpp"

namespace ntr::remaster {

struct HudRectF {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;

    constexpr bool contains(float px, float py) const noexcept {
        return px >= x && px <= x + w && py >= y && py <= y + h;
    }
};

struct HudRenderConfig {
    HudMode mode = HudMode::Classic;  // Default Classic (0.0 ms overhead)
    float dpi_scale = 1.0f;
    float hud_safe_margin = 0.0f;     // Extra margin in logical px (Android notches / TV overscan)
    bool physical_dual_screen = false; // Auto-hides Engine B minimap on AYN Thor etc.
    bool dock_expanded = false;       // Bottom-center slide-up item dock state
};

struct HudLayout {
    bool visible = false;
    HudRectF hearts_rupees{};
    HudRectF minimap{};
    bool show_minimap = false;
    HudRectF equipped_item{};
    HudRectF item_dock{};
};

class RemasteredHudRenderer {
public:
    void setConfig(const HudRenderConfig& cfg) noexcept { config_ = cfg; }
    const HudRenderConfig& config() const noexcept { return config_; }

    // Computes DPI- and safe-margin-adjusted HUD layout.
    // Returns visible=false immediately in Classic mode or when DS HUD is not suppressed.
    HudLayout computeLayout(float viewport_w, float viewport_h, const GameHudState& state) const noexcept;

    // Returns true if a pointer/touch event at (px, py) hits the slide-up item dock.
    // Never swallows stylus aiming outside the dock rect.
    bool hitTestItemDock(float px,
                         float py,
                         float viewport_w,
                         float viewport_h,
                         const GameHudState& state) const noexcept;

    // Renders the native HUD overlay strictly after 3D + Post-FX + 2D compositing.
    // Returns false (0.0 ms no-op) in Classic mode or when blocked by menus/maps/dialogue.
    bool render(float viewport_w, float viewport_h, const GameHudState& state) const noexcept;

private:
    HudRenderConfig config_{};
};

}  // namespace ntr::remaster
