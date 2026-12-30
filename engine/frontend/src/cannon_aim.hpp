// Vehicle cannon aiming (Phantom Hourglass ship, Spirit Tracks train): decoupled from ntr::Pointer so gamepad,
// mouse, keyboard and touch operate as native aiming devices without showing the virtual stylus.
// Pure logic, no SDL/GL (engine/tests/test_cannon_aim.cpp).
#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include "vehicle_input.hpp"

namespace ntr {

enum class CannonSource : uint8_t {
    None,
    Stick,
    Mouse,
    Keyboard,
    Touch,
};

// Something to shoot at (Cannon aim assist): its middle on the screen, where the crosshair settles, and the spot to tap
// for a hit (DS pixels), low on it: the ball flies to where the tap meets the ground.
struct CannonTarget {
    uint32_t id = 0;
    float x = 0, y = 0;
    float tap_x = 0, tap_y = 0;
};

struct CannonRaw {
    bool active = false;            // driving a cannon-equipped vehicle (false resets state)
    bool use_right_stick = false;   // false: L-stick (ST train, PH route mode); true: R-stick (PH free sailing)
    bool show_idle = false;         // show reticle at ahead/last point even before first move (e.g. gamepad connected)
    float lx = 0, ly = 0;           // left stick, -1..1, y down
    float rx = 0, ry = 0;           // right stick, -1..1, y down
    bool fire_held = false;         // gamepad/keyboard Fire held (kVbFire: A / F)
    bool fire_pressed = false;      // optional explicit Fire edge (OR'd with rising edge of fire_held)
    float kb_dx = 0, kb_dy = 0;     // optional keyboard aim offset (-1..1, y down)
    float mouse_x = 0, mouse_y = 0; // cursor in DS coords (-wide_extra..255+wide_extra x 0..191)
    bool mouse_valid = false;       // cursor is over the touch/bottom screen
    bool mouse_left = false;        // left mouse button held (semantic fire)
    bool mouse_right = false;       // right mouse button held (camera drag, never aim/fire)
    float mouse_dx = 0, mouse_dy = 0; // relative mouse motion this frame (window pixels)
    bool touch_tap = false;         // viewport touch tap this frame (ZoneKind::Viewport)
    float touch_x = 0, touch_y = 0; // tap point in DS coords
    float origin_x = 128, origin_y = 120; // cannon origin for edge_safe_touch (DS pixels)
    float ahead_x = 128, ahead_y = 80;    // default straight-ahead shot point (DS pixels)
    int wide_extra = 0;             // widescreen pixels each side of the 256px DS screen
    int aim_speed = 2;              // Aim speed setting (0..4, default 2 -> aim_speed_px)
    const std::vector<CannonTarget>* targets = nullptr;  // Cannon aim assist: what is in view (null: off)
};

struct CannonOut {
    float x = 128, y = 80;          // reticle position in DS coords (-wide_extra..255+wide_extra x 0..191)
    int tap_x = 128, tap_y = 80;    // edge_safe_touch-clamped shot coordinates (DS pixels)
    bool active = false;            // cannon aim is active this frame
    bool shown = false;             // draw_cannon_reticle should draw the crosshair
    bool aim_valid = false;         // tap_x/tap_y hold a valid shot point
    bool fire_pressed = false;      // a shot this frame (a press or a tap; held, again every kRepeat frames)
    bool fire_held = false;         // fire held this frame
    bool mouse_right_drag = false;  // right mouse button held for camera orbit
    float look_dx = 0, look_dy = 0; // camera motion from mouse right-drag (window pixels)
    CannonSource source = CannonSource::None;
    bool on_target = false;         // Cannon aim assist: the stick's crosshair is on a target, and a shot goes to it
};

class CannonAim {
public:
    static constexpr float kDeadZone = 0.20f;
    static constexpr float kMouseMoveEps = 0.25f;
    // Cannon aim assist (LinkFarore's ST-PC-Recomp, the train's crosshair): a target this near the crosshair is under it;
    // the stick moves it slower there, and at rest (or only just tilted) it settles on the target and goes along with it.
    static constexpr float kCatch = 18.0f, kOverSpeed = 0.5f, kRestTilt = 0.5f, kSettleRest = 0.25f, kSettleTilt = 0.10f;
    static constexpr int kRepeat = 15;  // frames between shots while Fire is held (the ship's cannon takes taps this far apart)

    CannonOut step(const CannonRaw& raw);
    void reset();

    float x() const { return x_; }
    float y() const { return y_; }
    bool active() const { return active_; }
    CannonSource source() const { return source_; }

private:
    const CannonTarget* over(const CannonRaw& raw) const;  // the target under the crosshair, or null

    uint32_t over_id_ = 0;       // the one it was on last frame: kept, unless another is clearly nearer
    bool active_ = false;
    float x_ = 128.0f, y_ = 80.0f;
    CannonSource source_ = CannonSource::None;
    bool has_last_mouse_ = false;
    float last_mouse_x_ = 0.0f, last_mouse_y_ = 0.0f;
    bool last_mouse_left_ = false;
    bool last_fire_held_ = false;
    bool mouse_firing_ = false;  // the mouse's press began as a shot, and is still held
    int held_frames_ = 0;        // frames since the last shot, Fire still held
};

// One frame of a vehicle's cannon, the same for both games: `raw`'s sticks, Fire, camera drag and touch tap come from
// `v` (the frame's input, the touch zones taken), and a shot is put back in it for VehicleInput::blend - Fire, and the
// point the game is tapped at. `control`: whether the game has one of its own touch controls at a DS pixel (each game's
// control_at; empty: none). A shot is never a press of one: see shot_clear_of. A finger's tap on a control is the
// control's, as on the DS.
using CannonControls = std::function<bool(int x, int y)>;
CannonOut cannon_frame(CannonAim& aim, CannonRaw raw, VehicleRaw& v, const CannonControls& control = {});

// A shot's touch (`tx`,`ty`, DS pixels, inside the safe box) taken off the game's controls: back along the line to the
// cannon (`ox`,`oy`) until it is clear, so that the ball keeps its direction and lands a little nearer, as
// edge_safe_touch does at the screen's edge. The controls are where the game has them: in widescreen they are drawn
// farther out, but still take their touches there. With no clear place on that line: the clear one nearest to it.
void shot_clear_of(float ox, float oy, const CannonControls& control, int& tx, int& ty);

// Whose a press of the mouse's left button is while a vehicle's cannon may be aimed with the mouse, decided where it
// begins and kept until it is let go: the cannon's on the view; the stylus's on the game's own controls (the lever,
// the cord, Route, Menu), which are dragged or tapped as on the DS. So a click on Route does not draw on the chart it
// opens, and a line being drawn as the chart closes is not a shot. The crosshair is the mouse's wherever it goes, over a
// control and while one is dragged too: it never stands still somewhere else.
class CannonMouse {
public:
    // left: the button held; cannon: the cannon is aimed now; over: the mouse is on the touch screen;
    // control: on one of the game's controls (or a hint, the small screen) there.
    void update(bool left, bool cannon, bool over, bool control) {
        if (!left) owner_ = Owner::None;
        else if (owner_ == Owner::None) owner_ = cannon && over && !control ? Owner::Cannon : Owner::Stylus;
        aims_ = cannon && over;
    }
    bool fires() const { return owner_ == Owner::Cannon; }  // (then it is not the stylus)
    bool aims() const { return aims_; }                     // the crosshair follows the mouse

private:
    enum class Owner : uint8_t { None, Stylus, Cannon };
    Owner owner_ = Owner::None;
    bool aims_ = false;
};

}  // namespace ntr
