// Unit tests for engine/frontend/src/menu_chord.hpp (Select + Start is the menu's, each alone the game's; no SDL needed).
#include <cstdio>
#include <cstdlib>
#include <initializer_list>

#include "hold_back.hpp"
#include "menu_chord.hpp"

#define CHECK(cond)                                                              \
    do {                                                                         \
        if (!(cond)) {                                                           \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            std::exit(1);                                                        \
        }                                                                        \
    } while (0)

// (hold_back.hpp: the press that closes the Adventure menu or the quick wheel is not the game's)
static void test_hold_back() {
    using ntr::HoldBack;
    HoldBack h;
    uint32_t held = 8, pressed = 0;
    h.set(8);  // (held as the menu closed: the game's again once let go and pressed anew)
    h.step(held, pressed);
    CHECK(held == 0 && pressed == 0);
    held = 0, pressed = 8;  // (let go, and its press only arriving now: the menu's still)
    h.step(held, pressed);
    CHECK(pressed == 0);
    held = 8, pressed = 8;
    h.step(held, pressed);
    CHECK(held == 8 && pressed == 8);

    h.set(8);  // (the menu closed on the press, before the button read as held)
    held = 0, pressed = 0;
    h.step(held, pressed);
    held = 8, pressed = 8;
    h.step(held, pressed);
    CHECK(held == 0 && pressed == 0);
    held = 8 | 1, pressed = 1;  // (another button is the game's)
    h.step(held, pressed);
    CHECK(held == 1 && pressed == 1);
    held = 0, pressed = 0;
    h.step(held, pressed);
    CHECK(h.mask() == 0);

    h.set(8);  // (never held at all: forgotten after the wait)
    for (int i = 0; i < HoldBack::kWait; i++) held = 0, pressed = 0, h.step(held, pressed);
    CHECK(h.mask() == 0);
}

int main() {
    test_hold_back();
    using ntr::MenuChord;
    constexpr uint32_t kSelect = MenuChord::kSelect, kStart = MenuChord::kStart, kBoth = MenuChord::kBoth, kUp = 1u << 6;
    MenuChord c;
    uint64_t now = 5000;
    struct Got {
        uint32_t held = 0, pressed = 0;
        int presses = 0;
        bool nothing() const { return !held && !pressed; }
    };
    const auto run = [&](uint32_t pad, uint64_t ms, uint32_t taken = 0, bool start_now = false) {
        Got g;
        for (const uint64_t end = now + ms; now < end; now += 4) {
            const MenuChord::Out o = c.update(pad, taken, start_now, now);
            g.held |= o.held, g.pressed |= o.pressed, g.presses += o.pressed != 0;
        }
        return g;
    };
    Got g;

    // Select alone: nothing while it is held, however long; one press as it is let go.
    CHECK(run(kSelect, 2000).nothing());
    g = run(0, 300);
    CHECK(g.pressed == kSelect && g.presses == 1 && !g.held);
    // Start alone, a tap: the same.
    CHECK(run(kStart, 80).nothing());
    g = run(0, 300);
    CHECK(g.pressed == kStart && g.presses == 1 && !g.held);
    // Start held: the game's after the wait, pressed once, and not again as it is let go.
    CHECK(run(kStart, MenuChord::kStartWait - 20).nothing());
    g = run(kStart, 500);
    CHECK(g.pressed == kStart && g.presses == 1 && g.held == kStart);
    CHECK(run(0, 300).nothing());
    // The two, either first, let go in either order: never the game's.
    for (const uint32_t first : {kSelect, kStart})
        for (const uint32_t last : {kSelect, kStart}) {
            CHECK(run(first, 100).nothing() && run(kBoth, 200).nothing() && run(last, 400).nothing() && run(0, 300).nothing());
        }
    // Select held long before Start comes: not the game's either.
    CHECK(run(kSelect, 3000).nothing() && run(kBoth, 100).nothing() && run(0, 300).nothing());
    // The phone: its menu takes the second button (it never comes here) and says so, even as late as the first's release.
    CHECK(run(kSelect, 60).nothing() && run(kSelect, 40, kBoth).nothing() && run(kSelect, 100).nothing() &&
          run(0, 300).nothing());
    CHECK(run(kStart, 60).nothing() && run(0, 4, kBoth).nothing() && run(0, 300).nothing());
    // Pressed under the menu, let go after it closed: not the game's. And then as ever.
    CHECK(run(kStart, 60, kBoth).nothing() && run(kStart, 600).nothing() && run(0, 300).nothing());
    CHECK(run(kSelect, 60).nothing() && run(0, 300).pressed == kSelect);
    // Select + D-pad is the game's: held for it from then on, and no tap as it is let go.
    CHECK(run(kSelect, 60).nothing());
    g = run(kSelect | kUp, 100);
    CHECK(g.held == kSelect && !g.pressed);
    CHECK(run(kSelect, 100).held == kSelect && run(0, 300).nothing());
    // ...and Start then: the menu's.
    run(kSelect | kUp, 60);
    CHECK(run(kBoth, 100).nothing() && run(0, 300).nothing());
    // Other buttons are not this one's.
    CHECK(run(3, 100).nothing() && run(0, 100).nothing());
    // Down and up between two looks: one press.
    c.press(kSelect | 1);
    g = run(0, 300);
    CHECK(g.pressed == kSelect && g.presses == 1);
    // Select + a direction, the direction down and up between two looks: the game's still, and no tap after.
    CHECK(run(kSelect, 60).nothing());
    c.press(kUp);
    g = run(kSelect, 100);
    CHECK(g.held == kSelect && !g.pressed);
    CHECK(run(0, 300).nothing());
    // ...and the two of them down and up between two looks.
    c.press(kSelect);
    c.press(kUp);
    g = run(0, 300);
    CHECK(g.held == kSelect && !g.pressed);
    // (its event and its state seen in the same look: one too)
    c.press(kStart);
    CHECK(run(kStart, 60).nothing());
    g = run(0, 300);
    CHECK(g.pressed == kStart && g.presses == 1);
    // "Hold Start for menu" on: Start goes on at once, to its own wait.
    g = run(kStart, 40, 0, true);
    CHECK(g.held == kStart && g.pressed == kStart && g.presses == 1);
    CHECK(run(kBoth, 100, 0, true).nothing() && run(0, 300, 0, true).nothing());

    std::printf("menu_chord: all tests passed\n");
    return 0;
}
