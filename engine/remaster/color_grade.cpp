#include "color_grade.hpp"

#include <algorithm>
#include <cmath>

namespace remaster {

namespace {

constexpr float kNeutralEps = 1e-6f;
constexpr float kPi = 3.14159265358979323846f;
constexpr float kInvSqrt3 = 0.57735026918962576451f;

float sanitize_range(float v, ColorGradeRange r) noexcept {
    if (!std::isfinite(v)) return r.neutral_val;
    return std::clamp(v, r.min_val, r.max_val);
}

float smoothstep_f(float edge0, float edge1, float x) noexcept {
    float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

float wrap_hue_deg(float deg) noexcept {
    if (!std::isfinite(deg)) return 0.0f;
    float wrapped = std::fmod(deg + 180.0f, 360.0f);
    if (wrapped < 0.0f) wrapped += 360.0f;
    return wrapped - 180.0f;
}

std::uint8_t float_to_u8(float v) noexcept {
    float clamped = std::clamp(v, 0.0f, 1.0f);
    return static_cast<std::uint8_t>(std::lround(clamped * 255.0f));
}

}  // namespace

const std::array<BuiltinLookInfo, static_cast<std::size_t>(BuiltinLook::Count)>& builtin_looks() {
    static const std::array<BuiltinLookInfo, static_cast<std::size_t>(BuiltinLook::Count)> kLooks = {{
        {
            BuiltinLook::Off,
            "off",
            "Off",
            ColorGradeParams{1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f},
        },
        {
            BuiltinLook::Warm,
            "warm",
            "Warm",
            ColorGradeParams{1.03f, 0.06f, 0.04f, 0.04f, 1.06f, 0.0f, 0.22f},
        },
        {
            BuiltinLook::Cool,
            "cool",
            "Cool",
            ColorGradeParams{1.00f, 0.06f, 0.02f, -0.02f, 1.02f, -2.0f, -0.22f},
        },
        {
            BuiltinLook::Vivid,
            "vivid",
            "Vivid",
            ColorGradeParams{1.04f, 0.14f, 0.06f, -0.04f, 1.24f, 0.0f, 0.04f},
        },
        {
            BuiltinLook::Soft,
            "soft",
            "Soft",
            ColorGradeParams{1.02f, -0.14f, -0.08f, 0.14f, 0.90f, 0.0f, 0.06f},
        },
        {
            BuiltinLook::NightBlue,
            "night_blue",
            "Night blue",
            ColorGradeParams{0.84f, 0.08f, -0.10f, 0.08f, 0.92f, -6.0f, -0.34f},
        },
        {
            BuiltinLook::OldFilm,
            "old_film",
            "Old film",
            ColorGradeParams{0.97f, -0.06f, -0.10f, 0.12f, 0.78f, 4.0f, 0.28f},
        },
    }};
    return kLooks;
}

const BuiltinLookInfo& builtin_look_info(BuiltinLook look) {
    const auto idx = static_cast<std::size_t>(look);
    const auto& looks = builtin_looks();
    if (idx < looks.size()) return looks[idx];
    return looks[0];
}

ColorGradeParams builtin_look_params(BuiltinLook look) {
    return builtin_look_info(look).params;
}

bool is_neutral(const ColorGradeParams& p) noexcept {
    return std::fabs(p.exposure - kExposureRange.neutral_val) <= kNeutralEps &&
           std::fabs(p.contrast - kContrastRange.neutral_val) <= kNeutralEps &&
           std::fabs(p.highlights - kHighlightsRange.neutral_val) <= kNeutralEps &&
           std::fabs(p.shadows - kShadowsRange.neutral_val) <= kNeutralEps &&
           std::fabs(p.saturation - kSaturationRange.neutral_val) <= kNeutralEps &&
           std::fabs(p.hue_shift - kHueShiftRange.neutral_val) <= kNeutralEps &&
           std::fabs(p.warmth - kWarmthRange.neutral_val) <= kNeutralEps;
}

ColorGradeParams clamp_grade(const ColorGradeParams& p) noexcept {
    ColorGradeParams out;
    out.exposure   = sanitize_range(p.exposure, kExposureRange);
    out.contrast   = sanitize_range(p.contrast, kContrastRange);
    out.highlights = sanitize_range(p.highlights, kHighlightsRange);
    out.shadows    = sanitize_range(p.shadows, kShadowsRange);
    out.saturation = sanitize_range(p.saturation, kSaturationRange);
    out.hue_shift  = sanitize_range(p.hue_shift, kHueShiftRange);
    out.warmth     = sanitize_range(p.warmth, kWarmthRange);
    return out;
}

ColorGradeParams lerp_grade(const ColorGradeParams& a, const ColorGradeParams& b, float t) noexcept {
    const float u = std::clamp(t, 0.0f, 1.0f);
    const float inv = 1.0f - u;
    ColorGradeParams out;
    out.exposure   = a.exposure   * inv + b.exposure   * u;
    out.contrast   = a.contrast   * inv + b.contrast   * u;
    out.highlights = a.highlights * inv + b.highlights * u;
    out.shadows    = a.shadows    * inv + b.shadows    * u;
    out.saturation = a.saturation * inv + b.saturation * u;
    // Shortest-arc hue interpolation.
    float dh = wrap_hue_deg(b.hue_shift - a.hue_shift);
    out.hue_shift  = wrap_hue_deg(a.hue_shift + dh * u);
    out.warmth     = a.warmth     * inv + b.warmth     * u;
    return clamp_grade(out);
}

ColorGradeParams compose_grades(const ColorGradeParams& day_grade,
                                const ColorGradeParams& user_look,
                                bool day_active,
                                float min_exposure_floor) noexcept {
    const ColorGradeParams look = clamp_grade(user_look);
    if (!day_active || is_neutral(day_grade)) {
        return look;
    }

    const ColorGradeParams day = clamp_grade(day_grade);
    ColorGradeParams out;

    // 1. Exposure: multiplicative, then enforce readability floor when day/night is active.
    const float combined_exp = day.exposure * look.exposure;
    out.exposure = std::clamp(std::max(combined_exp, min_exposure_floor),
                              kExposureRange.min_val, kExposureRange.max_val);

    // 2-4. Tonal controls: additive.
    out.contrast   = std::clamp(day.contrast + look.contrast,
                                kContrastRange.min_val, kContrastRange.max_val);
    out.highlights = std::clamp(day.highlights + look.highlights,
                                kHighlightsRange.min_val, kHighlightsRange.max_val);
    out.shadows    = std::clamp(day.shadows + look.shadows,
                                kShadowsRange.min_val, kShadowsRange.max_val);

    // 5. Saturation: multiplicative so Vivid stays vivid at night.
    out.saturation = std::clamp(day.saturation * look.saturation,
                                kSaturationRange.min_val, kSaturationRange.max_val);

    // 6. Hue shift: additive with [-180, 180] wrap.
    out.hue_shift = wrap_hue_deg(day.hue_shift + look.hue_shift);

    // 7. Warmth: additive.
    out.warmth = std::clamp(day.warmth + look.warmth,
                            kWarmthRange.min_val, kWarmthRange.max_val);

    return out;
}

Rgb apply_color_grade(Rgb rgb, const ColorGradeParams& raw_p) noexcept {
    if (is_neutral(raw_p)) {
        return rgb;
    }

    const ColorGradeParams p = clamp_grade(raw_p);

    // 1. Exposure
    float r = rgb.r * p.exposure;
    float g = rgb.g * p.exposure;
    float b = rgb.b * p.exposure;

    // 2. Warmth (gentle R/B balance, exact 1.0 when warmth == 0)
    r *= (1.0f + 0.14f * p.warmth);
    g *= (1.0f + 0.02f * p.warmth);
    b *= (1.0f - 0.14f * p.warmth);

    // Clamp intermediate before tonal curves to keep masks bounded.
    r = std::clamp(r, 0.0f, 1.0f);
    g = std::clamp(g, 0.0f, 1.0f);
    b = std::clamp(b, 0.0f, 1.0f);

    // 3. Shadows & Highlights (Rec.709 luma masks)
    const float luma_tone = 0.2126f * r + 0.7152f * g + 0.0722f * b;
    const float shadow_w = 1.0f - smoothstep_f(0.0f, 0.55f, luma_tone);
    const float highlight_w = smoothstep_f(0.45f, 1.0f, luma_tone);

    const float sh = p.shadows * 0.25f * shadow_w;
    const float hi = p.highlights * 0.25f * highlight_w;

    r += sh * (1.0f - r) + hi * r;
    g += sh * (1.0f - g) + hi * g;
    b += sh * (1.0f - b) + hi * b;

    // 4. Contrast around 0.5 pivot (factor in [0.5, 1.5], exact 1.0 when contrast == 0)
    const float c_factor = 1.0f + p.contrast * 0.5f;
    r = 0.5f + (r - 0.5f) * c_factor;
    g = 0.5f + (g - 0.5f) * c_factor;
    b = 0.5f + (b - 0.5f) * c_factor;

    // 5. Saturation (Rec.709 luminance lerp)
    const float luma_sat = 0.2126f * r + 0.7152f * g + 0.0722f * b;
    r = luma_sat + (r - luma_sat) * p.saturation;
    g = luma_sat + (g - luma_sat) * p.saturation;
    b = luma_sat + (b - luma_sat) * p.saturation;

    // 6. Hue shift (Rodrigues rotation around unit vector k = (1,1,1)/sqrt(3))
    if (std::fabs(p.hue_shift) > kNeutralEps) {
        const float rad = p.hue_shift * (kPi / 180.0f);
        const float cos_a = std::cos(rad);
        const float sin_a = std::sin(rad);
        const float k_dot_v = (r + g + b) * kInvSqrt3;
        // k x v = (1/sqrt(3)) * (b - g, r - b, g - r)
        const float cross_r = (b - g) * kInvSqrt3;
        const float cross_g = (r - b) * kInvSqrt3;
        const float cross_b = (g - r) * kInvSqrt3;
        const float one_minus_cos = 1.0f - cos_a;

        const float nr = r * cos_a + cross_r * sin_a + kInvSqrt3 * k_dot_v * one_minus_cos;
        const float ng = g * cos_a + cross_g * sin_a + kInvSqrt3 * k_dot_v * one_minus_cos;
        const float nb = b * cos_a + cross_b * sin_a + kInvSqrt3 * k_dot_v * one_minus_cos;
        r = nr;
        g = ng;
        b = nb;
    }

    // 7. Clamp to [0, 1]
    return Rgb{
        std::clamp(r, 0.0f, 1.0f),
        std::clamp(g, 0.0f, 1.0f),
        std::clamp(b, 0.0f, 1.0f),
    };
}

void apply_color_grade_rgba8(std::uint8_t* rgba, std::size_t pixel_count, const ColorGradeParams& p) noexcept {
    if (!rgba || pixel_count == 0 || is_neutral(p)) {
        return;
    }
    constexpr float kInv255 = 1.0f / 255.0f;
    for (std::size_t i = 0; i < pixel_count; ++i) {
        std::uint8_t* px = rgba + i * 4;
        const Rgb out = apply_color_grade(
            Rgb{px[0] * kInv255, px[1] * kInv255, px[2] * kInv255}, p);
        px[0] = float_to_u8(out.r);
        px[1] = float_to_u8(out.g);
        px[2] = float_to_u8(out.b);
        // Alpha channel untouched.
    }
}

}  // namespace remaster
