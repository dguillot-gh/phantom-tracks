// ph_temple_time.hpp: the time a chosen floor of the Temple of the Ocean King starts with.
#include <cstdio>
#include <map>
#include <utility>

#include "ph_temple_time.hpp"

static int failures = 0;
#define CHECK(x) do { if (!(x)) std::printf("FAILED %s:%d %s\n", __FILE__, __LINE__, #x), failures++; } while (0)
using namespace ph::temple;

namespace {
constexpr uint32_t kOwned = 25 * 60 * 60;
Sand sand(int seconds, uint32_t owned = kOwned) { return {true, true, 0x02200000, uint32_t(seconds) * 60, owned}; }
struct Game {
    FloorTimes t;
    std::optional<uint32_t> set;
    bool go(int from_course, int from_map, int map, int left, bool jump = false, uint32_t owned = kOwned) {
        for (int i = 0; i < 3; i++) t.exit(from_course, from_map, kFloorsCourse, map, jump);  // (asked more than once)
        t.frame(from_course, from_map, sand(left + 1, owned), set);
        return t.frame(kFloorsCourse, map, sand(left, owned), set);
    }
};

void test_walk() {
    Game g;
    CHECK(!g.go(kHallCourse, 0, 0, 1500) && g.t.counts());
    CHECK(!g.go(37, 0, 1, 1400));                                   // (B1 is the game's own)
    CHECK(g.go(37, 1, 2, 1300) && g.t.used[2] == 200 && !g.set);
    CHECK(!g.go(37, 2, 1, 1250) && g.t.used.size() == 1);           // (back up: no time of its own)
    CHECK(!g.go(37, 1, 2, 1200) && g.t.used[2] == 200);             // (down again on the same visit: not kept)
    CHECK(!g.t.frame(37, 2, sand(900), g.set) && g.t.used[2] == 200);
    CHECK(g.go(37, 7, 9, 800) && g.t.used[9] == 700);               // (B6's red door, past the crest's room)
    g.go(kHallCourse, 0, 0, 1500);
    CHECK(g.go(37, 1, 2, 1200) && g.t.used[2] == 300);              // (the next visit replaces it, slower or not)
}

void test_jump() {
    Game g;
    g.t.used = {{10, 920}, {18, 1490}};
    g.go(kHallCourse, 0, 0, 1500);
    CHECK(!g.go(37, 0, 10, 1490, true) && g.set && *g.set == 580u * 60);  // (9:40)
    CHECK(g.go(37, 10, 11, 500) && g.t.used[11] == 1000 && g.t.used[10] == 920);  // (the floors after it stay honest)
    CHECK((g.go(37, 11, 10, 480), !g.go(37, 9, 10, 400)) && g.t.used[10] == 920);  // (up and down again)
    // Sand won since counts; dawdling on 1F is not given back; a minute at the least.
    g.go(kHallCourse, 0, 0, 1500);
    CHECK((g.go(37, 0, 10, 300, true), g.set && *g.set == 300u * 60));
    g.go(kHallCourse, 0, 0, 1500);
    CHECK((g.go(37, 0, 18, 1490, true), g.set && *g.set == 60u * 60));
    CHECK(start_seconds(kOwned, 920) == 580 && start_seconds(kOwned - 7200, 920) == 460 && start_seconds(30 * 60, 920) == 30);
    // A floor with no time kept: all of it, and nothing kept from there on.
    g.go(kHallCourse, 0, 0, 1500);
    CHECK((g.go(37, 0, 5, 1490, true), !g.set) && !g.go(37, 5, 6, 1400) && !g.t.used.count(6));
}

void test_unknown() {
    Game g;
    CHECK(!g.go(37, 3, 4, 1000) && g.t.used.empty());  // (no way in seen: a state loaded there)
    g.go(kHallCourse, 0, 0, 1500), g.t.forget();
    CHECK(!g.go(37, 1, 2, 1400) && g.t.used.empty());
    g.go(kHallCourse, 0, 0, 1500), g.go(-1, 0, 6, 1500);  // (the developer's warp)
    CHECK(!g.go(37, 6, 7, 1400) && g.t.used.empty());
    g.go(kHallCourse, 0, 0, 1500), g.t.frame(37, 0, sand(600), g.set), g.t.frame(37, 3, sand(1500), g.set);
    CHECK(!g.go(37, 3, 4, 1400));  // (full again out of nothing)
    g.go(kHallCourse, 0, 9, 700);
    CHECK(g.go(37, 9, 10, 650) && g.t.used[10] == 850);  // (the game's own shortcut has its time already)
    // Out of the temple, the temple done, no hourglass yet, a timer not there yet.
    g.t.used.clear(), g.go(kHallCourse, 0, 0, 1500), g.t.frame(11, 0, {}, g.set);
    CHECK(!g.t.counts());
    g.go(kHallCourse, 0, 0, 1500), g.t.exit(37, 1, 37, 2, false);
    Sand s = sand(1400);
    s.running = false;
    CHECK(!g.t.frame(37, 2, s, g.set) && g.t.used.empty());
    g.go(kHallCourse, 0, 0, 1500), g.t.exit(37, 1, 37, 2, false);
    CHECK(!g.t.frame(37, 2, {}, g.set) && g.t.frame(37, 2, sand(1400), g.set) && g.t.used[2] == 100);
}

void test_read() {
    std::map<uint32_t, uint32_t> m{{0x027E0FB4, 0x021BA4DC}, {0x021BA4DC + 0x0C, kOwned}, {0x021BA4DC + 0x12C, 1},
                                   {0x027E103C, 0x021E0000}, {0x021E0024, 3u << 16}, {0x021E0000, 0x021E1000},
                                   {0x021E103C, 0x021E2954}, {0x021E2954 + 0xB0, 60}, {0x021E2954 + 0xB4, 43000},
                                   {0x021E2954 + 0xC0, 1u << 16}};
    const auto peek = [&](uint32_t a) { const auto it = m.find(a); return it == m.end() ? 0u : it->second; };
    const Sand s = read_sand(peek);
    CHECK(s.ok && s.running && s.at == 0x021E2A08 && s.left == 43000 && s.owned == kOwned);
    for (const uint32_t a : {0x027E0FB4u, 0x021BA4DCu + 0x12C, 0x027E103Cu, 0x021E0024u, 0x021E0000u, 0x021E103Cu, 0x021E2954u + 0xB0}) {
        const uint32_t v = std::exchange(m[a], 0u);
        CHECK(!read_sand(peek).ok);
        m[a] = v;
    }
    m[0x021E2954 + 0xB4] = kOwned + 1;
    CHECK(!read_sand(peek).ok);
    CHECK(used_seconds(kOwned, kOwned) == 0 && used_seconds(kOwned, kOwned - 1) == 0 && used_seconds(kOwned, 1) == 1499);
    CHECK(clock_text(580) == "9:40" && clock_text(1500) == "25:00" && clock_text(9) == "0:09");
}
}  // namespace

int main() {
    test_walk(), test_jump(), test_unknown(), test_read();
    if (!failures) std::puts("temple_time: ok");
    return failures != 0;
}
