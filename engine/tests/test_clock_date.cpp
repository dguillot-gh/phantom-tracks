// The DS clock setting's date sums (engine/runtime/include/ntr/clock_date.hpp).
#include <cstdio>

#include "ntr/clock_date.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

using namespace ntr::ds_clock;

static std::tm at(int year, int month, int day, int hour = 15, int minute = 37, int second = 12) {
    std::tm t{};
    t.tm_year = year - 1900, t.tm_mon = month - 1, t.tm_mday = day;
    t.tm_wday = int((day_number(year, month, day) + 4) % 7);
    t.tm_hour = hour, t.tm_min = minute, t.tm_sec = second;
    return t;
}

static bool is(const std::tm& t, int year, int month, int day, int weekday, int hour) {
    return t.tm_year == year - 1900 && t.tm_mon == month - 1 && t.tm_mday == day && t.tm_wday == weekday && t.tm_hour == hour &&
           t.tm_min == 0 && t.tm_sec == 0;
}

int main() {
    // Real: now, whatever days are left in the settings.
    std::tm t = wanted(-1, 5, at(2026, 12, 31));
    CHECK(t.tm_mday == 31 && t.tm_mon == 11 && t.tm_hour == 15 && t.tm_min == 37 && t.tm_sec == 12);
    CHECK(wanted(-1, 0, at(2026, 12, 31, 23, 59, 60)).tm_sec == 59);
    // An hour, today.
    CHECK(is(wanted(22, 0, at(2026, 12, 24)), 2026, 12, 24, 4, 22));
    // The next day; the end of a month, of a year.
    CHECK(is(wanted(0, 1, at(2026, 12, 24)), 2026, 12, 25, 5, 0));
    CHECK(is(wanted(14, 1, at(2027, 4, 30)), 2027, 5, 1, 6, 14));
    CHECK(is(wanted(0, 1, at(2026, 12, 31)), 2027, 1, 1, 5, 0));
    CHECK(wanted(0, 1, at(2026, 12, 31)).tm_yday == 0);
    // 29 February, in a leap year and not.
    CHECK(is(wanted(9, 1, at(2028, 2, 28)), 2028, 2, 29, 2, 9));
    CHECK(is(wanted(9, 2, at(2028, 2, 28)), 2028, 3, 1, 3, 9));
    CHECK(is(wanted(9, 1, at(2027, 2, 28)), 2027, 3, 1, 1, 9));
    CHECK(is(wanted(9, 366, at(2028, 2, 29)), 2029, 3, 1, 4, 9));
    // The DS's last day: never past it.
    CHECK(days_left(at(2099, 12, 31)) == 0 && days_left(at(2099, 12, 30)) == 1 && days_left(at(2098, 12, 31)) == 365);
    CHECK(is(wanted(23, 1, at(2099, 12, 30)), 2099, 12, 31, 4, 23));
    CHECK(is(wanted(23, 9, at(2099, 12, 30)), 2099, 12, 31, 4, 23));
    CHECK(is(wanted(23, 36524, at(2026, 12, 31)), 2099, 12, 31, 4, 23));
    CHECK(days_left(at(2101, 1, 1)) == 0);
    // Every day of the DS's century follows the one before.
    int year = 2000, month = 1, day = 1;
    for (long n = day_number(2000, 1, 1), end = day_number(2099, 12, 31); n < end; n++) {
        int y, m, d;
        day_date(n + 1, y, m, d);
        const bool next = (y == year && m == month && d == day + 1) || (y == year && m == month + 1 && d == 1 && day >= 28) ||
                          (y == year + 1 && m == 1 && d == 1 && month == 12 && day == 31);
        if (!next || day_number(y, m, d) != n + 1) CHECK(!"a day out of order");
        year = y, month = m, day = d;
    }
    CHECK(year == 2099 && month == 12 && day == 31);
    if (failures) return std::fprintf(stderr, "%d checks failed\n", failures), 1;
    std::puts("clock_date: all checks passed");
    return 0;
}
