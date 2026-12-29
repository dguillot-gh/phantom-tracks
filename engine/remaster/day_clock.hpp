#pragma once

#include "picture_style.hpp"

#include <cstdint>
#include <optional>
#include <string_view>

namespace remaster {

// Read-only snapshot of the emulated DS RTC time (hours, minutes, seconds).
// Never writes back to the DS clock or touches game memory (item 8).
struct DsRtcTime {
    int hour   = 12;  // 0..23
    int minute = 0;   // 0..59
    int second = 0;   // 0..59

    float to_hours() const noexcept;
};

// Manages the picture-only day/night clock (item 8 + --day-time debug flag):
// - Off:      returns std::nullopt (day/night disabled)
// - DsClock:  returns the read-only emulated RTC time directly
// - Fast:     starts at the DS clock's time, advances 24 virtual hours in 24 real
//             minutes (86,400 frames at 60 fps = 1 virtual second per game frame),
//             and stands completely still while paused.
// - Debug override (`--day-time <hours>`): overrides picture time regardless of clock.
class DayClock {
public:
    static constexpr double kDefaultFps = 60.0;
    static constexpr double kFastCycleMinutes = 24.0;
    static constexpr double kFastHoursPerFrameAt60Fps =
        24.0 / (kFastCycleMinutes * 60.0 * kDefaultFps);  // 1/3600 hours per 60fps frame

    void set_mode(DayNightMode mode) noexcept;
    DayNightMode mode() const noexcept { return mode_; }

    // Debug CLI override (e.g. `--day-time 21.5`). Pass std::nullopt to clear.
    void set_debug_time_override(std::optional<float> hours) noexcept;
    std::optional<float> debug_time_override() const noexcept { return debug_override_; }

    // Resets Fast clock seed so the next step re-seeds from the DS RTC.
    void reset_fast_seed() noexcept { fast_seeded_ = false; }

    // Advances the picture clock by one emulated game frame.
    // `ds_rtc`: read-only time queried from the runtime's emulated RTC.
    // `paused`: when true, Fast clock stands completely still.
    // `frame_rate_hz`: game frame rate (defaults to 60.0 Hz; e.g. 59.826098 Hz or 60.0 Hz).
    // Returns active picture time in [0, 24), or std::nullopt when Off and no debug override.
    std::optional<float> step_frame(const DsRtcTime& ds_rtc,
                                    bool paused,
                                    double frame_rate_hz = kDefaultFps) noexcept;

    // Current picture time without advancing.
    std::optional<float> current_hours(const DsRtcTime& ds_rtc) const noexcept;

    // Parses a `--day-time <val>` CLI argument (accepts 0..24 floats, e.g. "21.5").
    static std::optional<float> parse_day_time_arg(std::string_view arg) noexcept;

private:
    DayNightMode mode_ = DayNightMode::Off;
    bool fast_seeded_ = false;
    double fast_hours_ = 12.0;
    std::optional<float> debug_override_{};
};

}  // namespace remaster
