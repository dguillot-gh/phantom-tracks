// Spirit Tracks's shops for the controller's shop selector (frontend/src/st_shop.hpp): the wares on the counter, where
// each one is on the touch screen (only on the close-up's frames), the buttons along the bottom, the page arrow.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <vector>

#include "st_shop.hpp"

namespace {
int failures = 0;
#define CHECK(c)                                                                \
    do {                                                                        \
        if (!(c)) {                                                             \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); \
            failures++;                                                         \
        }                                                                       \
    } while (0)

namespace sh = st::shop;

struct Ram {
    std::map<uint32_t, uint32_t> w;
    uint32_t get(uint32_t a) const {
        const auto it = w.find(a & ~3u);
        return it == w.end() ? 0 : it->second;
    }
    void set(uint32_t a, uint32_t v) { w[a & ~3u] = v; }
    static uint32_t q(float f) { return uint32_t(int32_t(std::lround(f * 4096.0f))); }
    sh::Peek peek() {
        return [this](uint32_t a) { return get(a); };
    }
};

constexpr uint32_t kMgr = 0x02100000, kTable = 0x02100100;

// An actor in the table: its profile ID, position, flags (+0x58) and item (+0xE4).
uint32_t actor(Ram& r, int n, uint32_t id, float x, float y, float z, uint32_t flags, int item = 0) {
    const uint32_t a = 0x02110000 + 0x200 * uint32_t(n), prof = a + 0x180;
    r.set(a + 4, Ram::q(x)), r.set(a + 8, Ram::q(y)), r.set(a + 12, Ram::q(z));
    r.set(a + 0x90, prof), r.set(prof + 0x20, id), r.set(a + 0x58, flags), r.set(a + 0xE4, uint32_t(item));
    const uint32_t end = r.get(kMgr + 4);
    r.set(end, a), r.set(kMgr + 4, end + 4);
    return a;
}
Ram counter() {
    Ram r;
    r.set(sh::kActors, kMgr), r.set(kMgr, kTable), r.set(kMgr + 4, kTable);
    return r;
}

// The counter's close-up: a camera at the origin looking straight down. A point (x, -d, z) is at (128 + 128 x / d,
// 96 + 96 z / d).
st::prompt::Matrices close_up() {
    st::prompt::Matrices m;
    m.c[0] = m.c[5] = 1, m.c[7] = -1;
    m.p[0] = m.p[5] = 1, m.p[11] = -1;
    return m;
}
// The shopkeeper's view: a camera 3 back, looking level across the counter. A point (x, y, z) is at
// (128 + 128 x / d, 96 - 96 y / d), d = 3 - z.
st::prompt::Matrices level() {
    st::prompt::Matrices m;
    m.c[0] = m.c[4] = m.c[8] = 1, m.c[11] = -3;
    m.p[0] = m.p[5] = 1, m.p[11] = -1;
    return m;
}

ntr::ObjRect obj(float x, float y, float w, float h, int palette) {
    ntr::ObjRect o;
    o.x0 = x, o.y0 = y, o.x1 = x + w, o.y1 = y + h, o.palette = palette;
    return o;
}

// The wares: SHIT actors shown (+0x58 & 3 == 3), with their items, in the table's order; nothing else.
void wares() {
    Ram r = counter();
    actor(r, 0, 0x4C494E4B, 0, 0, -2, 3);  // (another actor)
    const uint32_t potion = actor(r, 1, sh::kWare, 0, 0, -2, 3, 0x43);
    actor(r, 2, sh::kWare, 0.5f, 0, -2, 1, 0x01);  // (not shown)
    const uint32_t loop = actor(r, 3, sh::kWare, -0.5f, 0.5f, -2, 7, 0x4B);
    std::vector<sh::Ware> w;
    sh::counter_wares(r.peek(), w);
    CHECK(w.size() == 2 && w[0].actor == potion && w[0].item == 0x43 && w[1].actor == loop && w[1].item == 0x4B);
    CHECK(std::fabs(w[1].x + 0.5f) < 1e-3f && std::fabs(w[1].y - 0.5f) < 1e-3f && std::fabs(w[1].z + 2) < 1e-3f);
    Ram none;  // (no actor table)
    sh::counter_wares(none.peek(), w);
    CHECK(w.empty());
}

// One held up: lifted above the others (0.05 or more); none with fewer than two wares to compare.
void raised() {
    std::vector<sh::Ware> w{{1, 0, 0, 0.3f, -1}, {2, 0, 1, 0.3f, -1}, {3, 0, 2, 0.32f, -1}};
    CHECK(!sh::ware_raised(w));
    w[1].y = 0.6f;
    CHECK(sh::ware_raised(w));
    CHECK(!sh::ware_raised({{1, 0, 0, 0.9f, -1}}));
    // The last ware left: told by the counter's height seen before.
    sh::Rest rest;
    CHECK(std::isnan(rest.frame({})));
    CHECK(rest.frame({{1, 0, 0, 0.3f, -1}, {2, 0, 1, 0.3f, -1}}) == 0.3f);
    const std::vector<sh::Ware> one{{2, 0, 1, 0.6f, -1}};
    CHECK(sh::ware_raised(one, rest.frame(one)));
    const std::vector<sh::Ware> down{{2, 0, 1, 0.3f, -1}};
    CHECK(!sh::ware_raised(down, rest.frame(down)));
    CHECK(std::isnan(rest.frame({})));  // (away from the counter: forgotten)
    CHECK(!sh::ware_raised(one, rest.frame(one)));  // (first seen raised: nothing to compare with)
}

