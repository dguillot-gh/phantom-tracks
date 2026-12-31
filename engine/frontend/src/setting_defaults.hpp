// Defaults that several places have to agree on (a game's settings, the menus, the launcher). The phone's own copy:
// engine/android/.../MenuRows.java.
#pragma once

namespace ntr {

// "Auto Puzzle Solve" (auto_puzzles), one setting for all of them: what a puzzle wants rubbed, marked or drawn on the
// touch screen is done for a controller or keyboard player; off, as it is until the player turns it on, the pointer comes
// up there by itself instead. A finger, the mouse or the stylus does it by hand either way.
constexpr bool kAutoPuzzlesDefault = false;

// Autosave (autosave.hpp): minutes of play between autosaves for a player who has not chosen; on, so that a crash costs
// a few minutes at most.
constexpr int kAutosaveDefault = 5;

// May a puzzle do itself now? Every one of them asks here, each frame, so the setting may change in the middle of one.
// (The one place to say no: RetroAchievements' Hardcore belongs here, once the games have it.) `hand`: a finger, the
// mouse or the stylus is on the touch screen, or was used last.
constexpr bool puzzles_automatic(bool setting, bool hand) { return setting && !hand; }

// RetroAchievements Hardcore mode is automatically disabled whenever a Randomizer session is active.
constexpr bool kRandomizerDefault = false;
// Is the randomizer's part of the menu there at all? Not until a whole seed has been played through: nothing is shuffled
// yet. While false, a rando_enabled=1 in settings.ini counts for nothing. (The phone's: MenuRows.RANDOMIZER_SHOWN.)
constexpr bool kRandomizerShown = false;
constexpr bool ra_hardcore_allowed(bool randomizer_enabled) { return !randomizer_enabled; }

}  // namespace ntr
