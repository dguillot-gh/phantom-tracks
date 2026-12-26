// engine/frontend/src/last_input.hpp: whose buttons the hints on the screen name, the controller's or the keyboard's.
#include "last_input.hpp"

#include <cstdio>

namespace {

int g_failures = 0;

void check(bool cond, const char* msg) {
    if (!cond) std::fprintf(stderr, "FAIL: %s\n", msg), g_failures++;
}

void test_buttons_and_keys() {
    ntr::LastInput in;
    check(in.pad(), "nothing used yet: a controller that is there is the player's");
    in.keyboard();
    check(!in.pad(), "a key: the keyboard's names");
    in.pad_button();
    check(in.pad(), "a controller's button: its names again");
}

void test_sticks() {
    ntr::LastInput in;
    in.keyboard();
    for (int v : {0, 900, -2500, 6000, -9000}) in.pad_axis(1, 0, v);
    check(!in.pad(), "an idle stick's drift is not a hand");
    in.pad_axis(1, 1, -32768);
    check(in.pad(), "a stick pushed up");
    in.keyboard();
    in.pad_axis(1, 1, -32000);
    in.pad_axis(1, 1, -30000);
    in.pad_axis(1, 1, -12000);
    in.pad_axis(1, 1, -20000);
    check(!in.pad(), "still held, or stuck there: not used again");
    in.pad_axis(1, 1, 100);
    in.pad_axis(1, 1, 20000);
    check(in.pad(), "let go and pushed again");
    in.keyboard();
    in.pad_axis(2, 1, 20000);
    check(in.pad(), "another controller's own stick");
    in.keyboard();
    in.pad_axis(1, 99, 32767), in.pad_axis(1, -1, 32767);
    check(!in.pad(), "no such axis");
    in.pad_removed(2);
    in.pad_axis(2, 1, 20000);
    check(in.pad(), "plugged in again, it starts afresh");
}

void test_stylus() {
    ntr::LastInput in;
    check(!in.stylus(), "nothing used yet: no finger");
    in.finger();
    check(in.stylus() && in.pad(), "a finger: the stylus's hand, the hints as they were");
    in.pad_button();
    check(!in.stylus(), "a controller's button after it");
    in.mouse();
    check(in.stylus() && !in.pad(), "a mouse button: the stylus's hand, the keyboard's names");
    in.keyboard();
    check(!in.stylus() && !in.pad(), "a key after it");
    in.finger();
    in.pad_axis(1, 0, 3000);
    check(in.stylus(), "a stick's drift is not a hand");
    in.pad_axis(1, 0, 30000);
    check(!in.stylus(), "a stick pushed out is");
}

}  // namespace

int main() {
    test_buttons_and_keys();
    test_stylus();
    test_sticks();
    if (g_failures == 0) return std::printf("test_last_input: PASS\n"), 0;
    std::fprintf(stderr, "test_last_input: %d failure(s)\n", g_failures);
    return 1;
}
