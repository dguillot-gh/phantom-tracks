// Direct control of a possessed Phantom (engine/remaster/src/phantom_control.cpp) against a made-up game: the gate and
// its pass-through, giving her up, riding, the orders, the drawn path, the mouse, the eyes and the Wrecker's roll.
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "phantom_control.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

using namespace ntr::remaster;
using K = PhantomTargetKind;
using S = PhantomState;

namespace {
// The camera looks straight down the z axis: a pixel is 1/16 unit, (128, 96) is the world's origin.
struct Fake : IPhantomControlAdapter {
    PhantomContext c;
    std::vector<PhantomTarget> things;
    std::string log;  // the orders, each once a frame
    int asked = 0, path_n = 0, drawn_n = 0;
    float dx = 0, dz = 0, tilt = 0;
    uint32_t last = 0;
    Vec3 path_end;

    Fake() {
        c.build_ok = c.on_foot = c.ui_free = c.zelda = c.possessing = true;
        c.form = PhantomForm::Normal, c.scene = 19, c.room = 4;
        c.her = {2, 0, 0}, c.link = {0, 0, 0}, c.link_dx = 0, c.link_dz = -1;
    }
    void add(uint32_t id, K k, float x, float z, bool projected = true) {
        things.push_back({id, k, {x, 0, z}, projected, 128 + x * 16, 96 + z * 16});
    }
    PhantomContext context() override { return asked++, c; }
    void targets(const PhantomContext&, std::vector<PhantomTarget>& out) override { out = things; }
    void ground_dir(float sx, float sy, float& x, float& z) override { x = sx, z = sy; }
    bool ground_at(float px, float py, Vec3& g) override { return g = {(px - 128) / 16, c.her.y, (py - 96) / 16}, true; }
    void steer(float x, float z, float t) override { log += "steer ", dx = x, dz = z, tilt = t; }
    void stop() override { log += "stop "; }
    void draw_path(const std::vector<Vec3>& p) override { log += "draw ", drawn_n = int(p.size()); }
    void follow_pen(Vec3& p, bool start) override { log += start ? "down " : "pen ", p.y = 1; }
    void walk_path(const std::vector<Vec3>& p) override { log += "walk ", path_n = int(p.size()), path_end = p.back(); }
    void act_on(const PhantomTarget& t) override { log += "act ", last = t.id; }
    void attack() override { log += "attack "; }
    void roll(bool on) override { log += on ? "roll " : "unroll "; }
    void shield(bool on) override { log += on ? "shield " : "unshield "; }
    void call() override { log += "call "; }
    void warp_to(const PhantomTarget& t) override { log += "warp ", last = t.id; }
    void hop_off(float, float) override { log += "hop "; }
    void focus(bool her) override {
        log += her ? "her " : "him ";
        if (!c.link_riding) c.view_on_her = her;  // (aboard the view stays Link's)
    }
    std::string take() { return std::exchange(log, std::string()); }
};

struct Rig {
    Fake g;
    PhantomControlController p;
    PhantomInput in;
    bool on = true;
    PhantomOutput out;
    PhantomOutput& step(int n = 1) {
        while (n--) out = p.step(g, in, on);
        return out;
    }
    void tap_swap() { in.swap = true, step(3), in.swap = false, step(); }
    void hers() { step(), tap_swap(), g.take(); }
};
bool passes(const PhantomOutput& o) {
    return !o.takes_stick && !o.takes_attack && !o.takes_eyes && !o.takes_dpad && !o.takes_camera && !o.has_marker;
}
void press_everything(PhantomInput& in) {
    in.lx = 1, in.ry = 1, in.shield = in.attack = in.action = in.eyes = in.call = in.stay = in.go = true;
    in.mouse = in.right_button = true, in.mx = 100, in.my = 60;
}

void gate() {
    PhantomContext c = Fake().c;
    CHECK(can_control_phantom_now(c));
    CHECK(!can_control_phantom_now(PhantomContext{}));  // nothing known: closed
    const auto closed = [&](auto&& change, PhantomGate want) {
        PhantomContext d = c;
        change(d);
        CHECK(phantom_gate(d) == want);
        CHECK(!can_control_phantom_now(d));
        // ...and every input reaches the game, tapping and holding the swap key too
        Rig r;
        r.g.c = d;
        press_everything(r.in);
        CHECK(passes(r.step(3)));
        r.in.swap = true;
        CHECK(passes(r.step(40)));
        r.in = {};
        CHECK(passes(r.step(2)));
        CHECK(r.out.state == S::Off && r.g.log.empty());
    };
    closed([](auto& d) { d.build_ok = false; }, PhantomGate::Build);  // Phantom Hourglass, another release
    closed([](auto& d) { d.on_foot = false; }, PhantomGate::Scene);   // the train, the flute
    closed([](auto& d) { d.ui_free = false; }, PhantomGate::Interface);
    closed([](auto& d) { d.cutscene = true; }, PhantomGate::Cutscene);
    closed([](auto& d) { d.loading = true; }, PhantomGate::Loading);
    closed([](auto& d) { d.zelda = false; }, PhantomGate::NoZelda);
    closed([](auto& d) { d.possessing = false; }, PhantomGate::NotInPhantom);  // her ghost
    closed([](auto& d) { d.form = PhantomForm::None; }, PhantomGate::NotInPhantom);
}

void off() {  // the setting off: the game is not even asked
    Rig r;
    r.on = false;
    press_everything(r.in);
    r.in.swap = true;
    CHECK(passes(r.step(30)));
    CHECK(r.g.asked == 0 && r.g.log.empty());
    // turned off while she has the stick: she stops, once
    Rig s;
    s.hers();
    s.in.lx = 1, s.step(5), s.g.take();
    s.on = false;
    CHECK(passes(s.step()) && s.out.swapped);
    CHECK(s.g.take() == "stop ");
    s.step(5);
    CHECK(s.g.log.empty());
}

void swap() {
    Rig r;
    r.step();
    CHECK(r.out.state == S::LinkActive && passes(r.out) && r.g.log.empty());
    r.in.lx = 1, r.in.attack = r.in.action = r.in.eyes = true;
    CHECK(passes(r.step(5)) && r.g.log.empty());  // Link's own stick, sword and buttons
    r.in = {};
    r.step();
    r.tap_swap();
    CHECK(r.out.state == S::ZeldaDirect && r.out.swapped && r.g.take() == "her ");
    r.in.lx = 0.6f, r.in.ly = -0.8f;
    r.step();
    CHECK(r.out.takes_stick && r.out.takes_attack && !r.out.takes_eyes && !r.out.takes_dpad);
    CHECK(r.g.take() == "steer " && std::fabs(r.g.dx - 0.6f) < 1e-4f && std::fabs(r.g.dz + 0.8f) < 1e-4f);
    r.in = {};
    r.step(3);
    CHECK(r.g.take() == "stop ");  // let go: once
    r.g.c.view_on_her = false, r.step(3);  // the game gave the view back to Link (#538): her next step has it, once
    CHECK(r.g.take().empty());
    r.in.lx = 1, r.step(3);
    CHECK(r.g.take() == "her steer steer steer " && r.g.c.view_on_her);
    r.in = {}, r.step(), r.g.take();
    r.tap_swap();
    CHECK(r.out.state == S::LinkActive && r.out.swapped && r.g.take() == "him ");
    r.g.c.view_on_her = true, r.step(2);  // the view turned to her by itself: Link's next step brings it back
    CHECK(r.g.log.empty());
    r.in.lx = 1, r.step(), r.g.c.view_on_her = false, r.in.lx = 0;
    CHECK(r.g.take() == "him ");
    r.in.swap = true, r.step(PhantomControlController::kTap + 2), r.in.swap = false, r.step();  // held, not a tap
    CHECK(r.out.state == S::LinkActive);
}

void gives_her_up() {
    const auto lost = [](auto&& change) {
        Rig r;
        r.hers();
        r.in.lx = 1, r.step(3), r.g.take();
        change(r.g.c);
        r.step();
        CHECK(passes(r.out) && r.out.swapped);
        CHECK(r.g.take() == "stop him ");
        r.g.c = Fake().c, r.g.c.room = 5;
        r.step(3);
        CHECK(r.out.state == S::LinkActive && passes(r.out) && r.g.log.empty());
    };
    lost([](PhantomContext& c) { c.room = 5; });
    lost([](PhantomContext& c) { c.scene = 20; });
    lost([](PhantomContext& c) { c.cutscene = true; });
    lost([](PhantomContext& c) { c.possessing = false; });
    lost([](PhantomContext& c) { c.loading = true; });
    Rig r;  // Link hurt
    r.hers();
    r.g.c.link_hurt = true;
    CHECK(r.step().state == S::LinkActive && r.g.take() == "him " && !r.out.takes_stick);
    Rig m;  // a message or a menu only pauses her
    m.hers();
    m.in.lx = 1, m.step(2), m.g.take();
    m.g.c.ui_free = false;
    CHECK(passes(m.step(5)) && m.g.take() == "stop ");
    m.g.c.ui_free = true;
    CHECK(m.step().state == S::ZeldaDirect && m.out.takes_stick && m.g.take() == "steer ");
    Rig k;  // the swap key held into a new room does not swap when it is let go there
    k.step(), k.in.swap = true, k.step(2), k.g.c.room = 9, k.step(2), k.in.swap = false, k.step(2);
    CHECK(k.out.state == S::LinkActive);
}

void riding() {
    Rig r;
    r.step();
    r.g.c.link_riding = true;
    CHECK(r.step().state == S::ZeldaDirect && r.g.take() == "her ");
    r.in.lx = 1, r.step(2);
    CHECK(r.g.take() == "steer steer ");
    r.in.action = true, r.step(3);
    CHECK(r.g.take() == "hop steer steer ");
    r.in = {};
    r.g.add(6, K::Switch, 3, 0), r.step(), r.g.take();
    r.in.action = true;
    CHECK(!r.step().has_marker && r.g.take().empty());  // (aboard, A is only the jump)
    r.in = {}, r.g.things.clear(), r.step(), r.g.take();
    r.tap_swap();
    CHECK(r.out.state == S::ZeldaDirect);  // (aboard, the stick has nothing of Link's to do)
    r.g.c.link_riding = false;
    CHECK(r.step().state == S::LinkActive && r.g.take() == "him ");
    // off again by himself from the shield after having been swapped to first
    Rig s;
    s.hers();
    s.g.c.link_riding = true, s.step();
    CHECK(s.out.state == S::ZeldaDirect && s.g.log.empty());
    s.g.c.link_riding = false;
    CHECK(s.step().state == S::LinkActive);
}

void orders() {
    Rig r;
    r.step();
    r.in.swap = true, r.step();
    CHECK(r.out.takes_dpad);
    r.in.call = true, r.step(4);
    CHECK(r.g.take() == "call ");  // once
    r.in.call = false, r.in.swap = false, r.step();
    CHECK(r.out.state == S::LinkActive);  // (the key was a modifier, not a tap)
    r.in.stay = true, r.step(2), r.in.stay = false, r.step();
    CHECK(r.g.take() == "stop ");
    r.in.swap = true, r.step(60), r.in.swap = false, r.step();
    CHECK(r.g.take().empty() && r.out.state == S::LinkActive);  // (the key alone never calls...)
    r.in.hold_call = r.in.swap = true, r.step(60);
    CHECK(r.g.take() == "call ");  // (...but where the D-pad cannot)
    r.in.hold_call = r.in.swap = false, r.step();
    CHECK(r.out.state == S::LinkActive);
    r.in.go = true, r.step(), r.in.go = false, r.step();  // nothing there: a spot ahead of Link
    CHECK(r.g.take() == "walk " && std::fabs(r.g.path_end.z + 6) < 0.6f);
    r.g.add(7, K::Switch, 0, -5), r.g.add(8, K::Torch, 0, -9), r.g.add(9, K::Switch, 0, 3);
    r.in.go = true, r.step(), r.in.go = false, r.step();
    CHECK(r.g.take() == "act " && r.g.last == 7);  // the nearest the way he faces
    r.in.rx = 0, r.in.ry = 1, r.in.go = true, r.step(), r.in = {}, r.step();
    CHECK(r.g.take() == "act " && r.g.last == 9);  // the right stick aims it
    r.g.c.busy = true, r.in.call = true, r.step(2);
    CHECK(r.g.log.empty());
}

void drawn_path() {
    Rig r;
    r.step();
    r.in.swap = true, r.in.lx = 1, r.step(60);
    CHECK(r.out.state == S::ZeldaTacticalPath && r.out.takes_stick && r.g.drawn_n > 8);
    r.g.take();
    r.in.swap = false, r.step();
    CHECK(r.g.take() == "walk " && r.g.path_n > 8 && r.g.path_end.x > 5);
    CHECK(r.step().state == S::LinkActive);
    r.in.swap = true, r.in.lx = 1, r.step(5000);  // never more points than the game has room for
    CHECK(r.g.drawn_n <= int(PhantomControlController::kMaxPoints));
    r.g.take(), r.g.c.room = 9, r.step();
    CHECK(r.g.take() == "stop him " && passes(r.out));
    Rig t;  // ended on a thing: she uses it
    t.g.add(3, K::Switch, 5, 0);
    t.step(), t.in.swap = true, t.in.lx = 1;
    for (int i = 0; i < 60 && !(t.out.has_marker && t.out.state == S::ZeldaTacticalPath); i++) t.step();
    t.g.take(), t.in.swap = false, t.step();
    CHECK(t.g.take() == "act " && t.g.last == 3);
}

void mouse() {
    Rig r;
    r.step();
    r.g.add(4, K::Switch, 0, -3);
    r.in.mouse = true, r.in.mx = 128 + 5, r.in.my = 96 - 48 + 4;
    r.in.right_button = true, r.step(3), r.in.right_button = false, r.step();
    CHECK(r.g.take() == "act " && r.g.last == 4);
    r.in.mx = 200, r.in.my = 96, r.in.right_button = true, r.step(2), r.in.right_button = false, r.step();
    CHECK(r.g.take() == "walk " && std::fabs(r.g.path_end.x - 4.5f) < 0.6f);
    r.in.right_button = true, r.step();
    for (int i = 0; i < 20; i++) r.in.my += 2, r.step();
    CHECK(r.out.state == S::ZeldaTacticalPath && r.g.drawn_n > 4);
    r.g.take(), r.in.right_button = false, r.step();
    CHECK(r.g.take() == "walk " && r.g.path_end.z > 1.5f);
    r.in.mx = 128 + 32, r.in.my = 96, r.in.right_button = true, r.step();  // begun on her: a wobble by her feet is no path
    for (int i = 0; i < 6; i++) r.in.mx += (i & 1) ? -8.0f : 8.0f, r.step();
    CHECK(r.g.drawn_n <= 1);
    r.in.right_button = false, r.step(), r.g.take();
    r.in.mouse = false, r.in.right_button = true, r.step(2), r.in.mouse = true, r.step(3), r.in.right_button = false, r.step();
    CHECK(r.g.log.empty());  // (pressed outside the picture)
}

void fights() {
    Rig r;
    r.hers();
    r.in.attack = true, r.step(5);
    CHECK(r.g.take() == "attack ");  // a press, a swing
    r.in = {}, r.step();
    r.in.lx = 1, r.step(2), r.g.take();
    r.in.shield = true, r.step(5);
    CHECK(r.g.take() == "shield ");  // she stands behind it, the stick or not
    r.in.shield = false, r.step();
    CHECK(r.g.take() == "unshield steer ");
    r.in = {}, r.step(), r.g.take();
    r.in.swap = r.in.swap_is_shield = true, r.step(30);  // LT held: the shield, and no swap when it is let go
    CHECK(r.g.take() == "shield ");
    r.in.swap = false, r.step(2);
    CHECK(r.g.take() == "unshield " && r.out.state == S::ZeldaDirect);
    r.in.swap_is_shield = false, r.in.swap = true, r.step(30), r.in.swap = false, r.step(2);  // (the phone's button and R are not a shield)
    CHECK(r.g.log.empty());
}

void herself() {  // no Phantom: a path with its pen followed, and neither sword nor shield
    Rig r;
    r.g.c.form = PhantomForm::Herself;
    r.hers();
    r.in.attack = true, r.step(), r.in.attack = false, r.step();
    r.in.shield = true, r.step(3), r.in.shield = false, r.step();
    r.in.swap = r.in.swap_is_shield = true, r.step(30), r.in.swap = false, r.step();
    CHECK(r.g.take().empty() && r.out.state == S::ZeldaDirect);
    r.in.lx = 1, r.step(), r.in.lx = 0, r.step();
    CHECK(r.g.take() == "steer stop ");
    r.tap_swap(), r.g.take();
    r.in = {}, r.in.swap = true, r.in.lx = 1, r.step(3);
    CHECK(r.g.take() == "down draw pen draw " && r.out.state == S::ZeldaTacticalPath);
    r.step(20), r.in = {}, r.step();
    CHECK(r.g.path_n > 2 && r.g.path_end.y == 1);
    r.g.take(), r.step();
    r.in.mouse = r.in.right_button = true, r.in.mx = 160, r.in.my = 96, r.step(), r.in.mx = 220, r.step(2);
    CHECK(r.g.take() == "down draw pen draw ");
    Rig q;  // (a Phantom's pen too)
    q.step(), q.in.swap = true, q.in.lx = 1, q.step(5);
    CHECK(q.g.take() == "down draw pen draw pen draw pen draw ");
}

void wrecker() {
    Rig r;
    r.g.c.form = PhantomForm::Wrecker;
    r.hers();
    r.in.attack = true, r.in.lx = 1, r.step(3);
    CHECK(r.g.take() == "roll steer steer steer ");
    r.in.attack = false, r.step();
    CHECK(r.g.take() == "unroll steer ");
    r.in.attack = true, r.step(), r.g.take();
    r.g.c.busy = true, r.step(3);
    CHECK(r.g.take() == "unroll ");  // stunned
    r.g.c.busy = false, r.step();
    CHECK(r.g.take() == "roll steer ");  // still held
    r.g.c.room = 9, r.step();
    CHECK(r.g.take() == "unroll stop him ");
}

void eyes() {
    Rig r;
    r.g.c.form = PhantomForm::Warp;
    r.g.add(1, K::Eye, 3, 0), r.g.add(2, K::Eye, -4, 0), r.g.add(5, K::Eye, 9, 0);  // (5: a little off the picture)
    r.hers();
    r.in.eyes = true, r.step();
    CHECK(r.out.aiming_eye && r.out.takes_eyes && r.out.takes_camera && r.out.has_marker && r.out.marker.id == 1);
    r.in.eyes = false, r.step();
    r.in.rx = 1, r.step(10);
    CHECK(r.out.marker.id == 5);  // one flick, one eye
    r.in.rx = 0, r.step(), r.in.rx = -1, r.step(), r.in.rx = 0, r.step();
    CHECK(r.out.marker.id == 1);
    r.in.rx = -1, r.step(), r.in.rx = 0, r.step();
    CHECK(r.out.marker.id == 2);
    r.in.eyes = true, r.step(), r.in.eyes = false, r.step();  // Y goes round them too
    CHECK(r.out.marker.id == 5);
    r.g.take();
    r.in.action = true, r.step(4);
    CHECK(r.g.take() == "warp " && r.g.last == 5 && !r.out.aiming_eye);
    r.in = {}, r.step();
    r.in.eyes = true, r.step(), r.in = {}, r.in.attack = true, r.step(3);
    CHECK(r.g.log.empty() && !r.out.aiming_eye);  // B leaves it, without a swing
    r.in = {}, r.step(), r.g.things.clear(), r.in.eyes = true, r.step(2);
    CHECK(!r.out.aiming_eye && r.g.log.empty());  // no eyes here
    Rig n;  // another Phantom has none: Y is the game's
    n.g.add(1, K::Eye, 3, 0), n.hers(), n.in.eyes = true, n.step();
    CHECK(!n.out.aiming_eye && !n.out.takes_eyes);
}

void things() {  // A uses the thing the stick points to
    Rig r;
    r.g.add(1, K::Switch, 6, 0), r.g.add(2, K::Torch, -3, 0);
    r.hers();
    r.in.lx = -1, r.in.action = true, r.step(2);
    CHECK(r.out.marker.id == 2 && r.g.take() == "act steer " && r.g.last == 2);
    r.in.lx = 0, r.in.action = false, r.step();
    CHECK(r.out.has_marker && r.out.marker.id == 1);  // the nearest, the stick at rest
    const float x = r.g.c.her.x, z = r.g.c.her.z;
    r.g.things.clear(), r.g.add(3, K::Switch, x, z + 4), r.g.add(4, K::Switch, x, z - 2);
    CHECK(r.step().marker.id == 4);  // (whichever side it is on)
    r.g.take(), r.in.attack = true, r.step(2);
    CHECK(r.g.take() == "act " && r.g.last == 4);  // B beside a switch strikes it
    r.in.attack = false, r.step(), r.g.take();
    r.g.add(5, K::Enemy, x + 2, z), r.in.attack = true, r.step(2);
    CHECK(r.g.take() == "attack ");  // an enemy as near: she swings
    r.in.attack = false, r.g.things.clear(), r.g.add(3, K::Switch, x, z + 4), r.step(), r.g.take();
    r.in.attack = true, r.step();
    CHECK(r.g.take() == "attack ");  // too far off
}

void companion() {  // the answers both games' companions share (companion_control.hpp)
    Fake g;
    CHECK(companion_of(PhantomContext{}, 0).kind == CompanionKind::None && !can_control_companion_now(companion_of(PhantomContext{}, 0)));
    const std::pair<PhantomForm, CompanionKind> forms[] = {{PhantomForm::Normal, CompanionKind::StPhantomNormal},
                                                           {PhantomForm::Torch, CompanionKind::StPhantomTorch},
                                                           {PhantomForm::Warp, CompanionKind::StPhantomWarp},
                                                           {PhantomForm::Wrecker, CompanionKind::StPhantomWrecker}};
    g.add(1, K::Eye, 3, 0), g.add(2, K::Eye, -3, 0), g.add(3, K::Switch, 1, 0);
    for (const auto& [form, kind] : forms) {
        g.c.form = form;
        const CompanionContext c = g.companion();
        CHECK(can_control_companion_now(c) && c.kind == kind);
        CHECK(c.available_warp_eyes == (form == PhantomForm::Warp ? 2 : 0));
    }
    g.c.link_riding = g.c.view_on_her = true;
    CHECK(g.companion().is_link_mounted && g.companion().is_companion_active);
    g.c.cutscene = true;
    CHECK(!can_control_companion_now(g.companion()));
    g.c.cutscene = false, g.c.possessing = false;
    CHECK(!can_control_companion_now(g.companion()));
}
}  // namespace

int main() {
    companion(), gate(), off(), swap(), gives_her_up(), riding(), orders(), drawn_path(), mouse(), fights(), wrecker(), herself(), eyes(), things();
    if (failures) return std::fprintf(stderr, "%d failure(s)\n", failures), 1;
    std::puts("phantom control: ok");
    return 0;
}
