#include "day_cycle.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace remaster {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;
constexpr float kRadToDeg = 180.0f / kPi;
constexpr float kMinSinElev = 0.42261826174f;  // sin(25 deg)

// Dawn and dusk swap centers and shadow-fade half-widths (hours).
// Sun shadows fade out over [5.50, 6.00], swap to/from moon at 6.00 while shadow == 0,
// and fade in over [6.00, 6.50]. Same at dusk around 19.00: [18.50, 19.00, 19.50].
constexpr float kDawnSwapHour = 6.0f;
constexpr float kDuskSwapHour = 19.0f;
constexpr float kSwapHalfWidth = 0.50f;

float wrap_hours(float h) noexcept {
    if (!std::isfinite(h)) return 12.0f;
    float r = std::fmod(h, 24.0f);
    if (r < 0.0f) r += 24.0f;
    return r;
}

float smoothstep_01(float t) noexcept {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

float lerpf(float a, float b, float t) noexcept {
    return a + (b - a) * t;
}

Vec3 lerp_vec3(Vec3 a, Vec3 b, float t) noexcept {
    return Vec3{lerpf(a.x, b.x, t), lerpf(a.y, b.y, t), lerpf(a.z, b.z, t)};
}

struct Keyframe {
    float hour;
    Vec3  light_color;
    float light_strength;
    float shadow_mul;       // Multiplies baseline.shadow_strength
    float softness_mul;     // Multiplies baseline.shadow_softness
    ColorGradeParams grade;
    float emissive_boost;
};

// Cyclic keyframes covering 0..24h.
// At 12.0h (noon), every multiplier is 1.0 and grade is exact neutral so noon
// reproduces today's `sun_style(0)` picture bit-for-bit.
// Night is calm twilight blue with exposure >= 0.66 (> 0.62 floor), lifted shadows,
// and retained saturation so enemies, holes, ledges, and signs stay readable.
constexpr std::array<Keyframe, 8> kKeyframes = {{
    // 00:00 Midnight (calm blue night)
    {
        0.0f,
        {0.58f, 0.72f, 1.00f},
        0.52f,
        0.34f,
        1.65f,
        ColorGradeParams{0.68f, 0.04f, -0.10f, 0.10f, 0.90f, -5.0f, -0.34f},
        1.65f,
    },
    // 03:00 Deep night (still calm blue, safely above 0.62 floor)
    {
        3.0f,
        {0.56f, 0.70f, 1.00f},
        0.50f,
        0.32f,
        1.70f,
        ColorGradeParams{0.66f, 0.04f, -0.10f, 0.10f, 0.90f, -5.0f, -0.36f},
        1.70f,
    },
    // 06:00 Dawn (cool-to-peach horizon transition)
    {
        6.0f,
        {0.98f, 0.78f, 0.68f},
        0.74f,
        0.65f,
        1.30f,
        ColorGradeParams{0.86f, 0.02f, -0.04f, 0.06f, 0.98f, -2.0f, 0.10f},
        1.25f,
    },
    // 08:30 Morning (fresh warm daylight)
    {
        8.5f,
        {1.00f, 0.96f, 0.90f},
        0.94f,
        0.92f,
        1.06f,
        ColorGradeParams{0.98f, 0.01f, 0.00f, 0.02f, 1.01f, 0.0f, 0.08f},
        1.04f,
    },
    // 12:00 Noon — EXACT baseline identity!
    {
        12.0f,
        {1.00f, 1.00f, 1.00f},
        1.00f,
        1.00f,
        1.00f,
        ColorGradeParams{1.00f, 0.00f, 0.00f, 0.00f, 1.00f, 0.0f, 0.00f},
        1.00f,
    },
    // 16:00 Afternoon (golden late sun)
    {
        16.0f,
        {1.00f, 0.92f, 0.80f},
        0.94f,
        0.92f,
        1.08f,
        ColorGradeParams{0.98f, 0.02f, 0.02f, 0.02f, 1.03f, 0.0f, 0.14f},
        1.08f,
    },
    // 19:00 Dusk (warm amber sunset)
    {
        19.0f,
        {1.00f, 0.72f, 0.56f},
        0.72f,
        0.65f,
        1.32f,
        ColorGradeParams{0.84f, 0.04f, -0.04f, 0.06f, 1.02f, 2.0f, 0.22f},
        1.35f,
    },
    // 21:00 Twilight into night
    {
        21.0f,
        {0.64f, 0.74f, 0.98f},
        0.56f,
        0.38f,
        1.58f,
        ColorGradeParams{0.72f, 0.04f, -0.08f, 0.09f, 0.92f, -4.0f, -0.26f},
        1.58f,
    },
}};

// Computes a smooth sun/moon direction arc whose:
// - elevation is ALWAYS >= 25.0 degrees
// - noon (12.0h) equals `normalize_vec3(baseline.sun_dir)` bit-for-bit
Vec3 compute_celestial_dir(float h, const NoonBaseline& baseline, bool& out_is_moon) noexcept {
    const Vec3 noon_dir = normalize_vec3(baseline.sun_dir);
    if (std::fabs(h - 12.0f) <= 1e-5f) {
        out_is_moon = false;
        return noon_dir;
    }

    // Extract noon spherical angles so the arc passes cleanly through `noon_dir`.
    const float noon_elev = std::asin(std::clamp(noon_dir.y, kMinSinElev, 0.999f));
    const float noon_azim = std::atan2(noon_dir.z, noon_dir.x);

    const bool is_day = (h >= kDawnSwapHour && h < kDuskSwapHour);
    out_is_moon = !is_day;

    float phase = 0.0f;  // 0 at rise, 0.5 at transit, 1.0 at set
    if (is_day) {
        // Map [6..12] -> [0..0.5] and [12..19] -> [0.5..1.0] so h == 12 is exact phase 0.5!
        if (h <= 12.0f) {
            phase = 0.5f * (h - kDawnSwapHour) / (12.0f - kDawnSwapHour);
        } else {
            phase = 0.5f + 0.5f * (h - 12.0f) / (kDuskSwapHour - 12.0f);
        }
    } else {
        // Night spans [19..24) U [0..6) = 11 hours; transit at 00:30.
        const float night_elapsed = (h >= kDuskSwapHour) ? (h - kDuskSwapHour) : (h + (24.0f - kDuskSwapHour));
        phase = night_elapsed / (24.0f - (kDuskSwapHour - kDawnSwapHour));
    }

    const float min_elev_rad = kMinLightElevationDeg * kDegToRad;
    const float peak_elev = is_day ? noon_elev : std::max(min_elev_rad + 0.35f, noon_elev * 0.80f);

    // Smooth dome elevation: min_elev_rad at rise/set, peak_elev at phase == 0.5.
    const float dome = std::sin(phase * kPi);
    const float elev = min_elev_rad + (peak_elev - min_elev_rad) * dome;

    // Azimuth sweeps smoothly +/- 65 degrees around noon_azim (opposite sweep at night).
    const float sweep_half_rad = 65.0f * kDegToRad;
    const float azim = is_day
                           ? (noon_azim + (phase - 0.5f) * 2.0f * sweep_half_rad)
                           : (noon_azim + kPi * 0.25f + (phase - 0.5f) * 1.6f * sweep_half_rad);

    const float cos_e = std::cos(elev);
    Vec3 dir{
        cos_e * std::cos(azim),
        std::sin(elev),
        cos_e * std::sin(azim),
    };
    return normalize_vec3(dir);
}

// Shadow envelope that smoothly hits 0.0 at kDawnSwapHour (6.0) and kDuskSwapHour (19.0)
// so sun <-> moon swaps happen with zero visible shadow pop (item 11).
float compute_swap_shadow_envelope(float h) noexcept {
    const float d_dawn = std::fabs(h - kDawnSwapHour);
    const float d_dusk = std::fabs(h - kDuskSwapHour);
    const float env_dawn = smoothstep_01(d_dawn / kSwapHalfWidth);
    const float env_dusk = smoothstep_01(d_dusk / kSwapHalfWidth);
    return std::min(env_dawn, env_dusk);
}

float step_toward(float cur, float target, float max_delta) noexcept {
    if (cur < target) return std::min(cur + max_delta, target);
    if (cur > target) return std::max(cur - max_delta, target);
    return target;
}

}  // namespace

