// Spirit Tracks's push blocks by controller (frontend/src/st_block.hpp, #310): the arrows found among the touch
// screen's sprites (live or greyed), the arrow the stick points at, the spots to let go from, and the hold frame by
// frame. The sprites are the game's own, as measured on the Tower of Spirits' floor 18 (2026-12-21).
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <vector>

#include "st_block.hpp"

namespace {
int failures = 0;
#define CHECK(c)                                                                \
    do {                                                                        \
        if (!(c)) {                                                             \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); \
            failures++;                                                         \
        }                                                                       \
    } while (0)

namespace bk = st::block;
using Objs = std::vector<ntr::ObjRect>;

void add(Objs& v, uint16_t a0, uint16_t a1, uint16_t a2) {
    ntr::ObjRect o;
    if (ntr::obj_rect(a0, a1, a2, o)) v.push_back(o);
}

// The touch screen's buttons on foot (the menu bar's corner, the item button): never arrows.
void hud(Objs& v) {
    add(v, 0x100a, 0x40f1, 0x6100), add(v, 0x100a, 0x40e6, 0x6100), add(v, 0x1008, 0x400a, 0x9046);
    add(v, 0x9008, 0x001a, 0x904a), add(v, 0x100b, 0xb00d, 0x60a2), add(v, 0x10fd, 0x900d, 0x60a2);
    add(v, 0x50af, 0x800c, 0x111f), add(v, 0x50ab, 0x9017, 0x1127);
}
// A live arrow above (Link holds the block from the south: a push), the frame in palette 7 and the arrow's head in 6.
void live_up(Objs& v) {
    add(v, 0x1022, 0x1080, 0x6098), add(v, 0x1022, 0x0078, 0x6098), add(v, 0x101a, 0x1080, 0x6099);
    add(v, 0x101a, 0x0078, 0x6099), add(v, 0x1022, 0x7080, 0x709a), add(v, 0x1022, 0x6070, 0x709a);
    add(v, 0x1012, 0x5080, 0x709a), add(v, 0x1012, 0x4070, 0x709a), add(v, 0x502c, 0x2070, 0x709e);
    add(v, 0x502c, 0x3080, 0x709e);
}
// A greyed arrow below (the pull: blocked there), palettes 6 and 11.
void grey_down(Objs& v) {
    add(v, 0x107b, 0x3080, 0xb098), add(v, 0x107b, 0x2078, 0xb098), add(v, 0x1083, 0x3080, 0xb099);
    add(v, 0x1083, 0x2078, 0xb099), add(v, 0x1083, 0x7080, 0x609a), add(v, 0x1083, 0x6070, 0x609a);
    add(v, 0x1073, 0x5080, 0x609a), add(v, 0x1073, 0x4070, 0x609a);
}
// The same arrow below, live (after a push the block can come back), all in palette 7 as the game draws it then.
void live_down(Objs& v) {
    add(v, 0x107b, 0x3080, 0x7098), add(v, 0x107b, 0x2078, 0x7098), add(v, 0x1083, 0x3080, 0x7099);
    add(v, 0x1083, 0x2078, 0x7099), add(v, 0x1083, 0x7080, 0x709a), add(v, 0x1083, 0x6070, 0x709a);
    add(v, 0x1073, 0x5080, 0x709a), add(v, 0x1073, 0x4070, 0x709a);
}
constexpr float kLx = 128, kLy = 94;  // (Link, as st::link_on_screen has him there)

void arrows() {
    Objs v;
    hud(v);
    bk::Arrow a[bk::kMaxArrows];
    CHECK(bk::find_arrows(v, kLx, kLy, a) == 0);  // (no hold: nothing but the buttons)
    live_up(v), grey_down(v);
    const int n = bk::find_arrows(v, kLx, kLy, a);
    CHECK(n == 2);
    int up = -1, down = -1;
    for (int i = 0; i < n; i++) (a[i].y < kLy ? up : down) = i;
    CHECK(up >= 0 && down >= 0);
    if (up < 0 || down < 0) return;
    CHECK(std::fabs(a[up].x - 128) < 1 && std::fabs(a[up].y - 34) < 2 && a[up].live);
    CHECK(std::fabs(a[down].x - 128) < 1 && std::fabs(a[down].y - 131) < 1 && !a[down].live);
    // (too far from Link: someone else's sprites)
    CHECK(bk::find_arrows(v, 128, 250, a) == 0);
}

