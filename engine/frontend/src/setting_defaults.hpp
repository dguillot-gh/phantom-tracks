// Defaults that several places have to agree on (a game's settings, the menus, the launcher). The phone's own copy:
// engine/android/.../MenuRows.java.
#pragma once

#include <algorithm>

namespace ntr {

// "Auto Puzzle Solve" (puzzle_solve), one setting for all of them: what a puzzle wants rubbed, marked or drawn on the
// touch screen, for a controller or keyboard player. A finger, the mouse or the stylus does it by hand either way.
enum class PuzzleSolve {
    Off = 0,    // the player does it: the pointer comes up there by itself
    Clues = 1,  // done for them once they have seen every clue the game gives; until then as Off, with how many were found
    Now = 2,    // done for them as soon as the story allows it
};
constexpr int kPuzzleSolveDefault = 0;
inline const char* const kPuzzleSolveNames[] = {"Off", "After the clues", "Right away"};
inline PuzzleSolve puzzle_solve(int setting) { return PuzzleSolve(std::clamp(setting, 0, 2)); }

// May a puzzle do itself now? Every one of them asks here, each frame, so the setting may change in the middle of one.
// (The one place to say no: RetroAchievements' Hardcore belongs here, once the games have it.) `hand`: a finger, the
// mouse or the stylus is on the touch screen, or was used last. (A puzzle whose clues are counted asks for them itself:
// clue_memory.hpp; one without a clue of its own is the same for Clues and Now.)
constexpr bool puzzles_automatic(PuzzleSolve setting, bool hand) { return setting != PuzzleSolve::Off && !hand; }

}  // namespace ntr
