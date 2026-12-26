// The DS clock setting (Runtime::set_clock), in the game: Phantom Hourglass reads the DS's clock once, as it starts, and
// counts on from there by itself (a VBlank at a time). A clock set later, from the menu or after a state was loaded, never
// reached it: the hour chosen did nothing until the game was started again. So it is written into the game's own time, too.
//
// The time (data_027e0dbc, DTCM: the same address on USA and Europe, zeldaret/ph): year from 2000, month, day, day of the
// week (0 Sunday), hour, minute, second, VBlanks of this second, a word each. Its reader and its count: USA 0x02042700
// (from the constructor, 0x0211367C) and 0x0207B97C.
//
// What the game does with it: Beedle is Masked Beedle from 22:00 to midnight on weekdays and from 10:00 to noon on
// Saturdays and Sundays, looked up as his ship is put on the sea (a sea entered, his shop left), not while on it or aboard.
// The rest (his stock, prices of the day, treasures and salvage) goes by the date alone, looked at as a save file starts.
// Header only (tests/test_clock.cpp).
#pragma once

#include <cstdint>
#include <ctime>

namespace ph::clock {

constexpr uint32_t kTime = 0x027E0DBCu;
constexpr int kYear = 0, kMonth = 1, kDay = 2, kWeekday = 3, kHour = 4, kMinute = 5, kSecond = 6, kVBlanks = 7, kWords = 8;

// The time the setting asks for: today at `hour` (0 to 23), or `now` itself (-1, Real). As Runtime::set_clock has it.
inline std::tm wanted(int hour, std::tm now) {
    if (hour >= 0) now.tm_hour = hour, now.tm_min = 0, now.tm_sec = 0;
    return now;
}

// Writes it into the game. False, with nothing written: the game has no time yet (it reads the DS's clock as it starts).
template <class Peek32, class Poke32>
bool set(const std::tm& t, const Peek32& peek32, const Poke32& poke32) {
    const auto word = [&](int i) { return peek32(kTime + uint32_t(i) * 4); };
    if (word(kMonth) < 1 || word(kMonth) > 12 || word(kDay) < 1 || word(kDay) > 31 || word(kYear) > 99 || word(kWeekday) > 6 ||
        word(kHour) > 23 || word(kMinute) > 59 || word(kSecond) > 59)
        return false;
    const uint32_t v[kWords] = {uint32_t(t.tm_year - 100), uint32_t(t.tm_mon + 1), uint32_t(t.tm_mday), uint32_t(t.tm_wday),
                                uint32_t(t.tm_hour), uint32_t(t.tm_min), uint32_t(t.tm_sec > 59 ? 59 : t.tm_sec), 0};
    for (int i = 0; i < kWords; i++) poke32(kTime + uint32_t(i) * 4, v[i]);
    return true;
}

}  // namespace ph::clock
