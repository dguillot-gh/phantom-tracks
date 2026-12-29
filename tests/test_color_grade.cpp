#include "color_grade.hpp"
#include "gl_color_grade.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace remaster;

static bool near_f(float a, float b, float eps = 1e-4f) {
    return std::fabs(a - b) <= eps;
}

static void test_neutral_is_bit_exact() {
    const ColorGradeParams neutral{};
    assert(is_neutral(neutral));
    for (int i = 0; i <= 10; ++i) {
        const float v = static_cast<float>(i) / 10.0f;
        const Rgb in{v, 1.0f - v, 0.37f};
        const Rgb out = apply_color_grade(in, neutral);
        assert(out.r == in.r && out.g == in.g && out.b == in.b);
    }
}

static void test_each_of_seven_controls() {
    const Rgb mid{0.45f, 0.50f, 0.55f};

    // 1. Exposure
    {
        ColorGradeParams brighter{}; brighter.exposure = 1.30f;
        ColorGradeParams darker{};   darker.exposure   = 0.70f;
        const Rgb b = apply_color_grade(mid, brighter);
        const Rgb d = apply_color_grade(mid, darker);
        assert(b.r > mid.r && b.g > mid.g && b.b > mid.b);
        assert(d.r < mid.r && d.g < mid.g && d.b < mid.b);
    }

    // 2. Contrast (expands away from 0.5 when positive, compresses toward 0.5 when negative)
    {
        const Rgb dark{0.25f, 0.25f, 0.25f};
        const Rgb bright{0.75f, 0.75f, 0.75f};
        ColorGradeParams hi_c{}; hi_c.contrast = 0.6f;
        ColorGradeParams lo_c{}; lo_c.contrast = -0.6f;
        assert(apply_color_grade(dark, hi_c).r < dark.r);
        assert(apply_color_grade(bright, hi_c).r > bright.r);
        assert(apply_color_grade(dark, lo_c).r > dark.r);
        assert(apply_color_grade(bright, lo_c).r < bright.r);
    }

    // 3. Highlights (affects bright pixels much more than dark pixels)
    {
        const Rgb dark{0.15f, 0.15f, 0.15f};
        const Rgb bright{0.85f, 0.85f, 0.85f};
        ColorGradeParams hi{}; hi.highlights = -0.8f;
        const float d_dark = std::fabs(apply_color_grade(dark, hi).r - dark.r);
        const float d_bright = std::fabs(apply_color_grade(bright, hi).r - bright.r);
        assert(d_bright > d_dark * 5.0f);
        assert(apply_color_grade(bright, hi).r < bright.r);
    }

    // 4. Shadows (affects dark pixels much more than bright pixels)
    {
        const Rgb dark{0.15f, 0.15f, 0.15f};
        const Rgb bright{0.85f, 0.85f, 0.85f};
        ColorGradeParams sh{}; sh.shadows = 0.8f;
        const float d_dark = std::fabs(apply_color_grade(dark, sh).r - dark.r);
        const float d_bright = std::fabs(apply_color_grade(bright, sh).r - bright.r);
        assert(d_dark > d_bright * 5.0f);
        assert(apply_color_grade(dark, sh).r > dark.r);
    }

    // 5. Saturation (0 -> grayscale; >1 increases spread)
    {
        const Rgb color{0.80f, 0.40f, 0.20f};
        ColorGradeParams gray{}; gray.saturation = 0.0f;
        const Rgb g = apply_color_grade(color, gray);
        assert(near_f(g.r, g.g) && near_f(g.g, g.b));

        ColorGradeParams vivid{}; vivid.saturation = 1.5f;
        const Rgb v = apply_color_grade(color, vivid);
        assert((v.r - v.b) > (color.r - color.b));
    }

    // 6. Hue shift (preserves neutral grey, rotates chromatic colour)
    {
        const Rgb grey{0.5f, 0.5f, 0.5f};
        const Rgb redish{0.8f, 0.3f, 0.3f};
        ColorGradeParams rot{}; rot.hue_shift = 120.0f;
        const Rgb g_out = apply_color_grade(grey, rot);
        assert(near_f(g_out.r, 0.5f) && near_f(g_out.g, 0.5f) && near_f(g_out.b, 0.5f));

        const Rgb r_out = apply_color_grade(redish, rot);
        // 120-deg rotation moves dominant channel away from R
        assert(std::fabs(r_out.r - redish.r) > 0.2f);
    }

    // 7. Warmth (positive raises R / lowers B; negative lowers R / raises B)
    {
        const Rgb neutral_px{0.5f, 0.5f, 0.5f};
        ColorGradeParams warm{}; warm.warmth = 0.5f;
        ColorGradeParams cool{}; cool.warmth = -0.5f;
        const Rgb w = apply_color_grade(neutral_px, warm);
        const Rgb c = apply_color_grade(neutral_px, cool);
        assert(w.r > w.b);
        assert(c.b > c.r);
    }
}

