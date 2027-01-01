// Lock-on (frontend/src/st_lock.hpp): which enemy LT picks, LT again, and when it is let go - on a made-up memory: Link in
// the middle, facing down the map, a camera straight above him.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>

#include "st_lock.hpp"

using namespace st;

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

static std::map<uint32_t, uint32_t> memory;  // (words)
static uint32_t rd(uint32_t a) {
    const auto it = memory.find(a & ~3u);
    return it == memory.end() ? 0 : it->second;
}
static void wf(uint32_t a, double v) { memory[a] = uint32_t(int32_t(std::lround(v * 4096))); }

constexpr uint32_t kManager = 0x027E0CE4, kLinkRec = 0x027E0CE0;
constexpr uint32_t kActors = 0x02200000, kTable = 0x02200100, kRec = 0x02201000, kLand = 0x02202000, kLinkPos = 0x02203000;
static lock::LockOn on;
static prompt::Matrices cam;
static uint64_t now = 0;
static uint32_t actor_at(int i) { return 0x02300000 + 0x400 * uint32_t(i); }

static void start() {
    memory.clear(), on.reset(), now = 1000;
    memory[kManager] = kActors, memory[kActors] = memory[kActors + 4] = kTable;
    memory[kLinkRec] = kRec, memory[kRec + 0x40] = kLand, memory[kLand + 0x32C] = kLinkPos;
    // the camera 20 units up, looking down: the map's right and down are the screen's; 10 units to its left and right edge
    cam = {};
    cam.c[0] = 1, cam.c[7] = -1, cam.c[5] = 1, cam.c[11] = -20;  // (x: right; z: down; y: towards it)
    cam.p[0] = 2, cam.p[5] = 8.0f / 3, cam.p[10] = -1, cam.p[11] = -1;
}
static uint32_t enemy(int i, double x, double z, double y = 0, uint32_t flags = 0x43) {
    const uint32_t a = actor_at(i), sphere = a + 0x200, profile = a + 0x300;
    memory[kTable + 4 * uint32_t(i)] = a, memory[kActors + 4] = std::max(memory[kActors + 4], kTable + 4 * uint32_t(i + 1));
    wf(a + 4, x), wf(a + 8, y), wf(a + 12, z);
    memory[a + 0x30] = sphere, memory[a + 0x58] = flags, memory[a + 0x90] = profile, memory[profile + 0x20] = 0x54455354;
    wf(sphere + 4, 0.5), wf(sphere + 0xC, 0.4);
    return a;
}
static uint32_t frame(bool held, bool able = true, int n = 1) {
    for (int i = 0; i < n; i++) on.frame([](uint32_t a) { return rd(a); }, prompt::Release{}, &cam, {held, able, 0}, ++now);
    return on.actor();
}

int main() {
    // Nothing without LT, with nothing there, or while it can't; the nearest, one ahead before one as near behind him.
    start();
    CHECK(frame(true) == 0);
    start(), enemy(0, 0, 2);
    CHECK(frame(false) == 0 && frame(true, false) == 0);
    start(), enemy(0, 0, -2.2), enemy(1, 0, 2.5), enemy(2, 0, 5);
    CHECK(frame(true) == actor_at(1));
    CHECK(on.shown() && std::fabs(on.middle_x() - 128) < 1 && on.middle_y() > 96 && on.top_y() != on.middle_y());
    CHECK(std::fabs(on.angle()) < 0.01f && std::fabs(on.distance() - 2.5f) < 0.01f);
    // To his right: a quarter turn. It walks, and the way to it goes with it.
    start(), enemy(0, 3, 0);
    CHECK(frame(true) == actor_at(0) && std::fabs(on.angle() - 1.5708f) < 0.01f);
    wf(actor_at(0) + 4, -3);
    CHECK(frame(true) == actor_at(0) && std::fabs(on.angle() + 1.5708f) < 0.01f);

    // No person or thing (no enemy's flag), none too far, on another floor or off the screen.
    start(), enemy(0, 0, 2, 0, 0x03), enemy(1, 0, 9), enemy(2, 1, 1, 4);
    CHECK(frame(true) == 0);

    // LT again soon: the next one, each in its turn, then round again. Later: the nearest once more.
    start(), enemy(0, 0, 2), enemy(1, 2, 2), enemy(2, -3, 3);
    CHECK(frame(true) == actor_at(0));
    CHECK(frame(false) == 0 && frame(true) == actor_at(1));
    CHECK(frame(false) == 0 && frame(true) == actor_at(2));
    CHECK(frame(false) == 0 && frame(true) != actor_at(2) && on.on());
    frame(false, true, int(lock::kAgain) + 2);
    CHECK(frame(true) == actor_at(0));

    // Beaten: the next best one, or let go with none. LT still held takes no new one by itself.
    start(), enemy(0, 0, 2), enemy(1, 2, 4);
    CHECK(frame(true) == actor_at(0));
    memory[actor_at(0) + 0x58] = 0;
    CHECK(frame(true) == actor_at(1));
    memory[kActors + 4] = kTable;  // (gone from the table)
    CHECK(frame(true) == 0);
    enemy(2, 0, 2);
    CHECK(frame(true, true, 5) == 0);

    // The over-shoulder aim's view shows one side of him: with none left in it, the next one is out of it, but one in it goes first.
    for (const bool around : {false, true}) {
        const auto go = [&] {
            on.frame([](uint32_t a) { return rd(a); }, prompt::Release{}, &cam, {true, true, 0, true, around}, ++now);
            return on.actor();
        };
        start(), enemy(0, 0, 2), enemy(1, 0, 8), enemy(2, -5, -5);  // (the second one: past the lower edge)
        CHECK(go() == actor_at(0));
        memory[actor_at(0) + 0x58] = 0;
        CHECK(go() == actor_at(2));
        memory[actor_at(2) + 0x58] = 0;
        CHECK(go() == (around ? actor_at(1) : 0));
        CHECK(!around || std::fabs(on.distance() - 8) < 0.01f);
    }

    // Unseen for a moment (a blow's blink) it stays, its mark away; for long it is let go. Too far: let go.
    start(), enemy(0, 0, 2);
    CHECK(frame(true) == actor_at(0));
    memory[actor_at(0) + 0x58] = 0x41;
    CHECK(frame(true, true, 10) == actor_at(0) && !on.shown());
    memory[actor_at(0) + 0x58] = 0x43;
    CHECK(frame(true) == actor_at(0) && on.shown());
    memory[actor_at(0) + 0x58] = 0x41;
    CHECK(frame(true, true, int(lock::kUnseen) + 2) == 0);
    start(), enemy(0, 0, 6);
    CHECK(frame(true) == actor_at(0));
    wf(actor_at(0) + 12, 12);
    CHECK(frame(true) == 0);

    // A scene or a talk lets go, and LT held through it takes none back.
    start(), enemy(0, 0, 2);
    CHECK(frame(true) == actor_at(0) && frame(true, false) == 0);
    CHECK(frame(true, true, 3) == 0);

    if (failures == 0) std::printf("st lock: all passed\n");
    return failures ? 1 : 0;
}
