// The controller's pointer (frontend/src/pointer.hpp): on demand with the right stick, its speed setting, and what it
// takes from the game. (The plain form - up while Link cannot move - is tested by each game's test_actions.cpp.)
#include <cstdint>
#include <cstdio>

#include "ntr/runtime.hpp"
#include "pointer.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

using ntr::Pointer;

namespace {
Pointer::Input idle(bool needed = false) {
    Pointer::Input in;
    in.needed = needed;
    return in;
}
Pointer::Input right(float x, float y) {
    Pointer::Input in;
    in.right_x = x, in.right_y = y;
    return in;
}
}  // namespace

// The right stick brings it up where it is not needed, and moves it; a while unused, it goes again.
static void test_summon_idle() {
    Pointer p;
    p.step(idle());
    CHECK(!p.shown());
    p.step(right(0.1f, 0.0f));  // (resting: not pushed)
    CHECK(!p.shown());
    p.step(right(1.0f, 0.0f));
    CHECK(p.shown() && p.summoned() && p.x() > 128.0f);
    for (int i = 0; i < Pointer::kSummonIdleFrames - 1; i++) p.step(idle());
    CHECK(p.shown());
    p.step(idle());
    CHECK(!p.shown() && !p.summoned());
    // (used meanwhile: the wait starts again)
    p.step(right(1.0f, 0.0f));
    for (int i = 0; i < 100; i++) p.step(idle());
    Pointer::Input a = idle();
    a.held = ntr::KeyA, a.pressed = ntr::KeyA;
    CHECK(p.step(a).on);  // (A touches where it is)
    for (int i = 0; i < 100; i++) p.step(idle());
    CHECK(p.shown());
}

// B puts the summoned pointer away (it touches no back arrow then); where it is needed B is the back arrow.
static void test_summon_b() {
    Pointer p;
    p.step(right(0.0f, 1.0f));
    Pointer::Input b = idle();
    b.pressed = ntr::KeyB;
    CHECK(!p.step(b).on && !p.shown());
    Pointer q;
    Pointer::Input nb = idle(true);
    nb.pressed = ntr::KeyB;
    const Pointer::Touch t = q.step(nb);
    CHECK(q.shown() && t.on && t.x == Pointer::kBackX && t.y == Pointer::kBackY);
}

// On demand, where Link can walk: his stick puts it away at once, and the right stick does not bring it up while he
// walks; not with A held (a line drawn), where the pointer is needed, or where he cannot walk.
static void test_summon_walk() {
    Pointer p;
    p.step(right(1.0f, 0.0f));
    const float x = p.x();
    Pointer::Input w = idle();
    w.walks = true, w.stick_x = 0.25f;  // (a stick a little off its middle)
    p.step(w);
    CHECK(p.shown());
    w.stick_x = 1.0f;
    CHECK(!p.step(w).on && !p.shown() && !p.summoned());
    CHECK(p.x() < x + 2.0f);  // (nor moved by it)
    w.right_x = 1.0f;
    for (int i = 0; i < 30; i++) p.step(w);
    CHECK(!p.shown());
    w.stick_x = 0.0f;  // (he stands: the right stick has it again)
    p.step(w);
    CHECK(p.shown() && p.summoned());
    // (A held: the stick goes on helping the line)
    Pointer d;
    d.step(right(0.0f, 1.0f));
    Pointer::Input a = idle();
    a.walks = true, a.held = a.pressed = ntr::KeyA;
    CHECK(d.step(a).on);
    a.pressed = 0, a.stick_x = 1.0f;
    const float before = d.x();
    CHECK(d.step(a).on && d.shown() && d.x() > before + 4.0f);
    a.held = 0;  // (let go: he walks)
    d.step(a);
    CHECK(!d.shown());
    // (needed, or where he cannot walk: the stick moves it)
    Pointer n;
    Pointer::Input ni = idle(true);
    ni.walks = true, ni.stick_x = 1.0f;
    n.step(ni);
    CHECK(n.shown() && n.x() > 132.0f);
    Pointer m;
    m.step(right(1.0f, 0.0f));
    Pointer::Input mi = idle();
    mi.stick_x = 1.0f;
    const float mx = m.x();
    m.step(mi);
    CHECK(m.shown() && m.x() > mx + 4.0f);
}

