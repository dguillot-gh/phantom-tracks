// Pure window geometry, viewport, and input-mapping planner for
// overlay-friendly borderless fullscreen on Windows (Issue #123).
// Zero SDL / Win32 / emulator dependencies so it can be unit-tested on any OS.

#pragma once

#include <cstdint>
#include <span>
#include <string_view>

namespace remaster::display {

enum class FullscreenType : int {
    Normal = 0,           // Default: standard SDL fullscreen (existing behavior)
    OverlayFriendly = 1,  // Borderless window extended by 1 px so OpenGL drivers
                          // stay in DWM composition for Lossless Scaling / OBS
};

enum class OverlayEdgeExtension : int {
    None = 0,
    Bottom = 1,  // (x, y, w, h + 1) — preferred; covers monitor, hides taskbar
    Top = 2,     // (x, y - 1, w, h + 1) — used when a monitor abuts the bottom
    Right = 3,   // (x, y, w + 1, h) — used when monitors abut top and bottom
    Left = 4,    // (x - 1, y, w + 1, h) — used when top, bottom, right abut
};

struct DisplayRect {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;

    constexpr int right() const noexcept { return x + w; }
    constexpr int bottom() const noexcept { return y + h; }
    constexpr bool empty() const noexcept { return w <= 0 || h <= 0; }
};

struct MonitorInfo {
    uint32_t id = 0;
    DisplayRect bounds{};          // Full monitor rect in SDL screen coords
    DisplayRect usable_bounds{};   // Work area excluding taskbar (informational)
    float content_scale = 1.0f;    // Windows DPI scale (e.g. 1.0, 1.25, 1.5, 2.0)
    float pixel_density = 1.0f;    // Framebuffer pixels per SDL screen coord
    bool is_primary = false;
};

struct OverlayFullscreenPlan {
    bool valid = false;
    OverlayEdgeExtension edge_extension = OverlayEdgeExtension::None;

    // Target SDL window rect in screen coordinates (SDL_SetWindowPosition/Size).
    DisplayRect window_rect{};

    // Portion of the window that is physically visible on the target monitor,
    // expressed in window-local screen coordinates (origin = window top-left).
    DisplayRect visible_local_rect{};

    // Framebuffer dimensions in physical pixels (window_rect * pixel_density).
    int framebuffer_w = 0;
    int framebuffer_h = 0;

    // OpenGL glViewport rectangle in physical pixels (origin = framebuffer
    // bottom-left) covering ONLY the visible on-monitor region so 0 pixels of
    // game artwork are clipped at the extended edge.
    DisplayRect gl_viewport{};

    // Diagnostics / invariants for testing.
    bool covers_full_monitor = false;
    bool exact_monitor_match = false;
    bool spills_into_neighbor = false;
};

struct Point2D {
    float x = 0.0f;
    float y = 0.0f;
};

// Compile-time platform gate: setting is Windows-only and hidden on Android,
// Linux, and macOS.
constexpr bool IsOverlayFullscreenSupported() noexcept {
#if defined(_WIN32)
    return true;
#else
    return false;
#endif
}

// Config serialization helpers. Unknown or empty values safely default to Normal.
std::string_view FullscreenTypeToConfigString(FullscreenType type) noexcept;
FullscreenType FullscreenTypeFromConfigString(std::string_view value) noexcept;
FullscreenType FullscreenTypeFromInt(int value) noexcept;

// Computes the borderless overlay-friendly window rect, client-local visible
// rect, and OpenGL bottom-left viewport for `target_monitor` given all active
// monitors. Always uses a +1 screen-coordinate extension (never -1) so the
// window covers 100% of the monitor and Windows keeps the taskbar hidden.
OverlayFullscreenPlan ComputeOverlayFullscreenPlan(
    const MonitorInfo& target_monitor,
    std::span<const MonitorInfo> all_monitors) noexcept;

// Computes a standard (Normal) fullscreen plan where the window matches the
// monitor bounds exactly.
OverlayFullscreenPlan ComputeNormalFullscreenPlan(
    const MonitorInfo& target_monitor) noexcept;

// Maps window-local mouse coordinates (SDL screen coords) to visible-area
// coordinates clamped to [0, visible_w] x [0, visible_h], preserving exact
// reachability of all four screen edges.
Point2D MapWindowMouseToVisible(float mouse_x,
                                float mouse_y,
                                const OverlayFullscreenPlan& plan) noexcept;

// Maps normalized [0, 1] window-local mouse coordinates to normalized [0, 1]
// coordinates over the visible monitor area (clamped to [0.0, 1.0]).
Point2D MapWindowMouseToVisibleNormalized(
    float mouse_x,
    float mouse_y,
    const OverlayFullscreenPlan& plan) noexcept;

// Maps SDL3 normalized touch coordinates [0, 1] (which span the full window
// surface) to normalized [0, 1] coordinates over the visible monitor area so
// touches at all four monitor edges reach exact [0.0, 1.0] bounds.
Point2D MapNormalizedTouchToVisible(
    float norm_x,
    float norm_y,
    const OverlayFullscreenPlan& plan) noexcept;

}  // namespace remaster::display
