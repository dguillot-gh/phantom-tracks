// The ship at sea with buttons, keys and the mouse (the "Ship controls" setting, on by default, whatever the ROM): go
// and stop, the jump, the cannon, the sea chart and the view, each done as the player would do it with the stylus
// (touch_seq.hpp: a tap on the Go / Stop lever, on the jump button, on the sea, on Route; a touch held at the screen's
// edge). The ship keeps to the route drawn on the chart, as on the DS: there is no free steering.
//
// Measured 2026-12-10 on the USA release with scripted touches from a save state at sea (the PC build):
// - The lever (Go above, Stop below, x 216-256, y 67-135) is one switch: a tap anywhere on it flips it, whichever
//   half. So the controls read which way it is before tapping (Readback).
// - Its state is in the game's sprite buffer in main RAM (where it builds the OAM): the lit half is a sprite at x 222,
//   palette 8 (Go, y 87 and 103) or palette 9 (Stop, y 111 and 127). No other sprite matches, at sea or elsewhere.
// - With the game's own Hand Setting (Options, on the title's file screen) on Left-handed the lever is at the left edge,
//   mirrored: its lit half at x 2, the same rows and palettes (2026-12-24). Menu, Jump, Route and GO! stay where they are.
// - The jump button (bottom centre, 128,183): a tap jumps (Link's height -180 -> 1057 -> 2437 over 16 frames).
// - The cannon fires toward a tapped point of the view; taps 15 frames apart each fire.
// - Held at (4,150), (252,150), (128,4), (128,150) the view turns left, right, up, down; none of them touches the
//   lever or the buttons.
// - Route (240,183) opens the chart on the touch screen; the lever is gone meanwhile (the stylus draws: Map mode).
// The fog before the Ghost Ship, where the ship is steered with an on-screen wheel, is the same deck with its lever: the
// wheel itself is ph_minigames.hpp's (2026-12-23).
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "cannon_aim.hpp"
#include "obj_rect.hpp"
#include "touch_seq.hpp"
#include "vehicle_input.hpp"