// A ware picked up, as the buttons came in the game: the choosing's Quit a moment more, none, then Quit and Buy; Buy
// refused: Quit alone, until the ware is back on the counter.
void turned_down() {
    sh::TurnedDown t;
    CHECK(!t.frame(false, 1));
    for (int i = 0; i < 4; i++) CHECK(!t.frame(true, 1));
    for (int i = 0; i < 8; i++) CHECK(!t.frame(true, 0));
    CHECK(!t.frame(true, 2));
    CHECK(t.frame(true, 1) && t.frame(true, 1));
    CHECK(!t.frame(false, 1));
    CHECK(!t.frame(true, 1));  // (the next one picked up)
    CHECK(!t.frame(true, 0) && t.frame(true, 1));  // (refused at once, Buy never shown)
}

// Their places: taken on the close-up's frames, kept through the other camera's (even where that one has every ware on
// the screen too, as in the Goron Village), stale after kStale frames without the close-up, gone with the wares.
void places() {
    std::vector<sh::Ware> w{{0x10, 0x43, 0, -2, 0}, {0x20, 0x4B, -1, -2, -0.5f}};
    const st::prompt::Matrices close = close_up(), other = level();
    CHECK(sh::close_up(close) && !sh::close_up(other));
    for (const sh::Ware& i : w) {  // (the other has them all on the screen: 128, 160 and 91, 151)
        float x = 0, y = 0;
        CHECK(st::prompt::project(other, i.x, i.y, i.z, x, y) && x > 4 && x < 252 && y > 4 && y < 188);
    }
    sh::Places p;
    CHECK(!p.fresh());
    p.frame(w, &other);
    CHECK(!p.fresh());
    p.frame(w, &close);
    CHECK(p.fresh() && p.places().size() == 2);
    const auto at = [&p](size_t i, uint32_t actor, float x, float y) {
        return p.places()[i].actor == actor && std::fabs(p.places()[i].x - x) < 0.01f &&
               std::fabs(p.places()[i].y - y) < 0.01f;
    };
    CHECK(at(0, 0x10, 128, 96) && at(1, 0x20, 64, 72));
    for (int i = 0; i < sh::Places::kStale; i++) {  // (alternate frames: they stay where the close-up has them)
        p.frame(w, i % 2 ? &close : &other);
        CHECK(p.fresh() && at(0, 0x10, 128, 96) && at(1, 0x20, 64, 72));
    }
    for (int i = 0; i < sh::Places::kStale; i++) p.frame(w, &other);
    CHECK(p.fresh());
    p.frame(w, &other);
    CHECK(!p.fresh());  // (no close-up for kStale + 1 frames)
    p.frame(w, nullptr);
    CHECK(!p.fresh());
    p.frame(w, &close);
    CHECK(p.fresh());
    p.frame({}, &close);  // (the wares gone: the counter left)
    CHECK(!p.fresh() && p.places().empty());
}

// The buttons: Quit alone; Quit (left) and Buy (right), each of several sprites; the words' box and small sprites
// are not buttons.
void buttons() {
    sh::Button b[2];
    std::vector<ntr::ObjRect> objs{obj(96, 160, 32, 16, 2), obj(128, 160, 32, 16, 2), obj(96, 176, 32, 8, 2),
                                   obj(4, 4, 16, 16, 3), obj(230, 170, 16, 16, 13)};
    CHECK(sh::buttons(objs, b) == 1 && b[0].x0 == 96 && b[0].x1 == 160 && b[0].y0 == 160 && b[0].y1 == 184);
    objs = {obj(150, 160, 64, 24, 2), obj(40, 160, 32, 24, 2), obj(72, 160, 32, 24, 2)};
    CHECK(sh::buttons(objs, b) == 2 && b[0].x0 == 40 && b[0].x1 == 104 && b[1].x0 == 150 && b[1].x1 == 214);
    objs = {obj(0, 100, 256, 64, 14)};  // (a message box: starts above y 140)
    CHECK(sh::buttons(objs, b) == 0);
    objs = {obj(0, 150, 256, 40, 14)};  // (a box across the bottom: too wide for a button)
    CHECK(sh::buttons(objs, b) == 0);
}

// The page arrow: palette 13, 16 x 16, in the bottom right corner, whatever its tile; held a few frames.
void page() {
    CHECK(sh::page_arrow({obj(232, 172, 16, 16, 13)}));
    CHECK(!sh::page_arrow({obj(232, 172, 16, 16, 12)}));
    CHECK(!sh::page_arrow({obj(100, 172, 16, 16, 13)}));
    CHECK(!sh::page_arrow({obj(232, 40, 16, 16, 13)}));
    sh::PageWait w;
    CHECK(w.frame(true));
    for (int i = 0; i < sh::PageWait::kHold - 1; i++) CHECK(w.frame(false));
    CHECK(!w.frame(false));
}
}  // namespace

int main() {
    wares();
    raised();
    turned_down();
    places();
    buttons();
    page();
    if (failures == 0) std::printf("test_st_shop: all passed\n");
    return failures == 0 ? 0 : 1;
}
