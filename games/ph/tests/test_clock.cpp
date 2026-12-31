// The DS clock setting written into the game's own time (frontend/src/ph_clock.hpp).
#include <cstdint>
#include <cstdio>
#include <map>

#include "ntr/clock_date.hpp"
#include "ph_clock.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

namespace {

using namespace ph::clock;
using ntr::ds_clock::wanted;

struct Ram {
    std::map<uint32_t, uint32_t> m;
    uint32_t word(int i) { return m[kTime + uint32_t(i) * 4]; }
    bool set(const std::tm& t) {
        return ph::clock::set(t, [this](uint32_t a) { return m[a]; }, [this](uint32_t a, uint32_t v) { m[a] = v; });
    }
    void is(int year, int month, int day, int weekday, int hour, int minute, int second) {
        const int v[] = {year, month, day, weekday, hour, minute, second, 40};
        for (int i = 0; i < kWords; i++) m[kTime + uint32_t(i) * 4] = uint32_t(v[i]);
        m[kTime + 32] = 1234, m[kTime + 36] = 0x02001000;  // (its last VBlank, and the things of the day)
    }
};

std::tm at(int year, int month, int day, int weekday, int hour, int minute, int second) {
    std::tm t{};
    t.tm_year = year - 1900, t.tm_mon = month - 1, t.tm_mday = day, t.tm_wday = weekday;
    t.tm_hour = hour, t.tm_min = minute, t.tm_sec = second;
    return t;
}

void hour_chosen() {
    const std::tm t = wanted(22, 0, at(2026, 12, 24, 4, 15, 37, 12));
    Ram r;
    r.is(26, 12, 24, 4, 15, 37, 12);
    CHECK(r.set(t));
    CHECK(r.word(kYear) == 26 && r.word(kMonth) == 12 && r.word(kDay) == 24 && r.word(kWeekday) == 4);
    CHECK(r.word(kHour) == 22 && r.word(kMinute) == 0 && r.word(kSecond) == 0 && r.word(kVBlanks) == 0);
    CHECK(r.m[kTime + 32] == 1234 && r.m[kTime + 36] == 0x02001000);  // (nothing past the time is touched)
}

void real() {
    const std::tm t = wanted(-1, 0, at(2027, 1, 3, 0, 9, 5, 60));  // (a leap second)
    Ram r;
    r.is(26, 12, 24, 4, 22, 0, 9);  // a state from another day, at the hour chosen then
    CHECK(r.set(t));
    CHECK(r.word(kYear) == 27 && r.word(kMonth) == 1 && r.word(kDay) == 3 && r.word(kWeekday) == 0);
    CHECK(r.word(kHour) == 9 && r.word(kMinute) == 5 && r.word(kSecond) == 59);
}

void next_day() {
    const std::tm t = wanted(0, 1, at(2026, 12, 31, 4, 23, 50, 0));
    Ram r;
    r.is(26, 12, 31, 4, 23, 50, 0);
    const auto peek = [&](uint32_t a) { return r.m[a]; };
    CHECK(!same_day(t, peek));
    CHECK(r.set(t) && same_day(t, peek));
    CHECK(r.word(kYear) == 27 && r.word(kMonth) == 1 && r.word(kDay) == 1 && r.word(kWeekday) == 5 && r.word(kHour) == 0);
}

void letters() {
    Ram r;
    r.is(26, 12, 31, 4, 9, 0, 0);
    const uint32_t things = 0x02300000u;
    std::map<uint32_t, uint16_t> h;
    const auto date = [](int y, int m, int d) { return uint16_t(y | m << 7 | d << 11); };
    const auto slot = [&](int i) -> uint16_t& { return h[things + kDates + uint32_t(i) * 2]; };
    slot(5) = date(27, 1, 3);            // (not a letter's: the game sees to it)
    slot(19) = date(26, 12, 30);         // yesterday
    slot(20) = date(26, 12, 31);         // today
    slot(21) = date(27, 1, 1);           // ahead, by the year alone
    slot(22) = 0;                        // none
    slot(25) = date(99, 12, 31);
    const auto run = [&] {
        return letters_not_ahead(things, [&](uint32_t a) { return r.m[a]; }, [&](uint32_t a) { return h[a]; },
                                 [&](uint32_t a, uint16_t v) { h[a] = v; });
    };
    CHECK(run() == 2);
    CHECK(slot(5) == date(27, 1, 3) && slot(19) == date(26, 12, 30) && slot(20) == date(26, 12, 31) && slot(22) == 0);
    CHECK(slot(21) == date(26, 12, 31) && slot(25) == date(26, 12, 31));
    CHECK(run() == 0);
}

void not_started() {
    Ram r;  // all zero: month 0
    CHECK(!r.set(at(2026, 12, 24, 4, 22, 0, 0)));
    CHECK(r.word(kHour) == 0 && r.word(kMonth) == 0);
    r.is(26, 12, 24, 4, 77, 0, 0);  // something else there
    CHECK(!r.set(at(2026, 12, 24, 4, 22, 0, 0)));
    CHECK(r.word(kHour) == 77);
}

}  // namespace

int main() {
    hour_chosen();
    real();
    next_day();
    letters();
    not_started();
    if (failures) return std::fprintf(stderr, "%d checks failed\n", failures), 1;
    std::puts("clock: all checks passed");
    return 0;
}