namespace ph::boat {

// Where the ship's screen takes its touches (DS pixels).
constexpr int kLeverX = 237, kLeverGoY = 97, kLeverStopY = 120;  // the lever's two halves (either flips it)
constexpr int kLeverLeftX = 255 - kLeverX;                       // ...left-handed
constexpr int kJumpX = 128, kJumpY = 183;                        // the jump button
constexpr int kRouteX = 240, kRouteY = 183;                      // Route: the sea chart
// Where the buttons along the bottom begin to take touches, two pixels to spare. Measured with taps a pixel nearer each
// time (USA, 2026-12-24): Menu from y 167 (to x 55), Jump from 169 (from x 108), Route from 170 (from x 208); the lever
// x 218 on, y 83..136.
constexpr int kBottomY = 165, kMenuEnd = 58, kJumpFrom = 104, kJumpEnd = 152, kRouteFrom = 206;
constexpr int kAheadX = 128, kAheadY = 80;                       // the cannon's shot straight ahead (the Fire button)
constexpr int kLookStart = 3, kLookMinHold = 12, kLookGap = 4;  // the view: frames asked before it touches, frames it stays down
constexpr int kLookLeft[2] = {4, 150}, kLookRight[2] = {252, 150}, kLookUp[2] = {128, 4}, kLookDown[2] = {128, 150};
// Route slides off the screen while the view is turned and is back 8 frames after (7: now and then); a tap sooner is lost.
constexpr int kRouteGap = 8;
constexpr int kTapGap = 3;    // frames after a tap before the view's touch (two of them up, 2026-12-24)
constexpr int kTapFrames = 3;        // a tap on the game's buttons (two frames is enough for the cannon)
constexpr int kLeverSettle = 20;     // frames after a tap on the lever before it is read again
constexpr int kFireGap = 15;         // frames between two shots (the cannon takes taps this far apart)

// The release's sprite buffer (zero: not verified for the release, nothing is read).
struct Addresses {
    uint32_t oam_lo = 0, oam_hi = 0;  // main RAM: the range scanned for the lever's sprite
    bool usa = false;                 // the item flags are known here (has_cannon)
    uint32_t hand = 0;                // main RAM: the word with the save's Hand Setting (left_handed)
};
Addresses addresses_for(const std::string& game_code, int revision);  // "AZEE" USA, "AZEP" Europe (two states)
void set_release(const std::string& game_code, int revision);
const Addresses& release_addresses();

// What the game shows of the ship this frame.
struct Readback {
    bool valid = false;  // the release's addresses are known (else nothing below is)
    bool lever = false;  // the Go / Stop lever is on the touch screen (sailing, not the chart or a scene)
    bool going = false;  // ...on Go
    bool left = false;   // ...at the left edge (the game's Hand Setting: Left-handed)
};
// Reads it through `peek` (a 32-bit read of the game's memory).
Readback read(const Addresses& a, const std::function<uint32_t(uint32_t)>& peek);

// The save in play is left-handed (the game's Hand Setting, which a loaded save sets): on every screen the hearts are at
// the top right and the item box at the top left, and the ship's lever is at the left edge. Menu, Items, Route and the
// back arrows stay where they are. False if not known.
bool left_handed(const Addresses& a, const std::function<uint32_t(uint32_t)>& peek);

// Whether (x, y) (DS pixels) is on one of the deck's own touch controls: Menu, Jump and Route along the bottom, and the
// lever while it is shown (`left`: at the left edge). `bottom`: the three stand at rest, with the sea between them; there
// is no Route (the Ghost Ship's fight), or only Jump (the Cannon Game); or all of it is taken (the Menu bar is open over it). The mouse works those as the stylus does; anywhere else it is
// the cannon's (cannon_aim.hpp).
enum class Bottom { Bar = 0, Buttons = 1, Jump = 2, NoRoute = 3 };
bool control_at(int x, int y, bool lever, bool left = false, Bottom bottom = Bottom::Bar);
// The ship has its cannon (bought from Eddo): the item flag, where the release's memory is read. True if not known.
bool has_cannon(const std::function<uint32_t(uint32_t)>& peek);

// The cannon's tap for the controller's sight. Tested on the Pixel 8, 2026-12-10: a tap at the touch screen's very edge
// (x 0 or 255, y near 0) is the game's "turn the view" strip, so a shot there turned the camera and went off at an
// angle. In widescreen the sight can also be beside the DS's 256 pixels, where the game takes no touch. So a sight
// outside the safe box below is moved toward the cannon (`ox`,`oy`: Link on the deck, DS pixels) along the line to it
// until it is inside: the shot keeps its direction on the sea (a straight line on the sea is straight on the screen)
// and lands nearer. A sight inside the box is tapped where it is.
constexpr int kSightEdge = ntr::kSafeEdge, kSightTop = ntr::kSafeTop;  // the safe box: x 16..239, y 12..191 (vehicle_input.hpp)
void sight_tap(float ox, float oy, float sx, float sy, int& tx, int& ty);

// The newest ball from the ship's cannon among the game's actors (its id: they only grow), 0 with none, -1 not known (not
// the USA release).
// What the ship's cannon is for, in view and in reach (Cannon aim assist, cannon_aim.hpp): enemies, but not what the game
// only files with them (seagulls, fishing spots, reefs, buoys, a ball in flight); in the cannon game its targets alone.
// Placed by the camera's position and the point it looks at: its matrix is not kept up at sea. USA addresses. From
// LinkFarore's PH-PC-Recomp (assist.c sea_cannon, sea_project).
void cannon_targets(const std::function<uint32_t(uint32_t)>& peek, uint32_t cam, bool game_targets, int wide_extra,
                    std::vector<ntr::CannonTarget>& out);
int64_t newest_ball(const std::function<uint32_t(uint32_t)>& peek);

// The crosshair can rest where the game takes no shot: on the water beside the ship itself (sailing, all of the screen's
// lower part; how much depends on the view, 2026-12-24). A ball is there within 5 frames of a tap that was taken. With none, the
// shot is tapped again higher up, straight above the crosshair, until the game takes it. Not while the cannon is
// loading (a tap is lost for some 40 frames after a ball), nor for a finger, which shows the place itself.
class ShotAgain {
public:
    static constexpr int kWait = 5;     // frames after the tap's end without a ball: not taken
    static constexpr int kReload = 45;  // frames after a ball in which a tap may be lost to loading
    static constexpr int kRows[3] = {122, 100, 80};  // where it is tried again (DS pixels; the last always fires)
    // One frame. `shot`: tapped at (x, y) in this frame; `ball`: newest_ball (looked at only on a shot and while
    // watching); `tapping`: the tap is still to be made or down. True: tap (x, y) now.
    bool step(bool shot, int& x, int& y, int64_t ball, bool tapping);
    bool watching() const { return watch_ > 0; }  // a while after every shot: also one made while loading may fire
    bool busy() const { return on_; }  // a shot is not answered yet: a new press is this one's
    void cancel() { on_ = false; }

private:
    bool on_ = false;
    int x_ = 0, y_ = 0, quiet_ = 0;
    int64_t ball_ = 0;           // the newest ball so far
    int watch_ = 0;
    int since_ball_ = kReload;
};

constexpr int kCannonGame = 1;   // the Cannon Game's own sea (sea_minigame): the ship sails itself, no lever, no Route
constexpr int kShipBattle = 50;  // the course of the fight with Bellum's Ghost Ship (boss_last2)
// What the ship's controls are for this frame, from the course (ph_warp.hpp: 0 the sea) and the lever: the ship
// (Boat), the stylus's own (Map: the chart, a scene at sea), or nothing (None).
// `deck`: the deck's own touch screen up (deck_from_screen: 1, 0, -1 not known). Down, the touch screen is the stylus's
// even with the lever still read (the slate with a route set: the lever stays in the sprite buffer). The caller also
// gives 0 with the 3D on the top screen (POWCNT1: the chart opened from Route) and with a message box open. Without a
// route the deck shows no lever, but it is still the ship (the view, the cannon), not the stylus's chart.
// The fight with the Ghost Ship and the Cannon Game never show a lever (the ship sails itself): there the deck alone
// tells them from the scenes (in the Cannon Game by jump_shown: it has no Menu button either).
ntr::VehicleMode mode(int course, const Readback& rb, int deck = -1);
// The lever as read, but only where there is a ship. The game leaves old sprites in its buffer: after a cyclone took a
// moving ship, the lever can still be read there on land (issue 568: the ship's controls and Faster sailing on foot).
// A course not known (-1) keeps the lever.
Readback lever_at_sea(Readback rb, int course);

// The ship's controls, one frame at a time (pure: tests/test_boat.cpp).
class Boat {
public:
    // One frame on the ship: the player's intent and the game's state -> the touches to make, queued on `seq`, and
    // `look` (the view's touch this frame, when `seq` has nothing).
    void step(const ntr::VehicleIntent& in, const Readback& rb, ntr::TouchSeq& seq, ntr::TouchPoint& look);
    void reset();
    ntr::VehicleHud hud() const;
    bool going() const { return going_; }  // as last known (read back, else as last asked)
    int wanted() const { return want_; }   // -1 none, 0 stop, 1 go: asked for, not shown yet
    // The "Invert sea camera" setting: the stick (or the mouse) turns the view the other way.
    void set_invert_view(bool on) { invert_view_ = on; }
    // The cannon fired this frame (step): the controller's rumble pulse.
    bool fired() const { return fired_; }

private:
    void start(ntr::TouchSeq& seq, int gap = kLookGap);  // a new tap: the stylus up `gap` frames after the view's touch

