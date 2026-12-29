// The microphone started again once it has stopped for good (frontend/src/st_mic.hpp).
#include <cstdint>
#include <cstdio>

#include "st_mic.hpp"

namespace {
int failures = 0;
#define CHECK(c)                                                                \
    do {                                                                        \
        if (!(c)) {                                                             \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); \
            failures++;                                                         \
        }                                                                       \
    } while (0)

// How often it is started again over `n` frames asked about every `step`, the sample address moving by `move` a frame.
int starts(st::mic::Watch& w, uint64_t from, int n, int step, bool looping, uint32_t move) {
    int k = 0;
    for (int i = 0; i < n; i += step) k += w.look(from + uint64_t(i), looping, 0x021ABCE0u + (uint32_t(i) * move) % 0x400u);
    return k;
}
}  // namespace

int main() {
    // A healthy one (some 140 bytes a frame, round and round): never touched.
    { st::mic::Watch w; CHECK(starts(w, 100, 2000, 1, true, 140) == 0); }
    { st::mic::Watch w; CHECK(starts(w, 100, 2000, 2, true, 140) == 0); }
    // One that has stopped for good, as in the fault: started again in the first frames, whether asked every frame or
    // every second one.
    { st::mic::Watch w; CHECK(starts(w, 100, 6, 1, true, 0) == 0); CHECK(w.look(106, true, 0x021ABCE0)); }
    { st::mic::Watch w; CHECK(starts(w, 100, 8, 2, true, 0) == 1); }
    // It runs again after that: once was enough. A start refused as well: tried again.
    { st::mic::Watch w; CHECK(starts(w, 100, 7, 1, true, 0) == 1); CHECK(starts(w, 107, 500, 1, true, 140) == 0); }
    { st::mic::Watch w; CHECK(starts(w, 100, 13, 1, true, 0) == 2); }
    // A voice recording that has ended, or the game's microphone off: not ours to start.
    { st::mic::Watch w; CHECK(starts(w, 100, 500, 1, false, 0) == 0); }
    // The same address again after a time nobody asked: by chance, a new look.
    { st::mic::Watch w; CHECK(!w.look(100, true, 0x021ABCE0)); CHECK(!w.look(400, true, 0x021ABCE0)); CHECK(!w.look(401, true, 0x021ABD40)); }
    // Several asking in one frame count as one frame; a frame count that starts over is a new look.
    { st::mic::Watch w; int k = 0; for (int i = 0; i < 50; i++) k += w.look(100, true, 0x021ABCE0); CHECK(k == 0); CHECK(!w.look(3, true, 0x021ABCE0)); }
    if (failures == 0) std::printf("st_mic: all checks passed\n");
    return failures ? 1 : 0;
}