Vec3 normalize_vec3(Vec3 v) noexcept {
    const float len2 = v.x * v.x + v.y * v.y + v.z * v.z;
    if (!std::isfinite(len2) || len2 <= 1e-12f) {
        return Vec3{0.0f, 1.0f, 0.0f};
    }
    const float inv = 1.0f / std::sqrt(len2);
    return Vec3{v.x * inv, v.y * inv, v.z * inv};
}

float elevation_degrees(Vec3 dir) noexcept {
    const Vec3 n = normalize_vec3(dir);
    return std::asin(std::clamp(n.y, -1.0f, 1.0f)) * kRadToDeg;
}

DayCycleSample evaluate_day_cycle(float time_hours, const NoonBaseline& baseline) noexcept {
    const float h = wrap_hours(time_hours);

    // Exact noon short-circuit guarantees bit-identical match to today's sun_style(0).
    if (std::fabs(h - 12.0f) <= 1e-5f) {
        DayCycleSample noon{};
        noon.light_dir = normalize_vec3(baseline.sun_dir);
        noon.light_color = {1.0f, 1.0f, 1.0f};
        noon.light_strength = 1.0f;
        noon.shadow_strength = baseline.shadow_strength;
        noon.shadow_softness = baseline.shadow_softness;
        noon.grade = ColorGradeParams{};
        noon.emissive_boost = 1.0f;
        noon.is_moon = false;
        return noon;
    }

    // Find surrounding cyclic keyframes [i0, i1].
    std::size_t i0 = kKeyframes.size() - 1;
    std::size_t i1 = 0;
    for (std::size_t i = 0; i < kKeyframes.size(); ++i) {
        const std::size_t next = (i + 1) % kKeyframes.size();
        const float h0 = kKeyframes[i].hour;
        const float h1 = (next == 0) ? 24.0f : kKeyframes[next].hour;
        if (h >= h0 && h < h1) {
            i0 = i;
            i1 = next;
            break;
        }
    }

    const Keyframe& k0 = kKeyframes[i0];
    const Keyframe& k1 = kKeyframes[i1];
    const float span = (i1 == 0) ? (24.0f - k0.hour) : (k1.hour - k0.hour);
    const float raw_t = (span > 1e-5f) ? ((h - k0.hour) / span) : 0.0f;
    const float t = smoothstep_01(raw_t);

    DayCycleSample out{};
    out.light_dir = compute_celestial_dir(h, baseline, out.is_moon);
    out.light_color = lerp_vec3(k0.light_color, k1.light_color, t);
    out.light_strength = lerpf(k0.light_strength, k1.light_strength, t);

    const float swap_env = compute_swap_shadow_envelope(h);
    out.shadow_strength = baseline.shadow_strength * lerpf(k0.shadow_mul, k1.shadow_mul, t) * swap_env;
    out.shadow_softness = baseline.shadow_softness * lerpf(k0.softness_mul, k1.softness_mul, t);
    out.grade = lerp_grade(k0.grade, k1.grade, t);
    if (out.grade.exposure < kNightExposureFloor) {
        out.grade.exposure = kNightExposureFloor;
    }
    out.emissive_boost = lerpf(k0.emissive_boost, k1.emissive_boost, t);

    return out;
}

