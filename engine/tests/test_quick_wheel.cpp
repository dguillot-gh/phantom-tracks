// Unit tests for ntr::QuickWheel (engine/frontend/src/quick_wheel.hpp).
#include "hold_back.hpp"
#include "menu_keys.hpp"
#include "quick_wheel.hpp"

#include <cmath>
#include <cstdio>
#include <vector>

#include "ntr/runtime.hpp"

namespace {

int g_failures = 0;
#define CHECK(expr)                                                                      \
    do {                                                                                 \
        if (!(expr)) {                                                                   \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);         \
            g_failures++;                                                                \
        }                                                                                \
    } while (0)

using ntr::QuickWheel;
using Act = ntr::QuickWheelAction;

ntr::QuickWheelSlot item(int id, const char* name, bool equipped = false) {
    ntr::QuickWheelSlot s;
    s.id = id, s.name = name, s.equipped = equipped;
    return s;
}

ntr::QuickWheelSlot potion(int kind, int slot) {
    ntr::QuickWheelSlot s = item(kind, "Potion");
    s.is_potion = true, s.potion_slot = slot;
    return s;
}

// Up, right (in hand), down, left (a potion).
std::vector<ntr::QuickWheelSlot> sample() {
    return {item(5, "Bow"), item(2, "Boomerang", true), item(4, "Bombs"), potion(1, 0)};
}

void test_pick_wedge() {
    CHECK(QuickWheel::pick_wedge(0.0f, 0.0f, 4) == -1);
    CHECK(QuickWheel::pick_wedge(0.2f, -0.2f, 4) == -1);  // inside the deadzone
    CHECK(QuickWheel::pick_wedge(0.0f, -1.0f, 4) == 0);
    CHECK(QuickWheel::pick_wedge(1.0f, 0.0f, 4) == 1);
    CHECK(QuickWheel::pick_wedge(0.0f, 1.0f, 4) == 2);
    CHECK(QuickWheel::pick_wedge(-1.0f, 0.0f, 4) == 3);
    CHECK(QuickWheel::pick_wedge(-0.1f, -1.0f, 4) == 0);
    CHECK(QuickWheel::pick_wedge(0.0f, -1.0f, 0) == -1);
}

void test_hold() {
    const auto slots = sample();
    QuickWheel w;
    w.open(slots);
    CHECK(w.is_open() && w.selected() == 1);  // (the one in hand is framed)
    QuickWheel::In in;
    in.hold = true, in.aim_x = -1.0f;
    CHECK(w.step(in, slots).action == Act::None && w.selected() == 3);
    // The stick is back in the middle a moment before the button: the potion stays chosen.
    in.aim_x = 0;
    w.step(in, slots);
    in.hold = false;
    const auto out = w.step(in, slots);
    CHECK(out.action == Act::DrinkPotion && out.potion_slot == 0 && !w.is_open());

    // Held long with nothing chosen: nothing happens.
    w.open(slots);
    in = {}, in.hold = true;
    w.step(in, slots);
    in.ms = QuickWheel::kTapMs + 1, in.hold = false;
    CHECK(w.step(in, slots).action == Act::None && !w.is_open());
}

void test_tap_then_dpad() {
    const auto slots = sample();
    QuickWheel w;
    w.open(slots);
    QuickWheel::In in;
    in.hold = true;
    for (int i = 0; i < 4; i++) w.step(in, slots);
    in.hold = false;
    w.step(in, slots);
    CHECK(w.is_open() && w.staying());
    for (int i = 0; i < 600; i++) w.step(in, slots);
    CHECK(w.is_open());
    in.turn = 1;
    w.step(in, slots), w.step(in, slots), w.step(in, slots);
    CHECK(w.selected() == 0);  // (1, 2, 3, round to 0)
    in.turn = -1;
    w.step(in, slots);
    CHECK(w.selected() == 3);
    w.step(in, slots);
    in.turn = 0, in.accept = true;
    const auto out = w.step(in, slots);
    CHECK(out.action == Act::Equip && out.item_id == 4 && !w.is_open());

    // The same button again, or B, leaves it.
    for (int by = 0; by < 2; by++) {
        w.open(slots);
        in = {}, in.hold = true;
        w.step(in, slots);
        in.hold = false;
        w.step(in, slots);
        CHECK(w.staying());
        in.turn = 1;
        w.step(in, slots);
        in.turn = 0;
        (by ? in.cancel : in.hold) = true;
        CHECK(w.step(in, slots).action == Act::None && !w.is_open());
    }
}

