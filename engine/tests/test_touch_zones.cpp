// TouchZones (frontend/src/touch_zones.hpp): every finger owned by the zone it went down on, the view's tap or drag,
// the throttle rail, the layout both hit and drawn.
#include <cmath>
#include <cstdio>
#include <vector>

#include "touch_zones.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

namespace {

using namespace ntr;

bool near(float a, float b, float eps = 1e-3f) { return std::fabs(a - b) <= eps; }

// A landscape phone: 2400 x 1080, the touch screen alone, 4:3 in the middle (1440 x 1080: 5.625 px a DS pixel).
constexpr float kWinW = 2400, kWinH = 1080;
const Rect kTouch{480, 0, 1440, 1080};

VehicleLayout train() { return vehicle_layout(VehicleMode::Train, kWinW, kWinH, kTouch, {}); }

float cx(const Rect& r) { return r.x + r.w / 2; }
float cy(const Rect& r) { return r.y + r.h / 2; }

void test_layout_train() {
    const VehicleLayout l = train();
    CHECK(near(l.ds_px, 1080.0f / 192.0f));
    const int rail = l.find(ZoneKind::ThrottleRail), whistle = l.find(ZoneKind::Button, kVbWhistle);
    const int sl = l.find(ZoneKind::Button, kVbSwitchLeft), sr = l.find(ZoneKind::Button, kVbSwitchRight);
    const int view = l.find(ZoneKind::DsPassthrough);
    CHECK(rail >= 0 && whistle >= 0 && sl >= 0 && sr >= 0 && view >= 0);
    CHECK(l.find(ZoneKind::Viewport) < 0);  // the picture is the stylus, never a tap/camera viewport
    CHECK(l.find(ZoneKind::Button, kVbMap) >= 0 && l.find(ZoneKind::Button, kVbMenu) >= 0 &&
          l.find(ZoneKind::Button, kVbBoost) >= 0);
    const Rect& r = l.zones[size_t(rail)].rect;
    CHECK(r.x > kWinW / 2 && r.w >= 200);  // (on the right by default, a wide rail)
    CHECK(l.zones[size_t(whistle)].rect.x < kWinW / 2);
    // The drawn controls come first: a finger on the rail over the picture is the rail's, not the view's.
    CHECK(l.hit(cx(r), cy(r)) == rail);
    CHECK(l.hit(kWinW / 2, kWinH / 2) == view);
    CHECK(l.hit(kWinW / 2, kWinH + 5) == -1);
    // No two drawn controls overlap.
    for (int i = 0; i < l.count; i++)
        for (int j = i + 1; j < l.count; j++) {
            const Rect &a = l.zones[size_t(i)].rect, &b = l.zones[size_t(j)].rect;
            if (l.zones[size_t(i)].kind == ZoneKind::DsPassthrough || l.zones[size_t(j)].kind == ZoneKind::DsPassthrough) continue;
            CHECK(!(a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h));
        }
}


void test_layout_options() {
    VehicleOverlay o;
    o.throttle_left = true;
    o.scale = 1.2f;
    const VehicleLayout l = vehicle_layout(VehicleMode::Train, kWinW, kWinH, kTouch, o);
    const Rect& r = l.zones[size_t(l.find(ZoneKind::ThrottleRail))].rect;
    CHECK(r.x < kWinW / 2);
    CHECK(l.zones[size_t(l.find(ZoneKind::Button, kVbWhistle))].rect.x > kWinW / 2);
    CHECK(l.find(ZoneKind::DsPassthrough) >= 0);
    o.classic_stylus = true;
    const VehicleLayout c = vehicle_layout(VehicleMode::Train, kWinW, kWinH, kTouch, o);
    CHECK(c.count == 1 && c.zones[0].kind == ZoneKind::DsPassthrough);  // pure stylus stays reachable
    const VehicleLayout m = vehicle_layout(VehicleMode::Map, kWinW, kWinH, kTouch, {});
    CHECK(m.count == 1 && m.zones[0].kind == ZoneKind::DsPassthrough);
    CHECK(vehicle_layout(VehicleMode::None, kWinW, kWinH, kTouch, {}).count == 0);
    const Rect upright_touch{0, 400, 1080, 810};
    const VehicleLayout u = vehicle_layout(VehicleMode::Train, 1080, 2400, upright_touch, {});
    CHECK(u.zones[size_t(u.find(ZoneKind::ThrottleRail))].rect.y >= upright_touch.y + upright_touch.h);
    // Layout matrix: landscape Both anchors to the bottom picture, never the seam; portrait Both fits under;
    // Top/peek (no picture) still has every control; widescreen keeps controls on screen.
    const Rect both{660, 540, 1080, 540};
    const VehicleLayout b = vehicle_layout(VehicleMode::Train, kWinW, kWinH, both, {});
    CHECK(b.zones[size_t(b.find(ZoneKind::ThrottleRail))].rect.y >= both.y - 1);
    const Rect pboth{0, 500, 1080, 810};
    const VehicleLayout pb = vehicle_layout(VehicleMode::Train, 1080, 2340, pboth, {});
    CHECK(pb.zones[size_t(pb.find(ZoneKind::ThrottleRail))].rect.y >= pboth.y + pboth.h - 1);
    const VehicleLayout top = vehicle_layout(VehicleMode::Train, kWinW, kWinH, Rect{}, {});
    CHECK(top.find(ZoneKind::ThrottleRail) >= 0 && top.find(ZoneKind::Button, kVbWhistle) >= 0 &&
          top.find(ZoneKind::Button, kVbBoost) >= 0 && top.find(ZoneKind::DsPassthrough) < 0);
    for (const Rect& pic : {Rect{0, 0, 2400, 1080}, Rect{480, 0, 1440, 1080}, both}) {
        const VehicleLayout w = vehicle_layout(VehicleMode::Train, kWinW, kWinH, pic, {});
        for (int i = 0; i < w.count; i++) {
            const Rect& z = w.zones[size_t(i)].rect;
            CHECK(z.x >= 0 && z.y >= 0 && z.x + z.w <= kWinW + 1 && z.y + z.h <= kWinH + 1);
        }
    }
}

void test_rail() {
    TouchZones z;
    const VehicleLayout l = train();
    z.set_layout(l);
    const Rect& r = l.zones[size_t(l.find(ZoneKind::ThrottleRail))].rect;
    const float cell = r.h / 4;
    z.down(1, cx(r), r.y + r.h - cell * 0.5f, 0);  // the bottom notch: reverse
    TouchOutput o = z.take();
    CHECK(o.throttle == 0);
    CHECK(z.rail_notch() == 0);
    z.move(1, cx(r), r.y + r.h - cell * 0.6f, 10);  // (the same notch: nothing new)
    CHECK(z.take().throttle == -1);
    z.move(1, cx(r), r.y + cell * 0.5f, 20);  // up to Fast
    CHECK(z.take().throttle == 3);
    z.move(1, cx(r), r.y - 300, 30);  // past the top: still Fast, the finger still the rail's
    CHECK(z.take().throttle == -1);
    CHECK(z.rail_notch() == 3);
    z.up(1, cx(r), r.y - 300, 40);
    CHECK(z.rail_notch() == -1);
    CHECK(z.fingers() == 0);
}

constexpr float kDs = 1080.0f / 192.0f;  // window pixels a DS pixel

VehicleLayout viewport_only() {
    VehicleLayout l;
    Zone z; z.kind = ZoneKind::Viewport; z.rect = kTouch; l.add(z); l.ds_px = kDs; return l;
}
void test_view_tap() {
    TouchZones z;
    z.set_layout(viewport_only());
    // A tap: still, short.
    z.down(5, 1000, 500, 1000);
    z.move(5, 1000 + 3 * kDs, 500, 1050);  // (3 DS pixels: still a tap)
    z.up(5, 1000 + 3 * kDs, 500, 1100);
    TouchOutput o = z.take();
    CHECK(o.taps == 1);
    CHECK(near(o.tap_x, 1000) && near(o.tap_y, 500));  // (where it went down)
    CHECK(o.cam_dx == 0 && o.cam_dy == 0);
    CHECK(z.take().taps == 0);  // (taken)
    // Too long: neither a tap nor a drag (held still).
    z.down(6, 1000, 500, 2000);
    z.up(6, 1000, 500, 2000 + 181);
    o = z.take();
    CHECK(o.taps == 0 && o.cam_dx == 0);
    // At exactly the limit: a tap.
    z.down(7, 1000, 500, 3000);
    z.up(7, 1000, 500, 3180);
    CHECK(z.take().taps == 1);
    // Cancelled: no tap.
    z.down(8, 1000, 500, 4000);
    z.cancel(8);
    CHECK(z.take().taps == 0);
    CHECK(z.fingers() == 0);
}

void test_view_drag() {
    TouchZones z;
    z.set_layout(viewport_only());
    z.down(1, 1000, 500, 0);
    z.move(1, 1000 + 5 * kDs, 500, 16);  // under 12 DS pixels, early: not yet anything
    TouchOutput o = z.take();
    CHECK(o.cam_dx == 0);
    z.move(1, 1000 + 15 * kDs, 500 - 2 * kDs, 32);  // past 12: a drag, counted from where it went down
    o = z.take();
    CHECK(near(o.cam_dx, 15, 0.01f) && near(o.cam_dy, -2, 0.01f));
    z.move(1, 1000 + 25 * kDs, 500 - 2 * kDs, 48);
    CHECK(near(z.take().cam_dx, 10, 0.01f));
    z.up(1, 1000 + 25 * kDs, 500 - 2 * kDs, 60);  // (quick, but it was a drag: no tap)
    CHECK(z.take().taps == 0);
    // Slow: still under 12 DS pixels but past 180 ms, a drag (a slow look around).
    z.down(2, 1000, 500, 1000);
    z.move(2, 1000 + 4 * kDs, 500, 1200);
    o = z.take();
    CHECK(near(o.cam_dx, 4, 0.01f));
    z.up(2, 1000 + 4 * kDs, 500, 1210);
    CHECK(z.take().taps == 0);
}

void test_many_fingers() {
    // The done-when case: a thumb on the rail, a finger holding the whistle, another tapping the view, all at once.
    TouchZones z;
    const VehicleLayout l = train();
    z.set_layout(l);
    const int whistle = l.find(ZoneKind::Button, kVbWhistle), rail = l.find(ZoneKind::ThrottleRail);
    const Rect& wr = l.zones[size_t(whistle)].rect;
    const Rect& rr = l.zones[size_t(rail)].rect;
    z.down(100, cx(rr), rr.y + rr.h * 0.6f, 0);  // stop (notch 1)
    z.down(200, cx(wr), cy(wr), 5);
    CHECK(z.fingers() == 2);
    TouchOutput o = z.take();
    CHECK(o.throttle == 1);
    CHECK(o.buttons == kVbWhistle);
    CHECK(z.held_zones() == ((1u << whistle) | (1u << rail)));
    z.down(300, 1200, 400, 10);  // the picture: the stylus at once, held as long as the finger
    o = z.take();
    CHECK(o.stylus && near(o.stylus_x, 1200));
    z.up(300, 1200, 400, 60);
    z.move(100, cx(rr), rr.y + rr.h * 0.1f, 70);  // fast
    o = z.take();
    CHECK(o.taps == 0 && !o.stylus);
    CHECK(o.throttle == 3);
    CHECK(o.buttons == kVbWhistle);  // (still held through all of it)
    // The whistle's finger slides off onto the view: still the whistle's.
    z.move(200, 1200, 600, 400);
    o = z.take();
    CHECK(o.buttons == kVbWhistle);
    CHECK(o.cam_dx == 0 && o.taps == 0);
    z.up(200, 1200, 600, 500);
    CHECK(z.take().buttons == 0);
    CHECK(z.rail_notch() == 3);
    // A finger the zones don't track (down on nothing) changes nothing.
    z.down(400, 10, kWinH - 2, 600);
    CHECK(z.fingers() == 1);
    z.move(400, 1200, 500, 610);
    z.up(400, 1200, 500, 620);
    CHECK(z.take().taps == 0);
    // More than the table holds: refused, the others kept.
    for (uint64_t i = 0; i < 20; i++) z.down(1000 + i, 1000, 500, 700);
    CHECK(z.fingers() == TouchZones::kMaxFingers);
    CHECK(z.rail_notch() == 3);
    z.clear();
    CHECK(z.fingers() == 0);
    CHECK(z.take().throttle == -1);
}

void test_owner_fixed_across_layouts() {
    // The layout changes (the phone turned, the overlay resized) while a finger is down: it keeps its zone.
    TouchZones z;
    const VehicleLayout l = train();
    z.set_layout(l);
    const Rect& wr = l.zones[size_t(l.find(ZoneKind::Button, kVbWhistle))].rect;
    z.down(1, cx(wr), cy(wr), 0);
    VehicleOverlay o;
    o.throttle_left = true;  // (the whistle moves to the other side)
    z.set_layout(vehicle_layout(VehicleMode::Train, kWinW, kWinH, kTouch, o));
    z.move(1, cx(wr) + 2, cy(wr), 10);
    CHECK(z.take().buttons == kVbWhistle);
    // ...and a new finger takes the new layout's zone at that point.
    z.down(2, wr.x + 20, cy(wr), 20);
    const TouchOutput t = z.take();
    CHECK(t.throttle >= 0);  // (the rail is there now)
}

void test_stylus() {
    TouchZones z;
    z.set_layout(train());  // default: a slow, long, still or dragging picture touch is always the stylus
    z.down(1, 1000, 500, 0);
    TouchOutput t = z.take();
    CHECK(t.stylus && near(t.stylus_x, 1000) && near(t.stylus_y, 500));
    z.down(2, 1500, 300, 10);  // a second finger there: the stylus doesn't jump to it
    z.move(1, 1010, 510, 20);
    t = z.take();
    CHECK(t.stylus && near(t.stylus_x, 1010));
    CHECK(t.taps == 0 && t.cam_dx == 0);
    z.up(1, 1010, 510, 30);  // the stylus lifted: the other finger doesn't take over
    CHECK(!z.take().stylus);
    z.up(2, 1500, 300, 40);
    z.down(3, 900, 400, 50);
    CHECK(z.take().stylus);
}

// The ship: GO / STOP on the throttle's side, JUMP and the stylus toggle on the other, the view under them.
void test_layout_boat() {
    // The ship's controls are the game's own touch controls: at sea, as on the chart, the touch screen is the stylus,
    // nothing drawn (its controller and keys are the vehicle controls). Only the train has touch controls of its own.
    for (VehicleMode m : {VehicleMode::Boat, VehicleMode::Map}) {
        const VehicleLayout l = vehicle_layout(m, kWinW, kWinH, kTouch, {});
        CHECK(l.count == 1 && l.find(ZoneKind::DsPassthrough) == 0);
        CHECK(!vehicle_touch_controls(m));
    }
    CHECK(vehicle_touch_controls(VehicleMode::Train) && !vehicle_touch_controls(VehicleMode::None));
}

void test_stick() {
    TouchZones z;
    VehicleLayout l;  // (no game's layout has the floating stick now: one made for the test)
    Zone s;
    s.kind = ZoneKind::LeftControl;
    s.rect = {0, 0, kWinW * 0.4f, kWinH};
    l.add(s);
    l.ds_px = kDs;
    z.set_layout(l);
    CHECK(l.find(ZoneKind::LeftControl) >= 0);
    z.down(1, 200, 600, 0);
    z.move(1, 200 + 12 * kDs, 600, 10);  // half the travel right
    TouchOutput t = z.take();
    CHECK(near(t.stick_x, 0.5f, 0.01f) && near(t.stick_y, 0));
    z.move(1, 200, 600 + 100 * kDs, 20);  // far down: clamped to full
    t = z.take();
    CHECK(near(t.stick_x, 0) && near(t.stick_y, 1.0f));
    float sx, sy, fx, fy;
    CHECK(z.stick(sx, sy, fx, fy) && near(sx, 200) && near(sy, 600));
    z.up(1, 200, 600, 30);
    t = z.take();
    CHECK(t.stick_x == 0 && t.stick_y == 0);
    CHECK(!z.stick(sx, sy, fx, fy));
}


void test_toggle() {
    TouchZones z;
    VehicleLayout l;
    Zone t; t.kind = ZoneKind::Button; t.rect = {0, 0, 200, 100}; t.button = kVbMap; t.toggle = true; l.add(t);
    z.set_layout(l);
    z.down(1, 100, 50, 0);
    CHECK(z.latched() == kVbMap && z.take().buttons == 0);
    z.up(1, 100, 50, 50);
    z.down(2, 100, 50, 100); z.up(2, 100, 50, 150);
    CHECK(z.latched() == 0);
    z.clear(); CHECK(z.latched() == 0);
    z.down(3, 100, 50, 200); z.lift();  // (a menu opened over it: the toggle stays on)
    CHECK(z.latched() == kVbMap && z.fingers() == 0);
}


void test_link() {
    TouchZones z;
    const VehicleLayout l = train();
    z.set_layout(l);
    VehicleTouchLink link;
    VehicleRaw raw;
    CHECK(!link.take(raw));
    // A button down and up entirely between game frames: the edge still arrives.
    const Rect& lr = l.zones[size_t(l.find(ZoneKind::Button, kVbSwitchLeft))].rect;
    z.down(1, cx(lr), cy(lr), 0); z.up(1, cx(lr), cy(lr), 5);
    link.publish(true, z, z.take(), {});
    link.publish(true, z, z.take(), {});
    CHECK(link.take(raw) && (raw.touch_pressed & kVbSwitchLeft) && !(raw.touch_buttons & kVbSwitchLeft));
    // Rapid viewport taps queue in order, one edge a frame, never collapsed (no shipped layout uses one).
    TouchZones v; v.set_layout(viewport_only());
    v.down(1, 1000, 400, 0); v.up(1, 1000, 400, 20);
    v.down(2, 1300, 300, 30); v.up(2, 1300, 300, 50);
    VehicleTouchLink::TapDs ds{}; ds[0] = {90, 70}; ds[1] = {146, 53};
    link.publish(true, v, v.take(), ds);
    VehicleRaw a, b2, c;
    CHECK(link.take(a) && a.aim_x == 90 && (a.touch_pressed & kVbFire));
    CHECK(link.take(b2) && b2.aim_x == 146 && (b2.touch_pressed & kVbFire));
    CHECK(link.take(c) && !c.aim_valid);
    link.publish(false, v, {}, {});
    VehicleRaw raw3; CHECK(!link.take(raw3));
}

void test_draw() {
    // Drawn where it is hit: every box drawn for a control lies in that control's rectangle.
    const VehicleLayout l = train();
    VehicleDraw d;
    d.layout = l;
    d.held_zones = 1u << l.find(ZoneKind::Button, kVbWhistle);
    std::vector<Rect> boxes;
    int texts = 0;
    VehicleHud hud; hud.valid = true; hud.gear = 1; hud.target_gear = 2; hud.queued_switch = 1;
    draw_vehicle_layout(d, hud,
                        {[&](const Rect& r, uint32_t) { boxes.push_back(r); },
                         [&](const Rect& r, float, uint32_t, float) { boxes.push_back(r); },
                         [&](const Rect& r, float, const std::string&, uint32_t) { boxes.push_back(r), texts++; }});
    CHECK(!boxes.empty());
    CHECK(texts == 4 + 6);  // the rail's four notches, the six buttons
    for (const Rect& b : boxes) {
        bool inside = false;
        for (int i = 0; i < l.count; i++) {
            const Zone& zn = l.zones[size_t(i)];
            if (zn.kind == ZoneKind::DsPassthrough) continue;
            const Rect& r = zn.rect;
            if (b.x >= r.x - 1 && b.y >= r.y - 1 && b.x + b.w <= r.x + r.w + 1 && b.y + b.h <= r.y + r.h + 1) inside = true;
        }
        CHECK(inside);
    }
    // And drawn no smaller: each control's outer box is its hit rectangle exactly, however it is dressed.
    for (int i = 0; i < l.count; i++) {
        const Zone& zn = l.zones[size_t(i)];
        if (zn.kind == ZoneKind::DsPassthrough) continue;
        bool exact = false;
        for (const Rect& b : boxes)
            if (near(b.x, zn.rect.x) && near(b.y, zn.rect.y) && near(b.w, zn.rect.w) && near(b.h, zn.rect.h)) exact = true;
        CHECK(exact);
    }
}

void test_minimap_clear_of_controls() {
    const auto touches = [](const Rect& a, const Rect& b) {
        return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
    };
    const auto clear = [&](const Rect& r, const VehicleLayout& l) {
        for (int i = 0; i < l.count; i++) {
            const Zone& z = l.zones[size_t(i)];
            if (z.kind == ZoneKind::Viewport || z.kind == ZoneKind::DsPassthrough) continue;
            if (touches(r, z.rect)) return false;
        }
        return true;
    };
    // Single on a wide phone: the picture the whole window, the corner minimap left under the hearts
    // (single_screen.hpp: 0.34 of the height, the map's shape, at 0.185) -- over WHISTLE by default.
    const Rect picture{0, 0, 1920, 1080};
    const Rect mini{27, 200, 527, 367};
    for (const VehicleOverlay& o : {VehicleOverlay{}, [] { VehicleOverlay v; v.throttle_left = true; return v; }(),
                                    [] { VehicleOverlay v; v.scale = 2.0f; return v; }()}) {
        const VehicleLayout l = vehicle_layout(VehicleMode::Train, 1920, 1080, picture, o);
        CHECK(!clear(mini, l));  // (the bug: a drawn control under the corner minimap)
        const Rect r = minimap_clear_of_controls(mini, l, picture);
        CHECK(r.w > 0 && clear(r, l));
        CHECK(r.x >= picture.x && r.y >= picture.y && r.x + r.w <= picture.x + picture.w &&
              r.y + r.h <= picture.y + picture.h);
        CHECK(near(r.y, mini.y) && near(r.w / r.h, mini.w / mini.h, 0.01f));
    }
    // No drawn controls (the rail map: the stylus alone), and the controls under the picture (upright):
    // the minimap keeps its corner exactly.
    const Rect same = minimap_clear_of_controls(mini, vehicle_layout(VehicleMode::Map, 1920, 1080, picture, {}), picture);
    CHECK(near(same.x, mini.x) && near(same.y, mini.y) && near(same.w, mini.w) && near(same.h, mini.h));
    const Rect upright{0, 400, 1080, 810};
    const Rect umini{20, 550, 395, 275};
    const VehicleLayout u = vehicle_layout(VehicleMode::Train, 1080, 2400, upright, {});
    const Rect ur = minimap_clear_of_controls(umini, u, upright);
    CHECK(near(ur.x, umini.x) && near(ur.y, umini.y) && near(ur.w, umini.w));
    // A route map's finger: Map is the stylus straight away, a drag and all (no tap, no camera).
    TouchZones z;
    z.set_layout(vehicle_layout(VehicleMode::Map, 1920, 1080, picture, {}));
    z.down(1, 400, 500, 0);
    z.move(1, 900, 500, 300);
    const TouchOutput t = z.take();
    CHECK(t.stylus && near(t.stylus_x, 900) && t.taps == 0 && t.cam_dx == 0 && t.buttons == 0);
}


// A menu over the game (the adventure menu) opens under a finger, which lifts where the zones do not see it: no
// finger stays down, a later one is a new one, and the toggles are as they were.
void test_lift() {
    const Rect picture{0, 0, 1920, 1080};
    TouchZones z;
    z.set_layout(vehicle_layout(VehicleMode::Map, 1920, 1080, picture, {}));
    z.down(1, 1800, 1000, 0);
    CHECK(z.take().stylus);
    z.lift();
    CHECK(z.fingers() == 0);
    TouchOutput t = z.take();
    CHECK(!t.stylus && t.taps == 0 && t.buttons == 0);
    z.move(1, 1700, 900, 100);  // (the finger held on past the menu: not back until it goes down again)
    CHECK(!z.take().stylus);
    z.up(1, 1700, 900, 200);
    t = z.take();
    CHECK(!t.stylus && t.taps == 0);
    z.down(1, 400, 500, 300);
    CHECK(z.take().stylus);
}

}  // namespace

int main() {
    test_lift();
    test_layout_train();
    test_layout_options();
    test_rail();
    test_view_tap();
    test_view_drag();
    test_many_fingers();
    test_owner_fixed_across_layouts();
    test_stylus();
    test_layout_boat();
    test_stick();
    test_toggle();
    test_link();
    test_draw();
    test_minimap_clear_of_controls();
    if (failures) std::fprintf(stderr, "%d check(s) failed\n", failures);
    else std::printf("touch_zones: all passed\n");
    return failures ? 1 : 0;
}
