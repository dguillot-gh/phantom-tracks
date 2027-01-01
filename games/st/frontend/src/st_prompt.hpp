// Spirit Tracks's action prompt (the "Action prompt" setting, off by default; the same label and look as Phantom
// Hourglass's, engine action_prompt.hpp): "Speak", "Read", "Lift", "Open", "Check", "Stamp", "Grab" above the person
// or thing in front of Link that a tap on it acts on; "Throw" above Link while he carries something, "Place" above the
// door the Boss Key he carries belongs in. It only shows.
// A acts by the same choice (choose below, used by st_pad.cpp): the acting half of LinkFarore's design, whose showing half
// this file is.
//
// One list of things to act on: actors (people by their talk part's vtable, and a few by their ID) and map objects (by
// their profile's ID). The target is the best one in the direction the player steers (the stick, else the way Link
// faces), held while it stays reasonable so the prompt does not flicker between neighbours.
// Its place on the touch screen comes from the game's camera: NitroSystem's 3D state (NNS_G3dGlb), read when it holds
// the real camera, else the copy Link's own control saw a frame or two ago (st_pad_move notes it).
//
// Ported from LinkFarore's ST-PC-Recomp (commit 3c9ab82): runtime/src/assist_st.c st_choose_target, st_actor_verb,
// st_obj_verb, sverb_reach, st_carried, link_world, locate_link, st_project, st_camera, st_cam_read and st_cam_note.
// Not ported: st_cam_chain (the room's draw matrix after a state load; its base address is not certain on any
// release - the decomp's USA code loads 0x02049970 where ST-PC-Recomp reads 0x02049990 - so after a state load the
// prompt waits until Link's control has seen the camera), and the Phantom Zelda, train and rabbit-net prompts
// (other items).
//
// Addresses (zeldaret/st symbols and relocs.txt; the same in all three releases unless said):
// - NNS_G3dGlb data_027e0208 (DTCM): +0x08 the projection (4x4 Q12), +0x4C the camera (4x3 Q12).
// - data_027e0ce0 (DTCM): +0x3C a cutscene's position records; +0x40 -> +0x32C the player (PlayerActorBase: +0 the
//   position, +0x30 the facing, u16).
// - gpActorManager 0x027E0CE4, gpMapObjManager 0x027E0CE8 (DTCM): +0 the table, +4 its end.
// - Actor: +4 the position, +0x58 the flags (1 alive, 2 shown, 0x100 grabbed), +0x90 the profile (+0x20 the ID);
//   +0x12C a person's talk part, whose vtable is ov031's data_ov031_021131e4 - USA 0x021131E4, Europe 0x02113204,
//   Europe rev 1 0x02113344 (one load each, by func_ov031_020e7454).
// - MapObject: +4 the position, +0x16 the state (s16), +0x1C the flags (u16, 1 alive), +0x3C the profile (+0x10 the
//   ID, +0x14 the base ID). A Crested Door (DOPA) is closed while its word at +0x50 is 0.
// The +0x12C talk part and DOPA's +0x50 are ST-PC-Recomp's measurements on the USA release (not in the decomp's
// headers); being class layouts of the same code they are taken for Europe too - check them in play there.
//
// Pure: the game's memory through `peek` (tests/test_st_prompt.cpp).
#pragma once

#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "action_prompt.hpp"
#include "cannon_aim.hpp"
#include "st_targets.hpp"