// Not allowed (Touch controls, the train's camera): the right stick does nothing; taken away, it goes.
static void test_summon_blocked() {
    Pointer p;
    Pointer::Input in = right(1.0f, 0.0f);
    in.can_summon = false;
    p.step(in);
    CHECK(!p.shown());
    p.step(right(1.0f, 0.0f));
    CHECK(p.shown());
    Pointer::Input off = idle();
    off.can_summon = false;
    p.step(off);
    CHECK(!p.shown());
}

// Needed as it is up on demand: it stays as long as it is needed, then goes at once.
static void test_summon_then_needed() {
    Pointer p;
    p.step(right(1.0f, 0.0f));
    p.step(idle(true));
    CHECK(p.shown() && !p.summoned());
    for (int i = 0; i < Pointer::kSummonIdleFrames + 10; i++) p.step(idle(true));
    CHECK(p.shown());
    p.step(idle(false));
    CHECK(!p.shown());
}

// Where it is needed both sticks move it (added, as far as one stick pushed all the way).
static void test_both_sticks() {
    Pointer p;
    Pointer::Input in = idle(true);
    in.right_x = 1.0f;
    p.step(in);
    const float by_right = p.x() - 128.0f;
    CHECK(by_right > 4.9f && by_right < 5.1f);
    Pointer q;
    Pointer::Input both = idle(true);
    both.stick_x = 1.0f, both.right_x = 1.0f;
    q.step(both);
    CHECK(q.x() - 128.0f > 4.9f && q.x() - 128.0f < 5.1f);  // (not twice as fast)
}

// The Pointer speed setting: Slow, Normal and Fast move it 60, 100 and 160 % as far.
static void test_speed() {
    float moved[3] = {};
    for (int s = 0; s < 3; s++) {
        Pointer p;
        p.set_speed(s);
        Pointer::Input in = idle(true);
        in.stick_x = 1.0f;
        p.step(in);
        moved[s] = p.x() - 128.0f;
    }
    CHECK(moved[0] > 2.9f && moved[0] < 3.1f);
    CHECK(moved[1] > 4.9f && moved[1] < 5.1f);
    CHECK(moved[2] > 7.9f && moved[2] < 8.1f);
    Pointer d;
    d.set_speed(2);
    Pointer::Input dp = idle(true);
    dp.held = ntr::KeyRight;
    d.step(dp);
    CHECK(d.x() - 128.0f > 2.3f && d.x() - 128.0f < 2.5f);  // (the D-pad: 1.5 x 1.6)
    d.set_speed(9);
    CHECK(d.speed() == 2);
}

// Its buttons: the game must not see these while it is up (main.cpp takes them away).
static void test_keys() {
    CHECK((Pointer::kKeys & ntr::KeyA) && (Pointer::kKeys & ntr::KeyB) && (Pointer::kKeys & ntr::KeyLeft));
    CHECK(!(Pointer::kKeys & (ntr::KeyL | ntr::KeyR | ntr::KeyX | ntr::KeyY | ntr::KeyStart | ntr::KeySelect)));
}

// place() moves it even while it is up, and it stays where it was put: the frontend puts it on Link as an
// item comes out, however the pointer came up - a draw must not start from where it rested.
static void test_place_while_shown() {
    Pointer p;
    Pointer::Input in = idle(true);
    in.stick_x = 1.0f;
    p.step(in);
    CHECK(p.shown() && p.x() > 130.0f);
    p.place(64.0f, 50.0f);
    CHECK(p.x() == 64.0f && p.y() == 50.0f);
    const Pointer::Touch t = p.step(idle(true));
    CHECK(!t.on && p.x() == 64.0f && p.y() == 50.0f);
}

