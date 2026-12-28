#include "day_cycle.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>

using namespace remaster;

static bool near_f(float a, float b, float eps = 1e-5f) {
    return std::fabs(a - b) <= eps;
}

static float vec_dist(Vec3 a, Vec3 b) {
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    const float dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

int main() {
    const NoonBaseline base{
        normalize_vec3({0.35f, 0.85f, 0.39f}),
        0.55f,
        1.00f,
    };

    // 1. Noon (12.0h) equals today's sun_style(0) bit-for-bit, with neutral grade.
    {
        const DayCycleSample noon = evaluate_day_cycle(12.0f, base);
        assert(near_f(noon.light_dir.x, base.sun_dir.x));
        assert(near_f(noon.light_dir.y, base.sun_dir.y));
        assert(near_f(noon.light_dir.z, base.sun_dir.z));
        assert(near_f(noon.light_color.x, 1.0f));
        assert(near_f(noon.light_color.y, 1.0f));
        assert(near_f(noon.light_color.z, 1.0f));
        assert(near_f(noon.light_strength, 1.0f));
        assert(near_f(noon.shadow_strength, base.shadow_strength));
        assert(near_f(noon.shadow_softness, base.shadow_softness));
        assert(is_neutral(noon.grade));
        assert(near_f(noon.emissive_boost, 1.0f));
        assert(!noon.is_moon);
    }

    // 2. Full 24h sweep in 1-minute steps (1440 steps):
    //    - Explicit per-value continuity jump limits
    //    - Midnight wrap joins smoothly (23:59 -> 00:00)
    //    - Elevation ALWAYS >= 25.0 degrees
    //    - Exposure ALWAYS >= kNightExposureFloor (0.62)
    //    - Dawn/dusk sun<->moon swap occurs only while shadow_strength == 0
    {
        constexpr float kMaxColorStep    = 0.015f;
        constexpr float kMaxStrengthStep = 0.010f;
        constexpr float kMaxShadowStep   = 0.035f;
        constexpr float kMaxSoftnessStep = 0.020f;
        constexpr float kMaxExposureStep = 0.010f;
        constexpr float kMaxWarmthStep   = 0.020f;
        constexpr float kMaxEmissiveStep = 0.015f;
        constexpr float kMaxDirStep      = 0.025f;  // when not swapping at shadow == 0

        DayCycleSample prev = evaluate_day_cycle(0.0f, base);
        for (int minute = 1; minute <= 1440; ++minute) {
            const float h = static_cast<float>(minute % 1440) / 60.0f;
            const DayCycleSample cur = evaluate_day_cycle(h, base);

            // Elevation floor >= 25 degrees
            const float elev = elevation_degrees(cur.light_dir);
            assert(elev >= kMinLightElevationDeg - 1e-3f);

            // Exposure floor >= 0.62
            assert(cur.grade.exposure >= kNightExposureFloor - 1e-5f);

            // Continuity limits per 1-minute step
            assert(vec_dist(prev.light_color, cur.light_color) <= kMaxColorStep);
            assert(std::fabs(prev.light_strength - cur.light_strength) <= kMaxStrengthStep);
            assert(std::fabs(prev.shadow_strength - cur.shadow_strength) <= kMaxShadowStep);
            assert(std::fabs(prev.shadow_softness - cur.shadow_softness) <= kMaxSoftnessStep);
            assert(std::fabs(prev.grade.exposure - cur.grade.exposure) <= kMaxExposureStep);
            assert(std::fabs(prev.grade.warmth - cur.grade.warmth) <= kMaxWarmthStep);
            assert(std::fabs(prev.emissive_boost - cur.emissive_boost) <= kMaxEmissiveStep);

            if (prev.is_moon != cur.is_moon) {
                // Swap must happen while shadow is faded out!
                assert(cur.shadow_strength <= 0.01f || prev.shadow_strength <= 0.01f);
            } else {
                assert(vec_dist(prev.light_dir, cur.light_dir) <= kMaxDirStep);
            }

            prev = cur;
        }
    }

    // 3. Midnight (0.0) and 24.0 are identical.
    {
        const DayCycleSample h0 = evaluate_day_cycle(0.0f, base);
        const DayCycleSample h24 = evaluate_day_cycle(24.0f, base);
        assert(near_f(h0.grade.exposure, h24.grade.exposure));
        assert(near_f(h0.light_color.x, h24.light_color.x));
        assert(near_f(h0.shadow_strength, h24.shadow_strength));
        assert(vec_dist(h0.light_dir, h24.light_dir) < 1e-5f);
    }

    // 4. Night is blue & calm, keeps saturation, boosts point lights, casts weak soft shadows.
    {
        const DayCycleSample night = evaluate_day_cycle(2.0f, base);
        assert(night.is_moon);
        assert(night.light_color.z > night.light_color.x);   // blue tint
        assert(night.grade.exposure >= kNightExposureFloor);
        assert(night.grade.saturation >= 0.85f);
        assert(night.emissive_boost > 1.4f);                 // lamps/fires glow more
        assert(night.shadow_strength < base.shadow_strength * 0.5f);
        assert(night.shadow_softness > base.shadow_softness * 1.3f);
    }

    // 5. Shadow stabilizer stays >= 25 deg and blends smoothly between discrete steps.
    {
        DayShadowStabilizer stab(10.0f, 1.0f);
        Vec3 d0 = stab.update(10.0f, 1.0f / 60.0f, base, 0.5f);
        Vec3 d1 = stab.update(10.05f, 1.0f / 60.0f, base, 0.5f);
        // Same 10-minute bucket -> identical direction (zero crawl!)
        assert(vec_dist(d0, d1) < 1e-6f);

        // Next bucket -> starts smooth blend, reaches target after 1.0s
        Vec3 d_mid = stab.update(10.20f, 0.5f, base, 0.5f);
        Vec3 d_end = stab.update(10.20f, 0.6f, base, 0.5f);
        assert(elevation_degrees(d_mid) >= kMinLightElevationDeg - 1e-3f);
        assert(elevation_degrees(d_end) >= kMinLightElevationDeg - 1e-3f);
        assert(vec_dist(d0, d_mid) > 1e-4f);
        assert(vec_dist(d_mid, d_end) > 1e-4f);
    }

    std::printf("[PASS] test_day_cycle\n");
    return 0;
}
