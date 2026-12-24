// Lock-on (frontend/src/ph_lock.hpp): which enemy LT picks, LT again, and when it is let go - on a made-up memory: Link
// in the middle, facing down the map, a camera straight above him.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>

#include "ph_lock.hpp"

using namespace ph;

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

static std::map<uint32_t, uint8_t> memory;
static uint32_t rd(uint32_t a) {
    uint32_t v = 0;
    for (int i = 0; i < 4; i++)
        if (const auto it = memory.find(a + uint32_t(i)); it != memory.end()) v |= uint32_t(it->second) << (8 * i);
    return v;
}
static void wr(uint32_t a, uint32_t v, int n) {
    for (int i = 0; i < n; i++) memory[a + uint32_t(i)] = uint8_t(v >> (8 * i));
}
static void wf(uint32_t a, double v) { wr(a, uint32_t(int32_t(std::lround(v * 4096))), 4); }

constexpr uint32_t kActors = 0x02200000, kTable = 0x02200100, kCam = 0x02210000;
static lock::LockOn on;
static uint64_t now = 0;
static uint32_t actor_at(int i) { return 0x02300000 + 0x400 * uint32_t(i); }

static void start() {
    memory.clear(), on.reset(), now = 1000;
    wr(prompt::kActorManager, kActors, 4), wr(kActors + 0x10, kTable, 4);
    // the camera 20 units up, looking down (rows of right, up, back; the map's down is the screen's), half as wide again
    wr(kCam + 4, 0x1000, 2), wf(kCam + 8, 4.0 / 3), wf(kCam + 0x264, 20);
    wf(kCam + 0x1C, 1), wf(kCam + 0x1C + 24 + 4, -1), wf(kCam + 0x1C + 12 + 8, 1);
}
static uint32_t enemy(int i, double x, double z, double y = 0, uint32_t category = 2) {
    const uint32_t a = actor_at(i);
    wr(kActors, uint32_t(i + 1), 2), wr(kTable + 4 * uint32_t(i), a, 4);
    wr(a + 4, 0x54455354, 4), wr(a + 8, 0x100u + uint32_t(i), 4), wr(a + 0x118, 1, 1), wr(a + 0x11A, 1, 1), wr(a + 0x12C, category, 4);
    wf(a + 0x48, x), wf(a + 0x4C, y), wf(a + 0x50, z), wf(a + 0x80, 0.5), wf(a + 0x88, 0.4);
    return a;
}
static uint32_t frame(bool held, bool able = true, int n = 1) {
    for (int i = 0; i < n; i++) on.frame([](uint32_t a) { return rd(a); }, {held, able, kCam, 0}, ++now);
    return on.actor();
}

int main() {
    // Nothing without LT; nothing there; the nearest, one ahead before one as near behind him.
    start(), enemy(0, 0, 2);
    CHECK(frame(false) == 0);
    CHECK(frame(true) == actor_at(0) && on.shown());
    CHECK(std::abs(on.distance() - 2) < 0.01 && std::abs(on.angle()) < 0.01);
    CHECK(std::abs(on.middle_x() - 128) < 1 && on.middle_y() > 96);
    CHECK(frame(false) == 0);
    start();
    CHECK(frame(true) == 0);
    enemy(0, 0, 2);
    CHECK(frame(true, true, 30) == 0);  // (one that comes later waits for the next press)
    start(), enemy(0, 0, -3), enemy(1, 0, 4);
    CHECK(frame(true) == actor_at(1));
    start(), enemy(0, 0, -1), enemy(1, 0, 4);
    CHECK(frame(true) == actor_at(0));
    CHECK(std::abs(std::abs(on.angle()) - 3.1416) < 0.01);

    // Not someone who is no enemy, one too far, on another floor, or off the screen.
    start(), enemy(0, 0, 2, 0, 5);
    CHECK(frame(true) == 0);
    start(), enemy(0, 0, 9);
    CHECK(frame(true) == 0);
    start(), enemy(0, 0, 2, 3);
    CHECK(frame(true) == 0);
    start(), enemy(0, 0, 8.4), wr(kCam + 4, 0x0800, 2);
    CHECK(frame(true) == 0);

    // LT again soon: the next one, then back; alone: the same. Later: the best again.
    start(), enemy(0, 0, 2), enemy(1, 1, 3);
    CHECK(frame(true) == actor_at(0));
    frame(false, true, 10);
    CHECK(frame(true) == actor_at(1));
    frame(false, true, 10);
    CHECK(frame(true) == actor_at(0));
    frame(false, true, 60);
    CHECK(frame(true) == actor_at(0));
    start(), enemy(0, 0, 2);
    CHECK(frame(true) == actor_at(0));
    frame(false, true, 5);
    CHECK(frame(true) == actor_at(0));

    // Three of them, each in its turn, then round again; and one with its head on (a Stalfos) is one.
    start(), enemy(0, 0, 2), enemy(1, 1, 3), enemy(2, -2, 5);
    for (const int i : {0, 1, 2, 0, 1}) {
        CHECK(frame(true) == actor_at(i));
        frame(false, true, 10);
    }
    start(), enemy(0, 0, 2), enemy(1, 0.2, 2.2), enemy(2, -2, 5);
    for (const int i : {0, 2, 0}) {
        CHECK(frame(true) == actor_at(i));
        frame(false, true, 10);
    }

    // It stays on the one it has though another gets nearer. That one dead: the other; none left: let go, and it does not
    // come back by itself.
    start(), enemy(0, 0, 2), enemy(1, 0, 4);
    CHECK(frame(true) == actor_at(0));
    enemy(1, 0, 1);
    CHECK(frame(true, true, 60) == actor_at(0));
    wr(actor_at(0) + 0x118, 0, 1);
    CHECK(frame(true) == actor_at(1));
    wr(actor_at(1) + 0x118, 0, 1);
    CHECK(frame(true) == 0);
    enemy(1, 0, 1);
    CHECK(frame(true, true, 60) == 0);
    // Another actor in its place (a new room's): gone.
    start(), enemy(0, 0, 2), frame(true), wr(actor_at(0) + 8, 0x999, 4), wr(actor_at(0) + 0x12C, 5, 4);
    CHECK(frame(true) == 0);

    // A blink is not the end; out of sight for long is, and so is too far or too high.
    start(), enemy(0, 0, 2), frame(true), wr(actor_at(0) + 0x11A, 0, 1);
    CHECK(frame(true, true, 10) == actor_at(0) && !on.shown());
    CHECK(frame(true, true, 20) == 0);
    start(), enemy(0, 0, 2), frame(true), enemy(0, 0, 10);
    CHECK(frame(true) == actor_at(0));
    enemy(0, 0, 11.5);
    CHECK(frame(true) == 0);
    start(), enemy(0, 0, 2), frame(true), enemy(0, 0, 2, 4);
    CHECK(frame(true) == 0);

    // A message or a scene: let go, and LT still held does not take it up after.
    start(), enemy(0, 0, 2), frame(true);
    CHECK(frame(true, false) == 0);
    CHECK(frame(true, true, 30) == 0);
    frame(false);
    CHECK(frame(true) == actor_at(0));

    std::fprintf(stderr, failures ? "test_lock: %d failures\n" : "test_lock: all passed\n", failures);
    return failures ? 1 : 0;
}
