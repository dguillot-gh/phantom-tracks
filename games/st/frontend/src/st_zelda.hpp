// Phantom Zelda's controls (the "Phantom Zelda" setting: Drawn path (DS), the default, or Free move). In the Tower of
// Spirits, and the castle before it, Zelda's spirit takes over a Phantom. On the DS the player touches the swirl at her
// feet and draws a path; she walks it when the stylus lifts. A round icon at the bottom left of the touch screen turns
// the view to her and back, and "Call", above it while she is away, brings her back.
//
// The Zelda key (keyboard R; a controller's LT while she is there; the phone's ZELDA button):
// - Drawn path (DS): the stylus works as on the DS. Hold the key and steer: a path leaves her swirl the way the stick
//   points, written into her own path list as it grows, so the game draws its line; let go and she walks it while
//   the stick is Link's again. Ended on one of the things her line can go to (line_targets: a Warp Phantom's eyes, a
//   Torch Phantom's unlit torch, a free ring of a two-ringed door, a crystal switch, another Phantom), the line to it
//   is drawn instead (as the stylus would). A quick press turns the view to her and back. With the key unused nothing
//   changes.
// - Free move: a press hands the stick to her and back (the view goes with it). While she has it, the stick walks her
//   the way it walks Link and A draws the line to one of those things in view (its word over it: Warp, Light, Grab,
//   Hit, Talk).
// - Both, while the stick is Link's: the key held and a controller's D-pad Down (or G) calls her, by a tap on the game's
//   own "Call" (at his side, where it is not shown, she is only told to follow); D-pad Up (or Shift + G) has her stay where she is. The key held alone calls her only for a player who has
//   no such D-pad (In::hold_calls).
// - Riding her shield: A with the stick pushed hops off that way (the DS's double tap).
//
// As herself (Hyrule Castle, before she is a spirit; herself()) she only walks: her line has no things to end on.
// Her path's pen, as herself and in a Phantom, goes past the picture with the view after it, and keeps to the floor on stairs,
// as the stylus does (reach).
//
// How: her path record (P) holds her points (VecFx32, +0x880 begin, end, room 100; storage at +0x3D0), an offset for
// each (s16 x3, +0xAE8; storage +0x890) and the point she walks to (+0xAF8). Her standing state walks any path it
// finds; her walk's step (ov093 func_ov093_0216b060, hooked before and after) heads for the current point. Free move
// keeps that point two units ahead of her the way the stick points while it is pushed; let go, her own spot is the
// last point, so the game ends the walk where she stands. The DS's path line (func_ov093_0216b60c) and its end marker
// (func_ov093_021691e0) are skipped while she has the stick.
//
// Ported from LinkFarore's ST-PC-Recomp (commit 3c9ab82; the Grab and Hit targets from v0.9.2, Hit with her kind
// unknown and the Talk target from v0.9.5): runtime/src/assist_st.c zelda_icons, zelda_world,
// zelda_path_ok, zelda_path, zelda_npts, zelda_point, zelda_stick, hle_st_zelda_step, hle_st_zelda_pathdraw,
// hle_st_zelda_pathmark, zelda_tap_view, zelda_kind, zelda_line_targets, zelda_line_to, zelda_pen_seen, zelda_drawn,
// zelda_riding, zelda_hop_off and zelda_frame. Not ported: the "Ride" target of the action prompt (zelda_ride), and
// the camera chain (st_cam_chain: its base address is not certain on any release). The camera is the action prompt's
// (st_prompt.hpp: NitroSystem's NNS_G3dGlb, else the copy Link's control saw).
//
// Addresses: the land player record data_027e0478 (+0x328 her actor: its position +0, its facing +0x24), data_027e0ce0
// (+0x3C a cutscene's records; +0x40 -> +0x32C Link's actor), gpActorManager 0x027E0CE4, gpMapObjManager 0x027E0CE8 and
// NNS_G3dGlb 0x027E0208 are in DTCM, the same in every release. The record's offsets, the step's arguments (r1 P, r2
// her position, r3 her speed) and the actors' IDs are ST-PC-Recomp's measurements on the USA release: the controls
// are the USA release's only (usable()), Europe keeps the DS's (its hooks are there, inert).
//
// Pure: the game's memory through Mem (tests/test_st_zelda.cpp).
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "obj_rect.hpp"
#include "st_prompt.hpp"
#include "touch_seq.hpp"

