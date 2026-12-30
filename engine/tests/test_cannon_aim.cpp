// Vehicle cannon aiming (engine/frontend/src/cannon_aim.cpp): stick deadzone and L/R stick selection, aim speed,
// widescreen clamping + edge_safe_touch, mouse absolute click vs right-drag camera, keyboard straight-ahead/offset,
// touch viewport tap, and clean device handoff.
#include <cmath>
#include <cstdio>
#include <utility>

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
    const auto lever = [](int x, int y) { return x <= 255 && (y >= 168 || (x >= 214 && y >= 64 && y < 138)); };  // (the ship's controls)
    {  // widescreen, the mouse beside the lever's place: a shot that way, not a press of it
        CannonAim aim;
        CannonRaw r;
        r.active = true, r.wide_extra = 26, r.mouse_valid = r.mouse_left = true, r.mouse_x = 270, r.mouse_y = 100;
        VehicleRaw v;
        cannon_frame(aim, r, v, lever);
        CHECK(v.aim_valid && (v.buttons & kVbFire) && (v.touch_pressed & kVbFire));
        CHECK(near(v.aim_x, 213) && v.aim_y >= 100 && v.aim_y <= 120 && !lever(int(v.aim_x), int(v.aim_y)));
        v = {};
        cannon_frame(aim, r, v, lever);  // (still held: no new shot yet)
        CHECK((v.buttons & kVbFire) && !(v.touch_pressed & kVbFire));
    }
    {  // a finger's tap on a control is the control's; beside one it is a shot
        CannonAim aim;
        CannonRaw r;
        r.active = true, r.wide_extra = 26, r.origin_x = 128, r.origin_y = 100;
        VehicleRaw v;
        v.touch_buttons = v.touch_pressed = kVbFire;
        v.aim_valid = true, v.aim_x = 237, v.aim_y = 100;
        cannon_frame(aim, r, v, lever);
        CHECK(near(v.aim_x, 237) && near(v.aim_y, 100));
        v = {};
        v.touch_buttons = v.touch_pressed = kVbFire;
        v.aim_valid = true, v.aim_x = 275, v.aim_y = 100;  // (the wide picture's margin)
        cannon_frame(aim, r, v, lever);
        CHECK(near(v.aim_x, 213) && near(v.aim_y, 100));
    }
    {  // no cannon now: the input is left as it was
        CannonAim aim;
        VehicleRaw v;
        v.buttons = kVbFire;
        CHECK(!cannon_frame(aim, CannonRaw{}, v).active && !v.aim_valid && !v.touch_pressed);
    }
    {  // the stick and Fire from the vehicle's input
        CannonAim aim;
        CannonRaw r;
        r.active = true;
        VehicleRaw v;
        v.lx = 1.0f;
        for (int i = 0; i < 10; i++) cannon_frame(aim, r, v);
        v.lx = 0, v.buttons = kVbFire;
        cannon_frame(aim, r, v);
        CHECK(v.aim_valid && near(v.aim_x, 168) && near(v.aim_y, 80));
    }
}

// A shot taken off the game's controls: along the line to the cannon.
static void test_clear_of() {
    const auto at = [](const CannonControls& c, float ox, float oy, int x, int y) {
        shot_clear_of(ox, oy, c, x, y);
        return std::pair<int, int>{x, y};
    };
    using P = std::pair<int, int>;
    const auto box = [](int x, int y) { return x >= 200 && y >= 60 && y < 140; };
    CHECK(at(box, 128, 100, 150, 100) == P(150, 100) && at({}, 128, 100, 239, 100) == P(239, 100));  // (clear already)
    CHECK(at(box, 128, 100, 239, 100) == P(199, 100));  // level with the cannon: straight back
    CHECK(at(box, 100, 180, 220, 60) == P(199, 81));    // at an angle: the same direction
    CHECK(at(box, 230, 100, 239, 65) == P(239, 59));    // the cannon behind the control: the nearest clear place
    CHECK(at([](int, int) { return true; }, 128, 100, 239, 100) == P(239, 100));  // (no place at all: left alone)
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
    m.update(true, true, true, false);   // the chart closed meanwhile: not a shot, but the crosshair is the mouse's
    CHECK(!m.fires() && m.aims());
    m.update(false, true, true, false);
    m.update(true, true, true, true);    // the lever: dragged as with the stylus, off it too
    m.update(true, true, true, false);
    CHECK(!m.fires() && m.aims());
    m.update(false, true, true, true);   // over a control: the crosshair is there too
    CHECK(!m.fires() && m.aims());
    m.update(true, true, false, false);  // off the touch screen
    CHECK(!m.fires() && !m.aims());
    m.update(false, true, true, true);  // the big map open: the click that closes it, held on, is no shot; the next one is
    m.update(true, true, true, true);
    m.update(true, true, true, false);
    CHECK(!m.fires());
    m.update(false, true, true, false);
    m.update(true, true, true, false);
    CHECK(m.fires());
}

