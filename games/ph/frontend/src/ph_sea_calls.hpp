// Linebeck's sailing calls ("Linebeck's sailing calls" setting): what he shouts from the engine room while the ship
// sails, left out while Free sailing is on. A player who steers all the time hears "Hard turn to port!" all the time.
//
// Every call goes through one function of the sea (overlay 15 0x021859F0, Europe 0x02185A70: the message manager, a number 0..31)
// that looks the message up in a table (0x02187284) and opens its box. None of its callers looks at the answer, and
// the game itself drops a call while another message is up, so one that is not made holds nothing up. The story's
// lines, the tutorials and Linebeck in the fog do not come this way: they are started by their own message numbers.
// The table, by its number: 0-23 the ship is hit or runs into something, 24 "And we're off!", 25 "Hazard ahead!
// Leap it!", 26 "Enemy sighted!", 27 empty, 28 "OK, end of the line!", 29 "Hard turn to starboard!", 30 "Hard turn to
// port!", 31 "Course set! Let's go!".
#pragma once

#include "ph_release.hpp"

#include <cstdint>

struct NtrCpu;

namespace ph::seacalls {

// A call about the sailing itself, which the player does by hand. The warnings (25, 26) and the hits are not.
constexpr bool routine(uint32_t call) { return call == 24 || (call >= 28 && call <= 31); }

// Whether they are left out: Free sailing is on, and the setting is off. (Without it the
// player waits for the ship to follow the line, and his calls are the game's own word on that.)
constexpr bool left_out(bool free_sailing, Release release, bool calls) {
    return free_sailing && (release == Release::Usa || release == Release::Europe) && !calls;
}

void set_quiet(bool quiet);

}  // namespace ph::seacalls

extern "C" int ph_sea_call(NtrCpu* c);
