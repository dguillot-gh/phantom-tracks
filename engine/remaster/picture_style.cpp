#include "picture_style.hpp"

namespace remaster {

namespace {

bool matches_preset(const PictureSettings& s,
                    PictureStyle preset,
                    const RendererCaps& caps) noexcept {
    if (preset == PictureStyle::Custom) return false;

    PictureSettings expected = s;
    apply_picture_style(expected, preset, caps);

    if (caps.supports_realtime_lighting && s.realtime_lighting != expected.realtime_lighting) return false;
    if (caps.supports_contact_shadows   && s.contact_shadows   != expected.contact_shadows)   return false;
    if (caps.supports_glow              && s.glow              != expected.glow)              return false;
    if (caps.supports_depth_of_field    && s.depth_of_field    != expected.depth_of_field)    return false;
    if (caps.supports_color_grade) {
        if (s.color_look.is_custom != expected.color_look.is_custom) return false;
        if (s.color_look.is_user_file != expected.color_look.is_user_file) return false;
        if (!s.color_look.is_custom && !s.color_look.is_user_file &&
            s.color_look.builtin != expected.color_look.builtin) {
            return false;
        }
    }
    if (preset == PictureStyle::Original && s.day_night != DayNightMode::Off) {
        return false;
    }
    return true;
}

}  // namespace

void apply_picture_style(PictureSettings& settings,
                         PictureStyle style,
                         const RendererCaps& caps) noexcept {
    settings.style = style;
    if (style == PictureStyle::Custom) {
        return;
    }

    switch (style) {
        case PictureStyle::Original:
            if (caps.supports_realtime_lighting) settings.realtime_lighting = false;
            if (caps.supports_contact_shadows)   settings.contact_shadows   = false;
            if (caps.supports_glow)              settings.glow              = false;
            if (caps.supports_depth_of_field)    settings.depth_of_field    = false;
            if (caps.supports_color_grade)       select_builtin_look(settings.color_look, BuiltinLook::Off);
            // Item 15: Original switches day and night off too.
            settings.day_night = DayNightMode::Off;
            break;

        case PictureStyle::Enhanced:
            if (caps.supports_realtime_lighting) settings.realtime_lighting = true;
            if (caps.supports_contact_shadows)   settings.contact_shadows   = true;
            if (caps.supports_glow)              settings.glow              = true;
            if (caps.supports_depth_of_field)    settings.depth_of_field    = false;
            if (caps.supports_color_grade)       select_builtin_look(settings.color_look, BuiltinLook::Off);
            // Item 15: Enhanced leaves day_night as it is.
            break;

        case PictureStyle::Cinematic:
            if (caps.supports_realtime_lighting) settings.realtime_lighting = true;
            if (caps.supports_contact_shadows)   settings.contact_shadows   = true;
            if (caps.supports_glow)              settings.glow              = true;
            if (caps.supports_depth_of_field)    settings.depth_of_field    = true;
            if (caps.supports_color_grade)       select_builtin_look(settings.color_look, BuiltinLook::Warm);
            // Item 15: Cinematic leaves day_night as it is.
            break;

        case PictureStyle::Custom:
            break;
    }
}

PictureStyle detect_picture_style(const PictureSettings& settings,
                                  const RendererCaps& caps) noexcept {
    if (matches_preset(settings, PictureStyle::Original, caps))  return PictureStyle::Original;
    if (matches_preset(settings, PictureStyle::Enhanced, caps))  return PictureStyle::Enhanced;
    if (matches_preset(settings, PictureStyle::Cinematic, caps)) return PictureStyle::Cinematic;
    return PictureStyle::Custom;
}

void on_manual_picture_setting_changed(PictureSettings& settings) noexcept {
    settings.style = PictureStyle::Custom;
}

void select_builtin_look(ColorLookSelection& sel, BuiltinLook look) noexcept {
    sel.is_custom = false;
    sel.is_user_file = false;
    sel.builtin = look;
    sel.user_filename.clear();
    sel.params = builtin_look_params(look);
}

void select_user_look(ColorLookSelection& sel,
                      const std::string& filename,
                      const ColorGradeParams& params) {
    sel.is_custom = false;
    sel.is_user_file = true;
    sel.builtin = BuiltinLook::Off;
    sel.user_filename = filename;
    sel.params = clamp_grade(params);
}

void set_custom_slider_params(ColorLookSelection& sel, const ColorGradeParams& new_params) noexcept {
    sel.is_custom = true;
    sel.is_user_file = false;
    sel.user_filename.clear();
    sel.params = clamp_grade(new_params);
}

void reset_color_look(ColorLookSelection& sel) noexcept {
    select_builtin_look(sel, BuiltinLook::Off);
}

}  // namespace remaster
