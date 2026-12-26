// Defaults that several places have to agree on (a game's settings, the menus, the launcher). The phone's own copy:
// engine/android/.../MenuRows.java.
#pragma once

namespace ntr {

// Phantom Hourglass's torch map (games/ph/frontend/src/ph_torch_map.hpp) marked for a controller or keyboard player.
constexpr bool kAutoTorchesDefault = true;
// Symbol doors (both games) and the number sign (Phantom Hourglass) drawn for a controller or keyboard player
// (symbol_draw.hpp).
constexpr bool kAutoSymbolsDefault = true;

}  // namespace ntr
