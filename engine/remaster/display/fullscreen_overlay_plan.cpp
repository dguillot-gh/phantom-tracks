#include "fullscreen_overlay_plan.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>

namespace remaster::display {

namespace {

constexpr float SanitizeScale(float value) noexcept {
    return (value > 0.0f && std::isfinite(value)) ? value : 1.0f;
}

int ScaleToPixels(int coords, float pixel_density) noexcept {
    if (coords <= 0) {
        return 0;
    }
    const double scaled = static_cast<double>(coords) *
                          static_cast<double>(SanitizeScale(pixel_density));
    return std::max(1, static_cast<int>(std::lround(scaled)));
}

bool RectsOverlap(const DisplayRect& a, const DisplayRect& b) noexcept {
    if (a.empty() || b.empty()) {
        return false;
    }
    return a.x < b.right() && a.right() > b.x &&
           a.y < b.bottom() && a.bottom() > b.y;
}

bool RectContainsRect(const DisplayRect& outer,
                      const DisplayRect& inner) noexcept {
    if (outer.empty() || inner.empty()) {
        return false;
    }
    return outer.x <= inner.x && outer.y <= inner.y &&
           outer.right() >= inner.right() && outer.bottom() >= inner.bottom();
}

bool SpillsIntoAnyOtherMonitor(const DisplayRect& candidate,
                               const MonitorInfo& target,
                               std::span<const MonitorInfo> all_monitors) noexcept {
    for (const auto& mon : all_monitors) {
        if (mon.bounds.empty()) {
            continue;
        }
        // Skip the target monitor itself (match by id when non-zero, or by exact rect).
        const bool same_id = (target.id != 0 && mon.id == target.id);
        const bool same_rect =
            (mon.bounds.x == target.bounds.x && mon.bounds.y == target.bounds.y &&
             mon.bounds.w == target.bounds.w && mon.bounds.h == target.bounds.h);
        if (same_id || same_rect) {
            continue;
        }
        if (RectsOverlap(candidate, mon.bounds)) {
            return true;
        }
    }
    return false;
}

OverlayFullscreenPlan BuildPlanFromWindowRect(
    const MonitorInfo& target,
    const DisplayRect& win_rect,
    OverlayEdgeExtension edge,
    bool spills_into_neighbor) noexcept {
    OverlayFullscreenPlan plan{};
    if (target.bounds.empty() || win_rect.empty()) {
        return plan;
    }

    const float density = SanitizeScale(target.pixel_density);
    plan.valid = true;
    plan.edge_extension = edge;
    plan.window_rect = win_rect;

    // Visible portion of the window on the target monitor, in window-local coords.
    plan.visible_local_rect.x = std::max(0, target.bounds.x - win_rect.x);
    plan.visible_local_rect.y = std::max(0, target.bounds.y - win_rect.y);
    plan.visible_local_rect.w = target.bounds.w;
    plan.visible_local_rect.h = target.bounds.h;

    plan.framebuffer_w = ScaleToPixels(win_rect.w, density);
    plan.framebuffer_h = ScaleToPixels(win_rect.h, density);

    const int vis_px_x = ScaleToPixels(plan.visible_local_rect.x, density);
    const int vis_px_y_top = ScaleToPixels(plan.visible_local_rect.y, density);
    const int vis_px_w =
        std::min(plan.framebuffer_w - vis_px_x,
                 ScaleToPixels(plan.visible_local_rect.w, density));
    const int vis_px_h =
        std::min(plan.framebuffer_h - vis_px_y_top,
                 ScaleToPixels(plan.visible_local_rect.h, density));

    // Convert top-left screen-local visible rect to OpenGL bottom-left viewport.
    // gl_y = framebuffer_h - (vis_px_y_top + vis_px_h).
    // When extended at the bottom (vis_px_y_top == 0, fb_h == vis_px_h + extra),
    // gl_y == extra so the off-screen bottom pixel strip is excluded from rendering.
    // When extended at the top (vis_px_y_top == extra, fb_h == vis_px_h + extra),
    // gl_y == 0 so the off-screen top pixel strip is excluded from rendering.
    plan.gl_viewport.x = vis_px_x;
    plan.gl_viewport.y = std::max(0, plan.framebuffer_h - (vis_px_y_top + vis_px_h));
    plan.gl_viewport.w = std::max(1, vis_px_w);
    plan.gl_viewport.h = std::max(1, vis_px_h);

    plan.covers_full_monitor = RectContainsRect(win_rect, target.bounds);
    plan.exact_monitor_match =
        (win_rect.x == target.bounds.x && win_rect.y == target.bounds.y &&
         win_rect.w == target.bounds.w && win_rect.h == target.bounds.h);
    plan.spills_into_neighbor = spills_into_neighbor;

    return plan;
}

}  // namespace

std::string_view FullscreenTypeToConfigString(FullscreenType type) noexcept {
    switch (type) {
        case FullscreenType::OverlayFriendly:
            return "overlay";
        case FullscreenType::Normal:
        default:
            return "normal";
    }
}

FullscreenType FullscreenTypeFromConfigString(std::string_view value) noexcept {
    std::string lower;
    lower.reserve(value.size());
    for (unsigned char ch : value) {
        if (!std::isspace(ch)) {
            lower.push_back(static_cast<char>(std::tolower(ch)));
        }
    }
    if (lower == "overlay" || lower == "overlay_friendly" ||
        lower == "overlayfriendly" || lower == "1") {
        return FullscreenType::OverlayFriendly;
    }
    return FullscreenType::Normal;
}

FullscreenType FullscreenTypeFromInt(int value) noexcept {
    return (value == static_cast<int>(FullscreenType::OverlayFriendly))
               ? FullscreenType::OverlayFriendly
               : FullscreenType::Normal;
}

OverlayFullscreenPlan ComputeNormalFullscreenPlan(
    const MonitorInfo& target_monitor) noexcept {
    return BuildPlanFromWindowRect(target_monitor, target_monitor.bounds,
                                   OverlayEdgeExtension::None, false);
}

OverlayFullscreenPlan ComputeOverlayFullscreenPlan(
    const MonitorInfo& target_monitor,
    std::span<const MonitorInfo> all_monitors) noexcept {
    if (target_monitor.bounds.empty()) {
        return OverlayFullscreenPlan{};
    }

    const DisplayRect b = target_monitor.bounds;

    // Candidate order:
    // 1. Bottom (+1 height downward): standard single-monitor and side-by-side
    //    multi-monitor case. Keeps (x, y) aligned with monitor origin and hides
    //    the Windows taskbar while defeating exact-rect OpenGL exclusive promotion.
    // 2. Top (+1 height upward): avoids 1px spill onto a monitor stacked below.
    // 3. Right (+1 width rightward): avoids spill in 3-tall vertical stacks.
    // 4. Left (+1 width leftward): avoids spill when bottom/top/right are bounded.
    struct Candidate {
        OverlayEdgeExtension edge;
        DisplayRect rect;
    };

    const Candidate candidates[4] = {
        {OverlayEdgeExtension::Bottom, {b.x, b.y, b.w, b.h + 1}},
        {OverlayEdgeExtension::Top, {b.x, b.y - 1, b.w, b.h + 1}},
        {OverlayEdgeExtension::Right, {b.x, b.y, b.w + 1, b.h}},
        {OverlayEdgeExtension::Left, {b.x - 1, b.y, b.w + 1, b.h}},
    };

    for (const auto& c : candidates) {
        if (!SpillsIntoAnyOtherMonitor(c.rect, target_monitor, all_monitors)) {
            return BuildPlanFromWindowRect(target_monitor, c.rect, c.edge, false);
        }
    }

    // All 4 edges abut neighbor monitors (e.g., center of a 3x3 monitor wall).
    // Fall back to Bottom (+1 height) so full monitor coverage and non-exclusive
    // DWM composition are still guaranteed.
    return BuildPlanFromWindowRect(target_monitor, candidates[0].rect,
                                   candidates[0].edge, true);
}

Point2D MapWindowMouseToVisible(float mouse_x,
                                float mouse_y,
                                const OverlayFullscreenPlan& plan) noexcept {
    if (!plan.valid || plan.visible_local_rect.empty()) {
        return {mouse_x, mouse_y};
    }
    const float max_x = static_cast<float>(plan.visible_local_rect.w);
    const float max_y = static_cast<float>(plan.visible_local_rect.h);
    const float vx = std::clamp(
        mouse_x - static_cast<float>(plan.visible_local_rect.x), 0.0f, max_x);
    const float vy = std::clamp(
        mouse_y - static_cast<float>(plan.visible_local_rect.y), 0.0f, max_y);
    return {vx, vy};
}

Point2D MapWindowMouseToVisibleNormalized(
    float mouse_x,
    float mouse_y,
    const OverlayFullscreenPlan& plan) noexcept {
    if (!plan.valid || plan.visible_local_rect.empty()) {
        return {0.0f, 0.0f};
    }
    const Point2D vis = MapWindowMouseToVisible(mouse_x, mouse_y, plan);
    const float denom_x =
        static_cast<float>(std::max(1, plan.visible_local_rect.w - 1));
    const float denom_y =
        static_cast<float>(std::max(1, plan.visible_local_rect.h - 1));
    return {
        std::clamp(vis.x / denom_x, 0.0f, 1.0f),
        std::clamp(vis.y / denom_y, 0.0f, 1.0f),
    };
}

Point2D MapNormalizedTouchToVisible(
    float norm_x,
    float norm_y,
    const OverlayFullscreenPlan& plan) noexcept {
    if (!plan.valid || plan.window_rect.empty() ||
        plan.visible_local_rect.empty()) {
        return {std::clamp(norm_x, 0.0f, 1.0f), std::clamp(norm_y, 0.0f, 1.0f)};
    }
    // Convert normalized window coordinate to window-local coordinate, then
    // re-normalize over the visible on-monitor rect.
    const float win_x = norm_x * static_cast<float>(plan.window_rect.w);
    const float win_y = norm_y * static_cast<float>(plan.window_rect.h);
    const float vis_x =
        (win_x - static_cast<float>(plan.visible_local_rect.x)) /
        static_cast<float>(plan.visible_local_rect.w);
    const float vis_y =
        (win_y - static_cast<float>(plan.visible_local_rect.y)) /
        static_cast<float>(plan.visible_local_rect.h);
    return {
        std::clamp(vis_x, 0.0f, 1.0f),
        std::clamp(vis_y, 0.0f, 1.0f),
    };
}

}  // namespace remaster::display