void pick() {
    Objs v;
    live_up(v), grey_down(v);
    bk::Arrow a[bk::kMaxArrows];
    const int n = bk::find_arrows(v, kLx, kLy, a);
    const int k = bk::pick(a, n, kLx, kLy, 0, -1);
    CHECK(k >= 0 && a[k].y < kLy);
    CHECK(bk::pick(a, n, kLx, kLy, 0.3f, -1) == k);   // (near enough that way)
    CHECK(bk::pick(a, n, kLx, kLy, 0, 1) == -1);      // (the greyed one: never tapped)
    CHECK(bk::pick(a, n, kLx, kLy, 1, 0) == -1);      // (no arrow to the side)
    CHECK(bk::pick(a, n, kLx, kLy, 0, 0) == -1);
    Objs w;
    live_up(w), live_down(w);
    const int m = bk::find_arrows(w, kLx, kLy, a);
    const int d = bk::pick(a, m, kLx, kLy, 0, 1);
    CHECK(d >= 0 && a[d].y > kLy && a[d].live);
}

void release() {
    Objs v;
    hud(v), live_up(v), grey_down(v);
    bk::Arrow a[bk::kMaxArrows];
    const int n = bk::find_arrows(v, kLx, kLy, a);
    int k = 0, seen = 0;
    float x, y, px = -1, py = -1;
    while (bk::release_spot(k, kLx, kLy, a, n, v, x, y)) {
        seen++;
        CHECK(x >= 8 && x <= 247 && y >= 8 && y <= 183);
        for (int i = 0; i < n; i++) CHECK((x - a[i].x) * (x - a[i].x) + (y - a[i].y) * (y - a[i].y) >= 400);
        CHECK(std::hypot(x - kLx, y - kLy) < 60);
        CHECK(x != px || y != py);
        px = x, py = y;
    }
    CHECK(seen >= 6);
    // (the first: beside Link, not toward the block nor onto the arrow behind him - the game's own let go, measured:
    // 32 px to his side)
    k = 0;
    CHECK(bk::release_spot(k, kLx, kLy, a, n, v, x, y));
    CHECK(std::fabs(x - kLx) > 25 && std::fabs(y - kLy) < 12);
}

// One frame of the hold with these sprites and the stick.
bk::Hold::Out step(bk::Hold& h, const Objs& v, float sx, float sy, bool a = false, bool b = false, bool busy = false) {
    bk::Hold::In in;
    in.objs = &v, in.link = true, in.lx = kLx, in.ly = kLy, in.sx = sx, in.sy = sy, in.a = a, in.b = b, in.busy = busy;
    return h.frame(in);
}

void hold() {
    Objs none, both, slide;
    hud(none);
    hud(both), live_up(both), grey_down(both);
    hud(slide), live_up(slide);  // (sliding: only the arrow tapped stays)
    bk::Hold h;
    CHECK(!step(h, none, 0, -1).active);  // (no arrows: the stick is Link's)
    bk::Hold::Out o = step(h, both, 0, 0);
    CHECK(o.active && !o.touch);
    o = step(h, both, 0, 1);  // (toward the greyed arrow: nothing)
    CHECK(o.active && !o.touch);
    o = step(h, both, 0, -1);  // (toward the live one: tapped, briefly)
    CHECK(o.active && o.touch && o.y < kLy && o.frames > 0 && o.frames < 10 && !o.letting_go);
    // While it slides, a stick still held taps nothing; once both arrows are back, the next square.
    int taps = 0;
    for (int i = 0; i < 40; i++) taps += step(h, slide, 0, -1).touch;
    CHECK(taps == 0);
    o = step(h, both, 0, -1);
    CHECK(o.touch);
    for (int i = 0; i < bk::Hold::kSettle - 1; i++) CHECK(!step(h, both, 0, -1).touch);
    // A touch sequence still playing: no tap; Select held (its D-pad opens the game's screens): none either.
    bk::Hold g;
    step(g, both, 0, 0);
    CHECK(!step(g, both, 0, -1, false, false, true).touch);
    bk::Hold::In in;
    in.objs = &both, in.link = true, in.lx = kLx, in.ly = kLy, in.sy = -1, in.select = true;
    CHECK(g.frame(in).active && !g.frame(in).touch);
}

