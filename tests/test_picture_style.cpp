#include "picture_style.hpp"

#include <cassert>
#include <cstdio>

using namespace remaster;

int main() {
    const RendererCaps full_caps{true, true, true, true, true};

    // 1. Default state on first start: Original, everything OFF, nothing mutated.
    {
        PictureSettings s{};
        assert(s.style == PictureStyle::Original);
        assert(!s.realtime_lighting);
        assert(!s.contact_shadows);
        assert(!s.glow);
        assert(!s.depth_of_field);
        assert(!s.color_look.is_custom);
        assert(s.color_look.builtin == BuiltinLook::Off);
        assert(s.day_night == DayNightMode::Off);
        assert(detect_picture_style(s, full_caps) == PictureStyle::Original);
    }

    // 2. Enhanced & Cinematic set the right rows and leave day_night untouched (item 15).
    {
        PictureSettings s{};
        s.day_night = DayNightMode::Fast;

        apply_picture_style(s, PictureStyle::Enhanced, full_caps);
        assert(s.realtime_lighting && s.contact_shadows && s.glow);
        assert(!s.depth_of_field);
        assert(s.color_look.builtin == BuiltinLook::Off);
        assert(s.day_night == DayNightMode::Fast);  // untouched!
        assert(detect_picture_style(s, full_caps) == PictureStyle::Enhanced);

        apply_picture_style(s, PictureStyle::Cinematic, full_caps);
        assert(s.realtime_lighting && s.contact_shadows && s.glow && s.depth_of_field);
        assert(s.color_look.builtin == BuiltinLook::Warm);
        assert(s.day_night == DayNightMode::Fast);  // untouched!
        assert(detect_picture_style(s, full_caps) == PictureStyle::Cinematic);

        // Original turns day_night OFF too!
        apply_picture_style(s, PictureStyle::Original, full_caps);
        assert(!s.realtime_lighting && !s.contact_shadows && !s.glow && !s.depth_of_field);
        assert(s.color_look.builtin == BuiltinLook::Off);
        assert(s.day_night == DayNightMode::Off);
        assert(detect_picture_style(s, full_caps) == PictureStyle::Original);
    }

    // 3. Manual change turns Picture Style to Custom.
    {
        PictureSettings s{};
        apply_picture_style(s, PictureStyle::Enhanced, full_caps);
        s.glow = false;
        on_manual_picture_setting_changed(s);
        assert(s.style == PictureStyle::Custom);
        assert(detect_picture_style(s, full_caps) == PictureStyle::Custom);
    }

    // 4. Renderer capability filtering (e.g. phone without DoF).
    {
        RendererCaps mobile_caps{true, true, true, /*dof=*/false, true};
        PictureSettings s{};
        apply_picture_style(s, PictureStyle::Cinematic, mobile_caps);
        assert(!s.depth_of_field);  // skipped because unsupported
        assert(s.color_look.builtin == BuiltinLook::Warm);
        assert(detect_picture_style(s, mobile_caps) == PictureStyle::Cinematic);
    }

    // 5. Moving a slider while built-in look is active switches to Custom; built-in unchanged.
    {
        ColorLookSelection sel{};
        select_builtin_look(sel, BuiltinLook::Vivid);
        const ColorGradeParams orig_vivid = builtin_look_params(BuiltinLook::Vivid);
        assert(!sel.is_custom && sel.builtin == BuiltinLook::Vivid);

        ColorGradeParams edited = sel.params;
        edited.warmth += 0.15f;
        set_custom_slider_params(sel, edited);
        assert(sel.is_custom);
        assert(builtin_look_params(BuiltinLook::Vivid) == orig_vivid);  // immutable!

        reset_color_look(sel);
        assert(!sel.is_custom && sel.builtin == BuiltinLook::Off);
        assert(is_neutral(sel.params));
    }

    std::printf("[PASS] test_picture_style\n");
    return 0;
}