void test_mouse_and_finger() {
    const auto slots = sample();
    QuickWheel w;
    w.open(slots, true);
    CHECK(w.staying());
    QuickWheel::In in;
    w.step(in, slots);
    CHECK(w.is_open());
    in.point = 2;
    w.step(in, slots);
    CHECK(w.selected() == 2);
    in.point = -1;
    w.step(in, slots);
    CHECK(w.selected() == 2);
    in.press = true, in.press_slot = 0;
    const auto out = w.step(in, slots);
    CHECK(out.action == Act::Equip && out.item_id == 5 && !w.is_open());
    w.open(slots, true);
    in.press_slot = -1;  // beside the pictures: left
    CHECK(w.step(in, slots).action == Act::None && !w.is_open());
}

void test_nothing_owned() {
    QuickWheel w;
    w.open({});
    CHECK(!w.is_open());
    CHECK(w.step({}, {}).action == Act::None);
}

void test_quick_cycle() {
    const auto slots = sample();
    CHECK(QuickWheel::quick_cycle(slots, 5, +1) == 2);
    CHECK(QuickWheel::quick_cycle(slots, 4, +1) == 5);  // (past the potion, round)
    CHECK(QuickWheel::quick_cycle(slots, 5, -1) == 4);
    CHECK(QuickWheel::quick_cycle(slots, 99, +1) == 5);
    CHECK(QuickWheel::quick_cycle({item(5, "Bow")}, 5, +1) == -1);
    CHECK(QuickWheel::quick_cycle({item(5, "Bow")}, 99, +1) == 5);
    CHECK(QuickWheel::quick_cycle({potion(1, 0)}, 5, +1) == -1);
}

void test_input() {
    const auto l = ntr::QuickWheelLayout::at(1280, 720, 4);
    ntr::QuickWheelInput q;
    ntr::QuickWheelInput::Raw r;
    // Link walks right by the keys and the stick as it opens: neither chooses until let go.
    r.held = ntr::KeyRight, r.left_x = 1, r.button = true;
    q.begin(r.held);
    auto in = q.step(r, l, 4);
    CHECK(in.hold && in.turn == 0 && in.aim_x == 0);
    r.held = 0, r.left_x = 0;
    q.step(r, l, 4);
    r.held = ntr::KeyRight, r.left_x = 1;
    in = q.step(r, l, 4);
    CHECK(in.turn == 1 && in.aim_x == 1);
    CHECK(q.step(r, l, 4).turn == 0);  // (one step a press)
    // A press can be seen a look before its button reads as held: still one step.
    r = {}, q.step(r, l, 4);
    r.pressed = ntr::KeyRight;
    CHECK(q.step(r, l, 4).turn == 1);
    r = {}, r.held = ntr::KeyRight;
    CHECK(q.step(r, l, 4).turn == 0);
    r = {}, r.dpad = ntr::KeyLeft;
    CHECK(q.step(r, l, 4).turn == -1);
    r = {}, r.dpad = ntr::KeyUp;
    CHECK(q.step(r, l, 4).turn == -1);
    r = {}, r.held = r.dpad = ntr::KeyDown;
    CHECK(q.step(r, l, 4).turn == 1);
    // The D-pad's Right, held, opened the wheel: let go it does nothing, pressed again it turns as the others do.
    r = {}, r.held = r.dpad = ntr::KeyRight;
    q.begin(ntr::KeyUp | ntr::KeyDown | ntr::KeyLeft | ntr::KeyRight);
    in = q.step(r, l, 4);
    CHECK(in.turn == 0 && !in.hold);
    r = {}, in = q.step(r, l, 4);
    CHECK(in.turn == 0 && !in.hold);
    r.held = r.pressed = r.dpad = ntr::KeyRight;
    CHECK(q.step(r, l, 4).turn == 1);
    r = {}, q.step(r, l, 4);
    r = {}, r.pressed = ntr::KeyA;  // (a press shorter than a look at the buttons)
    CHECK(q.step(r, l, 4).accept);
    r = {}, r.back = true;
    CHECK(q.step(r, l, 4).cancel);
    r = {}, r.moved = true;
    l.slot_center(2, 4, r.x, r.y);
    in = q.step(r, l, 4);
    CHECK(in.point == 2 && !in.press);
    r.press = true;
    CHECK(q.step(r, l, 4).press_slot == 2);
    r.x = r.y = 1;
    in = q.step(r, l, 4);
    CHECK(in.press && in.press_slot == -1);
}

