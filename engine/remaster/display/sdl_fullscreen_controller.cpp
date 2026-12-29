#include "sdl_fullscreen_controller.hpp"

#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace remaster::display {

namespace {

#if defined(_WIN32)
HWND GetWin32Hwnd(SDL_Window* window) noexcept {
    if (!window) {
        return nullptr;
    }
    const SDL_PropertiesID props = SDL_GetWindowProperties(window);
    if (props == 0) {
        return nullptr;
    }
    return static_cast<HWND>(
        SDL_GetPointerProperty(props, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
}

// Applies exact borderless popup style and non-topmost Z-order via Win32.
// Using HWND_TOP (never HWND_TOPMOST) ensures:
//   1. Lossless Scaling / OBS overlay windows can draw above the game.
//   2. Alt+Tab cleanly yields focus and Z-order to other applications.
//   3. Covering the full monitor rect keeps the Windows taskbar hidden while
//      the game window is active.
void ApplyWin32OverlayWindowRect(SDL_Window* window,
                                 const DisplayRect& rect) noexcept {
    HWND hwnd = GetWin32Hwnd(window);
    if (!hwnd) {
        return;
    }
    LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    style &= ~(WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX |
               WS_MAXIMIZEBOX | WS_SYSMENU | WS_BORDER | WS_DLGFRAME);
    style |= (WS_POPUP | WS_VISIBLE);
    SetWindowLongPtrW(hwnd, GWL_STYLE, style);

    // Strip WS_EX_TOPMOST if set so overlays & Alt+Tab are never blocked.
    LONG_PTR ex_style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    ex_style &= ~WS_EX_TOPMOST;
    SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ex_style);

    SetWindowPos(hwnd, HWND_TOP,
                 rect.x, rect.y, rect.w, rect.h,
                 SWP_FRAMECHANGED | SWP_NOOWNERZORDER | SWP_SHOWWINDOW);
}

void RestoreWin32WindowedStyle(SDL_Window* window, bool resizable) noexcept {
    HWND hwnd = GetWin32Hwnd(window);
    if (!hwnd) {
        return;
    }
    LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    style &= ~WS_POPUP;
    style |= (WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX);
    if (resizable) {
        style |= (WS_THICKFRAME | WS_MAXIMIZEBOX);
    } else {
        style &= ~(WS_THICKFRAME | WS_MAXIMIZEBOX);
    }
    SetWindowLongPtrW(hwnd, GWL_STYLE, style);
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER |
                 SWP_NOOWNERZORDER | SWP_FRAMECHANGED);
}
#endif  // defined(_WIN32)

bool QueryMonitorSnapshot(SDL_Window* window,
                          MonitorInfo& out_target,
                          std::vector<MonitorInfo>& out_all) {
    out_all.clear();
    SDL_DisplayID target_id = SDL_GetDisplayForWindow(window);
    if (target_id == 0) {
        target_id = SDL_GetPrimaryDisplay();
    }
    if (target_id == 0) {
        return false;
    }

    const SDL_DisplayID primary_id = SDL_GetPrimaryDisplay();
    const float window_density = SDL_GetWindowPixelDensity(window);

    int count = 0;
    SDL_DisplayID* ids = SDL_GetDisplays(&count);
    bool found_target = false;

    auto populate = [&](SDL_DisplayID id) -> MonitorInfo {
        MonitorInfo info{};
        info.id = static_cast<uint32_t>(id);
        info.is_primary = (id == primary_id);

        SDL_Rect b{};
        if (SDL_GetDisplayBounds(id, &b)) {
            info.bounds = {b.x, b.y, b.w, b.h};
        }
        SDL_Rect u{};
        if (SDL_GetDisplayUsableBounds(id, &u)) {
            info.usable_bounds = {u.x, u.y, u.w, u.h};
        }
        const float scale = SDL_GetDisplayContentScale(id);
        info.content_scale = (scale > 0.0f) ? scale : 1.0f;
        info.pixel_density = (window_density > 0.0f) ? window_density : 1.0f;
        return info;
    };

    if (ids && count > 0) {
        out_all.reserve(static_cast<size_t>(count));
        for (int i = 0; i < count; ++i) {
            MonitorInfo info = populate(ids[i]);
            if (ids[i] == target_id) {
                out_target = info;
                found_target = true;
            }
            out_all.push_back(info);
        }
        SDL_free(ids);
    }

    if (!found_target) {
        out_target = populate(target_id);
        out_all.push_back(out_target);
    }

    return !out_target.bounds.empty();
}

}  // namespace

void SdlFullscreenController::CaptureWindowedState(SDL_Window* window) {
    if (!window || overlay_active_) {
        return;
    }
    const SDL_WindowFlags flags = SDL_GetWindowFlags(window);
    if ((flags & SDL_WINDOW_FULLSCREEN) != 0) {
        return;
    }
    saved_windowed_.maximized = (flags & SDL_WINDOW_MAXIMIZED) != 0;
    saved_windowed_.resizable = (flags & SDL_WINDOW_RESIZABLE) != 0;
    if (!saved_windowed_.maximized) {
        SDL_GetWindowPosition(window, &saved_windowed_.x, &saved_windowed_.y);
        SDL_GetWindowSize(window, &saved_windowed_.w, &saved_windowed_.h);
    }
    saved_windowed_.valid = true;
}

