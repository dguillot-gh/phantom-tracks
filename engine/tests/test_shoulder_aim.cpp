// The over-shoulder bow aim (frontend/src/shoulder_aim.hpp): the camera comes in behind Link whichever way he aims, turns
// no faster than it may, ends where the push pointed (no chase), and goes back to the player's own view without a jump.
#include "shoulder_aim.hpp"

#include <cstdio>

using namespace ntr::shoulder;
static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

static float len(Vec v) { return std::sqrt(dot(v, v)); }
static bool near(float a, float b, float e = 0.02f) { return std::fabs(a - b) <= e; }
static bool same_way(float a, float b, float e = 0.02f) { return std::fabs(wrap(a - b)) <= e; }
static const Vec link{5, 0, -3};
static const ntr::lowcam::Walls open_land;
static void test_next() {  // a push to where nobody is in the picture: the nearest one that way, whoever is not that way left out
    CHECK(suits(0, -3, kPi) > 0 && suits(0, -3, kPi) < suits(0, -6, kPi) && suits(0, -3, kPi) < suits(2, -3, kPi));
    CHECK(suits(0, 3, kPi) < 0 && suits(5, 0, kPi) < 0 && suits(-5, 0, -kPi / 2) > 0);
}
// Spirit Tracks's own view: 43 degrees down, 29 away, half the lens 6 degrees.
static Shot game() {
    const Vec look = link + Vec{0, 0.3f, 0};
    return {look + ntr::lowcam::back(43 * kDeg, 0) * 29.0f, look, 6 * kDeg};
}
// `n` frames; how far the camera turned at most in one of them.
static float run(Aim& a, bool on, float free_turn, int n) {
    float most = 0;
    for (int i = 0; i < n; i++) {
        const float was = a.turn();
        a.step(on, free_turn);
        most = std::max(most, std::fabs(wrap(a.turn() - was)));
    }
    return most;
}
// Where the camera is from Link, seen along the aim: 1 right behind him, -1 in front of him.
static float behind(Aim& a, Shot s) {
    const Vec d = s.pos - link;
    return -(d.x * std::sin(a.way()) + d.z * std::cos(a.way())) / std::hypot(d.x, d.z);
}

int main() {
    test_next();
    for (int deg = 0; deg < 360; deg += 15) {  // whichever way he faces: behind him, calmly, and there it stays
        Aim a;
        a.start(float(deg) * kDeg);
        CHECK(run(a, true, 0, 150) <= kSpeed * kFrame + 1e-4f);
        CHECK(same_way(a.view(), float(deg) * kDeg + kPi + kSide));
        Shot s;
        for (int i = 0; i < 90; i++) s = a.shot(game(), link, open_land);
        CHECK(behind(a, s) > 0.88f);
        {  // an enemy close before him is to the right of his head in the picture
            const Vec r{std::cos(a.view()), 0, -std::sin(a.view())}, foe{std::sin(a.way()) * 2, 0, std::cos(a.way()) * 2};
            CHECK(dot(r, foe) > 0.45f && dot(r, link - s.look) < -0.7f);
        }
        CHECK(s.pos.y > link.y + 2 && near(s.half_lens, kHalfLens));
        CHECK(run(a, true, 0, 60) < 0.001f);
    }
    {  // the first picture is the player's own view, and so is the last one
        Aim a;
        a.start(0);
        const float free_turn = 70 * kDeg;
        CHECK(!a.busy());
        a.step(true, free_turn);
        CHECK(a.busy() && same_way(a.turn(), free_turn, 0.01f));
        const Shot s = a.shot(game(), link, open_land);
        CHECK(len(s.look - game().look) < 0.05f && near(len(s.pos - s.look), 29.0f, 0.2f));
        run(a, true, free_turn, 120);
        CHECK(run(a, false, free_turn, 150) <= kBackSpeed * kFrame + 1e-4f);
        CHECK(!a.busy() && same_way(a.turn(), free_turn, 0.01f) && !a.has_way());
    }
    {  // a push held: the aim is that way in the world, the camera follows and comes to rest
        Aim a;
        a.start(kPi);  // (up the screen: the camera is behind him already)
        run(a, true, 0, 90);
        CHECK(same_way(a.view(), kSide));
        for (int i = 0; i < 300; i++) a.push(1, 0, false), a.step(true, 0);
        CHECK(same_way(a.way(), 90 * kDeg) && same_way(a.view(), -90 * kDeg + kSide));
        a.push(0, 0, false);
        run(a, true, 0, 60);
        CHECK(same_way(a.way(), 90 * kDeg));
        for (int i = 0; i < 200; i++) a.push(1, 0, false), a.step(true, 0);  // again right: from the new view
        CHECK(same_way(a.way(), 0));
        a.push(0, 0, false);
        for (int i = 0; i < 100; i++) a.push(0, -1, false), a.step(true, 0);  // ahead: stays
        CHECK(same_way(a.way(), 0));
    }
    {  // the keys turn it a little at a time
        Aim a;
        a.start(kPi);
        run(a, true, 0, 90);
        a.push(1, 0, true);
        CHECK(same_way(a.way(), kPi - kKeyTurn, 0.001f));
    }
    {  // the mouse aims in the picture: the camera stays
        Aim a;
        a.start(kPi);
        run(a, true, 0, 90);
        a.mouse(120 * kDeg);
        CHECK(run(a, true, 0, 60) < 0.001f && same_way(a.way(), 120 * kDeg));
    }
    {  // a target that moves round him
        Aim a;
        a.start(0);
        for (int i = 0; i < 300; i++) a.at(float(i) * 0.5f * kDeg), a.step(true, 0);
        CHECK(std::fabs(wrap(a.view() - a.way() - kPi - kSide)) < 6 * kDeg);
    }
    {  // a cliff behind him: in front of it
        ntr::lowcam::Walls w;
        w.add({-20, 0, 0}, {30, 0, 0}, {30, 30, 0});
        w.add({-20, 0, 0}, {30, 30, 0}, {-20, 30, 0});
        Aim a;
        a.start(kPi);
        Shot s;
        for (int i = 0; i < 200; i++) a.step(true, 0), s = a.shot(game(), link, w);
        CHECK(s.pos.z < 0);
        // right at his back: from high up, and never so near that he is out of the picture
        const Vec close{5, 0, -0.6f};
        for (int i = 0; i < 200; i++) a.step(true, 0), s = a.shot(game(), close, w);
        CHECK(len(s.pos - s.look) > 4 && std::asin((s.pos.y - s.look.y) / len(s.pos - s.look)) > 60 * kDeg);
        {  // his feet are still inside the lower edge
            const Vec f = (s.look - s.pos) * (1 / len(s.look - s.pos)), up{0, 1, 0};
            const Vec u = (up - f * dot(up, f)) * (1 / len(up - f * dot(up, f))), to = close - s.pos;
            CHECK(-dot(to, u) < dot(to, f) * std::tan(s.half_lens));
        }
    }
    {  // another map, a state loaded: nothing left of it
        Aim a;
        a.start(1);
        run(a, true, 0, 30);
        a.reset();
        CHECK(!a.busy() && a.weight() == 0 && !a.has_way());
    }
    if (failures) return std::fprintf(stderr, "%d failed\n", failures), 1;
    std::puts("shoulder aim: ok");
    return 0;
}
