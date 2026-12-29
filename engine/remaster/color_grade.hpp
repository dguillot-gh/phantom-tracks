#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace remaster {

// Pure CPU colour grading parameters (no GL dependency).
// Neutral values produce an exact bit-identical pass-through and skip the GPU pass.
struct ColorGradeParams {
    float exposure   = 1.0f;  // Linear multiplier: 1.0 = neutral, range [0.40, 1.60]
    float contrast   = 0.0f;  // Pivot 0.5 adjustment: 0.0 = neutral, range [-1.0, 1.0]
    float highlights = 0.0f;  // Upper-luma rolloff/boost: 0.0 = neutral, range [-1.0, 1.0]
    float shadows    = 0.0f;  // Lower-luma lift/deepen: 0.0 = neutral, range [-1.0, 1.0]
    float saturation = 1.0f;  // Rec.709 chroma scale: 1.0 = neutral, range [0.0, 2.0]
    float hue_shift  = 0.0f;  // Degrees around achromatic axis: 0.0 = neutral, range [-180.0, 180.0]
    float warmth     = 0.0f;  // Colour temperature bias: 0.0 = neutral, range [-1.0, 1.0]

    constexpr bool operator==(const ColorGradeParams&) const = default;
};

struct ColorGradeRange {
    float min_val;
    float max_val;
    float neutral_val;
};

inline constexpr ColorGradeRange kExposureRange   = {0.40f, 1.60f, 1.0f};
inline constexpr ColorGradeRange kContrastRange   = {-1.0f, 1.0f,  0.0f};
inline constexpr ColorGradeRange kHighlightsRange = {-1.0f, 1.0f,  0.0f};
inline constexpr ColorGradeRange kShadowsRange    = {-1.0f, 1.0f,  0.0f};
inline constexpr ColorGradeRange kSaturationRange = {0.0f,  2.0f,  1.0f};
inline constexpr ColorGradeRange kHueShiftRange   = {-180.0f, 180.0f, 0.0f};
inline constexpr ColorGradeRange kWarmthRange     = {-1.0f, 1.0f,  0.0f};

// Minimum exposure floor for night and combined day+look grades so enemies,
// holes, ledges, and signs always stay readable.
inline constexpr float kNightExposureFloor = 0.62f;

enum class BuiltinLook : std::uint8_t {
    Off = 0,
    Warm,
    Cool,
    Vivid,
    Soft,
    NightBlue,
    OldFilm,
    Count
};

struct BuiltinLookInfo {
    BuiltinLook id;
    const char* key;           // Stable internal/config key
    const char* display_name;  // Short plain English label (translation key source)
    ColorGradeParams params;
};

// Built-in looks are immutable and intentionally gentle so DS cel-shaded art stays recognisable.
const std::array<BuiltinLookInfo, static_cast<std::size_t>(BuiltinLook::Count)>& builtin_looks();
const BuiltinLookInfo& builtin_look_info(BuiltinLook look);
ColorGradeParams builtin_look_params(BuiltinLook look);

// Exact neutrality test (epsilon 1e-6f). When true, the post-3D pass must not run at all.
bool is_neutral(const ColorGradeParams& p) noexcept;

// Clamps all seven parameters to their valid ranges (non-finite values reset to neutral).
ColorGradeParams clamp_grade(const ColorGradeParams& p) noexcept;

// Linear interpolation between two grades (used for door/cutscene blends and keyframe transitions).
ColorGradeParams lerp_grade(const ColorGradeParams& a, const ColorGradeParams& b, float t) noexcept;

// Composes a time-of-day grade with a player's colour look into a single pass.
//
// Composition order (applied in one unified post-3D shader pass):
//   1. Exposure:   multiplicative (day.exposure * look.exposure), then clamped to
//                  >= min_exposure_floor when day_active is true so night + dark look
//                  never crushes scene readability below the 0.62 floor.
//   2. Contrast:   additive (day.contrast + look.contrast), clamped to kContrastRange.
//   3. Highlights: additive (day.highlights + look.highlights), clamped to kHighlightsRange.
//   4. Shadows:    additive (day.shadows + look.shadows), clamped to kShadowsRange.
//   5. Saturation: multiplicative (day.saturation * look.saturation), clamped to kSaturationRange,
//                  so a player's "Vivid" look stays vivid at night.
//   6. Hue shift:  additive (day.hue_shift + look.hue_shift), wrapped to [-180, 180].
//   7. Warmth:     additive (day.warmth + look.warmth), clamped to kWarmthRange.
//
// Note: when day_active is false (or day_grade is neutral), returns clamp_grade(user_look)
// without imposing the night exposure floor (so user looks still work freely on their own).
ColorGradeParams compose_grades(const ColorGradeParams& day_grade,
                                const ColorGradeParams& user_look,
                                bool day_active,
                                float min_exposure_floor = kNightExposureFloor) noexcept;

struct Rgb {
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
};

// Reference CPU implementation matching the GLSL 330 core / 320 es fragment shader formula
// operation-for-operation:
//   1. Exposure scale
//   2. Warmth R/G/B balance
//   3. Shadows & Highlights (Rec.709 luma smoothstep masks)
//   4. Contrast around 0.5 pivot
//   5. Saturation (Rec.709 luma mix)
//   6. Hue shift (Rodrigues rotation around achromatic (1,1,1)/sqrt(3) axis)
//   7. Clamp to [0, 1]
// If is_neutral(p) is true, returns input rgb bit-for-bit unchanged.
Rgb apply_color_grade(Rgb rgb, const ColorGradeParams& p) noexcept;

// Convenience helper for CPU-side screenshot or save-state thumbnail grading (RGBA8 in-place).
// Does nothing if is_neutral(p) is true.
void apply_color_grade_rgba8(std::uint8_t* rgba, std::size_t pixel_count, const ColorGradeParams& p) noexcept;

}  // namespace remaster
