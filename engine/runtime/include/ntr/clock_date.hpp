// The DS clock setting's date sums (Runtime::set_clock): an hour, and a number of days after today. No time zone or
// summer time comes into it, as the DS knows neither. Header only (engine/tests/test_clock_date.cpp).
#pragma once

#include <algorithm>
#include <ctime>

namespace ntr::ds_clock {

// The DS's clock ends with the year 2099.
constexpr int kLastYear = 2099;

// Days since 1 January 1970, and back (the Gregorian calendar).
constexpr long day_number(int year, int month, int day) {
    const long y = year - (month <= 2), era = (y >= 0 ? y : y - 399) / 400, yoe = y - era * 400;
    const long doy = (153L * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    return era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;
}
constexpr void day_date(long number, int& year, int& month, int& day) {
    const long z = number + 719468, era = (z >= 0 ? z : z - 146096) / 146097, doe = z - era * 146097;
    const long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const long mp = (5 * doy + 2) / 153;
    day = int(doy - (153 * mp + 2) / 5 + 1), month = int(mp < 10 ? mp + 3 : mp - 9);
    year = int(yoe + era * 400 + (month <= 2));
}

// How many days may be added to `now` before the DS's clock ends.
inline int days_left(const std::tm& now) {
    return int(std::max(0L, day_number(kLastYear, 12, 31) - day_number(now.tm_year + 1900, now.tm_mon + 1, now.tm_mday)));
}

// The time the setting asks for: `now` itself (hour -1, Real; `days` is not looked at), or `hour` (0 to 23) o'clock,
// `days` days after today, 31 December 2099 at the latest.
inline std::tm wanted(int hour, int days, std::tm now) {
    now.tm_sec = std::min(now.tm_sec, 59);  // (a leap second)
    if (hour < 0) return now;
    now.tm_hour = hour, now.tm_min = 0, now.tm_sec = 0;
    if (days <= 0) return now;
    const long number = day_number(now.tm_year + 1900, now.tm_mon + 1, now.tm_mday) + std::min(days, days_left(now));
    int year = 0, month = 0, day = 0;
    day_date(number, year, month, day);
    now.tm_year = year - 1900, now.tm_mon = month - 1, now.tm_mday = day;
    now.tm_wday = int((number + 4) % 7);  // (1 January 1970 was a Thursday)
    now.tm_yday = int(number - day_number(year, 1, 1));
    return now;
}

}  // namespace ntr::ds_clock