static void test_output_always_in_0_1() {
    const float vals[] = {0.0f, 0.1f, 0.5f, 0.9f, 1.0f};
    const std::vector<ColorGradeParams> extremes = {
        {1.60f,  1.0f,  1.0f,  1.0f, 2.0f,  180.0f,  1.0f},
        {0.40f, -1.0f, -1.0f, -1.0f, 0.0f, -180.0f, -1.0f},
        {1.60f,  1.0f, -1.0f,  1.0f, 2.0f,   90.0f, -1.0f},
    };
    for (const auto& p : extremes) {
        for (float r : vals) {
            for (float g : vals) {
                for (float b : vals) {
                    const Rgb out = apply_color_grade({r, g, b}, p);
                    assert(std::isfinite(out.r) && out.r >= 0.0f && out.r <= 1.0f);
                    assert(std::isfinite(out.g) && out.g >= 0.0f && out.g <= 1.0f);
                    assert(std::isfinite(out.b) && out.b >= 0.0f && out.b <= 1.0f);
                }
            }
        }
    }
}

static void test_builtin_looks() {
    const auto& looks = builtin_looks();
    assert(looks.size() == 7);
    assert(is_neutral(builtin_look_params(BuiltinLook::Off)));
    for (std::size_t i = 1; i < looks.size(); ++i) {
        assert(!is_neutral(looks[i].params));
        // Built-in looks must remain gentle and readable
        assert(looks[i].params.exposure >= 0.80f && looks[i].params.exposure <= 1.15f);
        assert(looks[i].params.saturation >= 0.70f && looks[i].params.saturation <= 1.35f);
    }
}

static void test_compose_order_and_floor() {
    // Night grade + Vivid look -> Vivid stays vivid (saturation > 1.0)
    ColorGradeParams night{};
    night.exposure = 0.66f;
    night.saturation = 0.90f;
    night.warmth = -0.35f;

    const ColorGradeParams vivid = builtin_look_params(BuiltinLook::Vivid);
    const ColorGradeParams night_vivid = compose_grades(night, vivid, true);
    assert(night_vivid.saturation > 1.05f);  // 0.90 * 1.24 = 1.116
    assert(night_vivid.exposure >= kNightExposureFloor);

    // Night grade + dark NightBlue look -> floor prevents crushing below 0.62
    const ColorGradeParams night_blue = builtin_look_params(BuiltinLook::NightBlue);
    const ColorGradeParams double_dark = compose_grades(night, night_blue, true);
    // 0.66 * 0.84 = 0.5544 -> clamped up to 0.62!
    assert(near_f(double_dark.exposure, kNightExposureFloor));

    // Day/night OFF -> user look passes through without artificial 0.62 clamp
    ColorGradeParams dark_custom{};
    dark_custom.exposure = 0.50f;
    const ColorGradeParams off_res = compose_grades(night, dark_custom, false);
    assert(near_f(off_res.exposure, 0.50f));
}

static void test_off_setting_zero_gl_calls() {
    GlColorGrade pass;
    pass.reset_counters();
    const ColorGradeParams neutral{};
    const bool ran = pass.apply(/*src_color_tex=*/1, 256, 192, neutral, /*is_gles=*/false);
    assert(!ran);
    assert(pass.draw_count() == 0);
    assert(pass.was_skipped_last_frame());
    assert(!pass.is_initialized());
}

int main() {
    test_neutral_is_bit_exact();
    test_each_of_seven_controls();
    test_output_always_in_0_1();
    test_builtin_looks();
    test_compose_order_and_floor();
    test_off_setting_zero_gl_calls();
    std::printf("[PASS] test_color_grade\n");
    return 0;
}