    bool going_ = false;
    int want_ = -1;
    int attempts_ = 0;    // taps on the lever for want_ (read back: given up after two)
    int settle_ = 0;      // frames until the lever is read again
    int fire_wait_ = 0;   // frames until the cannon takes another shot
    bool looking_ = false;
    bool invert_view_ = false;
    bool fired_ = false;
    int look_frames_ = 0;  // frames the stick has asked for the view in a row (a blip is not a touch)
    const int* last_look_ = kLookLeft;
    int since_look_ = kRouteGap;  // frames since the view's touch was down
    int rest_ = 0;         // frames left after a tap before the view's touch
    int look_held_ = 0;    // frames the view's touch has been down (released early it reads as a tap: a shot)
};

// The deck's own touch screen, from the sprites shown on it (`objs`: ph_text.hpp touch_objs, the touch screen's OAM as
// shown): its Menu button bottom left (a 32x16 sprite at y 168, tile 0x013; slid a little left while the Menu bar opens
// over it) or the lever's lit half (x 222, or 2 left-handed, palette 8 or 9). The chart, the slate and salvage show neither
// (USA: 23 save states and the debug log's sprite lists). 1 the deck, 0 not. The game slides the Menu button away while the view is
// dragged, so the caller keeps the deck while the ship's own touches are down and a moment after. (A byte in main RAM,
// 0x02060D78 on USA, looked like the deck's flag but stayed 0 on the deck after the slate was opened and closed, and
// read 1 on a slate with a line drawn.)
int deck_from_screen(const std::vector<ntr::ObjRect>& objs);
// The Jump button on it (32x16 at 127,176, tile 0x089): the Cannon Game is being played. It is there from the countdown on,
// through a jump too, and not in the talk or the scene before (USA, a whole round's sprite lists, 2026-12-24).
bool jump_shown(const std::vector<ntr::ObjRect>& objs);
// The Route button is up: anything the game draws in the bottom right corner.
bool route_shown(const std::vector<ntr::ObjRect>& objs);

// The salvage arm (the treasure hunt under the sea, course 3): one lever on the touch screen. Left and right move the
// arm along and stay where they are put; up slows its fall, down speeds it. With a treasure on it the arm comes up, and
// there the game's lever is the other way round (up fast, down slow: 82, 41 and 20 a step, as going down): the player's
// Faster and Slower are turned over with it, so each does what it says both ways. The lever is held as the stylus would hold
// it, taken where it is, and taken again when something knocks the arm loose. Read from the game itself (DTCM
// 0x027E0F90, what the player is in), the same in USA and Europe. By Vizpok (PH-Recomp, GPL-3.0; see NOTICE.md).
class Crane {
public:
    static constexpr uint32_t kScreen = 34;  // the touch screen's mode while the arm is down
    static constexpr int kMiddle = 128, kLever = 179, kEnd = 49;
    static constexpr int kSlow = -24, kFast = 8;
    static constexpr float kAlong = 1.5f;                // DS pixels a frame at full push
    static constexpr float kPushed = 0.45f, kLet = 0.3f;  // the speed's push, and where it is let go
    static constexpr int kGrabs = 5;                     // frames held still before the lever follows
    static constexpr int kLost = 16, kWaits = 3;         // frames it may not follow; frames up before the next take
    static constexpr int kRests = 8;                     // frames at rest before the pen lifts
    static constexpr int kBackX = 25, kBackY = 170;      // the game's own Back button
    struct In {
        bool active = false;
        int lever = 0, gear = 0;      // where the lever is (-49..49), its height (below 0 slow, above 0 fast)
        bool rising = false;          // a treasure is on it: it comes up
        float along = 0, speed = 0;   // the player's push, -1..1 (speed: below 0 slower, above 0 faster)
        float dead = 0.22f;
    };
    ntr::TouchPoint step(const In& in);
    void reset() { *this = {}; }
    bool down() const { return down_; }

private:
    bool down_ = false;
    int held_ = 0, lost_ = 0, wait_ = 0, rest_ = 0, gear_ = 0;
    float x_ = 0;
};
// The arm as the game has it: active only on its screen and while it can be steered. `blocked`: a message is up.
Crane::In read_crane(uint32_t screen, bool blocked, const std::function<uint32_t(uint32_t)>& peek);

}  // namespace ph::boat
