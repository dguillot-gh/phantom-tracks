// SDL3 + Windows controller for Normal vs. Overlay-Friendly Fullscreen
// (Issue #123: Lossless Scaling / OBS visibility with OpenGL).
//
// Design invariants:
// - When fullscreen_type == FullscreenType::Normal (the default), calls
//   SDL_SetWindowFullscreen(window, fullscreen) verbatim so existing behavior
//   is 100% unchanged on all platforms.
// - On non-Windows platforms (Android, Linux, macOS), OverlayFriendly is never
//   activated and always behaves identically to Normal.
// - On Windows, OverlayFriendly uses a borderless non-topmost WS_POPUP window
//   extended by +1 screen coord on a free monitor edge (usually bottom) so
//   Windows keeps the taskbar hidden while preventing OpenGL drivers from
//   promoting the window to exclusive/direct-flip output.

#pragma once

#include "fullscreen_overlay_plan.hpp"

#include <SDL3/SDL.h>

namespace remaster::display {

class SdlFullscreenController {
public:
    SdlFullscreenController() = default;

    // Applies fullscreen state and type to `window`.
    // Safe to call when toggling fullscreen, changing FullscreenType while
    // already fullscreen, or switching back to windowed mode.
    bool Apply(SDL_Window* window,
               bool fullscreen,
               FullscreenType type);

    // Call from the main SDL3 event pump. Automatically recalculates and
    // reapplies the overlay-friendly window rect when display resolution,
    // DPI scale, monitor layout, or focus changes while playing.
    void HandleEvent(SDL_Window* window, const SDL_Event& event);

    // Re-queries current display bounds and reapplies the overlay-friendly
    // window rect if currently active.
    bool RefreshIfActive(SDL_Window* window);

    bool IsFullscreen() const noexcept { return is_fullscreen_; }
    bool IsOverlayFullscreenActive() const noexcept { return overlay_active_; }
    FullscreenType CurrentType() const noexcept { return current_type_; }
    const OverlayFullscreenPlan& ActivePlan() const noexcept { return active_plan_; }

    // Helper for renderers: returns the OpenGL glViewport covering the visible
    // monitor area when overlay-friendly fullscreen is active; otherwise returns
    // full (0, 0, fb_w, fb_h).
    DisplayRect GetEffectiveGlViewport(int fb_w, int fb_h) const noexcept;

    // Helper for input handlers: remaps window-local mouse or normalized touch
    // coordinates when overlay-friendly fullscreen is active; pass-through otherwise.
    Point2D MapMousePosition(float mouse_x, float mouse_y) const noexcept;
    Point2D MapTouchPosition(float norm_x, float norm_y) const noexcept;

private:
    struct SavedWindowedState {
        bool valid = false;
        int x = SDL_WINDOWPOS_CENTERED;
        int y = SDL_WINDOWPOS_CENTERED;
        int w = 1280;
        int h = 720;
        bool maximized = false;
        bool resizable = true;
    };

    bool EnterOverlayFullscreen(SDL_Window* window);
    void ExitOverlayFullscreen(SDL_Window* window, bool restore_windowed_rect);
    void CaptureWindowedState(SDL_Window* window);

    bool is_fullscreen_ = false;
    bool overlay_active_ = false;
    FullscreenType current_type_ = FullscreenType::Normal;
    OverlayFullscreenPlan active_plan_{};
    SavedWindowedState saved_windowed_{};
};

}  // namespace remaster::display