void test_dpad_hold() {
    using ntr::DpadHold;
    constexpr uint32_t L = ntr::KeyLeft, R = ntr::KeyRight, U = ntr::KeyUp, D = ntr::KeyDown;
    const auto none = [](const DpadHold::Out& o) { return !o.cycle && !o.menu && !o.wheel && !o.map && !o.travel; };
    DpadHold h;
    // Tapped: the item changes as it is let go, not before.
    for (const uint32_t side : {L, R}) {
        for (int i = 0; i < DpadHold::kFrames - 1; i++) CHECK(none(h.step(side, true)));
        CHECK(h.pending() && h.side() == side && h.fill() > 0.9f && h.fill() < 1.0f);
        const auto o = h.step(0, true);
        CHECK(o.cycle == (side == R ? 1 : -1) && !o.menu && !o.wheel && !h.pending());
        CHECK(none(h.step(0, true)));
    }
    // Held: the menu or the wheel, once, and no item as it is let go.
    for (const uint32_t side : {L, R}) {
        for (int i = 0; i < DpadHold::kFrames - 1; i++) CHECK(none(h.step(side, true)));
        const auto o = h.step(side, true);
        CHECK(o.menu == (side == L) && o.wheel == (side == R) && !o.cycle && h.fill() == 0.0f);
        for (int i = 0; i < 40; i++) CHECK(none(h.step(side, true)));
        CHECK(none(h.step(0, true)));
    }
    // Up and Down at once, and once a press.
    CHECK(h.step(U, true).map && none(h.step(U, true)) && none(h.step(0, true)));
    CHECK(h.step(D, true).travel && none(h.step(D, true)) && none(h.step(0, true)));
    // The thumb slips from Left to Up: nothing. Rolled over to Right: that one's tap alone.
    h.step(L, true);
    CHECK(none(h.step(L | U, true)) && none(h.step(U, true)) && none(h.step(0, true)));
    h.step(L, true);
    CHECK(none(h.step(L | R, true)) && none(h.step(R, true)) && h.step(0, true).cycle == 1);
    CHECK(none(h.step(L | U, true)) && none(h.step(0, true)));
    // A conversation begins meanwhile, or it was down before: nothing until it is pressed anew.
    h.step(L, true);
    CHECK(none(h.step(L, false)));
    for (int i = 0; i < 40; i++) CHECK(none(h.step(L, true)));
    CHECK(none(h.step(0, true)));
    h.seen(R);
    for (int i = 0; i < 40; i++) CHECK(none(h.step(R, true)));
    CHECK(none(h.step(0, true)));
    h.step(R, true);
    CHECK(h.step(0, true).cycle == 1);
}

void test_hold_items_button() {
    using Out = ntr::QuickWheelHold::Out;
    ntr::QuickWheelHold h;
    CHECK(h.step(true, true) == Out::Eat);
    CHECK(h.step(true, true) == Out::Eat);
    CHECK(h.step(false, true) == Out::Tap);  // a tap: the game's
    CHECK(h.step(false, true) == Out::None);
    CHECK(h.step(true, true) == Out::Eat);
    for (int i = 2; i < ntr::QuickWheelHold::kFrames; i++) CHECK(h.step(true, false) == Out::Eat);
    CHECK(h.step(true, true) == Out::Open);
    CHECK(h.step(true, true) == Out::None);  // (once a touch)
    CHECK(h.step(false, true) == Out::None);
    CHECK(h.step(true, false) == Out::None);  // begun elsewhere, then moved onto it: a walk
    CHECK(h.step(true, true) == Out::None);
    // At once: open as it comes down, and nothing more until it is let go.
    CHECK(h.step(false, false) == Out::None);
    CHECK(h.step(true, true, true) == Out::Open);
    CHECK(h.step(true, true, true) == Out::None);
    CHECK(h.step(false, true, true) == Out::None);
    CHECK(h.step(true, false, true) == Out::None);  // (beside the button)
}

// Every picture and its frame inside the window, none over another, and a press on each is that one's.
void test_layout() {
    const int sizes[][2] = {{960, 720}, {1152, 720}, {1280, 720}, {1680, 720}, {3840, 2160}, {320, 240}, {480, 360},
                            {1080, 2400}, {2400, 1080}, {600, 1100}};
    for (const auto& s : sizes)
        for (int n = 1; n <= 9; n++) {
            const auto l = ntr::QuickWheelLayout::at(s[0], s[1], n);
            const float half = l.icon * 0.5f + 5.0f * l.scale;
            for (int i = 0; i < n; i++) {
                float x, y;
                l.slot_center(i, n, x, y);
                CHECK(x - half >= 0 && y - half >= 0 && x + half <= float(s[0]) && y + half <= float(s[1]));
                CHECK(l.slot_at(x, y, n) == i);
                CHECK(l.slot_at(x + l.icon * 0.45f, y, n) == i);
                float x2, y2;
                l.slot_center((i + 1) % n, n, x2, y2);
                if (n > 1) CHECK(std::hypot(x2 - x, y2 - y) >= l.icon);
            }
            CHECK(l.slot_at(l.cx, l.cy, n) == -1);
        }
}