// The crosshair goes with the mouse over a control and off it, with no stop and no jump; a click there is no shot, Fire is.
static void test_mouse_over_control() {
    const auto lever = [](int x, int y) { return x >= 214 && x <= 255 && y >= 64 && y < 138; };
    CannonMouse m;
    CannonAim aim;
    CannonRaw r;
    r.active = true, r.wide_extra = 43;
    const auto frame = [&](float x, bool left, VehicleRaw& v) {
        m.update(left, true, true, lever(int(x), 100));
        r.mouse_valid = m.aims(), r.mouse_left = m.fires(), r.mouse_x = x, r.mouse_y = 100;
        return cannon_frame(aim, r, v, lever);
    };
    for (float x = 150; x < 290; x += 5) {
        VehicleRaw v;
        const CannonOut o = frame(x, false, v);
        CHECK(o.shown && near(o.x, x) && !o.fire_pressed);
    }
    VehicleRaw v;
    frame(237, false, v);
    CHECK(near(frame(237, true, v).x, 237) && !v.touch_pressed && !v.aim_valid);  // (the stylus's press)
    CHECK(near(frame(180, true, v).x, 180) && !v.touch_pressed);                  // (dragged off it)
    frame(237, false, v);
    v.buttons = kVbFire;
    const CannonOut o = frame(237, false, v);  // Fire there: a shot, beside the lever
    CHECK(o.fire_pressed && v.aim_valid && !lever(int(v.aim_x), int(v.aim_y)));
}

// From one device to another in the middle of aiming: the crosshair stays shown; it goes on from where it was for the stick
// and the keys, and to the pointer for the mouse, once that moves.
static void test_change_device() {
    for (const bool pad : {false, true}) {
        CannonAim aim;
        CannonRaw r;
        r.active = true, r.wide_extra = 43, r.show_idle = pad, r.mouse_valid = true, r.mouse_x = 60, r.mouse_y = 50;
        CannonOut o = aim.step(r);
        CHECK(o.shown && near(o.x, 60) && near(o.y, 50));
        for (int turn = 0; turn < 6; turn++) {
            const bool keys = turn & 1;
            float lx = o.x, ly = o.y;
            for (int i = 0; i < 12; i++) {
                (keys ? r.kb_dx : r.lx) = 1.0f;
                o = aim.step(r);
                CHECK(o.shown && o.x - lx > 0 && o.x - lx < 9 && near(o.y, ly));  // (no jump: a step at a time)
                lx = o.x, ly = o.y;
            }
            r.kb_dx = r.lx = 0;
            r.fire_held = true, o = aim.step(r), r.fire_held = false;  // a shot there; the resting mouse does not take it back
            CHECK(o.shown && o.fire_pressed && near(o.x, lx));
            o = aim.step(r);
            CHECK(o.shown && near(o.x, lx) && near(o.y, ly));
            r.mouse_x += 3, o = aim.step(r);
            CHECK(o.shown && near(o.x, r.mouse_x) && near(o.y, r.mouse_y));
        }
    }
}

// A mouse moved very slowly, less than kMouseMoveEps a frame, is followed all the same; one at rest takes nothing back.
static void test_slow_mouse() {
    CannonAim aim;
    CannonRaw r;
    r.active = true, r.mouse_valid = true, r.mouse_x = 100, r.mouse_y = 80;
    aim.step(r);
    for (int i = 0; i < 600; i++) {
        r.mouse_x += 0.1f;
        CHECK(std::fabs(aim.step(r).x - r.mouse_x) <= CannonAim::kMouseMoveEps + 0.01f);
    }
    r.lx = 1, aim.step(r), r.lx = 0;
    const float x = aim.step(r).x;
    for (int i = 0; i < 60; i++) {
        r.mouse_x += i & 1 ? 0.1f : -0.1f;  // (a sensor's tremble)
        CHECK(near(aim.step(r).x, x));
    }
}

static void test_assist() {
    CannonRaw r;
    r.active = true, r.aim_speed = 2;  // (4 px a frame)
    r.ahead_x = 100, r.ahead_y = 80;
    std::vector<CannonTarget> t{{7, 130, 80, 131, 88}};
    CannonAim off, on;
    CannonRaw plain = r;
    plain.lx = 1;
    CHECK(near(off.step(plain).x, 104) && !off.step(plain).on_target);
    r.targets = &t;
    r.lx = 1;
    CannonOut o;
    int frames = 0;
    for (; frames < 40 && !o.on_target; frames++) o = on.step(r);
    CHECK(o.on_target && o.x >= 112 && o.x <= 118);  // (the target's edge)
    const float before = o.x;
    CHECK(near(on.step(r).x, before + 2));  // slower over it
    r.lx = 0;
    for (int i = 0; i < 30; i++) o = on.step(r);
    CHECK(std::fabs(o.x - 130) < 0.5f && std::fabs(o.y - 80) < 0.5f);  // let go: settled on it
    CHECK(o.tap_x == 131 && o.tap_y == 88);                            // and the shot goes to its own spot
    t[0].x = 140, t[0].tap_x = 141;
    for (int i = 0; i < 30; i++) o = on.step(r);
    CHECK(std::fabs(o.x - 140) < 0.5f && o.tap_x == 141);  // goes along with it
    t.push_back({9, 146, 80, 146, 88});
    CHECK(on.step(r).tap_x == 141);  // (another beside it: not taken over)
    r.lx = 1;
    for (int i = 0; i < 40; i++) o = on.step(r);
    CHECK(!o.on_target && o.x > 164);  // and the stick leaves it
    r.lx = 0, r.mouse_valid = true, r.mouse_x = 141, r.mouse_y = 80;
    on.step(r);
    r.mouse_x = 143;
    o = on.step(r);
    CHECK(!o.on_target && near(o.x, 143));  // (the mouse is never helped)
}

int main() {
    test_assist();
    test_slow_mouse();
    test_change_device();
    test_mouse_over_control();
    test_repeat();
    test_frame();
    test_clear_of();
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
