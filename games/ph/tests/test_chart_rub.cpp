// The first sea chart rubbed for a player without a stylus (frontend/src/ph_chart_rub.hpp): only in that scene, only
// once the text is read, over the whole square the game counts, until it is done, and never against a finger.
#include <array>
#include <cstdint>
#include <cstdio>
#include <map>

#include "ph_chart_rub.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

namespace {

using namespace ph::chart_rub;
constexpr uint32_t kTouchMode = 0x027E077C, kMessages = 0x027E0C68;

// The scene's RAM, as the game's code reads it.
struct Ram {
    std::map<uint32_t, uint32_t> w;
    Ram() {
        w[kTouchMode] = w[kTouchMode + 4] = kRubMode;
        w[kMessages + 0x30] = 0x02100000, w[0x0210015C] = 0;
        w[kMapScreens] = 0x02110000, w[0x02110000] = 0x02120000, w[0x02110024] = 0x00010000;
        w[0x02120000 + kScene] = 0x02130000, w[0x02130000] = 0;
        w[kChartObjects] = 0x02140000, w[0x02140010] = 0x02150000;
        w[0x02150004 + 4 * kMark] = 0x02160000, w[0x02160008] = 200, w[0x0216000C] = 150;
    }
    Seen read(ph::Release release = ph::Release::Usa) const {
        return ph::chart_rub::read([this](uint32_t a) {
            const auto it = w.find(a);
            return it == w.end() ? 0u : it->second;
        }, ph::game_memory::for_release(release));
    }
};

void test_read() {
    Ram r;
    Seen s = r.read();
    CHECK(s.rubbing && s.x == 200 && s.y == 150);
    CHECK(r.read(ph::Release::Europe).rubbing);
    CHECK(!r.read(ph::Release::Korea).rubbing);
    Ram kor = r;
    kor.w.erase(kTouchMode + 4);
    kor.w.erase(kMessages + 0x30);
    kor.w[0x027E0778] = kRubMode;
    kor.w[0x027E0C64 + 0x30] = 0x02100000;
    CHECK(kor.read(ph::Release::Korea).rubbing);
    CHECK(!kor.read().rubbing);
    const auto off = [](uint32_t a, uint32_t v) {
        Ram q;
        q.w[a] = v;
        return !q.read().rubbing;
    };
    CHECK(off(kTouchMode, 4));               // another map
    CHECK(off(kTouchMode, 57));              // the dusty chart
    CHECK(off(kTouchMode + 4, 6));           // on its way out
    CHECK(off(0x0210015C, 1));               // a text is up
    CHECK(off(0x02110024, 0x01010000));      // the game takes no drawing
    CHECK(off(0x02110024, 0));               // another screen
    CHECK(off(0x02130000, 0x0100));          // done
    CHECK(off(0x02130000, 0x0001));          // hidden
    CHECK(off(kMapScreens, 0));              // nothing there yet
    CHECK(off(0x02160008, uint32_t(-40)));   // a mark off the screen
    r.w[0x0210015C] = 0xFFFF;                // (the count is signed)
    CHECK(r.read().rubbing);
    // A view that scrolls: twice as large, its centre at 180,140.
    r.w[kChartView] = 0x02170000, r.w[0x02170000] = 0x02180000;
    r.w[0x02180008] = 0x2000, r.w[0x0218000C] = 180 << 12, r.w[0x02180010] = 140 << 12;
    s = r.read();
    CHECK(s.x == 168 && s.y == 116);
}

void test_waits_first() {
    AutoRub rub;
    const Seen s{true, 200, 150};
    for (int i = 0; i < kWaitFrames; i++) CHECK(!rub.step(s, false).on);
    CHECK(rub.step(s, false).on);
    CHECK(!rub.step({}, false).on);  // (done: up at once)
    CHECK(!rub.step(s, false).on);   // (and a new chart waits again)
}

// How much of the game's square the sweep crosses, the game taking a point every `every` frames and drawing a line two
// pixels wide between them.
int covered(int every, int frames, int cx, int cy) {
    AutoRub rub;
    std::array<bool, 256 * 192> px{};
    bool was = false;
    int lx = 0, ly = 0;
    for (int f = 0; f < kWaitFrames + frames; f++) {
        const ntr::TouchPoint t = rub.step({true, cx, cy}, false);
        if (f % every) continue;
        if (t.on && was)
            for (int i = 0; i <= 64; i++) {
                const int x = lx + (t.x - lx) * i / 64, y = ly + (t.y - ly) * i / 64;
                for (int k = 0; k < 4; k++)
                    if (x + (k & 1) < 256 && y + (k >> 1) < 192) px[size_t((y + (k >> 1)) * 256 + x + (k & 1))] = true;
            }
        was = t.on, lx = t.x, ly = t.y;
    }
    int n = 0;
    for (int y = cy - 15; y < cy + 15; y++)
        for (int x = cx - 15; x < cx + 15; x++) n += px[size_t(y * 256 + x)];
    return n * 100 / 900;
}

void test_covers_the_square() {
    for (int every : {1, 2, 3}) {
        CHECK(covered(every, 250, 200, 150) > 92);
        CHECK(covered(every, 250, 238, 174) > 92);  // (in the corner)
    }
}

void test_hand_takes_over() {
    AutoRub rub;
    const Seen s{true, 200, 150};
    for (int i = 0; i < kWaitFrames + 5; i++) rub.step(s, false);
    CHECK(!rub.step(s, true).on);
    for (int i = 0; i < 1000; i++) CHECK(!rub.step(s, true).on);
    for (int i = 0; i < kWaitFrames; i++) CHECK(!rub.step(s, false).on);  // (a button again: after the wait)
    CHECK(rub.step(s, false).on);
}

}  // namespace

int main() {
    test_read();
    test_waits_first();
    test_covers_the_square();
    test_hand_takes_over();
    if (failures) return std::fprintf(stderr, "test_chart_rub: %d failure(s)\n", failures), 1;
    return std::printf("test_chart_rub: PASS\n"), 0;
}