bool SdlFullscreenController::EnterOverlayFullscreen(SDL_Window* window) {
#if !defined(_WIN32)
    return SDL_SetWindowFullscreen(window, true);
#else
    if (!window) {
        return false;
    }

    CaptureWindowedState(window);

    // Exit SDL's native fullscreen first so the driver drops exclusive/direct-flip.
    if ((SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0) {
        SDL_SetWindowFullscreen(window, false);
    }

    // Un-maximize so Win32 does not clamp the window to the taskbar work area.
    if ((SDL_GetWindowFlags(window) & SDL_WINDOW_MAXIMIZED) != 0) {
        SDL_RestoreWindow(window);
    }

    MonitorInfo target{};
    std::vector<MonitorInfo> all_monitors;
    if (!QueryMonitorSnapshot(window, target, all_monitors)) {
        // Fallback to standard fullscreen if display query unexpectedly fails.
        overlay_active_ = false;
        active_plan_ = {};
        return SDL_SetWindowFullscreen(window, true);
    }

    const OverlayFullscreenPlan plan =
        ComputeOverlayFullscreenPlan(target, all_monitors);
    if (!plan.valid) {
        overlay_active_ = false;
        active_plan_ = {};
        return SDL_SetWindowFullscreen(window, true);
    }

    SDL_SetWindowBordered(window, false);
    SDL_SetWindowResizable(window, false);
    SDL_SetWindowPosition(window, plan.window_rect.x, plan.window_rect.y);
    SDL_SetWindowSize(window, plan.window_rect.w, plan.window_rect.h);
    ApplyWin32OverlayWindowRect(window, plan.window_rect);

    overlay_active_ = true;
    active_plan_ = plan;
    return true;
#endif
}

void SdlFullscreenController::ExitOverlayFullscreen(
    SDL_Window* window,
    bool restore_windowed_rect) {
    if (!window || !overlay_active_) {
        overlay_active_ = false;
        active_plan_ = {};
        return;
    }

    overlay_active_ = false;
    active_plan_ = {};

#if defined(_WIN32)
    const bool resizable = saved_windowed_.valid ? saved_windowed_.resizable : true;
    SDL_SetWindowBordered(window, true);
    SDL_SetWindowResizable(window, resizable);
    RestoreWin32WindowedStyle(window, resizable);

    if (restore_windowed_rect && saved_windowed_.valid) {
        SDL_SetWindowSize(window, saved_windowed_.w, saved_windowed_.h);
        SDL_SetWindowPosition(window, saved_windowed_.x, saved_windowed_.y);
        if (saved_windowed_.maximized) {
            SDL_MaximizeWindow(window);
        }
    }
#else
    (void)restore_windowed_rect;
#endif
}

bool SdlFullscreenController::Apply(SDL_Window* window,
                                    bool fullscreen,
                                    FullscreenType type) {
    if (!window) {
        return false;
    }

    // Non-Windows platforms always use Normal fullscreen.
    const FullscreenType effective_type =
        IsOverlayFullscreenSupported() ? type : FullscreenType::Normal;

    current_type_ = effective_type;
    is_fullscreen_ = fullscreen;

    if (!fullscreen) {
        if (overlay_active_) {
            ExitOverlayFullscreen(window, /*restore_windowed_rect=*/true);
            return true;
        }
        return SDL_SetWindowFullscreen(window, false);
    }

    if (effective_type == FullscreenType::OverlayFriendly) {
        return EnterOverlayFullscreen(window);
    }

    // Normal fullscreen (default): leave existing SDL3 fullscreen path untouched.
    if (overlay_active_) {
        ExitOverlayFullscreen(window, /*restore_windowed_rect=*/false);
    }
    return SDL_SetWindowFullscreen(window, true);
}

bool SdlFullscreenController::RefreshIfActive(SDL_Window* window) {
    if (!window || !is_fullscreen_ || !overlay_active_) {
        return false;
    }
    return EnterOverlayFullscreen(window);
}

void SdlFullscreenController::HandleEvent(SDL_Window* window,
                                          const SDL_Event& event) {
    if (!window || !is_fullscreen_ || !overlay_active_) {
        return;
    }

    switch (event.type) {
        case SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED:
        case SDL_EVENT_DISPLAY_USABLE_BOUNDS_CHANGED:
        case SDL_EVENT_DISPLAY_CONTENT_SCALE_CHANGED:
        case SDL_EVENT_DISPLAY_ADDED:
        case SDL_EVENT_DISPLAY_REMOVED:
        case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
        case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
        case SDL_EVENT_WINDOW_RESTORED:
        case SDL_EVENT_WINDOW_FOCUS_GAINED:
            RefreshIfActive(window);
            break;
        default:
            break;
    }
}

DisplayRect SdlFullscreenController::GetEffectiveGlViewport(
    int fb_w,
    int fb_h) const noexcept {
    if (!overlay_active_ || !active_plan_.valid) {
        return {0, 0, fb_w, fb_h};
    }
    // Clamp to actual framebuffer dimensions in case of a mid-resize frame.
    DisplayRect vp = active_plan_.gl_viewport;
    if (vp.x < 0) vp.x = 0;
    if (vp.y < 0) vp.y = 0;
    if (vp.x + vp.w > fb_w) vp.w = (fb_w > vp.x) ? (fb_w - vp.x) : 0;
    if (vp.y + vp.h > fb_h) vp.h = (fb_h > vp.y) ? (fb_h - vp.y) : 0;
    return vp;
}

Point2D SdlFullscreenController::MapMousePosition(
    float mouse_x,
    float mouse_y) const noexcept {
    if (!overlay_active_ || !active_plan_.valid) {
        return {mouse_x, mouse_y};
    }
    return MapWindowMouseToVisible(mouse_x, mouse_y, active_plan_);
}

Point2D SdlFullscreenController::MapTouchPosition(
    float norm_x,
    float norm_y) const noexcept {
    if (!overlay_active_ || !active_plan_.valid) {
        return {norm_x, norm_y};
    }
    return MapNormalizedTouchToVisible(norm_x, norm_y, active_plan_);
}

}  // namespace remaster::display
