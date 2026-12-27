// melonDS adapter implementing IHudCompositorHook for 2D layer/sprite culling.
// No-op when disabled (Classic mode = 0.0 ms overhead).
// All melonDS headers are strictly isolated inside backends/melonds/.
#pragma once

#include "hud_state.hpp"
#include "i_hud_compositor_hook.hpp"

namespace ntr::remaster::melonds {

class MelonDS2DCull final : public IHudCompositorHook {
public:
    MelonDS2DCull() = default;

    // Fast inline query for the melonDS 2D compositor.
    bool isLayerCulled(int engine, int bg_layer) const noexcept {
        if (!rule_.enabled || rule_.engine != engine || bg_layer < 0 || bg_layer > 3) {
            return false;
        }
        return (rule_.cull_bg_mask & (1u << bg_layer)) != 0u;
    }

    bool isSpriteCulled(int engine, int obj_priority, int x, int y) const noexcept {
        if (!rule_.enabled || !rule_.cull_sprites || rule_.engine != engine) {
            return false;
        }
        if (obj_priority > rule_.max_obj_priority || (rule_.hud_corners_only && !is_in_hud_corner(x, y))) {
            return false;
        }
        return x >= rule_.x0 && x < rule_.x1 && y >= rule_.y0 && y < rule_.y1;
    }

    // IHudCompositorHook
    void setCullRule(const HudCullRule& rule) override;
    HudCullRule currentCullRule() const override;
    void clearCullRules() override;

private:
    HudCullRule rule_{};
};

}  // namespace ntr::remaster::melonds
