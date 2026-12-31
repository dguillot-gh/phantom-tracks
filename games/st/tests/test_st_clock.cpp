// The DS clock setting written into the game's own time (frontend/src/st_clock.hpp).
#include <cstdint>
#include <cstdio>
#include <map>

#include "ntr/clock_date.hpp"
#include "st_clock.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

int main() {
    using namespace st::clock;
    std::tm now{};
    now.tm_year = 126, now.tm_mon = 11, now.tm_mday = 31, now.tm_wday = 4, now.tm_hour = 15, now.tm_min = 37, now.tm_sec = 12;
    for (const Where& at : {kUsa, kEurope}) {
        std::map<uint32_t, uint32_t> m;
        const auto peek = [&](uint32_t a) { return m[a]; };
        const auto poke = [&](uint32_t a, uint32_t v) { m[a] = v; };
        CHECK(!set(now, at, peek, poke) && m[at.time] == 0 && m[at.time + 4] == 0);  // (month 0: not started)
        const uint32_t was[] = {26, 12, 31, 4, 15, 30, 0, 0x55550000u, 1};
        for (uint32_t i = 0; i < 9; i++) m[at.time + i * 4] = was[i];
        m[at.time + 36] = 77;
        m[at.overflows] = 0x00031234u, m[at.overflows + 4] = 0;
        CHECK(set(ntr::ds_clock::wanted(14, 2, now), at, peek, poke));
        const uint32_t want[] = {27, 1, 2, 6, 14, 0, 0, 0x12340000u, 3, 77};  // (nothing past it is touched)
        for (uint32_t i = 0; i < 10; i++) CHECK(m[at.time + i * 4] == want[i]);
        CHECK(set(now, at, peek, poke) && m[at.time] == 26 && m[at.time + 16] == 15 && m[at.time + 24] == 12);  // (back)
    }
    if (failures) return std::fprintf(stderr, "%d checks failed\n", failures), 1;
    std::puts("st_clock: all checks passed");
    return 0;
}
