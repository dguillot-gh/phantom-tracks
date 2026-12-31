// The time a chosen floor of the Temple of the Ocean King starts with (ph_temple.hpp): what Link had left when he last
// walked down to it, as the game's own shortcut past the halfway room does. Without it a jump would give the way down back.
//
// The game's rule, kept here: not the time left but the time used, in whole seconds (the sand Link owns less what is
// left, that rounded up), so sand won later still counts; the newest visit replaces the one before. A visit's first time on
// a floor is the one kept, not a later one after going back up. The yellow light saves
// it for the halfway room (PlayerManager + 0x0A, func_ov000_020d20e8), and the timer then starts at owned less used
// (func_ov026_0216e8b8).
// Header only (tests/test_temple_time.cpp).
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <map>
#include <optional>
#include <set>
#include <string>

namespace ph::temple {

constexpr int kFloorsCourse = 37, kHallCourse = 38;  // dngn_main: the temple's floors, one map each; dngn_main_f: the hall
constexpr uint32_t kSecond = 60;                     // frames
constexpr int kLeastStart = 60;                      // seconds a chosen floor starts with at the least (if Link owns them)

// The temple's timer as the game finds it itself (func_ov000_020cfbb0): *0x027E103C, whose byte + 0x26 is 3 while its
// parts are there; + 0x00 those parts, + 0x3C of them the timer. The same in both releases (zeldaret/ph).
struct Sand {
    bool ok = false;       // the timer is there, and Link has the Phantom Hourglass
    bool running = false;  // ... in play (not before it was started, nor once the temple is done)
    uint32_t at = 0;       // the address of `left`
    uint32_t left = 0, owned = 0;  // frames
};
template <class Peek>
Sand read_sand(const Peek& peek32) {
    const auto ram = [](uint32_t a) { return a >= 0x02000000u && a < 0x02400000u && !(a & 3u); };
    const auto byte = [&](uint32_t a) { return peek32(a & ~3u) >> ((a & 3u) * 8) & 0xFFu; };
    Sand s;
    const uint32_t items = peek32(0x027E0FB4u), parts_of = peek32(0x027E103Cu);
    if (!ram(items) || !ram(parts_of)) return s;
    s.owned = peek32(items + 0x0Cu);
    if (!(peek32(items + 0x12Cu) & 1u) || byte(parts_of + 0x26u) != 3) return s;  // (item 32: the Phantom Hourglass)
    const uint32_t parts = peek32(parts_of);
    const uint32_t timer = ram(parts) ? peek32(parts + 0x3Cu) : 0;
    if (!ram(timer) || byte(timer + 0xB0u) != 60) return s;  // (+ 0xB0: 60 from the start on, a check that it is one)
    s.at = timer + 0xB4u, s.left = peek32(s.at);
    s.ok = s.owned && s.left <= s.owned;
    s.running = byte(timer + 0xC2u) == 1;
    return s;
}

inline int used_seconds(uint32_t owned, uint32_t left) {
    return std::max(0, int(owned / kSecond) - int((left + kSecond - 1) / kSecond));
}
// What a floor starts with, in seconds, after `used`.
inline int start_seconds(uint32_t owned, int used) {
    const int all = int(owned / kSecond);
    return std::max(all - used, std::min(all, kLeastStart));
}
inline std::string clock_text(int seconds) {
    char t[16];
    std::snprintf(t, sizeof t, "%d:%02d", seconds / 60, seconds % 60);
    return t;
}

// Which walks count, and what a jump starts with.
class FloorTimes {
public:
    std::map<int, int> used;  // map -> the seconds used on the way down to it, the last time

    // The game took an exit (asked again every few frames while Link walks through). `jump`: 1F's stairs, led to a
    // chosen floor. Any other way in (the developer's warp): from_course -1.
    void exit(int from_course, int from_map, int course, int map, bool jump) {
        next_ = map;
        way_ = course != kFloorsCourse        ? Way::Other
               : from_course == kHallCourse   ? Way::Enter
               : from_course != kFloorsCourse ? Way::Unknown
               : jump                         ? Way::Jump
               : map > from_map               ? Way::Walk
                                              : Way::Other;
    }
    // A state was loaded, or another game: how Link came here is not known, so nothing is kept until he enters again.
    void forget() { counts_ = false, way_ = Way::None, last_ = 0; }

    // Once a frame. True if `used` changed; `set`: the sand to leave in the timer (frames).
    bool frame(int course, int map, const Sand& s, std::optional<uint32_t>& set) {
        set.reset();
        if (course != kFloorsCourse) {
            counts_ = false, last_ = 0;
            return false;
        }
        if (!s.ok) return false;
        // (more sand than a pot holds, out of nothing: not the walk it was. 1F is where one starts)
        if (map != 0 && last_ && s.left > last_ + 90 * kSecond) counts_ = false;
        last_ = s.left;
        if (way_ == Way::None || map != next_) return false;
        const Way way = way_;
        way_ = Way::None;
        if (way == Way::Enter) counts_ = true, seen_.clear();
        const bool first = seen_.insert(map).second;  // (this visit)
        if (way == Way::Unknown) counts_ = false;
        if (!s.running) return false;
        if (way == Way::Jump) {
            const auto it = used.find(map);
            if (it == used.end()) counts_ = false;  // (all of the time: the floors after it would be told a wrong one)
            else set = last_ = std::min(s.left, uint32_t(start_seconds(s.owned, it->second)) * kSecond);
        }
        if (way != Way::Walk || !counts_ || !first || map < 2) return false;
        used[map] = used_seconds(s.owned, s.left);
        return true;
    }
    bool counts() const { return counts_; }

private:
    enum class Way { None, Enter, Walk, Jump, Other, Unknown };
    Way way_ = Way::None;
    int next_ = -1;
    std::set<int> seen_;   // the floors of this visit
    bool counts_ = false;  // this visit's time is the one the way down took
    uint32_t last_ = 0;
};

}  // namespace ph::temple