// The buttons' names in the wheel and the Adventure menu: the DS's letters, or the player's own controls.
void test_menu_keys() {
    const ntr::MenuKeys ds, keys{"X", "Z", "Q", "W"}, part{"Return", "", "LB", "RB"};
    CHECK(ds.text("A") == "A" && ds.text("L R") == "L R" && ds.text("A: put in hand") == "A: put in hand");
    CHECK(keys.text("A") == "X" && keys.text("B") == "Z" && keys.text("L R") == "Q W" && keys.text("R") == "W");
    CHECK(keys.text("A: take it out,") == "X: take it out," && keys.text("and play this song.") == "and play this song.");
    CHECK(keys.text("Bombs") == "Bombs" && keys.text("") == "" && part.text("A") == "Return" && part.text("B") == "B");
}

void test_hold_back() {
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

void test_wheel_cycle() {
    ntr::WheelCycle wc;
    // Off (0) does nothing
    CHECK(wc.step(-1.0f, false, 0, false, false) == 0);
    CHECK(wc.step(1.0f, false, 0, false, false) == 0);
    CHECK(wc.step(-1.0f, true, 0, false, false) == 0);
    // On (1): notch down (-y) -> next (+1), notch up (+y) -> prev (-1)
    CHECK(wc.step(-1.0f, false, 1, false, false) == 1);
    CHECK(wc.step(1.0f, false, 1, false, false) == -1);
    // Flipped (SDL_MOUSEWHEEL_FLIPPED)
    CHECK(wc.step(-1.0f, true, 1, false, false) == -1);
    CHECK(wc.step(1.0f, true, 1, false, false) == 1);
    // Reversed (2): opposite of On
    CHECK(wc.step(-1.0f, false, 2, false, false) == -1);
    CHECK(wc.step(1.0f, false, 2, false, false) == 1);
    CHECK(wc.step(-1.0f, true, 2, false, false) == 1);
    CHECK(wc.step(1.0f, true, 2, false, false) == -1);
    // Fractions (touchpads) add up to whole notches
    wc.reset();
    CHECK(wc.step(-0.3f, false, 1, false, false) == 0);
    CHECK(wc.step(-0.3f, false, 1, false, false) == 0);
    CHECK(wc.step(-0.4f, false, 1, false, false) == 1);
    CHECK(wc.step(0.0f, false, 1, false, false) == 0);
    // No queue after a fast spin: large event returns at most 1 step and drops excess whole notches
    wc.reset();
    CHECK(wc.step(-5.0f, false, 1, false, false) == 1);
    CHECK(wc.step(0.0f, false, 1, false, false) == 0);
    CHECK(wc.step(-0.5f, false, 1, false, false) == 0);
    CHECK(wc.step(5.2f, false, 1, false, false) == -1);  // (-0.5 + -5.2 = -5.7 -> -1, rem -0.7)
    CHECK(wc.step(0.0f, false, 1, false, false) == 0);
    // Wheel over the minimap: returns 0 and clears partial fraction
    wc.reset();
    CHECK(wc.step(-0.6f, false, 1, false, false) == 0);
    CHECK(wc.step(-1.0f, false, 1, false, true) == 0);
    CHECK(wc.step(-0.5f, false, 1, false, false) == 0);  // cleared by minimap
    // Wheel in a menu: returns 0 and clears partial fraction
    wc.reset();
    CHECK(wc.step(-0.6f, false, 1, false, false) == 0);
    CHECK(wc.step(-1.0f, false, 1, true, false) == 0);
    CHECK(wc.step(-0.5f, false, 1, false, false) == 0);  // cleared by menu
}

void test_item_key_equip() {
    const auto slots = sample();  // Bow(5), Boomerang(2, equipped), Bombs(4), Potion(1, is_potion)
    // Item owned and not in hand -> returns it
    CHECK(QuickWheel::item_key_equip(slots, 2, 5) == 5);
    CHECK(QuickWheel::item_key_equip(slots, 2, 4) == 4);
    // Item already in hand -> -1
    CHECK(QuickWheel::item_key_equip(slots, 2, 2) == -1);
    // Item not owned -> -1
    CHECK(QuickWheel::item_key_equip(slots, 2, 6) == -1);
    // Potion id -> -1
    CHECK(QuickWheel::item_key_equip(slots, 2, 1) == -1);
    // Negative id -> -1
    CHECK(QuickWheel::item_key_equip(slots, 2, -1) == -1);
}

}  // namespace

int main() {
    test_hold_back();
    test_menu_keys();
    test_pick_wedge();
    test_hold();
    test_tap_then_dpad();
    test_mouse_and_finger();
    test_nothing_owned();
    test_quick_cycle();
    test_wheel_cycle();
    test_item_key_equip();
    test_input();
    test_hold_items_button();
    test_dpad_hold();
    test_layout();
    if (g_failures == 0) std::printf("test_quick_wheel: PASS\n");
    return g_failures ? 1 : 0;
}
