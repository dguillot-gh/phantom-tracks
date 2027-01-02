// The train with buttons, keys and the mouse (the "Train controls" setting, on by default, whatever the ROM: a D-pad
// patched one's own code never sees the buttons they take on the train): the lever's gears, the
// whistle, the rail switch and the view, each done as the player would do it with the stylus (touch_seq.hpp: a drag
// on the lever, a pull on the cord, a slide of the switch's handle, a touch held at the screen's edge). The game's own
// state is read back where the release's addresses are verified (USA so far, below); elsewhere the module keeps its
// own count of the gear, and a junction's switch is slid at once instead of queued.
//
// Measured 2026-12-08 on the USA release with scripted touches from save states (the PC build), the same at 4:3,
// 16:9, 21:9 and 16:10: touches are DS pixels, the renderer moves the gear box and the cord out to the edge in
// widescreen, not where the game takes their touches.
#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "obj_rect.hpp"
#include "touch_seq.hpp"
#include "vehicle_input.hpp"

namespace st::train {

// The gears, as the game numbers them (the index of its TrainSpeedPreset entry).
enum Gear : int { kReverse = 0, kStop = 1, kSlow = 2, kFast = 3 };

// Where the train's screen takes its touches (DS pixels).
constexpr int kLeverX = 246;
constexpr int kNotchY[4] = {133, 118, 103, 87};  // reverse, stop, slow, fast (each notch's centre: a drag starts there)
// Where a drag to each notch ends: Fast only takes when the drag goes past its notch (ending at 87 it stays in Slow;
// at 80 and above it shifts, measured 2026-12-09).
constexpr int kNotchDragY[4] = {133, 118, 103, 76};
// The whistle's cord, pulled down. The game counts the pull in 8 steps, all of them only some 64 pixels below where the
// cord was taken, and most of what listens wants nearly all of them for a few of its frames running: cows all 8, a
// whistle sign 7. (Ending at 60 the pull was 3 or 4: a whistle that sounds and scares nothing.) After 5 seconds (150 of
// its frames) the game ends the whistle: held longer, the cord is pulled again, so that a Warp Gate, lit only while it
// sounds, stays lit until the train is there. (It rests at the top first and goes well past the full pull: the game looks
// at the stylus every other frame, and may take the cord a little below the top.)
constexpr int kCordX = 231, kCordTopY = 20, kCordPulledY = 120;
constexpr int kCordTopFrames = 2, kCordFrames = 8, kTootFrames = 20;  // taken, pulled, and the shortest whistle after it
constexpr int kBlowFrames = 300;                  // pulled again after this long
constexpr int kSwitchY = 165, kSwitchLeftX = 100, kSwitchRightX = 152;  // the rail switch's handle, slid either way
// Held there, the view turns that way (the game's own: "touch and hold at the screen's edge"). (128,150) rather than
// the bottom edge: the switch's handle, the Route and Menu buttons are along it. Left and right sit at the bottom
// corners instead, below the lever: its box is drawn at y 72..156 at its edge (either side) and its handle rests
// at the notches (y 87..133), while the Route and Menu buttons are tapped at y 182. At the old mid height (y 96,
// between the Fast and Slow notches) a held look on the lever's own side started on the handle in a forward gear,
// and the game took it for the lever, never the view: a left-handed save lost look-left, a right-handed one
// look-right (a player's report, both ways, 2026-12-19). The ship's points sit in the bottom corners too (ph_boat.hpp:
// the bottom corners, measured clear of its lever). The look points are not mirrored for a left-handed save, as
// the lever, cord, Route and Menu are: those are controls the game itself moves to the other side, but the view
// turns toward the edge touched, so a mirrored look would turn it the wrong way; and mirroring changes nothing in
// a right-handed save, where the point as it stood was on the lever. At y 165 both points are clear of the lever
// on either side as they stand.
constexpr int kLookLeft[2] = {4, 165}, kLookRight[2] = {252, 165}, kLookUp[2] = {128, 4}, kLookDown[2] = {128, 150};
constexpr int kLookStart = 3, kLookMinHold = 12;  // the view: frames asked before it touches, frames it stays down (the ship's, ph_boat.hpp)

constexpr int kRouteX = 16, kRouteY = 182;    // the game's Route button (st_actions.hpp)
constexpr int kMenuX = 236, kMenuY = 182;     // and its Menu button (a gamepad's Start taps it too)
// They begin to take touches at y 166 (Route; Menu there or a pixel higher), measured with taps a pixel nearer each time
// (USA, 2026-12-24): two pixels to spare, in the corners they are in.
constexpr int kBottomY = 163, kRouteEnd = 34, kMenuFrom = 200;
// Between two gestures the stylus is up this long: the game looks at it every other frame, and one that it does not see
// lifted is dragged on to the next place (the lever, with the cord's pull or the view's touch: another gear).
constexpr int kLiftFrames = 2;
constexpr int kDragFrames = 10, kHoldFrames = 6;  // a drag of the lever or the switch, then held at its end
constexpr int kDetentFrames = 20;                  // at Stop this long before a step down enters Reverse
constexpr int kDetentCueFrames = 120;              // the HUD's "Down: reverse" after a step down stopped at Stop

// The game's train, read from its memory (zero `train_ptr`: not verified for the release, nothing is read). Main RAM
// only: the frontend's reads of DTCM came back wrong in a test run, so the DTCM pointers to it are not used.
struct Addresses {
    uint32_t train_ptr = 0;    // main RAM word (the train overlay's data): the train's object while on the train
    uint32_t ctrl_offset = 0;  // its controller, at this offset in it
};
// The addresses for a release ("BKIE": USA verified; the European releases none yet).
Addresses addresses_for(const std::string& game_code, int revision);

// The release being played (set once at start, from the ROM), and its addresses.
void set_release(const std::string& game_code, int revision);
const Addresses& release_addresses();

// The train's speeds as the game's Default preset has them (each a target and how fast it gets there, a game update of two
// frames at a time; zeldaret/st src/026_Train/code_02102924.cpp: +0x00 +0x04 +0x10 +0x14 +0x18 +0x1C +0x24 +0x2C).
struct Speeds {
    int32_t reverse, reverse_acc, slow, slow_acc, fast, fast_acc, decel;
    int32_t emergency = 50;  // the brake when the lever goes to reverse at speed
    bool operator==(const Speeds&) const = default;
};
enum class Boost { None, One, Both };                          // L or R held; both pressed, until both are let go
constexpr Speeds kGameSpeeds = {-143, 50, 115, 50, 193, 20, 12};  // the game's own
// The speeds to drive at. `play`: Button actions, with d0k3's QoL patch's train overdrive (2nd gear and reverse 1.5 times the
// game's, and the boosts). `setting`, "Train speed" (0 Normal, 1 1.5x, 2 2x): 2nd gear and reverse that many times
// those, the brakes as much stronger as it takes to stop in the same distance (the square of it), so that stations, signs
// and animals on the track are as far off as before; 1st gear too, but never above kSignLimit, as it is the way to keep to
// a speed limit sign. The boost is its own, and faster than any of them.
constexpr int32_t kSignLimit = 143;  // faster than this for 3 seconds past the sign, a passenger minds (USA 0x021048F4)
Speeds speeds(bool play, Boost boost, int setting);

// What the game shows of the train this frame.
struct Readback {
    bool valid = false;         // the controller was found (else the rest is unknown)
    int gear = -1;              // Gear
    bool switch_shown = false;  // the rail switch's handle is up (a fork ahead)
    bool whistling = false;
};
// Reads it through `peek` (a 32-bit read of the game's memory).
Readback read(const Addresses& a, const std::function<uint32_t(uint32_t)>& peek);

struct Options {
    bool left_handed = false;  // the save's own setting: lever, cord and Menu on the left, Route on the right
    bool reverse_detent = true;   // a step down stops at Stop first (kDetentFrames), so braking cannot slip into Reverse
    bool queued_switches = true;  // a switch asked for before the fork is slid when its handle comes up
};

// Which side the game's own train controls are on, from the touch screen's sprites: -1 left, +1 right, 0 not clear.
// The lever box is the tall sprite cluster in its band at one edge; the switch is central and the timer is above it.
int controls_side(const std::vector<ntr::ObjRect>& objs);
// Whether the lever stands on its side of the picture, by its own tall sprite there: gone while the train is destroyed and
// in scenes that keep the train's mode. (Not by how much is drawn there: a rabbit's field has its round frame's corners
// in that place, the Collection its pictures.)
bool lever_shown(const std::vector<ntr::ObjRect>& objs, bool left_handed);
// Whether a rabbit is being caught, by the clock's frame at the bottom of its field: there the net can be thrown.
bool rabbit_clock_shown(const std::vector<ntr::ObjRect>& objs);

// Whether (x, y) (DS pixels) is on one of the train's own touch controls: the lever, the whistle's cord, Route and Menu,
// and the rail switch's handle while it is up. The mouse works those as the stylus does; anywhere else it is the
// cannon's (cannon_aim.hpp).
bool control_at(int x, int y, bool left_handed, bool switch_shown);

// The train's controls, one frame at a time (pure: tests/test_train.cpp).
class Train {
public:
    // One frame on the train: the player's intent and the game's state -> the touches to make, queued on `seq` (a
    // gear, the whistle, the switch), and `look` (the view's touch this frame, when `seq` has nothing).
    void step(const ntr::VehicleIntent& in, const Readback& rb, ntr::TouchSeq& seq, ntr::TouchPoint& look);
    void reset();  // off the train: the next trip starts at Stop
    ntr::VehicleHud hud() const;
    int gear() const { return gear_; }  // as last known (read back, else as set)
    int target() const { return target_; }
    int queued_switch() const { return queued_; }
    Options& options() { return options_; }

private:
    void start(ntr::TouchSeq& seq);  // a new gesture: lifted first if a touch was just down

