// Phantom Hourglass's side of the companion controls (backends/melonds/src/gongoron_ph.cpp) on a made-up memory: when
// Gongoron can be played, the swap's byte, and whom a strike goes for.
#include <cmath>
#include <cstdio>
#include <map>

#include "gongoron_ph.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

using namespace ntr::remaster;
namespace g = ph::gongoron;

namespace {
constexpr uint32_t kLink = 0x02100000, kDatas = 0x02100100, kHisData = 0x02100300, kLinkData = 0x02100200;
constexpr uint32_t kStates = 0x02100400, kState = 0x02100500, kMgr = 0x02100800, kTable = 0x02100900, kActors = 0x02110000;
constexpr uint32_t kHud = 0x02100A00, kParts = 0x02100B00, kPortrait = 0x02100C00;
uint32_t q(double v) { return uint32_t(int32_t(std::lround(v * 4096))); }

struct Game {
    std::map<uint32_t, uint32_t> w;
    int writes = 0;
    uint32_t n = 0;
    g::GongoronAdapter a;
    g::GongoronAdapter::Frame f;

    uint32_t get(uint32_t at) const {
        const auto it = w.find(at);
        return it == w.end() ? 0 : it->second;
    }
    void begin() {
        a.begin({[this](uint32_t at) { return get(at); }, [this](uint32_t at, uint32_t v) { writes++, w[at] = v; }}, f);
    }
    uint32_t add(uint32_t type, uint32_t category, double x, double y, double z, double size = 0.5) {
        const uint32_t at = kActors + 0x400 * n;
        w[kTable + 4 * n++] = at, w[kMgr] = n;
        w[at + 4] = type, w[at + 0x12C] = category, w[at + 0x48] = q(x), w[at + 0x4C] = q(y), w[at + 0x50] = q(z);
        w[at + 0x88] = q(size);
        return at;
    }
    void state(int i, uint32_t sub = 0) { w[0x027E0FD0] = kState + 0x40 * uint32_t(i), w[kState + 0x40 * uint32_t(i) + 4] = sub; }
    CompanionContext ask() { return begin(), a.companion(); }