namespace st::zelda {

constexpr uint32_t kLand = 0x027E0478;       // data_027e0478: the land player record (+0x328 her actor)
constexpr uint32_t kPlayers = 0x027E0CE0;    // data_027e0ce0 (+0x3C a cutscene's records, +0x40 -> +0x32C Link)
constexpr uint32_t kActors = 0x027E0CE4;     // gpActorManager
constexpr uint32_t kMapObjs = 0x027E0CE8;    // gpMapObjManager
constexpr uint32_t kG3dGlb = prompt::kG3dGlb;  // NNS_G3dGlb: +0x08 the projection, +0x4C the camera

// The controls are the USA release's (the offsets above were measured there).
bool usable(const std::string& game_code, int revision);

// The game's memory: words, and halfwords made of them.
struct Mem {
    std::function<uint32_t(uint32_t)> rd;
    std::function<void(uint32_t, uint32_t)> wr;
    uint32_t r32(uint32_t a) const { return rd(a & ~3u); }
    uint16_t r16(uint32_t a) const { return uint16_t(rd(a & ~3u) >> (8 * (a & 2))); }
    void w32(uint32_t a, uint32_t v) const { wr(a & ~3u, v); }
    void w16(uint32_t a, uint16_t v) const;
};

constexpr uint32_t fcc(char a, char b, char c, char d) {
    return uint32_t(uint8_t(a)) << 24 | uint32_t(uint8_t(b)) << 16 | uint32_t(uint8_t(c)) << 8 | uint32_t(uint8_t(d));
}

// Her path record.
bool path_ok(const Mem& m, uint32_t p);
uint32_t find_path(const Mem& m, uint32_t hint);  // (hint: the last one found; 0 none)
int points(const Mem& m, uint32_t p);
void set_point(const Mem& m, uint32_t p, int i, float x, float y, float z);
void set_points(const Mem& m, uint32_t p, int n);  // the lists' ends: n points

bool her_world(const Mem& m, float& x, float& y, float& z);
bool link_world(const Mem& m, float& x, float& y, float& z);  // (false in a cutscene)
bool riding(float lx, float ly, float lz, float hx, float hy, float hz);  // Link on her shield

// Which Phantom she is in (PHTM, PMTB Torch, PMTC Warp, PMTD Wrecker), 0 none known.
uint32_t kind(const Mem& m);
// The same from her own record alone (+0x84: an entry of the game's table of bodies), in any room and any boss scene; she
// may have left it since. 0: an entry that is no Phantom's, or a table not understood - never a guess.
uint32_t body_kind(const Mem& m);
// She is in a Phantom, whatever its kind: her actor's +0x80 is 1. After a stair or a save state's load the floor can
// have no actor for the Phantom she is in, so kind() is 0 while she still is in one.
bool in_phantom(const Mem& m);
// She walks as herself, in no Phantom (Hyrule Castle, the last battle): by her actor's size there (+0x78, +0x7C). Its +0x80 is 1
// as in a Phantom (asleep, far from the view: 0).
bool herself(const Mem& m);
// What her line can be drawn to (nothing as herself), each with its word (as on the DS, where a line ended on it does the same):
// - "Warp": a Warp Phantom's eyes (in a Warp Phantom);
// - "Light": a Torch Phantom's unlit torches (in a Torch Phantom);
// - "Grab": a free ring of the Tower's two-ringed doors (map object DRTW, +0x16 0), when there is no Warp or Light;
// - "Hit": a crystal switch not yet struck (map object SWHT, +0x16 0), in a Phantom with a sword (the plain, Torch and
//   Warp Phantoms, or one of unknown kind): she walks over and strikes it;
// - "Talk": another Phantom that is shown (actors PHTM, PMTB, PMTC, PMTD), in any Phantom but a Wrecker, which can't
//   talk: she walks over and talks to it (she distracts it; some give hints);
// - "Lift": the Tower's big key (actor KEYT), which shocks Link; "Place": its closed door (map object DRTK, +0x16 0)
//   while she carries it, and nothing else then.
// `verb`: the first target's word (null: none).
struct Target {
    float x = 0, y = 0, z = 0;
    const char* verb = nullptr;
    uint32_t ref = 0;  // (what the path's list of things names it by)
};
constexpr int kMaxTargets = 32;
int line_targets(const Mem& m, uint32_t kind, Target* out, const char** verb);
// The Tower's big key: she carries it (not one of the hands that steal it).
bool carries_key(const Mem& m);
// Byrne's claw (an actor) while it is stuck in the floor by a shot that missed, he on his pillar: her line to it has her
// pull him down, and nothing else brings him down. 0: not now.
uint32_t stuck_claw(const Mem& m);

// The camera: the action prompt's (st_prompt.hpp: NNS_G3dGlb's, else the copy Link's control saw), and whether there
// is one (none: the identity a screen-space pass left, and no copy).
struct Camera {
    prompt::Matrices m;
    bool ok = false;
};
bool read_camera(const Mem& m, Camera& cam);
bool project(const Camera& cam, float x, float y, float z, float& sx, float& sy);  // (touch-screen pixels)
// Two-screen 3D: the camera at hand is the upper half's and the touch screen's in turn (the same view, one screen apart).
// The touch screen's of the two: a thing is higher up in it than in the other.
class LowerHalf {
public:
    void reset() { *this = LowerHalf{}; }
    Camera pick(const Camera& now, float x, float y, float z);  // once a frame; (x, y, z): any place in the scene

private:
    Camera last_, lower_;
    bool upper_ = false;
    int age_ = 0;
};
// The stick's way on the ground as the camera shows it (as Link walks): a unit world direction.
void stick_dir(const Camera& cam, float sx, float sy, float& dx, float& dz);

// The round view icon and "Call", from the touch screen's sprites (bottom left).
struct Box {
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    float cx() const { return (x0 + x1) * 0.5f; }
    float cy() const { return (y0 + y1) * 0.5f; }
};
struct Icons {
    bool view = false, call = false;
    bool on_her = false;  // the view is on her (the icon shows Link's face)
    Box view_box, call_box;
};
Icons find_icons(const std::vector<ntr::ObjRect>& objs);
// A text box that lies over them and the hint beside them: a message's, as wide as the screen nearly. Not the name of a
// floor at the top, shown while she is steered.
bool covers_icons(const Box& text);
// One of those icons' sprites by its picture, wherever it is as they slide in or out at the left edge (find_icons knows
// them only in place). USA release.
bool icon_sprite(const ntr::ObjRect& o);
// What marks a place on the floor, not the HUD: the swirl at her feet, which the stylus draws her path from, and the
// path's own marks (where it starts, the pen, its ends). USA release.
bool floor_sprite(const ntr::ObjRect& o);

// What the frontend steers and the step hook reads (the game thread: on_frame and the hooks).
struct Steer {
    bool on = false;      // the controls usable (the release, a field)
    bool mode = false;    // Free move: the stick is hers
    int halt = 0;         // handed back: she stops at her next step
    int warp = 0;         // a line to a thing is being followed (hands off)
    bool push = false;    // the stick pushed (for her)
    float dx = 0, dz = 1, tilt = 0;
    uint32_t kind = 0;
    bool drawing = false;  // a path is being drawn: she waits
    uint32_t path = 0;
    int steps = 0;
    // The path's pen (reach): the floor under it, asked of the game at her next step (st_pad.cpp)...
    struct Floor {
        bool ask = false, got = false, inside = true;  // (inside: the spot is in the room)
        float x = 0, y = 0, z = 0, at = 0;
    } floor;
    float good_x = 0, good_z = 0;  // the last spot of it in the room
    // ...and how far the view is moved on the ground to keep it in the picture (st_freecam.hpp's set_shift).
    float view_x = 0, view_z = 0;
    bool looking = false;  // (this frame)
    bool still = false;    // one view over both screens: it is not moved, and the pen stays in the picture
};
Steer& steer();
// The pen of her path, once a frame (`start`: it goes down): put on the floor and back into the room, by the
// game's answer about where it was, and the view moved after it where it nears the picture's edge.
// `view` false: the view is on its way to her by itself, and is left alone (the floor and the room are asked about all the same).
void reach(Steer& s, const Camera& cam, bool start, float& x, float& y, float& z, bool view = true);
bool far_pen(const Steer& s);  // the view has been moved after the pen: on the DS it stays with her then, as she walks the path
void settle(Steer& s);  // once a frame, after the controls: with no pen the view goes back

// The walk step's hooks: before it (r3 her speed, maybe changed) and after it (the facing put back while drawing).
struct StepHold {
    bool hold = false;
    uint32_t pos = 0;
    uint16_t face = 0;
};
StepHold step_pre(const Mem& m, Steer& s, uint32_t path, uint32_t pos, uint32_t& r3);
void step_post(const Mem& m, const StepHold& h);
bool skip_path_line(const Steer& s);  // the DS's path line and marker are not drawn

// One frame of the controls.
struct In {
    bool on = false;       // usable now: the release, the setting known, a field (no train, aiming, cutscene, talk)
    bool free_move = false;  // the setting: Free move (else Drawn path)
    Icons icons;
    Camera cam;
    float sx = 0, sy = 0;  // the stick (screen right / down, -1..1)
    bool link_screen = false;  // where Link is on the touch screen (a hop off her shield lands from there)
    float link_x = 128, link_y = 96;
    bool key = false;      // the Zelda key held
    bool action = false;   // A held
    bool slash = false;    // B held
    bool touching = false;  // the player touches the screen (a finger, the mouse)
    bool call = false, stay = false;  // those orders held (D-pad Down / Up with the key, G / Shift + G)
    bool hold_calls = false;  // the key held still calls her: D-pad Up is the key, or D-pad Down has another job
};
struct Out {
    bool active = false;      // she is there (her icons, or aboard)
    bool link_stands = false;  // the stick and A are hers this frame: Link's are at rest
    bool aboard = false;       // Link rides on her shield
    bool marker = false;      // a thing her line can be drawn to: its word above it
    const char* verb = nullptr;
    float mx = 0, my = 0;
    int steering = -1;  // for the HUD: -1 not there, 0 Link has the stick, 1 Zelda, 2 Drawn path, 3 drawing, 4 aboard
    bool viewed = false;  // the view is on her
    Icons icons;
    const char* toast = nullptr;
    bool stay = false;  // she is told to stay, this once (PhantomAdapter::order_stay)
    bool call = false;  // ...to come, where the game shows no "Call" to tap: at Link's side (order_call)
};

// Whether what Link has in hand can't be changed now (the quick wheel, the item keys, the D-pad, the mouse wheel): she has
// the stick and he stands somewhere else, or her path is being drawn. Riding on her he uses his items as ever.
constexpr bool items_wait(const Out& o) { return o.link_stands && (!o.aboard || o.steering == 3); }

// A controller's LT as the Zelda key: a pull begun while `free` (she is there, no item held ready or aimed, whose quick
// action LT is), until it is let go.
class TriggerKey {
public:
    bool step(float lt, bool free) {
        const bool was = down_;
        down_ = lt >= (down_ ? 0.3f : 0.5f);
        if (!down_) key_ = false;
        else if (!was) key_ = free;
        return key_;
    }

private:
    bool down_ = false, key_ = false;
};

class Controller {
public:
    // The frame's taps and lines go into `seq` (when it is idle). Steer() is updated for the step hook.
    Out frame(const Mem& m, const In& in, ntr::TouchSeq& seq);
    void reset();  // (a state loaded, the game restarted)

