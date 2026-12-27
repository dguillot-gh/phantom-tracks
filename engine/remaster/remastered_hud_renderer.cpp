// Implementation of Native Remastered HUD Overlay (Phase 4).
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#include "remastered_hud_renderer.hpp"

#include <algorithm>

namespace ntr::remaster {

HudLayout RemasteredHudRenderer::computeLayout(float viewport_w,
                                               float viewport_h,
                                               const GameHudState& state) const noexcept {
    HudLayout layout{};
    if (!state.shouldSuppress(config_.mode) || viewport_w <= 0.0f || viewport_h <= 0.0f) {
        return layout;
    }

    const float dpi = std::max(0.5f, config_.dpi_scale);
    const float margin = (16.0f + std::max(0.0f, config_.hud_safe_margin)) * dpi;

    layout.visible = true;

    // Top-left: crisp hearts + rupee counter.
    layout.hearts_rupees = HudRectF{margin, margin, 220.0f * dpi, 56.0f * dpi};

    // Top-right: ROM-baked equipped item icon + cropped Engine B minimap (auto-hidden on physical dual-screen).
    const float item_size = 64.0f * dpi;
    layout.equipped_item = HudRectF{viewport_w - margin - item_size, margin, item_size, item_size};

    layout.show_minimap = !config_.physical_dual_screen;
    if (layout.show_minimap) {
        const float map_w = 144.0f * dpi;
        const float map_h = 108.0f * dpi;
        layout.minimap = HudRectF{
            layout.equipped_item.x - 12.0f * dpi - map_w,
            margin,
            map_w,
            map_h,
        };
    }

    // Bottom-center: compact slide-up item dock.
    const float dock_w = 360.0f * dpi;
    const float dock_h = config_.dock_expanded ? (72.0f * dpi) : (28.0f * dpi);
    layout.item_dock = HudRectF{
        (viewport_w - dock_w) * 0.5f,
        viewport_h - margin - dock_h,
        dock_w,
        dock_h,
    };

    return layout;
}

bool RemasteredHudRenderer::hitTestItemDock(float px,
                                            float py,
                                            float viewport_w,
                                            float viewport_h,
                                            const GameHudState& state) const noexcept {
    const HudLayout layout = computeLayout(viewport_w, viewport_h, state);
    if (!layout.visible) {
        return false;
    }
    return layout.item_dock.contains(px, py);
}

bool RemasteredHudRenderer::render(float viewport_w,
                                   float viewport_h,
                                   const GameHudState& state) const noexcept {
    // Classic mode fast path: 0.0 ms overhead.
    if (!state.shouldSuppress(config_.mode)) {
        return false;
    }
    const HudLayout layout = computeLayout(viewport_w, viewport_h, state);
    return layout.visible;
}

}  // namespace ntr::remaster