    // He is played, at the origin facing +z, in the boss's room, and Link waits.
    Game() {
        w[0x027E0FC8] = kLink, w[0x027E0FD8] = kDatas, w[kDatas] = kLinkData, w[kDatas + 4] = kHisData;
        w[0x027E0FCC] = kHisData, w[0x027E0FDC] = kStates, w[0x027E0FE4] = kMgr, w[kMgr + 0x10] = kTable;
        for (uint32_t i = 0; i < 7; i++) w[kStates + 4 * i] = kState + 0x40 * i;
        state(0), add(0x504C444D, 0, 0, 0, 9);
        w[0x027E103C] = kHud, w[kHud + 0x24] = 2u << 16, w[kHud] = kParts, w[kParts + 0x30] = kPortrait, w[kPortrait + 0xA0] = 1u << 24;
        f.build_ok = f.free = true, f.course = g::kDongorongo, f.camera = 0;
    }
};

void gate() {
    Game p;
    CompanionContext c = p.ask();
    CHECK(can_control_companion_now(c) && c.kind == CompanionKind::PhGongoron && c.is_companion_active);
    CHECK(!c.is_rolling && !c.is_busy_or_locked && !c.is_link_mounted && c.available_warp_eyes == 0);
    p.f.course = g::kGoronTemple;
    CHECK(can_control_companion_now(p.ask()));
    p.w[0x027E0FCC] = kLinkData;
    CHECK(can_control_companion_now(p.ask()) && !p.a.companion().is_companion_active);

    const auto closed = [](auto&& change) {
        Game x;
        change(x);
        return !can_control_companion_now(x.ask()) && x.writes == 0;
    };
    CHECK(closed([](Game& x) { x.f.build_ok = false; }));
    CHECK(closed([](Game& x) { x.f.free = false; }));
    CHECK(closed([](Game& x) { x.f.course = 0; }));                     // anywhere else
    CHECK(closed([](Game& x) { x.w[kDatas + 4] = 0; }));                // no Gongoron
    CHECK(closed([](Game& x) { x.w[kActors + 4] = 0x50574253; }));      // he is not in this room
    CHECK(closed([](Game& x) { x.w[0x027E0FD0] = 0x02345678; }));       // a state not known
    CHECK(closed([](Game& x) { x.w[0x027E0FC8] = 0; }));
    CHECK(closed([](Game& x) { x.w[0x027E0FE4] = 0; }));
    CHECK(closed([](Game& x) { x.w.clear(); }));
}

void states() {
    Game p;
    p.state(4, 9);
    CHECK(p.ask().is_rolling);
    p.state(4, 2);
    CHECK(!p.ask().is_rolling);
    p.state(4, 9), p.w[0x027E0FCC] = kLinkData;  // (Link's)
    CHECK(!p.ask().is_rolling);
    p.state(5);
    CHECK(p.ask().is_busy_or_locked);
    p.state(6);
    CHECK(p.ask().is_busy_or_locked);
}

// The game's portrait hidden or not there: no swap, though he can be played.
void no_portrait() {
    const auto quiet = [](auto&& change) {
        Game x;
        change(x);
        const bool can = can_control_companion_now(x.ask());
        x.a.ask_swap();
        return can && x.writes == 0;
    };
    CHECK(!quiet([](Game&) {}));
    CHECK(quiet([](Game& x) { x.w[kPortrait + 0xA0] = 0x00FFFFFF; }));  // (its neighbours do not count)
    CHECK(quiet([](Game& x) { x.w[kHud + 0x24] = 0; }));
    CHECK(quiet([](Game& x) { x.w[kHud + 0x24] = 4u << 16; }));
    CHECK(quiet([](Game& x) { x.w[0x027E103C] = 0; }));
    CHECK(quiet([](Game& x) { x.w[kHud] = 0; }));
    CHECK(quiet([](Game& x) { x.w[kParts + 0x30] = 0; }));
}

void swap() {
    Game p;
    p.w[kLink + 0x5C] = 0xAB000012;
    p.begin(), p.a.ask_swap();
    CHECK(p.get(kLink + 0x5C) == 0xAB000112 && p.writes == 1);  // the one byte
    p.a.ask_swap();
    CHECK(p.writes == 1);  // (asked already)
}

int off(int a, double turns) { return std::abs(int(int16_t(uint16_t(a - int(std::lround(turns * 65536)))))); }

void strike() {
    Game p;  // nobody: straight on, as he faces, or as the stick says
    p.w[0x027E0FAC] = 0x2000, p.begin();
    CHECK(!p.a.strike(0, 0) && p.a.strike_target() == 0 && p.a.strike_angle() == 0x2000);
    CHECK(!p.a.strike(1, 0) && off(p.a.strike_angle(), 0.25) < 8);
    p.a.end_strike();
    CHECK(p.a.strike_angle() == -1);
    p.f.camera = 0x4000, p.begin(), p.a.strike(0, 1);  // (the camera's turn is in it)
    CHECK(off(p.a.strike_angle(), 0.25) < 8);

    Game e;  // the nearest enemy that way
    const uint32_t far_ = e.add(1, 2, 0, 0, 8), near_ = e.add(1, 2, 1, 0, 4);
    e.add(1, 0, 0, 0, 2), e.add(1, 2, 0, 0, -2), e.add(1, 2, 0, 5, 3), e.add(1, 2, 0, 0, 1, 0);  // no enemy, behind, above, no body
    e.begin();
    CHECK(e.a.strike(0, 0) && e.a.strike_target() == near_ && e.a.strike_fresh());
    CHECK(e.a.strike(0, 0) && !e.a.strike_fresh());  // one tap a strike
    e.w[near_ + 0x50] = q(-4);
    CHECK(e.a.strike(0, 0) && e.a.strike_target() == near_);  // the game is at it
    e.a.end_strike();
    CHECK(e.a.strike_target() == 0);
    CHECK(e.a.strike(0, 0) && e.a.strike_target() == far_ && e.a.strike_fresh());
    CHECK(e.writes == 0);

    e.a.end_strike(), e.f.refused = 0, e.begin(), e.a.strike(0, 0);  // one that cannot be tapped: straight on, to the end of it
    e.f.refused = far_, e.w[0x027E0FAC] = 0x100, e.begin();
    CHECK(!e.a.strike(0, 0) && e.a.strike_target() == 0 && !e.a.strike_fresh());
    e.f.refused = 0, e.begin();
    CHECK(!e.a.strike(0, 0) && !e.a.strike(1, 0) && off(e.a.strike_angle(), 0.25) < 8);
    e.a.end_strike();
    CHECK(e.a.strike(0, 0) && e.a.strike_target() == far_);

    Game b;  // a big one counts from its edge; too far is nobody
    const uint32_t boss = b.add(0x50574253, 2, 0, 0, 13, 2);
    b.begin();
    CHECK(b.a.strike(0, 0) && b.a.strike_target() == boss);
    b.a.end_strike(), b.w[boss + 0x50] = q(15);
    CHECK(!b.a.strike(0, 0) && !b.a.strike_fresh());
    b.w[boss + 0x50] = q(9);
    CHECK(b.a.strike(0, 0) && b.a.strike_fresh());  // rolled into reach: a tap now
}
}  // namespace

int main() {
    gate(), states(), no_portrait(), swap(), strike();
    if (failures) return std::fprintf(stderr, "%d failure(s)\n", failures), 1;
    std::puts("gongoron: ok");
    return 0;
}
