#include "day_clock.hpp"
#include "day_cycle.hpp"

#include <cassert>
#include <cmath>
#include <cstdio>

using namespace remaster;

static bool near_f(float a, float b, float eps = 1e-3f) {
    return std::fabs(a - b) <= eps;
}

static void test_fast_clock_24min_and_pause() {
    DayClock clock;
    const DsRtcTime rtc{10, 30, 0};  // 10.5h

    // Off -> nullopt
    assert(!clock.step_frame(rtc, false).has_value());

    // DS clock -> reads RTC directly
    clock.set_mode(DayNightMode::DsClock);
    auto t_ds = clock.step_frame(rtc, false);
    assert(t_ds.has_value() && near_f(*t_ds, 10.5f));

    // Fast clock -> seeds from RTC, advances 24h in 24 minutes at 60fps (86,400 frames)
    clock.set_mode(DayNightMode::Fast);
    const int kFramesPer24Min = 24 * 60 * 60;  // 86,400 frames

    // Stands still while paused
    auto t_start = clock.step_frame(rtc, /*paused=*/true, 60.0);
    assert(t_start.has_value() && near_f(*t_start, 10.5f));
    for (int i = 0; i < 600; ++i) {
        auto t_p = clock.step_frame(rtc, /*paused=*/true, 60.0);
        assert(near_f(*t_p, 10.5f));
    }

    // Half cycle (12 minutes = 43,200 frames) -> 10.5 + 12.0 = 22.5h
    std::optional<float> t;
    for (int i = 0; i < kFramesPer24Min / 2; ++i) {
        t = clock.step_frame(rtc, /*paused=*/false, 60.0);
    }
    assert(t.has_value() && near_f(*t, 22.5f, 1e-2f));

    // Full cycle (another 12 minutes = 43,200 frames) -> wraps back to 10.5h
    for (int i = 0; i < kFramesPer24Min / 2; ++i) {
        t = clock.step_frame(rtc, /*paused=*/false, 60.0);
    }
    assert(t.has_value() && near_f(*t, 10.5f, 1e-2f));
}

static void test_debug_day_time_cli() {
    auto ok1 = DayClock::parse_day_time_arg("21.5");
    assert(ok1.has_value() && near_f(*ok1, 21.5f));

    auto ok2 = DayClock::parse_day_time_arg("24");
    assert(ok2.has_value() && near_f(*ok2, 0.0f));

    assert(!DayClock::parse_day_time_arg("-1").has_value());
    assert(!DayClock::parse_day_time_arg("25").has_value());
    assert(!DayClock::parse_day_time_arg("NaN").has_value());
    assert(!DayClock::parse_day_time_arg("noon").has_value());

    DayClock clock;
    clock.set_debug_time_override(ok1);
    auto t = clock.step_frame(DsRtcTime{12, 0, 0}, false);
    assert(t.has_value() && near_f(*t, 21.5f));
}

static void test_door_and_cutscene_blends() {
    const ColorGradeParams night = evaluate_day_cycle(2.0f).grade;
    DaySceneBlender blender;
    blender.reset(/*indoors=*/false, /*in_cutscene=*/false);
    assert(near_f(blender.effective_lighting_weight(), 1.0f));
    assert(blender.effective_grade(night, IndoorKind::Unknown) == night);

    // Enter door -> blends over 0.5s and lands on exact 1.0
    blender.update(/*indoors=*/true, false, 0.25f);
    assert(blender.indoor_factor() > 0.4f && blender.indoor_factor() < 0.6f);
    blender.update(/*indoors=*/true, false, 0.25f);
    assert(blender.indoor_factor() == 1.0f);
    assert(blender.effective_lighting_weight() == 0.0f);

    // Unknown / Dungeon indoors -> exact neutral grade (0% tint)
    assert(is_neutral(blender.effective_grade(night, IndoorKind::Unknown)));
    assert(is_neutral(blender.effective_grade(night, IndoorKind::Dungeon)));

    // House indoors -> 25% of outdoor grade
    const ColorGradeParams house_grade = blender.effective_grade(night, IndoorKind::House);
    assert(!is_neutral(house_grade));
    const ColorGradeParams expected_house = lerp_grade(ColorGradeParams{}, night, 0.25f);
    assert(near_f(house_grade.exposure, expected_house.exposure));
    assert(near_f(house_grade.warmth, expected_house.warmth));

    // Exit door back outdoors -> blends over 0.5s to exact 0.0
    blender.update(/*indoors=*/false, false, 0.50f);
    assert(blender.indoor_factor() == 0.0f);
    assert(blender.effective_lighting_weight() == 1.0f);

    // Cutscene starts -> blends to exact neutral
    blender.update(false, /*in_cutscene=*/true, 0.25f);
    assert(blender.cutscene_factor() > 0.4f && blender.cutscene_factor() < 0.6f);
    blender.update(false, /*in_cutscene=*/true, 0.25f);
    assert(blender.cutscene_factor() == 1.0f);
    assert(blender.effective_lighting_weight() == 0.0f);
    assert(is_neutral(blender.effective_grade(night, IndoorKind::House)));

    // Cutscene ends -> blends back to exact outdoor night grade
    blender.update(false, /*in_cutscene=*/false, 0.50f);
    assert(blender.cutscene_factor() == 0.0f);
    assert(blender.effective_grade(night, IndoorKind::Unknown) == night);
}

int main() {
    test_fast_clock_24min_and_pause();
    test_debug_day_time_cli();
    test_door_and_cutscene_blends();
    std::printf("[PASS] test_day_clock_and_blenders\n");
    return 0;
}
