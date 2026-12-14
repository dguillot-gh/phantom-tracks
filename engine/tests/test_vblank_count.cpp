// VBlankCountGate (runtime/src/vblank_count.hpp): the ARM9 takes a VBlank IRQ only once the ARM7 has counted that
// VBlank, so a game paced by NitroSDK's VBlank count keeps its tick (issue #204).
#include <cstdint>
#include <cstdio>

#include "vblank_count.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

namespace {

using ntr::VBlankCountGate;
constexpr int kLine = VBlankCountGate::kVBlankLine;

void test_not_live_until_the_count_ticks() {
    VBlankCountGate g;
    CHECK(!g.should_wait(kLine, 0));  // nothing known yet
    g.frame_end(5);
    CHECK(!g.live());
    CHECK(!g.should_wait(kLine, 5));  // one frame end: not known to tick
    g.frame_end(6);
    CHECK(g.live());
    CHECK(g.should_wait(kLine, 6));
}

void test_once_a_frame() {
    VBlankCountGate g;
    g.frame_end(1);
    g.frame_end(2);
    CHECK(g.should_wait(kLine, 2));
    CHECK(!g.should_wait(kLine, 2));  // the wait ran out: not again this frame
    CHECK(!g.should_wait(kLine + 5, 2));
    g.frame_end(3);
    CHECK(g.should_wait(kLine, 3));
}

void test_already_counted() {
    VBlankCountGate g;
    g.frame_end(10);
    g.frame_end(11);
    CHECK(!g.should_wait(kLine, 12));  // the ARM7 got there first: no wait
    CHECK(g.counted(12));
    CHECK(!g.counted(11));
}

void test_not_before_the_vblank_lines() {
    VBlankCountGate g;
    g.frame_end(1);
    g.frame_end(2);
    CHECK(!g.should_wait(kLine - 1, 2));  // last frame's IRQ flag, still set: not this frame's VBlank
    CHECK(g.should_wait(kLine, 2));        // (and that did not use up this frame's decision)
}

void test_stopped_count() {
    VBlankCountGate g;
    g.frame_end(1);
    g.frame_end(2);
    g.frame_end(2);  // asleep, or a game that does not count: no waiting
    CHECK(!g.live());
    CHECK(!g.should_wait(kLine, 2));
}

void test_reset() {
    VBlankCountGate g;
    g.frame_end(1);
    g.frame_end(2);
    g.reset();
    CHECK(!g.live());
    CHECK(!g.should_wait(kLine, 2));
    g.frame_end(40);
    g.frame_end(41);
    CHECK(g.should_wait(kLine, 41));
}

// A model of the game's tick: the game thread sleeps until the VBlank count has gone up by `tick` since the last
// tick, waking at each VBlank IRQ. Before the gate the ARM9 woke ahead of the ARM7's count: the count it read was
// still the old one. Returns the VBlanks a tick took, on average over `frames`.
double vblanks_per_tick(bool gate, int tick, int frames) {
    VBlankCountGate g;
    uint32_t count = 0, last = 0;
    int ticks = 0;
    g.frame_end(count);
    for (int f = 0; f < frames; f++) {
        // The VBlank: the ARM9's IRQ comes first; with the gate it waits for the ARM7.
        uint32_t seen = count;
        if (gate && g.should_wait(kLine, count)) {
            count++;  // the ARM7's handler, run while the ARM9 waits
            seen = count;
        } else {
            seen = count;
            count++;  // the ARM7 counts after the ARM9 has looked
        }
        if (seen - last >= uint32_t(tick)) {
            ticks++;
            last = seen;
        }
        g.frame_end(count);
    }
    return ticks ? double(frames) / ticks : 0.0;
}

void test_tick_kept() {
    // With the gate every wake sees this VBlank counted: the tick is the game's own 2 (or 1) VBlanks.
    const double with = vblanks_per_tick(true, 2, 600);
    CHECK(with > 1.99 && with < 2.02);
    CHECK(vblanks_per_tick(true, 1, 600) < 1.02);
}

}  // namespace

int main() {
    test_not_live_until_the_count_ticks();
    test_once_a_frame();
    test_already_counted();
    test_not_before_the_vblank_lines();
    test_stopped_count();
    test_reset();
    test_tick_kept();
    if (failures) {
        std::fprintf(stderr, "vblank_count: %d check(s) failed\n", failures);
        return 1;
    }
    std::printf("vblank_count: all tests passed\n");
    return 0;
}
