// The vehicle controls on a touch screen (phones, tablets, touch PCs, the Steam Deck): every finger at once, each
// owned by the zone it went down on until it lifts, and never reclassified mid-gesture. The picture is always the
// DS stylus, forwarded on down, held and up: the game itself decides lever, cord, cannon tap, held camera edge,
// route line and menus, with no tap window or camera model of ours in between. Drawn train controls are additions
// around it where the layout allows. "Classic stylus" leaves the pure stylus with no drawn assists.
// State separation, complete held gestures, one pen with explicit ownership and readback-never-assumed follow the
// lessons of LinkFarore's ST-PC-Recomp train layer (commit 7bb67e4, GPL-2.0-or-later; see NOTICE.md); no code or
// coordinates were taken from it, and a finger stays the primary device his pad layer never had.
//
// One VehicleLayout (rectangles in window pixels) is both what the fingers hit and what is drawn, the way the menu's
// Geometry is. Plain logic, no SDL (tests/test_touch_zones.cpp): the main loop feeds the fingers in and hands the
// result to the game thread through a VehicleTouchLink; the game thread draws the layout with draw_vehicle_layout.
#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <deque>
#include <mutex>
#include <utility>
#include <string>

#include "layout.hpp"
#include "vehicle_input.hpp"

namespace ntr {

enum class ZoneKind : uint8_t {
    None,
    LeftControl,    // a floating stick: where the finger went down is its centre (the ship's steering)
    ThrottleRail,   // a column of notches: the notch under the finger is the gear asked for (the train's lever)
    Button,         // held while the finger is down on it (wherever it slides after)
    Viewport,       // the game's view: a tap is the game's (aim, fire), a drag turns the camera
    DsPassthrough,  // the stylus, as without the vehicle controls ("Classic stylus", the sea chart, the rail map)
};

struct Zone {
    ZoneKind kind = ZoneKind::None;
    Rect rect;                    // window pixels
    uint32_t button = 0;          // Button: its VehicleButton bit
    bool toggle = false;          // Button: each touch flips it on or off (latched), not held; not sent to the game
    std::string label;            // drawn on it (Button)
    int notches = 0;              // ThrottleRail: how many (notch 0 at the bottom)
    std::array<const char*, 4> notch_labels{};  // ThrottleRail: each notch's, bottom up
};

// The player's choices for the overlay (the phone's menu: NativeInput; the PC: defaults until V5's settings).
struct VehicleOverlay {
    float scale = 1.0f;          // the drawn controls' size
    float opacity = 0.6f;        // and how solid they are drawn
    bool throttle_left = false;  // the throttle rail on the left (the buttons then on the right)
    bool classic_stylus = false; // pure stylus: no drawn assists (the picture is the stylus either way)
};

struct VehicleLayout {
    static constexpr int kMaxZones = 12;
    std::array<Zone, kMaxZones> zones{};
    int count = 0;
    float ds_px = 1.0f;     // window pixels per DS pixel on the touch screen (the thresholds are in DS pixels)
    float opacity = 0.6f;
    Rect touch;             // the touch screen as shown (window pixels)

    bool add(const Zone& z);
    // The zone at a window point: the first in order (the drawn controls come before the view under them); -1 none.
    int hit(float x, float y) const;
    int find(ZoneKind kind, uint32_t button = 0) const;  // the first zone of that kind (and button); -1 none
};

// The layout for a vehicle mode, in a window `win_w` x `win_h` with the touch screen shown at `touch` (w 0: not
// shown: only drawn controls, no view). None: no zones at all.
VehicleLayout vehicle_layout(VehicleMode mode, float win_w, float win_h, const Rect& touch, const VehicleOverlay& o);

// A corner minimap (the Single layout's) clear of a layout's drawn controls: the train's buttons are on the
// opposite edge from its rail, so the minimap's usual corner can sit over WHISTLE (or the rail, with the throttle
// on the left). Unchanged when no drawn control touches it (no controls, or the controls under the picture);
// otherwise slid in between the two control columns, shrunk only if that space is narrower than it is. An empty
// rectangle when there is no space between them at all.
Rect minimap_clear_of_controls(const Rect& mini, const VehicleLayout& l, const Rect& picture);

struct TouchTuning {
    float tap_ds = 12.0f;      // a touch in the view that moves less than this (DS pixels)...
    uint64_t tap_ms = 180;     // ...and lifts within this is a tap; anything else a camera drag
    float stick_ds = 24.0f;    // the floating stick's full travel (DS pixels)
};

// What the fingers did, for the game thread.
struct TouchOutput {
    float stick_x = 0, stick_y = 0;  // the floating stick, -1..1 (y down)
    uint32_t buttons = 0;            // VehicleButton bits held
    uint32_t pressed = 0;            // bits that went down since the last take(), even if already lifted
    float cam_dx = 0, cam_dy = 0;    // the view dragged (DS pixels) since the last take()
    int throttle = -1;               // a notch moved to on the rail since the last take() (-1 none)
    static constexpr int kMaxTaps = 8;
    int taps = 0;                    // taps in a Viewport zone since the last take() (no shipped layout uses one)...
    float tap_x = 0, tap_y = 0;      // ...the last one's point (window pixels)
    std::array<std::pair<float, float>, kMaxTaps> tap_points{};  // every tap, in order, never collapsed
    bool stylus = false;             // the passthrough finger is down...
    float stylus_x = 0, stylus_y = 0;  // ...there (window pixels)
};

class TouchZones {
public:
    static constexpr int kMaxFingers = 10;

