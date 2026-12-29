// Brings all of the recompiled game's code into memory at the start. The system reads a program's file piece by piece,
// as each piece is first needed: for the game's module (tens of MB) that is in the middle of play, when a new area
// loads, and the game stands still for that long.
#pragma once

#include <cstddef>

namespace ntr {

// Reads the module that holds the address `inside`, on a thread of its own. The module must stay loaded.
void read_module_ahead(const void* inside);
// The same, on this thread; returns the bytes read (0: not possible on this system).
size_t read_module_now(const void* inside);

}  // namespace ntr
