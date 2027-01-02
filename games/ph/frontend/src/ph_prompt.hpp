// The action prompt (the "Action prompt" setting, off by default): "Speak", "Read", "Lift", "Open", ... above the
// person or thing in front of Link that a touch on it (or A, with Button actions) acts on; "Throw" above Link while he
// carries something, "Place" above the pedestal or lock it belongs in. The Mercay number sign (map object type 148, one in
// the game) reads as "Read" whatever the setting (main.cpp), and its drawing panel gets a guide.
//
// One list of things to act on: actors (people and creatures, by the category the game gives them at +0x12C) and map
// objects (by their map file type, ph_mapobj.hpp). The target is the best one in the direction the player steers (the
// stick, else the way Link faces), held while it stays reasonable so the prompt does not flicker between neighbours.
// Its place on the touch screen comes from the game's camera (ph_freecam.hpp active_camera), so it follows the free
// camera too.
//
// Ported from LinkFarore's PH-PC-Recomp (commit 4797c2a; the grown bomb flower, the closed boss chest, the desk
// book and the Grab, sign and book height gates from v0.9.7, commit ae59405; the carry check (the held actor still
// alive) from v0.9.6; no "Open" over an opened chest and the desk book's prompt on its desk from v0.9.9):
// runtime/src/assist.c choose_target,
// actor_verb, map_verb, verb_reach, cand_score, project, carrying, link_state and the prompt in assist_apply. Its
// addresses are the same in both releases (DTCM).
//
// Pure: the game's memory through `peek` (tests/test_prompt.cpp).
#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include "action_prompt.hpp"
#include "ph_mapobj.hpp"
#include "ph_targets.hpp"