void let_go() {
    Objs none, both, slide;
    hud(none);
    hud(both), live_up(both), grey_down(both);
    hud(slide), live_up(slide);
    for (int by_a = 0; by_a < 2; by_a++) {
        bk::Hold h;
        step(h, both, 0, 0);
        bk::Hold::Out o = step(h, both, 0, 0, by_a != 0, by_a == 0);
        CHECK(o.active && o.letting_go && !o.touch);
        o = step(h, both, 0, 0);
        CHECK(o.active && o.letting_go && o.touch && o.frames >= 10);  // (the stylus held on the ground beside him)
        const float x = o.x, y = o.y;
        CHECK(std::fabs(x - kLx) > 25);
        // (still holding: the next spot a while later, never the same)
        bool again = false;
        for (int i = 0; i < bk::Hold::kTryEvery + 2 && !again; i++) {
            o = step(h, both, 0, -1);
            if (o.touch) {
                again = true;
                CHECK(o.x != x || o.y != y);
            }
        }
        CHECK(again);
        CHECK(o.letting_go);  // (the stick does not move the block meanwhile)
        // (the arrows gone after a try: he let go)
        int f = 0;
        while (step(h, none, 0, 0).active && f < 20) f++;
        CHECK(f < 8);
        CHECK(!h.active());
    }
    // Let go while the block slides: no tap until it stops (the arrow behind him is away, its place free to tap).
    bk::Hold h;
    step(h, both, 0, 0);
    CHECK(step(h, both, 0, -1).touch);
    step(h, slide, 0, 0, false, true);
    int taps = 0;
    for (int i = 0; i < 40; i++) taps += step(h, slide, 0, 0).touch;
    CHECK(taps == 0);
    bool tapped = false;
    for (int i = 0; i < 4 && !tapped; i++) {
        const bk::Hold::Out o = step(h, both, 0, 0);
        if (o.touch) {
            tapped = true;
            CHECK(o.letting_go);
        }
    }
    CHECK(tapped);
    // Giving up: arrows that never go (a spot he can't walk to every time).
    bk::Hold s;
    step(s, both, 0, 0);
    step(s, both, 0, 0, false, true);
    int n = 0;
    while (step(s, both, 0, 0).active && n < 1000) n++;
    CHECK(n >= bk::Hold::kGiveUp - 2 && n <= bk::Hold::kGiveUp + 2);
}

void paused() {
    Objs both;
    hud(both), live_up(both), grey_down(both);
    bk::Hold h;
    bk::Hold::In p;
    p.paused = true;
    CHECK(!h.frame(p).active);  // (paused with no hold: nothing)
    step(h, both, 0, 0);
    for (int i = 0; i < bk::Hold::kPause; i++) CHECK(h.frame(p).active);  // (Link not free a moment: still its keys)
    CHECK(!h.frame(p).active);  // (too long: over)
    CHECK(!h.active());
    // (and a hold lost from sight a moment longer than the slide's gap ends by itself)
    Objs none;
    hud(none);
    bk::Hold g;
    step(g, both, 0, 0);
    int f = 0;
    while (step(g, none, 0, 0).active && f < 100) f++;
    CHECK(f == bk::Hold::kGone);
}
}  // namespace

int main() {
    arrows();
    pick();
    release();
    hold();
    let_go();
    paused();
    if (failures == 0) std::printf("test_st_block: all passed\n");
    return failures == 0 ? 0 : 1;
}
