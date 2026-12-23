// Vehicle cannon aiming (engine/frontend/src/cannon_aim.cpp): stick deadzone and L/R stick selection, aim speed,
// widescreen clamping + edge_safe_touch, mouse absolute click vs right-drag camera, keyboard straight-ahead/offset,
// touch viewport tap, and clean device handoff.
#include <cmath>
#include <cstdio>

#include "cannon_aim.hpp"
#include "vehicle_input.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

using namespace ntr;

static bool near(float a, float b, float eps = 0.05f) { return std::fabs(a - b) <= eps; }

static void test_stick_and_deadzone() {
    CannonAim aim;
    CannonRaw r;
    r.active = true;
    r.ahead_x = 128, r.ahead_y = 80;
    r.origin_x = 128, r.origin_y = 120;
    r.lx = 0.10f, r.ly = -0.10f;  // inside radial deadzone
    CannonOut o = aim.step(r);
    CHECK(o.active && o.aim_valid && o.source == CannonSource::None);
    CHECK(near(o.x, 128) && near(o.y, 80) && !o.shown);

    // Default show_idle exposes reticle even before first input (gamepad connected).
    r.show_idle = true;
    o = aim.step(r);
    CHECK(o.shown);

    // L-stick steers when use_right_stick == false; R-stick is ignored.
    r.rx = 1.0f, r.ry = 1.0f;
    r.lx = 1.0f, r.ly = 0.0f;
    r.aim_speed = 2;  // 4.0 px/frame
    o = aim.step(r);
    CHECK(o.source == CannonSource::Stick);
    CHECK(near(o.x, 132.0f) && near(o.y, 80.0f));

    // Aim speed scaling: step 4 = 7.0 px/frame.
    r.aim_speed = 4;
    o = aim.step(r);
    CHECK(near(o.x, 139.0f) && near(o.y, 80.0f));

    // Free sailing mode: use_right_stick == true uses R-stick and ignores L-stick.
    r.use_right_stick = true;
    r.lx = -1.0f, r.ly = -1.0f;
    r.rx = 0.0f, r.ry = 1.0f;
    r.aim_speed = 0;  // 2.0 px/frame
    o = aim.step(r);
    CHECK(near(o.x, 139.0f) && near(o.y, 82.0f));

    // Fire after stick release keeps aimed position.
    r.rx = r.ry = 0.0f;
    r.fire_held = true;
    o = aim.step(r);
    CHECK(o.fire_pressed && o.fire_held && near(o.x, 139.0f) && near(o.y, 82.0f));
    o = aim.step(r);
    CHECK(!o.fire_pressed && o.fire_held);
}

static void test_widescreen_and_edge_safe() {
    CannonAim aim;
    CannonRaw r;
    r.active = true;
    r.wide_extra = 48;
    r.origin_x = 128, r.origin_y = 120;
    r.lx = -1.0f, r.ly = -1.0f;
    r.aim_speed = 4;
    CannonOut o;
    for (int i = 0; i < 60; i++) o = aim.step(r);
    CHECK(near(o.x, -48.0f) && near(o.y, 0.0f));
    // tap_x / tap_y must stay strictly inside the DS safe box so edge shots never pan the camera.
    CHECK(o.tap_x >= kSafeEdge && o.tap_x <= 255 - kSafeEdge);
    CHECK(o.tap_y >= kSafeTop && o.tap_y <= 191);
    CHECK(o.tap_x == kSafeEdge || o.tap_y == kSafeTop);

    // Right edge clamp.
    r.lx = 1.0f, r.ly = 0.0f;
    for (int i = 0; i < 80; i++) o = aim.step(r);
    CHECK(near(o.x, 303.0f));
    CHECK(o.tap_x == 255 - kSafeEdge);
}

