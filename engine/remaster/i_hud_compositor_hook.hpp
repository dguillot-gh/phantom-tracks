// Backend-agnostic 2D HUD compositor culling hook interface.
// HARD RULE: No melonDS headers may ever be included inside engine/remaster/.
#pragma once

#include <cstdint>

namespace ntr::remaster {

// Describes a rectangular/layer culling rule for the emulated 2D compositor.
// Disabled by default so Classic mode has zero overhead and identical pixels.
struct HudCullRule {
    bool enabled = false;
    int engine = 0;              // 0 = main engine (A), 1 = sub engine (B)
    uint8_t cull_bg_mask = 0;    // Bits 0..3: BG0..BG3 layers to suppress
    bool cull_sprites = false;   // Suppress OBJ sprites within the region
    int max_obj_priority = 3;    // Only sprites at this priority or in front (0..3)
    bool hud_corners_only = false;  // Only sprites in the DS HUD's corners (hud_state.hpp is_in_hud_corner)
    int x0 = 0;
    int y0 = 0;
    int x1 = 256;
    int y1 = 192;

    constexpr bool operator==(const HudCullRule& o) const noexcept {
        return enabled == o.enabled && engine == o.engine && cull_bg_mask == o.cull_bg_mask &&
               cull_sprites == o.cull_sprites && max_obj_priority == o.max_obj_priority &&
               hud_corners_only == o.hud_corners_only && x0 == o.x0 && y0 == o.y0 && x1 == o.x1 && y1 == o.y1;
    }
};

// Allows remastered HUD layers to suppress original low-res DS 2D elements.
class IHudCompositorHook {
public:
    virtual ~IHudCompositorHook() = default;

    virtual void setCullRule(const HudCullRule& rule) = 0;
    virtual HudCullRule currentCullRule() const = 0;
    virtual void clearCullRules() = 0;
};

}  // namespace ntr::remaster