DayShadowStabilizer::DayShadowStabilizer(float step_minutes, float blend_duration_sec) noexcept
    : step_minutes_(std::max(1.0f, step_minutes)),
      blend_duration_sec_(std::max(0.05f, blend_duration_sec)) {}

void DayShadowStabilizer::reset() noexcept {
    initialized_ = false;
    last_bucket_ = -1;
    blend_t_ = 1.0f;
}

Vec3 DayShadowStabilizer::update(float time_hours,
                                 float dt_sec,
                                 const NoonBaseline& baseline,
                                 float current_shadow_strength) noexcept {
    const float h = wrap_hours(time_hours);
    const float total_minutes = h * 60.0f;
    const int bucket = static_cast<int>(std::floor(total_minutes / step_minutes_));
    const float snapped_hours = (static_cast<float>(bucket) * step_minutes_) / 60.0f;

    bool dummy_moon = false;
    const Vec3 quantized_dir = compute_celestial_dir(snapped_hours, baseline, dummy_moon);

    if (!initialized_) {
        initialized_ = true;
        last_bucket_ = bucket;
        from_dir_ = quantized_dir;
        target_dir_ = quantized_dir;
        blend_t_ = 1.0f;
        return target_dir_;
    }

    // If shadow is completely faded out (dawn/dusk swap), snap immediately so no sweep appears.
    if (current_shadow_strength <= 1e-4f) {
        last_bucket_ = bucket;
        from_dir_ = quantized_dir;
        target_dir_ = quantized_dir;
        blend_t_ = 1.0f;
        return target_dir_;
    }

    if (bucket != last_bucket_) {
        // Start short smooth blend from current interpolated direction to new bucket direction.
        const float u = smoothstep_01(blend_t_);
        from_dir_ = normalize_vec3(lerp_vec3(from_dir_, target_dir_, u));
        target_dir_ = quantized_dir;
        last_bucket_ = bucket;
        blend_t_ = 0.0f;
    }

    if (blend_t_ < 1.0f) {
        const float dt = std::max(0.0f, dt_sec);
        blend_t_ = std::min(1.0f, blend_t_ + dt / blend_duration_sec_);
    }

    const float u = smoothstep_01(blend_t_);
    Vec3 blended = normalize_vec3(lerp_vec3(from_dir_, target_dir_, u));
    // Enforce elevation floor even mid-blend.
    if (blended.y < kMinSinElev) {
        blended.y = kMinSinElev;
        blended = normalize_vec3(blended);
    }
    return blended;
}