    explicit TouchZones(TouchTuning t = {}) : tuning_(t) {}

    // The layout for fingers that go down from now on (a finger already down keeps the zone it went down on).
    void set_layout(const VehicleLayout& l) { layout_ = l; }
    const VehicleLayout& layout() const { return layout_; }

    // A finger's events, window pixels, `ms` a clock in milliseconds. A finger that goes down on no zone is not
    // tracked; one past kMaxFingers neither.
    void down(uint64_t id, float x, float y, uint64_t ms);
    void move(uint64_t id, float x, float y, uint64_t ms);
    void up(uint64_t id, float x, float y, uint64_t ms);
    void cancel(uint64_t id);  // (lifted without effect: no tap)
    void lift();               // every finger lifted without effect (a menu over the game takes them); the toggles stay
    void clear();              // every finger forgotten (the vehicle left), the pending output and toggles too

    // The output: what is held now, and what happened since the last take() (then cleared).
    TouchOutput take();
    const TouchOutput& peek() const { return out_; }

    int fingers() const;
    uint32_t held_zones() const;  // bit i: a finger is on zone i of the layout it went down on (for drawing)
    int rail_notch() const;       // the notch a finger holds on the rail, -1 none
    uint32_t latched() const { return latched_; }  // the toggle buttons on (VehicleButton bits)
    // The floating stick while held: its centre and the finger (window pixels).
    bool stick(float& cx, float& cy, float& x, float& y) const;

private:
    struct Finger {
        bool used = false;
        uint64_t id = 0;
        int zone = -1;  // index in the layout at the time it went down
        Zone z;         // (a copy: the layout may change while the finger is down)
        float ds_px = 1.0f;
        float x0 = 0, y0 = 0, x = 0, y = 0;
        uint64_t t0 = 0;
        bool drag = false;  // Viewport: it became a camera drag
        int notch = -1;     // ThrottleRail
        bool stylus = false;  // DsPassthrough: it is the stylus (the first such finger only)
    };
    Finger* find(uint64_t id);
    void update_held();
    int notch_at(const Finger& f, float y) const;

    TouchTuning tuning_;
    VehicleLayout layout_;
    std::array<Finger, kMaxFingers> fingers_{};
    TouchOutput out_;
    uint32_t latched_ = 0;
};

// What the game thread draws of the zones: the layout, and what the fingers hold on it.
struct VehicleDraw {
    VehicleLayout layout;
    uint32_t held_zones = 0;
    int rail_notch = -1;
    uint32_t latched = 0;              // the toggle buttons on
    bool stick = false;                // the floating stick is held...
    float stick_cx = 0, stick_cy = 0;  // ...its centre
    float stick_x = 0, stick_y = 0;    // ...and the finger
};

// The main thread's fingers to the game thread. The main thread publishes after its events each turn; the game thread
// takes once a frame (what happened since adds up meanwhile, so nothing is lost when the two run at different rates).
class VehicleTouchLink {
public:
    // Main thread: `out` (just taken from `z`), its taps' point already in DS pixels (`tap_ds_x/y`). `on`: the zones
    // are in use (off: the game thread gets nothing and draws nothing; what was pending is dropped).
    using TapDs = std::array<std::pair<int, int>, TouchOutput::kMaxTaps>;
    void publish(bool on, const TouchZones& z, const TouchOutput& out, const TapDs& tap_ds);
    // Game thread, once a frame: into the vehicle's raw input (stick, buttons, camera, throttle, a tap as fire at
    // its point). False when the zones are off.
    bool take(VehicleRaw& raw);
    // Game thread, to draw. False when the zones are off.
    bool drawn(VehicleDraw& d);
    bool on() const { return on_.load(); }

private:
    std::atomic<bool> on_{false};
    std::mutex mutex_;
    float stick_x_ = 0, stick_y_ = 0;
    uint32_t buttons_ = 0, pressed_ = 0;
    float cam_dx_ = 0, cam_dy_ = 0;
    int throttle_ = -1;
    std::deque<std::pair<int, int>> taps_;  // one delivered a frame, the rest kept
    VehicleDraw draw_;
};

// Draws the zones' controls (not the picture). `hud`: current and pending gear, queued switch and reverse cue,
// all shown on the controls. The painter is the caller's renderer: a plain box, a rounded box (border > 0: only
// its outline, that thick, inside the rectangle), and a label centred in its rectangle at `px`, shrunk only so
// it is no wider than 84% of it. Every rectangle handed to the painter lies in the control's own hit rectangle,
// and each control's outer rectangle is that hit rectangle exactly: the look can change, the touch never does.
struct VehiclePainter {
    std::function<void(const Rect&, uint32_t)> fill;
    std::function<void(const Rect&, float radius, uint32_t, float border)> round;
    std::function<void(const Rect&, float px, const std::string&, uint32_t)> label;
};
void draw_vehicle_layout(const VehicleDraw& d, const VehicleHud& hud, const VehiclePainter& paint);

}  // namespace ntr
