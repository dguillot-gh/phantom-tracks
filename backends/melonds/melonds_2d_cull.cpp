// melonDS adapter implementing IHudCompositorHook.
// No-op when disabled (Classic mode = 0.0 ms overhead).
#include "melonds_2d_cull.hpp"

namespace ntr::remaster::melonds {

void MelonDS2DCull::setCullRule(const HudCullRule& rule) {
    if (!rule.enabled) {
        rule_ = HudCullRule{};
        return;
    }
    rule_ = rule;
}

HudCullRule MelonDS2DCull::currentCullRule() const {
    return rule_;
}

void MelonDS2DCull::clearCullRules() {
    rule_ = HudCullRule{};
}

}  // namespace ntr::remaster::melonds