static void test_mouse_and_right_drag() {
    CannonAim aim;
    CannonRaw r;
    r.active = true;
    r.mouse_valid = true;
    r.mouse_x = 64.0f, r.mouse_y = 72.0f;
    CannonOut o = aim.step(r);
    CHECK(o.source == CannonSource::Mouse && o.shown);
    CHECK(near(o.x, 64.0f) && near(o.y, 72.0f) && !o.fire_pressed);

    // Left-click fires immediately without dragging.
    r.mouse_left = true;
    r.mouse_x = 200.0f, r.mouse_y = 50.0f;
    o = aim.step(r);
    CHECK(o.fire_pressed && o.fire_held && o.aim_valid);
    CHECK(o.tap_x == 200 && o.tap_y == 50);

    // Holding left button doesn't re-trigger fire_pressed.
    o = aim.step(r);
    CHECK(!o.fire_pressed && o.fire_held);

    // Right-drag turns the camera, does not snap reticle, and does not fire even if left is pressed.
    r.mouse_left = false;
    o = aim.step(r);
    r.mouse_right = true;
    r.mouse_left = true;
    r.mouse_dx = 12.0f, r.mouse_dy = -4.0f;
    r.mouse_x = 20.0f, r.mouse_y = 20.0f;
    o = aim.step(r);
    CHECK(o.mouse_right_drag && near(o.look_dx, 12.0f) && near(o.look_dy, -4.0f));
    CHECK(!o.fire_pressed && near(o.x, 200.0f) && near(o.y, 50.0f));

    // Releasing right button after drag doesn't cause a spurious mouse-move jump.
    r.mouse_right = false;
    r.mouse_left = false;
    r.mouse_dx = r.mouse_dy = 0.0f;
    o = aim.step(r);
    CHECK(!o.mouse_right_drag && near(o.x, 200.0f) && near(o.y, 50.0f));
}

static void test_handoff_keyboard_and_touch() {
    CannonAim aim;
    CannonRaw r;
    r.active = true;
    r.ahead_x = 128, r.ahead_y = 80;

    // Keyboard Fire before any aim shoots straight ahead.
    r.fire_held = true;
    CannonOut o = aim.step(r);
    CHECK(o.fire_pressed && o.tap_x == 128 && o.tap_y == 80 && o.source == CannonSource::None);
    r.fire_held = false;

    // Keyboard aim offset moves reticle.
    r.kb_dx = -1.0f, r.kb_dy = 0.0f;
    r.aim_speed = 2;  // 4 px/frame
    o = aim.step(r);
    CHECK(o.source == CannonSource::Keyboard && o.shown && near(o.x, 124.0f));
    r.kb_dx = 0.0f;

    // Stationary mouse hovering over screen does NOT steal reticle from keyboard/stick.
    r.mouse_valid = true;
    r.mouse_x = 20.0f, r.mouse_y = 20.0f;
    o = aim.step(r);
    CHECK(o.source == CannonSource::Keyboard && near(o.x, 124.0f));

    // Actually moving the mouse hands aiming over to Mouse.
    r.mouse_x = 25.0f, r.mouse_y = 22.0f;
    o = aim.step(r);
    CHECK(o.source == CannonSource::Mouse && near(o.x, 25.0f) && near(o.y, 22.0f));

    // Moving the stick takes aiming back, and stationary mouse leaves it alone.
    r.lx = 1.0f;
    o = aim.step(r);
    CHECK(o.source == CannonSource::Stick && near(o.x, 29.0f));
    r.lx = 0.0f;
    o = aim.step(r);
    CHECK(o.source == CannonSource::Stick && near(o.x, 29.0f));

    // Touch viewport tap sets aim and fires.
    r.touch_tap = true;
    r.touch_x = 180.0f, r.touch_y = 100.0f;
    o = aim.step(r);
    CHECK(o.source == CannonSource::Touch && o.fire_pressed && o.tap_x == 180 && o.tap_y == 100);

    // Leaving vehicle resets everything.
    r.active = false;
    o = aim.step(r);
    CHECK(!o.active && !o.shown && !aim.active() && aim.source() == CannonSource::None);
}

// Fire held (the button, the key, the mouse): a shot every kRepeat frames, from any of them alike; let go: none.
static void test_repeat() {
    for (const bool mouse : {false, true}) {
        CannonAim aim;
        CannonRaw r;
        r.active = true;
        if (mouse) r.mouse_valid = r.mouse_left = true, r.mouse_x = 90, r.mouse_y = 60;
        else r.fire_held = true;
        int shots = 0;
        for (int i = 0; i < 2 * CannonAim::kRepeat + 1; i++) shots += aim.step(r).fire_pressed;
        CHECK(shots == 3);
        r.fire_held = r.mouse_left = false;
        for (int i = 0; i < 2 * CannonAim::kRepeat; i++) CHECK(!aim.step(r).fire_pressed);
    }
}

