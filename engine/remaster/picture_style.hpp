#pragma once

#include "color_grade.hpp"

#include <cstdint>
#include <string>

namespace remaster {

enum class PictureStyle : std::uint8_t {
    Original = 0,  // Today's defaults (everything off)
    Enhanced,      // Clean lighting + contact shadows + subtle glow
    Cinematic,     // Lighting + contact shadows + glow + DoF + gentle Warm look
    Custom,        // User modified any controlled row manually
};

enum class DayNightMode : std::uint8_t {
    Off = 0,
    DsClock,
    Fast,  // Full 24h cycle in 24 minutes
};

// Capabilities reported by the current renderer / device.
// Picture style skips any setting the renderer or phone cannot support.
struct RendererCaps {
    bool supports_realtime_lighting = true;
    bool supports_contact_shadows   = true;
    bool supports_glow              = true;
    bool supports_depth_of_field    = true;
    bool supports_color_grade       = true;
};

// Represents the active colour selection in Graphics -> Colour.
struct ColorLookSelection {
    bool is_custom = false;
    bool is_user_file = false;
    BuiltinLook builtin = BuiltinLook::Off;
    std::string user_filename;  // Valid when is_user_file == true
    ColorGradeParams params{};  // Active live values
};

// Subset of Graphics settings coordinated by PictureStyle (item 7 & item 15).
struct PictureSettings {
    PictureStyle style = PictureStyle::Original;
    bool realtime_lighting = false;
    bool contact_shadows   = false;
    bool glow              = false;
    bool depth_of_field    = false;
    ColorLookSelection color_look{};
    DayNightMode day_night = DayNightMode::Off;
};

// Applies a chosen PictureStyle (Original, Enhanced, or Cinematic) to `settings`,
// respecting `caps`. Passing `Custom` only updates `settings.style = Custom` without
// changing any row.
// Per item 15:
// - `Original` switches day_night to Off as well.
// - `Enhanced` and `Cinematic` leave `day_night` untouched.
void apply_picture_style(PictureSettings& settings,
                         PictureStyle style,
                         const RendererCaps& caps) noexcept;

// Recomputes whether the current settings still match Original / Enhanced / Cinematic
// (given `caps`), or must be reported as `Custom`.
// Never mutates any setting other than returning the detected style.
PictureStyle detect_picture_style(const PictureSettings& settings,
                                  const RendererCaps& caps) noexcept;

// Call when the player manually changes any controlled Graphics row
// (realtime_lighting, contact_shadows, glow, depth_of_field, or color_look).
// Updates `settings.style` to `Custom` if it no longer matches its preset (or unconditionally
// flips to Custom when edited by hand).
void on_manual_picture_setting_changed(PictureSettings& settings) noexcept;

// Colour menu helpers (item 3):
// Selecting a built-in look copies its immutable params into `sel.params`.
void select_builtin_look(ColorLookSelection& sel, BuiltinLook look) noexcept;

// Selecting a player look file copies its params into `sel.params`.
void select_user_look(ColorLookSelection& sel,
                      const std::string& filename,
                      const ColorGradeParams& params);

// Moving any of the 7 sliders while a built-in (or file) look is active copies
// its values into "Custom" so built-in looks never change.
void set_custom_slider_params(ColorLookSelection& sel, const ColorGradeParams& new_params) noexcept;

// "Reset" button in Graphics -> Colour: resets to Off (neutral).
void reset_color_look(ColorLookSelection& sel) noexcept;

}  // namespace remaster
