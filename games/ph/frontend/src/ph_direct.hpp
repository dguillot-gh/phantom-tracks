// The "new" controls: Link moved by a stick or keys and a button for each thing he does, without a stylus.
//
// The game reads its stylus in one place, PlayerControl (zeldaret/ph src/00_Core/Player/PlayerControl.cpp), and
// everything Link does asks it: which way and how fast to walk, whether the last stroke was a slash, a thrust or a spin,
// whether a roll was drawn, what was tapped. The hooks here (config/<code>/hooks.txt) answer those questions from the
// buttons, and leave the game to do the rest as it always did: its animations, its rules about when Link may, and what
// each thing is when he reaches it. With nothing pressed they answer nothing and the stylus works as ever.
//
// All of it runs on the game's thread: frame() before each of its frames, the hooks in them.
//
// API: set_release() once, frame(Input) each frame, then the queries below (Link's place, the lock-on, what is near, the
// chests) for main.cpp's drawing and its other stylus helpers. Implementation and hooks: ph_direct.cpp; game-free rules:
// direct_rules.hpp.
#pragma once

#include <cstdint>
#include <vector>

#include "direct_rules.hpp"

namespace ph::direct {

// The player's buttons and sticks for one frame, as main.cpp maps them.
struct Input {
    bool on = false;           // these controls are the chosen ones, and the game is the player's
    float x = 0, y = 0;        // the stick, -1..1, y down
    float rx = 0, ry = 0;      // the right one (it rubs)
    float dead = 0.22f;        // its dead zone
    uint32_t pressed = 0;      // move_bit()s that went down since the last frame
    bool act_held = false;     // what is grabbed stays grabbed while it is
    bool lock = false;         // the lock-on's button
    bool look = false;         // whether there is something near is to be known (the tutorial)
    bool stop = false;         // an item has been used: what its stylus sent him to is not to be gone to
    int items = 0;             // the items turned to: so many on, or back (with the controls on or not)
};
// Before each of the game's frames: this frame's input (presses are kept a few frames for the hooks: Pending).
void frame(const Input& in);

// Whether the game module has the hooks, as heard in the last second of play. (One built before them does not.)
bool hooked();
// Link takes orders now: not in a cutscene, a talk or a menu.
bool in_control();
// Where Link is on the touch screen (DS pixels), and the way he faces (the game's angle). False: not known.
bool link_at(int& x, int& y, uint16_t& angle);
// What he is locked on to: where it is on the touch screen (its middle, and its top). False: nothing.
bool locked_at(int& x, int& y, int& top);
// Locked on to one of the hammer's (Eox: a red bolt, a catapult), and the hammer is not there yet: the stylus stays down.
bool hammer_going();
bool hammer_locked();  // (the same, wherever it is)
// Something to act on before him; an enemy (Input::look).
bool near_thing();
bool near_enemy();
// A talk waits for one of its choices.
bool asked();
// The chests of the dungeon's floor Link is on, shut and there to be opened, by where they are on its map (its pixels: the
// top screen's, when it shows the whole of it). Whatever the way of playing; looked for while want_chests is on.
struct ChestMark {
    float x = 0, y = 0;
};
// want_chests: look for them or not; chests(): the last whole pass over the floor (empty when it is not being looked at).
void want_chests(bool on);
void forget_chests();  // (a state was loaded)
const std::vector<ChestMark>& chests();
// On the ship (Input::look).
bool at_sea();
// Link has something in his hands.
bool carrying();
// Act let go of a statue Link holds: a tap on the ground just under him, for these frames (how the stylus lets go).
bool let_go_tap();
// The game waits for the stylus to rub: something holds him.
bool rubbing();
// The item he has at hand (the game's number, -1 for none).
int item_at_hand();
// He has it out, to be used.
bool item_out();
// The grappling hook, out, has caught something: the rope is stretched.
bool hook_caught();

// Which release runs (AZEP: `europe`; else AZEE, whose overlay 0 functions are 0x60 lower). ph_hooks.cpp's
// select_release() calls it.
void set_release(bool europe);

}  // namespace ph::direct