// The glue both games use: the shot put back in the vehicle's input, HUD clusters moved out for widescreen, touch taps.
static void test_frame() {
    const HudMove moved{216, 64, 256, 160, 20};  // (a lever moved out 20 pixels: drawn at 236..275)
    {
        CannonAim aim;
        CannonRaw r;
        r.active = true, r.wide_extra = 26, r.mouse_valid = r.mouse_left = true, r.mouse_x = 270, r.mouse_y = 100;
        VehicleRaw v;
        cannon_frame(aim, r, v, &moved, 1);
        CHECK(v.aim_valid && (v.buttons & kVbFire) && (v.touch_pressed & kVbFire));
        CHECK(near(v.aim_x, 250) && near(v.aim_y, 100));  // (on the cluster: its own place, not the edge-safe one)
        v = {};
        cannon_frame(aim, r, v, &moved, 1);  // (still held: no new shot yet)
        CHECK((v.buttons & kVbFire) && !(v.touch_pressed & kVbFire));
    }
    {  // a finger's tap is a DS pixel already: not taken off the cluster a second time
        CannonAim aim;
        CannonRaw r;
        r.active = true, r.wide_extra = 26, r.origin_x = 128, r.origin_y = 100;
        VehicleRaw v;
        v.touch_buttons = v.touch_pressed = kVbFire;
        v.aim_valid = true, v.aim_x = 237, v.aim_y = 100;
        cannon_frame(aim, r, v, &moved, 1);
        CHECK(near(v.aim_x, 237) && near(v.aim_y, 100));
    }
    {  // no cannon now: the input is left as it was
        CannonAim aim;
        VehicleRaw v;
        v.buttons = kVbFire;
        CHECK(!cannon_frame(aim, CannonRaw{}, v, nullptr, 0).active && !v.aim_valid && !v.touch_pressed);
    }
    {  // the stick and Fire from the vehicle's input
        CannonAim aim;
        CannonRaw r;
        r.active = true;
        VehicleRaw v;
        v.lx = 1.0f;
        for (int i = 0; i < 10; i++) cannon_frame(aim, r, v, nullptr, 0);
        v.lx = 0, v.buttons = kVbFire;
        cannon_frame(aim, r, v, nullptr, 0);
        CHECK(v.aim_valid && near(v.aim_x, 168) && near(v.aim_y, 80));
    }
}

// Whose the mouse's press is: decided where it begins, kept until let go.
static void test_mouse_owner() {
    CannonMouse m;
    m.update(false, true, true, false);
    CHECK(!m.fires() && m.aims());
    m.update(true, true, true, false);  // pressed on the view: a shot
    CHECK(m.fires() && m.aims());
    m.update(true, false, true, false);  // the chart opened under it: still not the stylus
    CHECK(m.fires() && !m.aims());
    m.update(false, false, true, false);
    m.update(true, false, true, false);  // a line drawn on the chart
    m.update(true, true, true, false);   // the chart closed meanwhile: not a shot, and the crosshair stays
    CHECK(!m.fires() && !m.aims());
    m.update(false, true, true, false);
    m.update(true, true, true, true);    // the lever: dragged as with the stylus, off it too
    m.update(true, true, true, false);
    CHECK(!m.fires() && !m.aims());
    m.update(false, true, true, true);   // over a control: the crosshair is left where it was
    CHECK(!m.aims());
    m.update(true, true, false, false);  // off the touch screen
    CHECK(!m.fires() && !m.aims());
}

int main() {
    test_repeat();
    test_frame();
    test_mouse_owner();
    test_stick_and_deadzone();
    test_widescreen_and_edge_safe();
    test_mouse_and_right_drag();
    test_handoff_keyboard_and_touch();
    if (failures) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::puts("cannon_aim: ok");
    return 0;
}
