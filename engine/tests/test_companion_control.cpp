// The companion controls (engine/remaster/src/companion_control.cpp) against a made-up game: the gate and its
// pass-through, the swap, the strike and what ends it, and the right stick's rest while he rolls.
#include <cstdio>
#include <string>
#include <utility>

#include "companion_control.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

using namespace ntr::remaster;
using C = CompanionControlController;

namespace {
struct Fake : ISwapCompanionAdapter {
    CompanionContext c;
    int asked = 0, swaps = 0, strikes = 0, ends = 0;
    bool enemy = false, takes_swap = true;
    Fake() { c.can_control_now = true, c.kind = CompanionKind::PhGongoron, c.is_companion_active = true; }
    CompanionContext companion() override { return asked++, c; }
    void ask_swap() override {
        swaps++;
        if (takes_swap) c.is_companion_active = !c.is_companion_active;
    }
    bool strike(float, float) override { return strikes++, enemy; }
    void end_strike() override { ends++; }
};
struct Run {
    Fake g;
    C k;
    CompanionInput in;
    CompanionOutput o;
    bool on = true;
    Run() { o = k.step(g, in, on), g.asked = 0; }  // (the gate opens with nothing held)
    const CompanionOutput& go(int n = 1) {
        while (n-- > 0) o = k.step(g, in, on);
        return o;
    }
    void tap_swap() { in.swap = true, go(3), in.swap = false, go(); }
};
bool nothing(const CompanionOutput& o) {
    return o.kind == CompanionKind::None && !o.active && !o.takes_attack && !o.takes_camera && !o.striking && !o.swapped;
}

void gate() {
    CHECK(!can_control_companion_now({}));  // (as it is made: no)
    CompanionContext c;
    c.can_control_now = true;
    CHECK(!can_control_companion_now(c));
    c.kind = CompanionKind::PhGongoron;
    CHECK(can_control_companion_now(c));
    c.can_control_now = false;
    CHECK(!can_control_companion_now(c));

    // Closed, or switched off: every input passes, and nothing is asked of the game.
    for (int off = 0; off < 2; off++) {
        Run r;
        if (off) r.on = false;
        else r.g.c.can_control_now = false;
        r.in.attack = true, r.in.rx = 1, r.g.c.is_rolling = true;
        CHECK(nothing(r.go(5)));
        r.tap_swap();
        CHECK(nothing(r.go(40)));
        CHECK(r.g.swaps == 0 && r.g.strikes == 0 && r.g.ends == 0);
        CHECK(off ? r.g.asked == 0 : r.g.asked > 0);
    }
}

void gate_opens() {
    Run r;  // Keys held as the gate opens were meant for something else.
    r.g.c.can_control_now = false, r.go(), r.in.swap = r.in.attack = true;
    r.go(3), r.g.c.can_control_now = true;
    r.go(3);
    CHECK(r.o.takes_attack && !r.o.striking && r.g.strikes == 0);
    r.in = {}, r.go(3);
    CHECK(r.g.swaps == 0);
    r.in.attack = true, r.go();
    CHECK(r.o.striking);
    r.g.c.can_control_now = false, r.go();  // ...and it closes in a strike: it ends, once
    CHECK(nothing(r.o) && r.g.ends == 1);
    r.go(3);
    CHECK(r.g.ends == 1);
}

void swap() {
    Run r;
    r.tap_swap();
    CHECK(r.g.swaps == 1 && !r.g.c.is_companion_active);
    CHECK(r.go().swapped && !r.o.active && !r.o.takes_attack);
    r.go(60);
    CHECK(r.g.swaps == 1);
    r.tap_swap(), r.go();
    CHECK(r.g.swaps == 2 && r.o.active);
    r.in.swap = true, r.go(C::kTap + 1), r.in.swap = false, r.go(40);  // held: another control's
    CHECK(r.g.swaps == 2);
    r.g.takes_swap = false, r.tap_swap(), r.go(100);  // the game will not: asked for a while, then given up
    CHECK(r.g.swaps == 2 + C::kPatience);
}

void strike() {
    Run r;
    r.in.attack = true, r.go(), r.in.attack = false;
    CHECK(r.o.striking && r.o.takes_attack);
    r.g.c.is_rolling = true, r.go(C::kStrike - 1);
    CHECK(r.o.striking);
    r.go(2);
    CHECK(!r.o.striking && r.g.ends == 1);

    Run h;  // B held: on and on
    h.in.attack = true, h.go(5), h.g.c.is_rolling = true, h.go(200);
    CHECK(h.o.striking && h.g.ends == 0);
    h.in.attack = false, h.go();
    CHECK(!h.o.striking);

    Run e;  // At an enemy: to the hit, held or not
    e.g.enemy = true, e.in.attack = true, e.go(3), e.in.attack = false, e.g.c.is_rolling = true, e.go(C::kStrike + 10);
    CHECK(e.o.striking);
    e.g.c.is_rolling = false, e.g.c.is_busy_or_locked = true, e.go();
    CHECK(!e.o.striking && e.g.ends == 1);
    e.g.c.is_busy_or_locked = false, e.in.attack = true, e.go();
    CHECK(e.o.striking);
    e.g.c.is_rolling = true, e.go(C::kHoming + 1);  // (and never for ever)
    CHECK(!e.o.striking);

    Run w;  // Something in his way: he never rolls
    w.in.attack = true, w.go(C::kWindUp + 1);
    CHECK(!w.o.striking);
}

void strike_in_a_roll() {
    Run r;  // Already rolling by the stick: B attacks, and the roll goes on
    r.g.c.is_rolling = true, r.go(10);
    CHECK(!r.o.striking);
    r.in.attack = true, r.go();
    CHECK(r.o.striking && r.g.ends == 0 && r.g.strikes == 1);
    r.go(20);
    CHECK(r.o.striking && r.g.ends == 0);
    r.in.attack = false, r.go(), r.in.attack = true, r.go();  // again: a new strike
    CHECK(r.o.striking && r.g.ends == 1);
}

void link_keeps_b() {
    Run r;
    r.g.c.is_companion_active = false, r.in.attack = true;
    CHECK(!r.go(1).striking);
    r.in.attack = false, r.go(2), r.in.attack = true, r.go(3);
    CHECK(!r.o.takes_attack && r.g.strikes == 0);

    Run s;  // B held through a swap is nobody's until pressed again
    s.in.attack = true, s.go(3), s.g.c.is_rolling = true, s.go(3);
    s.g.c.is_companion_active = false, s.g.c.is_rolling = false, s.go();
    CHECK(s.o.swapped && s.o.takes_attack && !s.o.striking && s.g.ends == 1);
    s.in.attack = false, s.go(), s.in.attack = true, s.go();
    CHECK(!s.o.takes_attack);
}

void right_stick() {
    Run r;
    r.in.rx = 1;
    CHECK(!r.go(3).takes_camera);
    r.g.c.is_rolling = true;
    CHECK(r.go().takes_camera);
    r.g.c.is_rolling = false;  // the roll is over, the stick still pushed: no touch out of nowhere
    CHECK(r.go(3).takes_camera);
    r.in.rx = 0;
    CHECK(!r.go().takes_camera);
    r.in.rx = 1;
    CHECK(!r.go().takes_camera);
    r.g.c.is_companion_active = false, r.g.c.is_rolling = true;  // Link's own roll is not his
    r.in.rx = 0, r.go(), r.in.rx = 1;
    CHECK(!r.go(2).takes_camera);
}
}  // namespace

int main() {
    gate(), gate_opens(), swap(), strike(), strike_in_a_roll(), link_keeps_b(), right_stick();
    if (failures) return std::fprintf(stderr, "%d failure(s)\n", failures), 1;
    std::puts("companion control: ok");
    return 0;
}