// A page to draw or write on: A held draws where the pointer goes and lifts when let go; the A that opened the page leaves
// no dot, however long it is held; B taps no arrow on a page without one.
static void test_draw() {
    Pointer p;
    Pointer::Input in = idle(true);
    in.can_summon = false, in.draw = in.no_back = true, in.draw_ready = false;
    in.held = in.pressed = ntr::KeyA;
    CHECK(!p.step(in).on && p.shown());
    in.pressed = 0;
    for (int i = 0; i < 20; i++) CHECK(!p.step(in).on);
    in.draw_ready = true;  // (it takes the pen, A still down)
    for (int i = 0; i < 20; i++) CHECK(!p.step(in).on);
    in.held = 0;
    CHECK(!p.step(in).on);
    p.place(100.0f, 90.0f);
    in.held = in.pressed = ntr::KeyA;
    CHECK(p.step(in).on);
    in.pressed = 0, in.stick_x = 1.0f;
    int last = 100;
    for (int i = 0; i < 10; i++) {
        const Pointer::Touch t = p.step(in);
        CHECK(t.on && t.x > last && t.x - last <= 6 && t.y == 90);  // (a line, not a dot)
        last = t.x;
    }
    in.held = 0;
    CHECK(!p.step(in).on && p.x() > float(last));  // (lifted: it moves on without drawing)
    in.stick_x = 0, in.pressed = in.held = ntr::KeyB;
    CHECK(!p.step(in).on);
    in.no_back = false;
    CHECK(p.step(in).on);
    // The next page asks for a new press again; a page not drawn on does not.
    in = idle(true);
    p.step(in);
    in.held = ntr::KeyA;
    CHECK(p.step(in).on);
    in.draw = true;
    CHECK(!p.step(in).on);
}

// Virtual stylus Off: never shown, never touching but for B, which taps the back arrow on a screen that has one.
static void test_back_only() {
    Pointer p;
    Pointer::Input in = idle(false);
    in.back_only = true, in.can_summon = false, in.held = in.pressed = ntr::KeyA;
    CHECK(!p.step(in).on && !p.shown());
    in.held = in.pressed = ntr::KeyB;
    Pointer::Touch t = p.step(in);
    CHECK(t.on && t.is_ds && t.x == Pointer::kBackX && t.y == Pointer::kBackY && !p.shown());
    in.pressed = 0;
    int taps = 1;
    for (int i = 0; i < 10; i++) taps += p.step(in).on;
    CHECK(taps == Pointer::kBackFrames);
    in.pressed = ntr::KeyB;
    p.step(in);
    in.back_only = false, in.pressed = 0;
    CHECK(!p.step(in).on);  // (the screen gone: the tap ends with it)
    in.pressed = ntr::KeyB;
    CHECK(!p.step(in).on);  // (in play)
}

// Over the title's film it is not drawn until a direction is pushed, but A touches; the next screen has it at once.
void test_unseen() {
    const auto push = [](Pointer::Input in, int way) {
        if (way == 0) in.held = in.pressed = ntr::KeyLeft;
        if (way == 1) in.stick_x = 0.8f;
        if (way == 2) in.right_x = 0.8f;
        return in;
    };
    for (int way = 0; way < 3; way++) {
        Pointer p;
        Pointer::Input in = idle(true);
        in.unseen = true;
        for (int i = 0; i < 30; i++) p.step(in);
        CHECK(p.shown() && !p.visible(true));
        Pointer::Input a = in;
        a.held = a.pressed = ntr::KeyA;
        CHECK(p.step(a).on);
        CHECK(!p.visible(true));
        p.step(push(in, way));
        CHECK(p.visible(true));
        p.step(in);
        CHECK(p.visible(true));  // (and it stays)
        in.unseen = false;
        p.step(in);
        CHECK(p.visible(true));
        in.unseen = true;
        p.step(in);
        CHECK(!p.visible(true));  // (the title again)
        in.unseen = false;
        p.step(in);
        CHECK(p.visible(true));  // (the file select: at once)
    }
}

int main() {
    test_unseen();
    test_back_only();
    test_draw();
    test_place_while_shown();
    test_summon_idle();
    test_summon_b();
    test_summon_walk();
    test_summon_blocked();
    test_summon_then_needed();
    test_both_sticks();
    test_speed();
    test_keys();
    if (failures) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::printf("pointer: all checks passed\n");
    return 0;
}
