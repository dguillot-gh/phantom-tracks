// engine/frontend/src/input_mode.hpp: what the player is doing, and when the controller's pointer comes up for it.
// The last test runs every combination of the signals against the pointer as it was before the setting (Always).
#include "input_mode.hpp"
#include "pointer.hpp"

#include <cstdio>
#include <cstring>

namespace {

using namespace ntr;
int g_failures = 0;

void check(bool cond, const char* msg) {
    if (!cond) std::fprintf(stderr, "FAIL: %s\n", msg), g_failures++;
}

constexpr VirtualStylusMode kOff = VirtualStylusMode::Off, kFallback = VirtualStylusMode::Fallback,
                            kAlways = VirtualStylusMode::Always;

void test_names_and_clamp() {
    for (int m = 0; m <= int(InputMode::Unmapped); m++)
        for (int n = 0; n < m; n++)
            check(std::strcmp(input_mode_name(InputMode(m)), input_mode_name(InputMode(n))) != 0, "every mode has its own name");
    check(virtual_stylus_mode(-1) == kOff && virtual_stylus_mode(0) == kOff, "0 and below: Off");
    check(virtual_stylus_mode(1) == kFallback, "1: Fallback");
    check(virtual_stylus_mode(2) == kAlways && virtual_stylus_mode(99) == kAlways, "2 and above: Always");
}

void test_priority() {
    // Each signal added wins over all those before it.
    InputModeSignals s;
    check(classify_input_mode(s) == InputMode::Unmapped, "nothing known: Unmapped");
    const struct { bool InputModeSignals::*signal; InputMode mode; } order[] = {
        {&InputModeSignals::link_free, InputMode::Field},      {&InputModeSignals::item_unmapped, InputMode::Unmapped},
        {&InputModeSignals::vehicle, InputMode::Vehicle},      {&InputModeSignals::map_chart, InputMode::MapChart},
        {&InputModeSignals::menu_bar, InputMode::MenuBar},     {&InputModeSignals::dialogue, InputMode::Dialogue},
        {&InputModeSignals::shop, InputMode::Shop},            {&InputModeSignals::minigame, InputMode::Minigame},
        {&InputModeSignals::spirit_flute, InputMode::SpiritFlute}, {&InputModeSignals::cutscene, InputMode::Cutscene},
        {&InputModeSignals::main_menu, InputMode::Unmapped},   {&InputModeSignals::save_screen, InputMode::SaveScreen},
        {&InputModeSignals::overlay_menu, InputMode::OverlayMenu},
    };
    for (const auto& o : order) {
        s.*(o.signal) = true;
        check(classify_input_mode(s) == o.mode, input_mode_name(o.mode));
    }
    InputModeSignals a, b;
    a.item_aiming = true, b.at_block = true;
    check(classify_input_mode(a) == InputMode::Field, "an item aimed its own way: Field");
    check(classify_input_mode(b) == InputMode::Field, "a block held: Field");
}

PointerGate playing() {
    PointerGate g;
    g.pointer_on = g.settled = g.live = true;
    return g;
}

void test_screens() {
    const PointerGate g = playing();
    const auto shown = [&](bool InputModeSignals::*signal, VirtualStylusMode v) {
        InputModeSignals s;
        s.*signal = true;
        return pointer_want(s, g, v).needed;
    };
    // Where only the stylus works, a controller must get its pointer by default.
    check(pointer_want({}, g, kFallback).needed, "an unknown screen: the pointer");
    check(shown(&InputModeSignals::map_chart, kFallback), "a map or chart to draw on: the pointer");
    check(shown(&InputModeSignals::spirit_flute, kFallback), "the flute: the pointer");
    check(shown(&InputModeSignals::minigame, kFallback), "a minigame: the pointer");
    check(shown(&InputModeSignals::item_unmapped, kFallback), "an item only the stylus aims: the pointer");
    check(!shown(&InputModeSignals::vehicle, kFallback) && !shown(&InputModeSignals::vehicle, kAlways),
          "driving: never, the cannon has its own crosshair");
    check(!shown(&InputModeSignals::link_free, kFallback) && !shown(&InputModeSignals::link_free, kAlways), "on foot: not by itself");
    check(!pointer_want({}, g, kOff).needed && !pointer_want({}, g, kOff).can_summon, "Off: never");
    const auto back = [&](bool InputModeSignals::*signal, VirtualStylusMode v) {
        InputModeSignals s;
        s.*signal = true;
        return pointer_want(s, g, v).back_only;
    };
    check(pointer_want({}, g, kOff).back_only && back(&InputModeSignals::map_chart, kOff), "Off: B still leaves a screen");
    check(!pointer_want({}, g, kFallback).back_only && !pointer_want({}, g, kAlways).back_only, "the pointer up: its own B");
    check(!back(&InputModeSignals::link_free, kOff) && !back(&InputModeSignals::vehicle, kOff) &&
              !back(&InputModeSignals::menu_bar, kOff) && !back(&InputModeSignals::item_unmapped, kOff) &&
              !back(&InputModeSignals::main_menu, kOff),
          "Off: no arrow in play, in a bar or on the title");

    // The keyboard alone (no controller): the Collection's pages get the pointer, other screens B's back arrow.
    PointerGate kg = playing();
    kg.pointer_on = false;
    const PointerWant none = pointer_want({}, kg, kFallback);
    check(!none.needed, "no controller: no pointer by itself");
    check(keyboard_want(none, false, true, kFallback, true, true).needed && !keyboard_want(none, false, true, kFallback, true, true).back_only,
          "the keyboard on the Collection: the pointer");
    check(!keyboard_want(none, false, true, kFallback, true, false).needed && keyboard_want(none, false, true, kFallback, true, false).back_only,
          "the keyboard on a map: B only");
    check(!keyboard_want(none, false, true, kFallback, false, false).back_only, "the keyboard elsewhere: neither");
    check(!keyboard_want(none, false, false, kFallback, true, true).needed && keyboard_want(none, false, false, kFallback, true, true).back_only,
          "a phone, or Input mode Touch: B only");
    check(!keyboard_want(none, false, true, kOff, true, true).needed && keyboard_want(none, false, true, kOff, true, true).back_only,
          "Virtual stylus Off: B only");
    check(keyboard_want(pointer_want({}, g, kFallback), true, true, kFallback, true, true).needed &&
              keyboard_want(pointer_want({}, g, kOff), true, true, kOff, true, true).back_only,
          "a controller: as it was");

    // The title and the file select: at once, whatever scene the game's memory still shows.
    InputModeSignals title;
    title.main_menu = title.cutscene = title.dialogue = true;
    PointerGate tg = playing();
    tg.scene = true, tg.settled = false;
    check(pointer_want(title, tg, kFallback).needed, "the title: the pointer at once");
    check(!pointer_want(title, tg, kOff).needed, "the title, Off: none");
    tg.pointer_on = false;
    check(!pointer_want(title, tg, kAlways).needed, "no controller in use: none");

    // Between two pages of a conversation nothing is known for a moment: no pointer until it has settled.
    PointerGate between = playing();
    between.settled = false;
    check(!pointer_want({}, between, kFallback).needed, "not settled: no pointer yet");
    PointerGate talk = playing();
    talk.scene = true;
    check(!pointer_want({}, talk, kFallback).needed, "a scene: no pointer");
}

void test_summon() {
    InputModeSignals foot;
    foot.link_free = true;
    PointerGate g = playing();
    check(!pointer_want(foot, g, kFallback).can_summon, "Fallback, all on the buttons: the right stick brings nothing");
    check(pointer_want(foot, g, kAlways).can_summon, "Always: the right stick brings it");
    g.field_needs_stylus = true;
    check(pointer_want(foot, g, kFallback).can_summon, "Fallback, not all on the buttons: the right stick brings it");
    check(!pointer_want(foot, g, kOff).can_summon, "Off: not even then");
    // An open menu bar is the selector's; the right stick may take it only where the pointer then comes.
    InputModeSignals bar;
    bar.menu_bar = true;
    check(!pointer_want(bar, g, kFallback).needed && !pointer_want(bar, g, kAlways).needed, "a bar: no pointer by itself");
    check(pointer_want(bar, g, kFallback).can_summon == pointer_policy(InputMode::Field, kFallback, true).allow_summon,
          "a bar, Fallback: the right stick as on foot");
    check(!pointer_want(bar, playing(), kFallback).can_summon && pointer_want(bar, playing(), kAlways).can_summon,
          "a bar, all on the buttons: the right stick only with Always");
    g.right_stick_taken = true;
    check(!pointer_want(foot, g, kAlways).can_summon, "the right stick is the item's or the camera's");
    check(!field_needs_stylus(true, true), "Button actions and the selectors: no stylus on foot");
    check(field_needs_stylus(false, true) && field_needs_stylus(true, false), "either off: the stylus is needed");
    // Through the pointer itself.
    Pointer p;
    Pointer::Input in;
    in.right_x = 1.0f, in.can_summon = pointer_want(foot, playing(), kFallback).can_summon;
    p.step(in);
    check(!p.shown(), "Fallback on foot: the pointer stays away");
    in.can_summon = pointer_want(foot, playing(), kAlways).can_summon;
    p.step(in);
    check(p.shown() && p.summoned(), "Always on foot: the pointer comes");
}

// Always is the pointer as it was; Fallback only ever takes away; Off is none. Every signal and gate, both ways.
void test_every_combination() {
    bool InputModeSignals::*const signals[] = {
        &InputModeSignals::overlay_menu, &InputModeSignals::cutscene, &InputModeSignals::spirit_flute,
        &InputModeSignals::minigame, &InputModeSignals::shop, &InputModeSignals::menu_bar, &InputModeSignals::map_chart,
        &InputModeSignals::vehicle, &InputModeSignals::link_free, &InputModeSignals::at_block,
        &InputModeSignals::item_aiming, &InputModeSignals::item_unmapped, &InputModeSignals::dialogue};
    bool PointerGate::*const gates[] = {&PointerGate::pointer_on, &PointerGate::scene, &PointerGate::settled, &PointerGate::live,
                                        &PointerGate::right_stick_taken, &PointerGate::field_needs_stylus};
    bool always = true, less = true, off = true;
    for (unsigned bits = 0; bits < 1u << 19; bits++) {
        InputModeSignals s;
        PointerGate g;
        for (unsigned i = 0; i < 13; i++) s.*signals[i] = bits >> i & 1;
        for (unsigned i = 0; i < 6; i++) g.*gates[i] = bits >> (13 + i) & 1;
        const bool needed = g.pointer_on && !g.scene &&
                            ((!s.link_free && !s.at_block && !s.vehicle && !s.menu_bar && g.settled) || s.item_unmapped);
        const bool summon = g.pointer_on && g.live && !g.right_stick_taken;
        const PointerWant a = pointer_want(s, g, kAlways), f = pointer_want(s, g, kFallback), o = pointer_want(s, g, kOff);
        always &= a.needed == needed && a.can_summon == summon;
        less &= (!f.needed || a.needed) && (!f.can_summon || a.can_summon);
        off &= !o.needed && !o.can_summon;
    }
    check(always, "Always: as before the setting");
    check(less, "Fallback: never more than Always");
    check(off, "Off: never");
}

void test_screen_press() {
    ScreenPress p;
    p.b = true, p.screen = 55, p.link_free = true, p.pad = true, p.stylus = 1;
    check(screen_press_line(p) == "screen: B on touch screen 55: left to the game (controller seen, Controls Auto, "
                                  "Virtual stylus 1, pointer hidden, Link free)", "a B nothing took");
    p.tap = true, p.x = 15, p.y = 175, p.pointer = true, p.controls = 1;
    check(screen_press_line(p) == "screen: B on touch screen 55: tap at 15,175 (controller seen, Controls Controller, "
                                  "Virtual stylus 1, pointer shown, Link free)", "the back arrow");
    p = {}, p.map = true, p.screen = 4, p.finger = true, p.controls = 2;
    check(screen_press_line(p) == "screen: the map button on touch screen 4: not used, a finger or the mouse is down "
                                  "(controller not seen, Controls Touch, Virtual stylus 0, pointer hidden, Link held)", "a finger");
}

void test_buttons_play() {
    check(buttons_play(0, false, true), "Auto, a keyboard alone: its keys play");
    check(buttons_play(0, true, false) && buttons_play(0, true, true), "Auto, a controller");
    check(!buttons_play(0, false, false), "Auto, a phone with no controller: touched");
    check(buttons_play(1, false, false), "Controller: always");
    check(!buttons_play(2, true, true), "Touch: never");
}

}  // namespace

int main() {
    test_buttons_play();
    test_screen_press();
    test_names_and_clamp();
    test_priority();
    test_screens();
    test_summon();
    test_every_combination();
    if (g_failures == 0) return std::printf("test_input_mode: PASS\n"), 0;
    std::fprintf(stderr, "test_input_mode: %d failure(s)\n", g_failures);
    return 1;
}
