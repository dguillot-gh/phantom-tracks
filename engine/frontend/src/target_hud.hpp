#pragma once

#include "item_targets.hpp"

#include <cstdint>
#include <vector>

namespace ntr {

// Viewport rect in window pixels matching layout.hpp's Rect / from_ds transform.
struct TargetHudViewport {
    float x = 0.0f;
    float y = 0.0f;
    float w = 256.0f;
    float h = 192.0f;
    int wide_extra = 0; // 0 for 4:3, 42 for 16:9, 96 for 21:9, etc.
};

struct TargetHudColor {
    float r = 1.0f;
    float g = 1.0f;
    float b = 1.0f;
    float a = 1.0f;
};

// Axis-aligned quad in window pixels (matches GlPresenter quad/rect drawing).
struct TargetHudQuad {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
    TargetHudColor color{};
};

// Line segment in window pixels (for boomerang path preview & rope preview).
struct TargetHudLine {
    float x0 = 0.0f;
    float y0 = 0.0f;
    float x1 = 0.0f;
    float y1 = 0.0f;
    float thickness = 2.0f;
    TargetHudColor color{};
};

// Pure geometry output consumed by GlPresenter (no ImGui, no external deps).
struct TargetHudDrawList {
    std::vector<TargetHudQuad> quads;
    std::vector<TargetHudLine> lines;

    void clear() {
        quads.clear();
        lines.clear();
    }
    bool empty() const { return quads.empty() && lines.empty(); }
};

// Maps a DS screen coordinate (accounting for wide_extra) to window pixels.
void target_ds_to_window(const TargetHudViewport& vp, float ds_x, float ds_y,
                         float& out_px, float& out_py);

// Builds all HUD primitives (4 corner brackets on selected target, faint small dots
// on other candidates, 7-segment vector digits 1..5 on boomerang targets, path & rope lines).
// Shape-distinct as well as color-distinct for accessibility.
void build_target_hud(const TargetHudState& state, const TargetHudViewport& vp,
                      TargetHudDrawList& out);

} // namespace ntr
