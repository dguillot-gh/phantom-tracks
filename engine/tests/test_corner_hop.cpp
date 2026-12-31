// The direction keys at the corner of a ledge (corner_hop.hpp): when Link's run is turned, which way, and when not.
#include <cstdio>
#include <initializer_list>

#include "corner_hop.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

using ntr::CornerHop;

namespace {

constexpr int kOne = 4096;
constexpr int kDiagonals[] = {0x2000, 0x6000, 0xA000, 0xE000};

// Link stuck at (x, 0) for `n` updates, two frames each, from `frame`: how many ran straight, to one side, to the other.
struct Count {
    int straight = 0, plus = 0, minus = 0, first = -1;
};
Count stuck(CornerHop& h, uint64_t& frame, int way, int n, int32_t x = 0) {
    Count c;
    for (int i = 0; i < n; i++, frame += 2) {
        const int w = h.run(frame, way, x, 0);
        CHECK(w >= 0 && w <= 0xFFFF);
        if (w == way) c.straight++;
        else if (w == ((way + CornerHop::kTurn) & 0xFFFF)) c.plus++;
        else if (w == ((way - CornerHop::kTurn) & 0xFFFF)) c.minus++;
        else CHECK(!"another way");
        if (w != way && c.first < 0) c.first = i;
    }
    return c;
}

}  // namespace

int main() {
    // Stuck on a diagonal: each side once, then straight on for as long as the keys are held.
    for (const int way : kDiagonals) {
        CornerHop h;
        uint64_t f = 100;
        const Count c = stuck(h, f, way, 200);
        CHECK(c.first == CornerHop::kStuck);
        CHECK(c.plus == CornerHop::kTry && c.minus == CornerHop::kTry);
        CHECK(c.straight == 200 - 2 * CornerHop::kTry);
    }
    // The turn is enough for the game: within 36.8 degrees of straight over either edge of a square corner.
    CHECK(0x2000 - CornerHop::kTurn <= int(36.8 / 360 * 0x10000));
    // One key alone is never turned.
    for (const int way : {0x0000, 0x4000, 0x8000, 0xC000}) {
        CornerHop h;
        uint64_t f = 100;
        CHECK(stuck(h, f, way, 50).straight == 50);
    }
    // Running, or sliding along an edge: not stuck.
    for (const int step : {kOne / 6, kOne / 16}) {
        CornerHop h;
        for (int i = 0; i < 100; i++) CHECK(h.run(100 + uint64_t(i) * 2, 0x2000, i * step, 0) == 0x2000);
    }
    // Once both sides were tried they are tried again only away from there...
    {
        CornerHop h;
        uint64_t f = 100;
        stuck(h, f, 0x2000, 40);
        CHECK(stuck(h, f, 0x2000, 40, kOne / 4).straight == 40);
        CHECK(stuck(h, f, 0x2000, 40, kOne).plus == CornerHop::kTry);
    }
    // ... or with other keys, or after something else moved him, or none did for a while.
    {
        CornerHop h;
        uint64_t f = 100;
        stuck(h, f, 0x2000, 40);
        CHECK(stuck(h, f, 0x6000, 40).plus == CornerHop::kTry);
        h.stop();
        CHECK(stuck(h, f, 0x6000, 40).plus == CornerHop::kTry);
        f += 30;
        CHECK(stuck(h, f, 0x6000, 40).first == CornerHop::kStuck);
    }
    // Off the ledge while turned: straight again at once.
    {
        CornerHop h;
        uint64_t f = 100;
        CHECK(stuck(h, f, 0x2000, CornerHop::kStuck + 1).plus == 1);
        CHECK(h.run(f, 0x2000, kOne, kOne) == 0x2000);
    }
    if (failures) return 1;
    std::puts("corner hop: OK");
    return 0;
}