namespace ph::prompt {

using Peek = std::function<uint32_t(uint32_t)>;

constexpr uint32_t kPlayerPos = 0x027E0F94;    // gPlayerPos: x, y, z (Q12)
constexpr uint32_t kPlayerAngle = 0x027E0FAC;  // Link's angle (u16, 0 = down the screen)
constexpr uint32_t kPlayerLink = 0x027E0FC8;   // -> +0x3C the actor carried (id; -1 none), +0x40 its table index
constexpr uint32_t kLinkState = 0x027E0FD0;    // -> the state now; one of:
constexpr uint32_t kLinkStates = 0x027E0FDC;   // -> 0 move, 1 item, 2 interact, 3 follow, 4 roll, 5 hurt, 6 scene
constexpr uint32_t kActorManager = 0x027E0FE4;  // -> +0 the count (u16), +0x10 the table

using Verb = ntr::prompt::Verb;  // (the labels: the same in both games, action_prompt.hpp)
using ntr::prompt::verb_name;

// The map object types that are read, lifted, opened, ... (+8 its state: candles and windmills are blown at).
Verb map_verb(int type, uint32_t state);
constexpr int kDesk = 51;         // a desk in a house: a desk book (type 115) lies on the nearest one
constexpr int kNumberSign = 148;  // the number sign at Oshus's sword door (Mercay): read, it opens a drawing panel

// A world point on the touch screen through the camera at `cam` (DS pixels; with a wide aspect, x runs from -extra to
// 256 + extra). False when behind the camera or no camera.
bool project(const Peek& peek, uint32_t cam, float wx, float wy, float wz, float& sx, float& sy);

// Where Link's middle is on the touch screen (as project). USA addresses.
bool link_at(const Peek& peek, uint32_t cam, float& sx, float& sy);

// What an item could be aimed at (the Targets choice of Item aiming, ph_targets.hpp): the enemies and the map objects
// ph_targets.cpp has a row for, on about Link's level, with where they are on the touch screen (`wide_extra`: its margins;
// `top`: the highest that counts, below 0 with the Shooting Range drawn as one picture, its targets over the counter).
constexpr float kThrowLevel = 0.5f;  // above the ground he stands on: an arrow's and the boomerang's height, where the game takes a touch to be
struct Here {
    float x = 0, y = 0, z = 0, facing = 0;  // (radians, 0 towards +z)
};
void world_entities(const Peek& peek, const mapobj::Typer& types, uint32_t cam, int wide_extra, std::vector<PhWorldEntity>& out, Here& link,
                    ntr::TargetMotion* motion = nullptr, ntr::TargetLead lead = {}, float top = 4.0f);

struct Shown {
    bool on = false;
    float x = 0, y = 0;  // where it points (DS pixels of the touch screen)
    Verb verb = Verb::None;
    int map_type = -1;   // the target's map object type (-1: an actor, or none)
};

class Chooser {
public:
    // One frame of plain play (Link is the player's, no message up): the target and the prompt. `stick_x/y`: where
    // the player steers (screen right / down, -1..1); `cam`: the camera to place it with (0: none). `acts`: Button actions
    // on, so A is what the label is about; off, it is what a touch on the target does.
    Shown frame(const Peek& peek, const mapobj::Typer& types, float stick_x, float stick_y, uint32_t cam, bool acts);
    void reset();

private:
    uint32_t ref_ = 0;
    int frames_ = 0;
};

// The prompt's target now (0: none), for the press's `held`.
uint32_t held_target();

// What A does, for the prompt and the press (ph_pad_hooks.cpp) alike: the best thing to act on the way he faces (`facing`,
// his world angle in radians: 0 towards +z), actors and map objects; or, when an enemy he faces comes before all of them
// (ntr::prompt::enemy_first), `enemy` and no target. Nothing while he carries something or has an item out. `held`: the
// target the prompt has now, which is kept while it stays reasonable. `foes` false (no Button actions, so the label is about
// a touch): an enemy is then one of the targets, which has no label.
struct ActTarget {
    bool on = false;
    uint32_t ref = 0;
    Verb verb = Verb::None;
    int map_type = -1;                    // (-1: an actor)
    float x = 0, y = 0, z = 0, head = 0;  // its place in the world, and the label's above it
    float score = 0;                      // (ntr::prompt::ahead_score's: less comes first)
};
struct Choice {
    ActTarget target;
    uint32_t enemy = 0;
};
Choice choose(const Peek& peek, const mapobj::Typer& types, float px, float py, float pz, float facing, uint32_t held = 0,
              bool foes = true);
int link_state(const Peek& peek);  // 0 move, 1 item, 2 interact, 3 follow, 4 roll, 5 hurt, 6 scene; -1 not known
uint32_t carried(const Peek& peek);  // the actor he holds over his head (0: none)
bool carrying(const Peek& peek);
// An enemy near Link, whichever way he faces: A with the stick pushed is a roll then, whatever lies about, and the prompt
// says nothing meanwhile.
// Where a throw of what he carries goes, from Link (units), or false: nothing to aim at, straight ahead. The nearest enemy
// the way he throws (`facing`, the world's): LinkFarore's rule (PH-PC-Recomp, find_enemy), his cone narrowed: the stick
// points too.
bool throw_target(const Peek& peek, uint32_t thrown, float px, float py, float pz, float facing, float& dx, float& dz);
// Where what he holds belongs, if that is free and in reach of him: a Force Gem's pedestal, the Boss Key's lock. By him, the
// one the way he faces first (LinkFarore's gem_pedestal); and the one at a place he throws it to, x and z.
struct Place {
    float x = 0, y = 0, z = 0;
};
bool place_by(const Peek& peek, uint32_t held, float px, float py, float pz, float facing, Place& out);
bool place_at(const Peek& peek, uint32_t held, float px, float py, float pz, float x, float z, Place& out);
// A post Link hops onto (a map object of kind 13: the wooden ones and the ones by Gleeok): the one `at` is, and the nearest
// within `reach` that way (0: none). And whether he stands on one.
bool is_post(const Peek& peek, uint32_t at);
uint32_t post_ahead(const Peek& peek, float px, float py, float pz, float facing, float reach);
bool on_post(const Peek& peek);
bool is_enemy(const Peek& peek, uint32_t actor);  // (not a shot of one)
bool enemy_near(const Peek& peek, float px, float py, float pz);
constexpr float kObjectTap = 0.35f;  // where a tap lands on a map object, above its place (LinkFarore's tap_cand)

}  // namespace ph::prompt
