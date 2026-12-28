#include "day_clock.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>

namespace remaster {

namespace {

double wrap_24(double h) noexcept {
    if (!std::isfinite(h)) return 12.0;
    double r = std::fmod(h, 24.0);
    if (r < 0.0) r += 24.0;
    return r;
}

}  // namespace

float DsRtcTime::to_hours() const noexcept {
    const int h = std::clamp(hour, 0, 23);
    const int m = std::clamp(minute, 0, 59);
    const int s = std::clamp(second, 0, 59);
    return static_cast<float>(h) + static_cast<float>(m) / 60.0f + static_cast<float>(s) / 3600.0f;
}

void DayClock::set_mode(DayNightMode mode) noexcept {
    if (mode_ != mode) {
        mode_ = mode;
        if (mode_ == DayNightMode::Fast) {
            fast_seeded_ = false;
        }
    }
}

void DayClock::set_debug_time_override(std::optional<float> hours) noexcept {
    if (hours.has_value() && std::isfinite(*hours)) {
        debug_override_ = static_cast<float>(wrap_24(*hours));
    } else {
        debug_override_ = std::nullopt;
    }
}

std::optional<float> DayClock::step_frame(const DsRtcTime& ds_rtc,
                                          bool paused,
                                          double frame_rate_hz) noexcept {
    if (debug_override_.has_value()) {
        return debug_override_;
    }

    if (mode_ == DayNightMode::Off) {
        return std::nullopt;
    }

    if (mode_ == DayNightMode::DsClock) {
        return static_cast<float>(wrap_24(ds_rtc.to_hours()));
    }

    // DayNightMode::Fast
    if (!fast_seeded_) {
        fast_hours_ = wrap_24(ds_rtc.to_hours());
        fast_seeded_ = true;
    }

    if (!paused) {
        const double fps = (std::isfinite(frame_rate_hz) && frame_rate_hz > 1.0)
                               ? frame_rate_hz
                               : kDefaultFps;
        // 24 virtual hours in 24 real minutes => 1 virtual hour per 60 real seconds.
        const double delta_hours = 24.0 / (kFastCycleMinutes * 60.0 * fps);
        fast_hours_ = wrap_24(fast_hours_ + delta_hours);
    }

    return static_cast<float>(fast_hours_);
}

std::optional<float> DayClock::current_hours(const DsRtcTime& ds_rtc) const noexcept {
    if (debug_override_.has_value()) {
        return debug_override_;
    }
    if (mode_ == DayNightMode::Off) {
        return std::nullopt;
    }
    if (mode_ == DayNightMode::DsClock) {
        return static_cast<float>(wrap_24(ds_rtc.to_hours()));
    }
    if (!fast_seeded_) {
        return static_cast<float>(wrap_24(ds_rtc.to_hours()));
    }
    return static_cast<float>(fast_hours_);
}

std::optional<float> DayClock::parse_day_time_arg(std::string_view arg) noexcept {
    if (arg.empty() || arg.size() > 32) return std::nullopt;
    std::string buf(arg);
    char* end = nullptr;
    float val = std::strtof(buf.c_str(), &end);
    if (end != buf.c_str() + buf.size() || !std::isfinite(val)) {
        return std::nullopt;
    }
    if (val < 0.0f || val > 24.0f) {
        return std::nullopt;
    }
    return static_cast<float>(wrap_24(val));
}

}  // namespace remaster
