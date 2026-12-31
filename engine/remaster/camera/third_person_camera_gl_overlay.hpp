#pragma once

#include <algorithm>

namespace remaster::camera {

struct LetterboxBarsNormalized {
    bool visible = false;
    float bar_height_fraction = 0.0f; // Height of each top/bottom bar in [0.0, 0.14]
};

// Pure math helper for GlPresenter so lock-on letterbox bars require zero lighting/cinema edits.
inline LetterboxBarsNormalized ComputeLockOnLetterbox(float letterbox_blend,
                                                      float max_bar_fraction = 0.095f) noexcept {
    const float clamped = std::clamp(letterbox_blend, 0.0f, 1.0f);
    if (clamped <= 0.001f) {
        return {false, 0.0f};
    }
    return {true, clamped * std::clamp(max_bar_fraction, 0.0f, 0.14f)};
}

} // namespace remaster::camera
