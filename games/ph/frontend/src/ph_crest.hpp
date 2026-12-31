// The Temple of the Ocean King's crest door (course 37, map 8): the player opens the Sea Chart on the touch screen
// (the Southwestern one) and closes the DS, and the crest on the top screen is stamped onto the chart. Done here for
// them: in that room, once a sea chart opened from the Sea Chart's four-quadrant overview is fully in view (kSettleFrames
// after it opens, past its zoom), the lid is closed for kLidFrames and opened once (ntr::pulse_lid_close). Closing on the overview itself stamps nothing (seen on a phone), so it waits
// for the chart. A quadrant other than the Southwestern one gets a harmless close (the DS sleeps and wakes); going back
// to the overview and opening the Southwestern chart closes it again.
// Header only (tests/test_crest.cpp).
//
// What the game shows, from RAM (DTCM, the same addresses on the USA and Europe releases, 4 lower on the Korean one; read in that room in play, by both ways to the
// chart: the tablet's own Sea Chart button and the menu bar's):
// - gGame + 0xF0 (0x027E0708): its low half is 6 while playing, 9 with a map on the touch screen (the floor map or the
//   Sea Chart).
// - The touch screen's mode (release-specific): 44 on the four-quadrant overview, 45 while a sea
//   chart zooms in, 3 as it settles, then 4 with it open. The floor map is 3 and 4 too, but it never comes through 45.
// (Until 2026-12-24 this read a word of the main binary's bss, 0x020679D8 on the USA release. It stayed 0 in that room by
// either way when checked, so the lid never closed.)
#pragma once

#include "ph_game_memory.hpp"

#include <cstdint>

namespace ph::crest {

constexpr int kTempleCourse = 37;  // dngn_main
constexpr int kCrestMap = 8;       // the crest door's floor
constexpr uint32_t kMapScreen = 9;
constexpr uint32_t kOverview = 44, kZooming = 45, kSettling = 3, kMapOpen = 4;
constexpr int kSettleFrames = 60;  // the chart open this long before the lid (its zoom in is done well before; seen on a phone)
constexpr int kLidFrames = 60;     // the lid kept closed (a second; a tap of C or LID is half that)

struct Seen {
    int course = -1, map = -1;
    uint32_t game_screen = 0;  // gGame + 0xF0
    uint32_t touch_mode = 0;   // the touch screen's mode
};

inline bool map_at_crest(const Seen& s) {
    return s.course == kTempleCourse && s.map == kCrestMap && (s.game_screen & 0xFFFFu) == kMapScreen;
}

// Once a frame: true on the frame a sea chart opened at the crest door has been in view for kSettleFrames (then not
// again until it has gone).
class AutoLid {
public:
    bool step(const Seen& s) {
        if (map_at_crest(s) && s.touch_mode == kZooming) {
            chart_ = true, open_ = 0;
            return false;
        }
        if (!map_at_crest(s) || (s.touch_mode != kSettling && s.touch_mode != kMapOpen)) chart_ = false;
        if (!chart_ || s.touch_mode != kMapOpen) {
            open_ = 0;
            return false;
        }
        if (open_ > kSettleFrames) return false;
        return ++open_ == kSettleFrames;
    }

private:
    bool chart_ = false;  // the map up (or coming up) is a sea chart: it zoomed in from the overview
    int open_ = 0;        // frames the chart has been in view (stops past kSettleFrames)
};

template <class Peek32>
Seen read(Peek32&& peek32, int course, int map, const game_memory::Addresses& addr) {
    Seen s;
    s.course = course, s.map = map;
    if (course != kTempleCourse || map != kCrestMap) return s;  // (nothing else is read anywhere else)
    if (!addr.game_screen || !addr.touch_mode) return s;
    s.game_screen = peek32(addr.game_screen);
    s.touch_mode = peek32(addr.touch_mode) & 0xFFu;
    return s;
}

}  // namespace ph::crest
