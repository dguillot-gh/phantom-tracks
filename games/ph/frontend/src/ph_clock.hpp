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
//
// The things of the day (the time's +0x24; made as a save file starts, by overlay 3 0x020F3914, Europe 0x020F3974): 72
// bytes as they are in the save, of which 26 dates from +12 (days from bit 11, months from 7, years from 0), then what
// it works out: the flags of today (+72) and the days since (+76). Nearly every date is asked only "is it today", and
// two are made afresh when they lie ahead. The last seven are not: a letter comes on a day after its date, so one from
// a day the setting had moved to would wait for the real calendar to get there (letters_not_ahead).
// Header only (tests/test_clock.cpp).
#pragma once

#include <cstdint>
#include <ctime>

namespace ph::clock {

constexpr uint32_t kTime = 0x027E0DBCu;
constexpr int kYear = 0, kMonth = 1, kDay = 2, kWeekday = 3, kHour = 4, kMinute = 5, kSecond = 6, kVBlanks = 7, kWords = 8;

constexpr uint32_t kThings = kTime + 0x24;  // the things of the day (0: no save file is being played)
constexpr uint32_t kThingsSaved = 72, kDates = 12;
constexpr int kLetters = 19, kLettersEnd = 26;

// Whether the game's date is t's.
template <class Peek32>
bool same_day(const std::tm& t, const Peek32& peek32) {
    return peek32(kTime) == uint32_t(t.tm_year - 100) && peek32(kTime + kMonth * 4) == uint32_t(t.tm_mon + 1) &&
           peek32(kTime + kDay * 4) == uint32_t(t.tm_mday);
}

// A letter's date after today becomes today, as if it had been written now: it comes tomorrow. How many were.
template <class Peek32, class Peek16, class Poke16>
int letters_not_ahead(uint32_t things, const Peek32& peek32, const Peek16& peek16, const Poke16& poke16) {
    const uint32_t year = peek32(kTime), month = peek32(kTime + kMonth * 4), day = peek32(kTime + kDay * 4);
    if (year > 99 || month < 1 || month > 12 || day < 1 || day > 31) return 0;
    const auto order = [](uint32_t y, uint32_t m, uint32_t d) { return y << 9 | m << 5 | d; };
    int n = 0;
    for (int i = kLetters; i < kLettersEnd; i++) {
        const uint32_t at = things + kDates + uint32_t(i) * 2, date = peek16(at);
        if (!date || order(date & 127, date >> 7 & 15, date >> 11) <= order(year, month, day)) continue;
        poke16(at, uint16_t(year | month << 7 | day << 11)), n++;
    }
    return n;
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