    static constexpr int kHold = 20, kCool = 40, kHalt = 8, kWarp = 90, kGone = 90, kCall = 90, kHopWait = 90, kHopStill = 40;

private:
    void tap_view(ntr::TouchSeq& seq);
    void line_to(ntr::TouchSeq& seq, float zx, float zy, float bx, float by);
    bool pen_seen(const In& in, float x, float y, float z, float hx, float hz) const;
    void orders(const In& in, ntr::TouchSeq& seq, bool aboard, Out& out);
    bool drawn(const Mem& m, const In& in, ntr::TouchSeq& seq, float mag, float wx, float wy, float wz, Out& out);

    Icons icons_;
    int hold_ = 0, cool_ = 0, gone_ = 0, lwait_ = 0, hop_wait_ = 0, hop_still_ = 0;
    bool called_ = false, view_ours_ = false;
    bool used_ = false;  // the key was held for an order: letting go is no press
    int call_ = 0;       // frames a call waits for the view to be Link's and "Call" to show
    bool call_back_ = false;  // ...the view was hers and is on its way back to Link
    bool link_ok_ = false;  // (Link's place this frame, for pen_seen)
    float link_wx_ = 0, link_wz_ = 0;
    float hop_x_ = 0, hop_z_ = 0;
    struct Pen {
        bool on = false, back = false, far = false, reached = false;  // (far: it goes past the picture, by reach)
        int n = 0, target = -1;
        uint32_t ref = 0;
        float cx = 0, cy = 0, cz = 0, lx = 0, lz = 0, tx = 0, ty = 0;
    } pen_;
    // A path past the picture that ended on a thing: no line of the stylus's can be laid to it from here, so once she
    // stands the points drawn are given back to the game with the thing at the last of them.
    struct Order {
        int wait = 0, n = 0;
        uint32_t ref = 0;
    } order_;
    bool prev_key_ = false, prev_action_ = false, prev_slash_ = false, prev_call_ = false, prev_stay_ = false;
};

}  // namespace st::zelda