void DaySceneBlender::reset(bool indoors, bool in_cutscene) noexcept {
    initialized_ = true;
    indoor_t_ = indoors ? 1.0f : 0.0f;
    cutscene_t_ = in_cutscene ? 1.0f : 0.0f;
}

void DaySceneBlender::update(bool indoors, bool in_cutscene, float dt_sec) noexcept {
    if (!initialized_) {
        reset(indoors, in_cutscene);
        return;
    }
    const float dt = std::max(0.0f, dt_sec);
    indoor_t_ = step_toward(indoor_t_, indoors ? 1.0f : 0.0f, dt / kDoorBlendSeconds);
    cutscene_t_ = step_toward(cutscene_t_, in_cutscene ? 1.0f : 0.0f, dt / kCutsceneBlendSeconds);
}

float DaySceneBlender::effective_lighting_weight() const noexcept {
    const float outdoor_w = 1.0f - smoothstep_01(indoor_t_);
    const float play_w = 1.0f - smoothstep_01(cutscene_t_);
    return outdoor_w * play_w;
}

ColorGradeParams DaySceneBlender::effective_grade(const ColorGradeParams& day_grade,
                                                  IndoorKind indoor_kind) const noexcept {
    const ColorGradeParams neutral{};
    const float indoor_tint_cap = (indoor_kind == IndoorKind::House) ? kHouseGradeScale : 0.0f;
    const float outdoor_w = 1.0f - smoothstep_01(indoor_t_);
    const float space_weight = lerpf(indoor_tint_cap, 1.0f, outdoor_w);
    const float play_w = 1.0f - smoothstep_01(cutscene_t_);
    const float final_w = space_weight * play_w;

    if (final_w <= 1e-6f) {
        return neutral;
    }
    if (final_w >= 1.0f - 1e-6f) {
        return day_grade;
    }
    return lerp_grade(neutral, day_grade, final_w);
}

}  // namespace remaster