namespace st::prompt {

using Peek = std::function<uint32_t(uint32_t)>;
using Verb = ntr::prompt::Verb;

constexpr uint32_t kG3dGlb = 0x027E0208;       // NNS_G3dGlb
constexpr uint32_t kPlayers = 0x027E0CE0;      // data_027e0ce0 (UnkStruct_027e0ce0 *)
constexpr uint32_t kActorManager = 0x027E0CE4;   // gpActorManager
constexpr uint32_t kMapObjManager = 0x027E0CE8;  // gpMapObjManager

// What differs between the releases: the person's talk-part vtable (0: not known, so no "Speak" by it).
struct Release {
    uint32_t person_vtable = 0;
};
constexpr uint32_t kPersonUsa = 0x021131E4, kPersonEur = 0x02113204, kPersonEur1 = 0x02113344;
Release release_for(const std::string& game_code, int revision);
void set_release(const std::string& game_code, int revision);  // the ROM's (main.cpp, at start)
Release release();

// The camera, as a 4x3 (rows: x, y, z axes and the translation) and a 4x4 projection, both as floats.
struct Matrices {
    float c[12] = {}, p[16] = {};
};
// NNS_G3dGlb's camera and projection; false when the camera is the identity (a pass drawn in screen space left it).
bool read_glb(const Peek& peek, Matrices& m);

// The camera to place things with: NNS_G3dGlb's when it is real, else the one Link's control saw (note) at most
// kNoteFrames frames ago. A save state loaded starts it over.
class Camera {
public:
    static constexpr int kNoteFrames = 2;
    void note(const Peek& peek, uint32_t view = 0);  // Link's control ran (the game thread, st_pad_move)
    void tick();                  // a frame went by (the frontend, once a frame)
    bool get(const Peek& peek, Matrices& m);
    void reset();

private:
    std::mutex mutex_;
    Matrices kept_;
    bool have_ = false;
    bool pair_ = false;  // (the last noted camera is one of two, a half each: note)
    int age_ = 0;
};
Camera& camera();
// The same for the item aiming (the Targets choice): noted on every field update (st_pad.cpp, a_tap), for camera()'s note is
// Link's walk, which rests while he aims. The Whirlwind's own drawing leaves no camera behind: then the view is `view`'s,
// the game's camera object's own matrix (+0x58, 4x3 Q12: st_freecam.hpp), with the last projection.
Camera& aim_camera();

// Link holds a ring of a two-ringed door (a map object DRTW in state 1, right before him: Zelda holds the other one a door's half
// away). `out`: Link's place and the ring's, so the way from one to the other is the way to the door.
struct Ring {
    float lx = 0, ly = 0, lz = 0, x = 0, z = 0;
};
bool held_ring(const Peek& peek, Ring& out);

// A world point on the touch screen (DS pixels; with a wide picture x runs past 0 and 256). False behind the camera
// or far off the screen.
bool project(const Matrices& m, float wx, float wy, float wz, float& sx, float& sy);

// What the train's cannon (or the rabbit net) is for, in view and in reach (Cannon aim assist, cannon_aim.hpp): the
// actors of the enemies' kind (their profile's +0x16 is 2) but the train itself, and rabbits; at the Goron Target Range
// not what costs points (a Goron's face). From LinkFarore's ST-PC-Recomp (assist_st.c train_target).
void cannon_targets(const Peek& peek, const Matrices& cam, int wide_extra, std::vector<ntr::CannonTarget>& out);

// What an item could be aimed at (the Targets choice of Item aiming, st_targets.hpp): the enemies (as A strikes them) and the
// map objects st_targets.cpp has a row for, on about Link's level, with where they are on the touch screen (`wide_extra`: its
// margins). False: Link's place is not known.
constexpr float kThrowLevel = 0.5f;  // above the ground he stands on: an arrow's and the boomerang's height, where the game takes a touch to be
struct Here {
    float x = 0, y = 0, z = 0, facing = 0;  // (radians, 0 towards +z)
};
bool world_entities(const Peek& peek, const Release& rel, const Matrices& cam, int wide_extra, std::vector<StWorldEntity>& out, Here& link,
                    ntr::TargetMotion* motion = nullptr, ntr::TargetLead lead = {});

// The enemies (as A strikes them), for Lock-on (st_lock.hpp): each with its place and how far up its middle is, its hit
// sphere's as A aims at it. False: Link's place is not known.
struct Foe {
    uint32_t ref = 0;
    float x = 0, y = 0, z = 0, up = 0;
};
bool foes(const Peek& peek, const Release& rel, Here& link, std::vector<Foe>& out);
bool foe_alive(const Peek& peek, uint32_t ref, Foe& out);  // one of them, seen before: still in the table and alive

// The verbs of an actor or a map object (None: nothing to act on), with where the label goes (head: above its
// position) and where a tap would land (tap_h).
Verb actor_verb(const Peek& peek, uint32_t a, const Release& rel, float& head, float& tap_h);
Verb obj_verb(const Peek& peek, uint32_t o, float& head, float& tap_h);
float reach(Verb v);  // how far from Link (world units, flat) it is offered

struct Shown {
    bool on = false;
    float x = 0, y = 0;  // where it points (DS pixels of the touch screen)
    Verb verb = Verb::None;
    uint32_t ref = 0;    // the target (actor or map object)
};

class Chooser {
public:
    // One frame where Link is the player's (no conversation, cutscene, train, aiming): the target and the prompt.
    // `stick_x/y`: where the player steers (screen right / down, -1..1). `acts`: Button actions on, so A is what the
    // label is about; off, it is what a touch on the target does, whoever else he faces.
    Shown frame(const Peek& peek, const Release& rel, const Matrices& cam, float stick_x, float stick_y, bool acts);
    void reset();

private:
    uint32_t ref_ = 0;
    int frames_ = 0;
};

// What A does, for the prompt and the press alike: the best thing to act on the way he faces (`facing`, his world angle in
// radians: 0 towards +z), actors and map objects, by actor_verb / obj_verb / reach; or, when an enemy he faces comes
// before all of them (ntr::prompt::enemy_first), `enemy` and no target. Nothing while he carries something (A throws
// then). `held`: the target the prompt has now, which is kept while it stays reasonable. `foes` false: the target whoever
// else he faces.
struct ActTarget {
    bool on = false;
    bool object = false;  // a map object (else an actor)
    uint32_t ref = 0;
    Verb verb = Verb::None;
    float x = 0, y = 0, z = 0, head = 0, tap_h = 0;  // its place in the world; a tap lands tap_h above it
    float score = 0;  // (ntr::prompt::ahead_score's: less comes first)
};
struct Choice {
    ActTarget target;
    uint32_t enemy = 0;
};
Choice choose(const Peek& peek, const Release& rel, float lx, float ly, float lz, float facing, uint32_t held = 0,
              bool foes = true);
// The prompt's target now (0: none, or the prompt off), for the press's `held`.
uint32_t held_target();
// Where what he carries belongs, in reach of him: the closed door ('DRBK') of a temple's Boss Key ('KEYB'). A taps
// its lock then, as a stylus does: a throw goes in only from straight in front of it, a step or more away. (The Tower's key,
// 'KEYT', only Phantom Zelda can carry.) `lock`: how far above the door's place the tap and the label go.
struct Place {
    float x = 0, y = 0, z = 0;
    static constexpr float lock = 1.0f, label = 1.9f;
};
bool place_by(const Peek& peek, uint32_t held, float facing, Place& out);
// An enemy near Link, whichever way he faces: A with the stick pushed is a roll then, whatever lies about, and the prompt
// says nothing meanwhile.
bool enemy_near(const Peek& peek, const Release& rel, float lx, float ly, float lz);
// The way Link faces (his world angle, radians), as the prompt reads it; false (and `facing` left) when not known.
bool link_heading(const Peek& peek, float& facing);

}  // namespace st::prompt