    Options options_;
    int gear_ = kStop;       // the gear as last known
    int target_ = kStop;     // the gear asked for
    bool want_ = false;      // target_ still to be made
    int attempts_ = 0;       // drags made for target_ (read back: tried again once if the gear did not move)
    int stop_frames_ = kDetentFrames;  // frames at Stop (the detent; a trip starts at rest, so a step down reverses)
    int cue_frames_ = 0;     // frames left of the detent's cue
    int queued_ = 0;         // -1 / +1: the switch asked for
    bool whistle_ = false;   // the cord is being held down
    int whistle_frames_ = 0; // for this long
    bool pending_whistle_ = false;  // a toot pressed while another gesture ran: never lost
    bool pending_route_ = false, pending_menu_ = false;
    bool touch_down_ = false;       // a real touch was down this frame (lift before grabbing)
    bool played_ = false;           // a gesture had this frame's touch
    int lifted_ = kLiftFrames + 1;  // frames since any of them was down
    bool looking_ = false;   // the view's touch was down last frame
    int look_frames_ = 0;    // frames the stick has asked for the view in a row (a blip is not a touch)
    const int* last_look_ = kLookLeft;
    int look_held_ = 0;      // frames the view's touch has been down (released early it reads as a tap: a shot)
    bool readback_ = false;  // the last frame's state was read back
};

}  // namespace st::train
