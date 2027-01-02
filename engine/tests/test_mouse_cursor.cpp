// The mouse cursor over the game (mouse_cursor.hpp): when Hide while playing hides it, and that it is never away where
// the mouse has to point.
#include <cstdio>

#include "mouse_cursor.hpp"

namespace {

int g_failures = 0;
void check(bool ok, const char* what) {
    if (!ok) std::fprintf(stderr, "FAIL: %s\n", what), g_failures++;
}

using ntr::InputMode;

void test_needed() {
    for (const InputMode m : {InputMode::Field, InputMode::Vehicle, InputMode::Cutscene}) {
        check(ntr::cursor_not_needed(m, false, false), "played with the buttons");
        check(!ntr::cursor_not_needed(m, false, true), "but something to point at");
    }
    for (const InputMode m : {InputMode::Dialogue, InputMode::Shop, InputMode::MenuBar, InputMode::OverlayMenu, InputMode::SaveScreen,
                              InputMode::MapChart, InputMode::Minigame, InputMode::SpiritFlute, InputMode::Unmapped})
        check(!ntr::cursor_not_needed(m, false, false), "a screen the mouse works");
    check(ntr::cursor_not_needed(InputMode::Field, true, true), "aiming: the game's own mark");
}

ntr::MouseCursor::Input play(uint64_t now) {
    ntr::MouseCursor::Input in;
    in.hide = in.playing = in.not_needed = true, in.said_ms = in.now_ms = now;
    return in;
}

void test_shown() {
    ntr::MouseCursor c;
    auto in = play(1000);
    check(c.step(in), "hidden while playing");
    in.hide = false;
    check(!c.step(in), "the setting on Show: never hidden");
    in = play(1020);
    check(c.step(in), "hidden again");
    in.playing = false;
    check(!c.step(in), "a menu, or the window left: shown at once");
    in = play(1040);
    check(c.step(in), "back in the game: hidden at once");
    in = play(2000), in.said_ms = 1000;
    check(c.step(in), "a slow picture: still hidden");
    in = play(3000), in.said_ms = 1400;
    check(!c.step(in), "no word from the game: shown");
}

void test_moment() {
    ntr::MouseCursor c;
    c.step(play(1000));
    auto in = play(1100);
    in.not_needed = false;
    check(c.step(in), "a moment without Link free: still hidden");
    in.now_ms = in.said_ms = 1290;
    check(c.step(in), "still that moment");
    in.now_ms = in.said_ms = 1301;
    check(!c.step(in), "a screen to point at: shown");
    check(c.step(play(1320)), "gone again: hidden");
    ntr::MouseCursor d;
    in.now_ms = in.said_ms = 100;
    check(!d.step(in), "a screen to point at from the start: never hidden");
}

void test_press() {
    ntr::MouseCursor c;
    c.step(play(1000));
    auto in = play(1100);
    in.press = true;
    check(!c.step(in), "a press of the stylus: shown");
    check(!c.step(play(1200)), "let go: a while longer");
    check(!c.step(play(4000)), "still");
    check(c.step(play(4101)), "then hidden");
    in = play(5000);
    in.press = in.aiming = true;
    check(c.step(in), "a shot is not the stylus");
    in.aiming = false, in.now_ms = in.said_ms = 5100;
    check(c.step(in), "nor the same press held on after it");
    c.step(play(5200));
    in.now_ms = in.said_ms = 5300;
    check(!c.step(in), "the next press is");
}

// Recenter mouse: the touch screen's picture where it is shown, else the window.
void test_middle() {
    const ntr::MousePoint a = ntr::mouse_middle(true, 100, 50, 400, 300, 1920, 1080), b = ntr::mouse_middle(false, 100, 50, 400, 300, 1920, 1080),
                          c = ntr::mouse_middle(true, 0, 0, 0, 0, 1280, 800);
    check(a.x == 300 && a.y == 200, "the picture's middle");
    check(b.x == 960 && b.y == 540, "no picture: the window's middle");
    check(c.x == 640 && c.y == 400, "an empty picture: the window's middle");
}

}  // namespace

int main() {
    test_middle();
    test_needed();
    test_shown();
    test_moment();
    test_press();
    if (g_failures == 0) return std::printf("test_mouse_cursor: PASS\n"), 0;
    std::fprintf(stderr, "test_mouse_cursor: %d failure(s)\n", g_failures);
    return 1;
}
