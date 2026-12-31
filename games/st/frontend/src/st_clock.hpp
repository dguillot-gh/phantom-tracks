// The DS clock setting (Runtime::set_clock), in the game: Spirit Tracks reads the DS's clock once, as it starts, and
// from there adds the CPU's ticks to it. A time set later never reached it, so it is written into the game's own time.
//
// The object (zeldaret/st UnkStruct_02049bac): +0x00 year from 2000, month, day, day of the week (0 Sunday), +0x10 hour,
// minute, second, a word each, +0x1C the ticks at that time (64 bits). OS_GetTick is the overflow count (64 bits, a
// word pair) times 0x10000, plus timer 0: a tick is 64 cycles, so an overflow is an eighth of a second.
//
// What the game does with it: only ever "is it another day than then" (shop goods as the shop is entered, a prize for
// posted cards, passengers), so a date before the last one counts as another day too. The hour itself is used
// for nothing; two rooms change every five minutes, and take a time gone back as a change.
// Header only (tests/test_st_clock.cpp).
#pragma once

#include <cstdint>
#include <ctime>

namespace st::clock {

struct Where {
    uint32_t time;       // the object
    uint32_t overflows;  // OS_GetTick's count
};
constexpr Where kUsa = {0x02049B8Cu, 0x0204E8ECu}, kEurope = {0x02049BACu, 0x0204E90Cu};
constexpr uint32_t kTicks = 0x1C;

// Writes it into the game. False, with nothing written: the game has no time yet (it reads the DS's clock as it starts).
template <class Peek32, class Poke32>
bool set(const std::tm& t, const Where& at, const Peek32& peek32, const Poke32& poke32) {
    const auto word = [&](uint32_t i) { return peek32(at.time + i * 4); };
    if (word(0) > 99 || word(1) < 1 || word(1) > 12 || word(2) < 1 || word(2) > 31 || word(3) > 6 || word(4) > 23 ||
        word(5) > 59 || word(6) > 59)
        return false;
    // (never later than now: the game takes the difference, unsigned. The timer's part, below an eighth of a second, is left out)
    const uint64_t ticks = (uint64_t(peek32(at.overflows + 4)) << 32 | peek32(at.overflows)) << 16;
    const uint32_t v[] = {uint32_t(t.tm_year - 100), uint32_t(t.tm_mon + 1), uint32_t(t.tm_mday), uint32_t(t.tm_wday),
                          uint32_t(t.tm_hour), uint32_t(t.tm_min), uint32_t(t.tm_sec > 59 ? 59 : t.tm_sec)};
    for (uint32_t i = 0; i < 7; i++) poke32(at.time + i * 4, v[i]);
    poke32(at.time + kTicks, uint32_t(ticks)), poke32(at.time + kTicks + 4, uint32_t(ticks >> 32));
    return true;
}

}  // namespace st::clock
