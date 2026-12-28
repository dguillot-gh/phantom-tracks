#pragma once

#include "color_grade.hpp"

#include <cstdint>

namespace remaster {

struct Vec3 {
    float x = 0.0f;
    float y = 1.0f;
    float z = 0.0f;
};

// Baseline values from today's `remaster::sun_style(0)` (outdoors) so that
// noon (12.0h) reproduces today's picture bit-for-bit (item 9).
struct NoonBaseline {
    Vec3  sun_dir         = {0.35f, 0.85f, 0.39f};  // Populated from sun_style(0) in realtime_light.cpp
    float shadow_strength = 0.55f;                  // Populated from sun_style(0)
    float shadow_softness = 1.00f;                  // Populated from sun_style(0)
};

// Full outdoor time-of-day lighting and grading output (item 9).
struct DayCycleSample {
    Vec3  light_dir       = {0.35f, 0.85f, 0.39f};  // Unit vector towards sun or moon (elev >= 25 deg)
    Vec3  light_color     = {1.0f, 1.0f, 1.0f};     // RGB tint multiplier
    float light_strength  = 1.0f;                   // Directional light intensity multiplier
    float shadow_strength = 0.55f;                  // Shadow opacity (0 at dawn/dusk swap, weak at night)
    float shadow_softness = 1.00f;                  // Shadow PCF/softness factor (softer at night)
    ColorGradeParams grade{};                       // Exact neutral at noon; floor >= 0.62 at night
    float emissive_boost  = 1.0f;                   // Point light boost for lamps, fires, lava (item 10)
    bool  is_moon         = false;                  // True during night window
};

// Minimum sun/moon elevation above horizon (degrees) so shadows never stretch endlessly (item 11).
inline constexpr float kMinLightElevationDeg = 25.0f;

// Normalizes a 3D vector safely (returns {0,1,0} for degenerate input).
Vec3 normalize_vec3(Vec3 v) noexcept;

// Computes elevation angle in degrees (asin(clamp(dir.y, -1, 1))).
float elevation_degrees(Vec3 dir) noexcept;

// Evaluates the 24-hour day/night cycle for `time_hours` in [0, 24) (wraps cleanly at midnight).
// Guarantees:
// - At time_hours == 12.0f: light_dir, shadow_strength, shadow_softness match `baseline`
//   exactly; light_color == (1,1,1); light_strength == 1.0; emissive_boost == 1.0;
//   grade is exact neutral.
// - Smooth C0/C1 transitions across all keyframes and across 24:00 -> 00:00 (no midnight jump).
// - Light elevation is ALWAYS >= 25.0 degrees.
// - Dawn/dusk swaps sun <-> moon only while shadow_strength == 0.0.
// - Night grade exposure is ALWAYS >= kNightExposureFloor (0.62f).
DayCycleSample evaluate_day_cycle(float time_hours,
                                  const NoonBaseline& baseline = NoonBaseline{}) noexcept;

// Prevents shadow crawling and flickering (item 11):
// Quantizes light direction updates to discrete angular/time steps and smoothly
// blends between the previous step and the new step over `blend_duration_sec`
// while keeping `snapped_shadow_view` texel snapping active in GlLighting.
class DayShadowStabilizer {
public:
    explicit DayShadowStabilizer(float step_minutes = 10.0f,
                                 float blend_duration_sec = 1.25f) noexcept;

    void reset() noexcept;

    // Updates stabilized direction for `time_hours` and frame `dt_sec`.
    // When `shadow_strength <= 1e-4f` (dawn/dusk swap), snaps immediately to the
    // new body (sun <-> moon) with zero visible shadow pop.
    Vec3 update(float time_hours,
                float dt_sec,
                const NoonBaseline& baseline,
                float current_shadow_strength) noexcept;

private:
    float step_minutes_ = 10.0f;
    float blend_duration_sec_ = 1.25f;

    bool initialized_ = false;
    int last_bucket_ = -1;
    Vec3 from_dir_{0.0f, 1.0f, 0.0f};
    Vec3 target_dir_{0.0f, 1.0f, 0.0f};
    float blend_t_ = 1.0f;
};

// Indoor space classification (item 12):
// - Unknown / Dungeon: NO outdoor grade tint indoors (0%), keeps today's indoor lighting.
// - House:             at most 25% of the outdoor colour grade, keeps today's indoor lighting.
enum class IndoorKind : std::uint8_t {
    Unknown = 0,
    House,
    Dungeon,
};

// Smoothly blends door transitions (0.5s, item 12) and cutscene fades (item 13),
// ending cleanly at exact 0.0f or 1.0f targets.
class DaySceneBlender {
public:
    static constexpr float kDoorBlendSeconds     = 0.50f;
    static constexpr float kCutsceneBlendSeconds = 0.50f;
    static constexpr float kHouseGradeScale      = 0.25f;

    void reset(bool indoors, bool in_cutscene) noexcept;

    // Advances both blends by `dt_sec`.
    void update(bool indoors, bool in_cutscene, float dt_sec) noexcept;

    // 0.0 = fully outdoors, 1.0 = fully indoors.
    float indoor_factor() const noexcept { return indoor_t_; }

    // 0.0 = normal play, 1.0 = full cutscene (today's neutral picture).
    float cutscene_factor() const noexcept { return cutscene_t_; }

    // Computes the effective lighting blend weight [0..1] for outdoor day/night lighting:
    // 1.0 = full outdoor day/night lighting, 0.0 = today's baseline lighting (indoors or cutscene).
    float effective_lighting_weight() const noexcept;

    // Computes the effective colour grade given the outdoor `day_grade` and `indoor_kind`.
    // - Outdoors (normal play): 100% of `day_grade`
    // - Indoors (House):        25% of `day_grade`
    // - Indoors (Unknown/Dungeon): 0% (exact neutral)
    // - Cutscene:               blends smoothly to exact neutral
    ColorGradeParams effective_grade(const ColorGradeParams& day_grade,
                                     IndoorKind indoor_kind = IndoorKind::Unknown) const noexcept;

private:
    bool initialized_ = false;
    float indoor_t_ = 0.0f;
    float cutscene_t_ = 0.0f;
};

}  // namespace remaster
