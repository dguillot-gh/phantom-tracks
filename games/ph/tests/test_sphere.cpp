// The Phantom Sphere's hourglass drawn by itself (frontend/src/ph_sphere.hpp), against a made-up game that keeps the real
// one's rules: the icon acts as the pen goes up and shuts an open drawing, the drawing is read every second frame, keeps
// its last 40 points and is taken once the whole hourglass is in them.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <map>

#include "ph_sphere.hpp"

static int failures = 0;
#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                      \
        }                                                                    \
    } while (0)

using namespace ph::sphere;

struct Game {
    View v;
    int stop_time = 180, tick = 0, down = 0, opening = 0, taps = 0, accepts = 0, touched = 0;
    bool judge = true, answers = true;  // (false: no drawing is ever good enough; the icon does nothing)
    ntr::TouchPoint last;
    std::deque<ntr::TouchPoint> points;
    Game() { v.here = v.given = true, v.charges = 1; }
    void frame(const ntr::TouchPoint& t) {
        touched += t.on;
        if (last.on && !t.on && std::abs(last.x - kIconX) < 16 && std::abs(last.y - kIconY) < 16 && !v.shut && v.stopped <= 0) {
            taps++;
            if (v.open) v.open = false;
            else if (answers && v.charges > 0) opening = 4;
        }
        if (opening > 0 && --opening == 0) v.open = true, points.clear();
        if (down > 0) down--;  // (Link knocked down: nothing is taken)
        ++tick;
        if (v.stopped > 0 && (tick & 1) && --v.stopped == 0) v.open = false;
        if (v.open && v.stopped <= 0 && (tick & 1)) {
            if (!t.on) points.clear();
            else points.push_back(t);
            if (points.size() > 40) points.pop_front();
            if (judge && down == 0 && drawn()) v.stopped = stop_time, v.charges--, accepts++;
        }
        last = t;
    }
    // All four corners reached in the points kept, in the hourglass's order, and back at the first.
    bool drawn() const {
        constexpr int kAt[5][2] = {{83, 46}, {173, 46}, {83, 146}, {173, 146}, {83, 46}};
        int next = 0;
        for (const ntr::TouchPoint& p : points) {
            if (p.x < 13 || p.x >= 243 || p.y < 30 || p.y >= 162) return false;
            if (next < 5 && std::hypot(p.x - kAt[next][0], p.y - kAt[next][1]) < 12) next++;
        }
        return next == 5;
    }
};

struct Run {
    Game g;
    AutoDraw d;
    bool on = true, paused = false;
    ntr::TouchPoint finger;
    int frames = 0;
    void go(int n, bool press = false, bool busy = false) {
        for (int i = 0; i < n; i++, frames++) {
            const ntr::TouchPoint pen = d.step({g.v, on, press && i == 0, busy, paused});
            g.frame(d.busy() ? pen : finger);
        }
    }
};

int main() {
    {  // The stroke: inside what the game reads, a point a frame no farther apart than it takes, and short enough to keep.
        const auto s = stroke();
        CHECK(s.size() >= 40 && s.size() <= 76);
        for (size_t i = 0; i < s.size(); i++) {
            CHECK(s[i].on && s[i].x >= 13 && s[i].x < 243 && s[i].y >= 30 && s[i].y < 162);
            if (i) CHECK(std::hypot(s[i].x - s[i - 1].x, s[i].y - s[i - 1].y) <= 16.0);
        }
        CHECK(s.front().x == s.back().x && s.front().y == s.back().y);
    }
    for (const int stop : {180, 210}) {  // The button: one tap, one hourglass, in little over a second; then nothing more.
        Run r;
        r.g.stop_time = stop;
        r.go(1, true);
        r.go(79);
        CHECK(r.g.accepts == 1 && r.g.taps == 1 && r.g.v.stopped > 0 && !r.d.busy());
        const int touched = r.g.touched;
        r.go(500);
        CHECK(r.g.touched == touched && !r.g.v.open);
    }
    {  // The player's own tap on the icon: drawn too, the finger still down or not.
        Run r;
        r.finger = {true, kIconX, kIconY};
        r.go(5);
        r.finger = {};
        r.go(6);
        r.finger = {true, 30, 60};  // (a finger put down meanwhile does not spoil it)
        r.go(70);
        CHECK(r.g.accepts == 1);
    }
    {  // Off, or not in these fights: the stylus is never touched.
        for (int k = 0; k < 6; k++) {
            Run r;
            if (k == 0) r.on = false;
            if (k == 1) r.g.v.here = false;
            if (k == 2) r.g.v.given = false;
            if (k == 3) r.g.v.shut = true;
            if (k == 4) r.g.v.charges = 0;
            if (k == 5) r.g.v.stopped = 100;
            for (int i = 0; i < 5; i++) r.go(10, true);
            CHECK(r.g.touched == 0);
        }
        Run r;
        r.go(10, true, true);  // (another touch sequence playing)
        CHECK(r.g.touched == 0);
    }
    {  // Link knocked down as it is drawn: drawn again, and taken.
        Run r;
        r.g.down = 75;
        r.go(140, true);
        CHECK(r.g.accepts == 1 && r.g.taps == 1);
    }
    {  // The pause screen: the pen is up at once and the player's touch gets through; after it, the drawing starts over.
        for (int at = 12; at < 60; at++) {
            Run r;
            r.go(at, true);
            if (!r.g.v.open || r.g.v.stopped > 0) continue;
            const int touched = r.g.touched;
            r.paused = true, r.go(30);
            CHECK(!r.d.busy() && r.g.touched == touched);
            r.paused = false, r.go(70);
            CHECK(r.g.accepts == 1 && r.g.taps == 1);
        }
    }
    {  // The icon does not answer: given up, no second tap by itself.
        Run r;
        r.g.answers = false;
        r.go(200, true);
        CHECK(r.g.taps == 1 && !r.d.busy());
    }
    {  // Never good enough: three tries, then the drawing is the player's, open as it was; the button tries again.
        Run r;
        r.g.judge = false;
        r.go(300, true);
        CHECK(!r.d.busy() && r.g.v.open && r.g.taps == 1);
        const int touched = r.g.touched;
        r.go(100);
        CHECK(r.g.touched == touched);
        r.g.judge = true;
        r.go(80, true);
        CHECK(r.g.accepts == 1 && r.g.taps == 1);
    }
    {  // Whose the hourglass is, the controller's pointer's or this: the player's with the setting off, else only once given up.
        Run r;
        CHECK(r.d.by_hand(false) && !r.d.by_hand(true));
        r.g.judge = false;
        r.go(1, true);
        while (r.d.busy()) {
            CHECK(!r.d.by_hand(true));
            r.go(1);
        }
        CHECK(r.g.v.open && r.d.by_hand(true));
        r.g.judge = true;
        r.go(1, true);  // (the button tries again)
        CHECK(!r.d.by_hand(true));
        r.go(80);
        CHECK(r.g.accepts == 1);
        r.go(500);
        CHECK(!r.d.by_hand(true));  // (and the next sphere is this one's again)
    }
    {  // Broken off at every frame, by a blow (closed), the clash (shut) or a load: the pen is up at once, and it works again.
        for (int at = 1; at < 70; at++)
            for (int how = 0; how < 3; how++) {
                Run r;
                r.go(at, true);
                if (r.g.v.stopped > 0) continue;
                if (how == 0 && !r.g.v.open) continue;
                r.g.opening = 0, r.g.v.open = false;
                if (how == 1) r.g.v.shut = true;
                if (how == 2) r.d.reset();
                const int touched = r.g.touched;
                r.g.last = {};
                r.go(40);
                CHECK(r.g.touched == touched && !r.d.busy());
                r.g.v.shut = false;
                r.go(80, true);
                CHECK(r.g.accepts == 1);
            }
    }
    {  // LT: pulled it counts at once; with Lock-on on a short pull does, let go. The frame it counts on, or -1.
        const auto when = [](int down, bool tap, int item_from = 1000, float first = 0.0f, float level = 1.0f) {
            LtPress p;
            int at = -1, times = 0;
            p.step(first, true, tap);
            for (int i = 0; i < down + 5; i++)
                if (p.step(i < down ? level : 0.0f, i < item_from, tap)) at = i, times++;
            CHECK(times <= 1);
            return at;
        };
        CHECK(when(4, false) == 0 && when(200, false) == 0);
        CHECK(when(1, true) == 1 && when(4, true) == 4 && when(LtPress::kTap, true) == LtPress::kTap);
        CHECK(when(LtPress::kTap + 1, true) == -1 && when(200, true) == -1);       // (held: Lock-on's)
        CHECK(when(4, false, 0) == -1 && when(4, true, 0) == -1 && when(4, true, 2) == -1);  // (an item held ready)
        CHECK(when(4, false, 1000, 0.5f) == -1 && when(4, true, 1000, 0.5f) == -1);          // (never seen let go)
        CHECK(when(4, false, 1000, 0.0f, 0.5f) == -1 && when(4, true, 1000, 0.0f, 0.5f) == -1);  // (half pulled)
        LtPress p;  // Lock-on switched while LT is down: nothing by itself, and the next pull is right.
        CHECK(!p.step(0, true, true) && !p.step(1, true, true) && !p.step(1, true, false) && !p.step(0, true, false));
        CHECK(p.step(1, true, false) && !p.step(1, true, true) && !p.step(0, true, true));
    }
    {  // The reads: only in the two courses, the class at its place, both releases.
        for (const auto region : {ph::Release::Usa, ph::Release::Europe}) {
            const auto rel = addresses_for(region);
            std::map<uint32_t, uint32_t> ram = {{rel.ui, rel.ui_class}, {rel.ui + 0x40, 7}, {rel.ui + 0x54, 0x00010101},
                                                {kItemManager, 0x02200000}, {0x022000B8, 0x00020000}};
            int reads = 0;
            const auto peek = [&](uint32_t a) { return reads++, ram.count(a) ? ram[a] : 0u; };
            CHECK(!read(peek, 50, rel).here && !read(peek, 0, rel).here && !read(peek, -1, rel).here && reads == 0);
            for (const int course : {kBellum, kBellumbeck}) {
                const View v = read(peek, course, rel);
                CHECK(v.here && v.open && v.given && v.shut && v.charges == 2 && v.stopped == 7);
            }
            ram[rel.ui] = 0;
            CHECK(!read(peek, kBellum, rel).here);
            ram[rel.ui] = rel.ui_class, ram[kItemManager] = 0;
            CHECK(read(peek, kBellum, rel).charges == 0);
        }
    }
    if (failures) return std::fprintf(stderr, "%d failed\n", failures), 1;
    std::puts("sphere: ok");
}
