// Aiming through Link's eyes (frontend/src/eye_aim.hpp): in from the game's own view and back to it without a jump, the view
// turned the way the stick goes, and an arrow that goes where the middle of the picture is.
#include "eye_aim.hpp"

#include <cstdio>

using namespace ntr::eyes;
static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

static float len(Vec v) { return std::sqrt(dot(v, v)); }
static bool near(float a, float b, float e = 0.01f) { return std::fabs(a - b) <= e; }
static const Vec link{5, 0, -3};
static Shot game() {  // Spirit Tracks's: 43 degrees down, 29 away, half the lens 6 degrees
    const Vec look = link + Vec{0, 0.3f, 0};
    return {look + ntr::lowcam::back(43 * kDeg, 0) * 29.0f, look, 6 * kDeg};
}
static Vec sight(const Shot& s) { const Vec d = s.look - s.pos; return d * (1 / len(d)); }

int main() {
    {  // nothing held: the game's own view
        Aim a;
        a.step(false);
        CHECK(!a.busy() && !a.hides_link());
    }
    for (const float way : {0.0f, 1.5f, 3.1f, -2.0f}) {  // in, whichever way he faces: no jump, and at the end his eyes
        Aim a;
        a.start(way);
        Shot was = game();
        for (int i = 0; i < 40; i++) {
            a.step(true);
            const Shot s = a.shot(game(), link);
            CHECK(len(s.pos - was.pos) < 4.0f && std::acos(std::min(1.0f, dot(sight(s), sight(was)))) < 15 * kDeg);
            CHECK(std::fabs(s.half_lens - was.half_lens) < 3 * kDeg);
            was = s;
        }
        CHECK(a.settled() && a.hides_link() && len(was.pos - (link + Vec{0, kHeight, 0})) < 0.01f);
        CHECK(near(was.half_lens, kHalfLens) && len(sight(was) - dir_of(way, 0)) < 0.01f);
        // and back, to the very view the game has
        for (int i = 0; i < 40 && a.busy(); i++) {
            a.step(false);
            const Shot s = a.shot(game(), link);
            CHECK(len(s.pos - was.pos) < 4.0f);
            was = s;
        }
        CHECK(!a.busy() && !a.has_way() && len(was.pos - game().pos) < 0.05f && near(was.half_lens, 6 * kDeg));
    }
    {  // the stick: right is right in the picture, up is up; softly, and not past the limits
        Aim a;
        a.start(0);
        for (int i = 0; i < 20; i++) a.push(1, 0);
        const Shot s{{0, 0, 0}, dir_of(0, 0), kHalfLens};
        int32_t m[12];
        CHECK(ntr::lowcam::matrix(s, m));
        const Vec to = a.dir();
        CHECK(to.x * float(m[0]) + to.y * float(m[1]) + to.z * float(m[2]) > 1000);  // (to the right of where he looked)
        CHECK(near(a.up(), 0));
        for (int i = 0; i < 10; i++) a.push(0, 0);
        const float rest = a.way();
        for (int i = 0; i < 30; i++) a.push(0.1f, 0.1f);
        CHECK(near(a.way(), rest, 0.02f));
        for (int i = 0; i < 300; i++) a.push(0, -1);
        CHECK(near(a.up(), kUpMost));
        for (int i = 0; i < 300; i++) a.push(0, 1);
        CHECK(near(a.up(), -kDownMost));
        Aim b;
        b.look(1, 1);  // (no bow out: nothing to turn)
        CHECK(!b.has_way() && b.way() == 0);
    }
    {  // the arrow: as fast as the game's, up and down with the view, to what is in the middle
        ntr::lowcam::Walls open;
        const Vec eye = link + Vec{0, kHeight, 0};
        for (const float up : {30 * kDeg, 0.0f, -20 * kDeg}) {
            const Vec dir = dir_of(0.7f, up);
            const Flight f = flight(open, eye, dir, 0.75f);
            CHECK(near(len(f.speed), 0.75f, 0.001f) && near(f.speed.y / 0.75f, std::sin(up), 0.02f));
            const float t = 40 / 0.75f;  // (far away it is on the line he looks along)
            CHECK(len(f.from + f.speed * t - (eye + dir * 40)) < 0.6f);
        }
        ntr::lowcam::Walls wall;
        wall.add({-20, 0, 2}, {30, 0, 2}, {30, 9, 2});
        wall.add({-20, 0, 2}, {30, 9, 2}, {-20, 9, 2});
        const Vec dir = dir_of(0, 20 * kDeg);
        const Flight f = flight(wall, eye, dir, 0.75f);
        const float t = (2 - f.from.z) / f.speed.z;
        const Vec hit = f.from + f.speed * t, seen = eye + dir * ((2 - eye.z) / dir.z);
        CHECK(len(hit - seen) < 0.02f);
        const Flight close = flight(wall, {5, 1.25f, 1.8f}, dir_of(0, 0), 0.75f);
        CHECK(close.from.z < 2);  // (never from behind the wall he stands at)
    }
    if (failures) return std::fprintf(stderr, "%d failed\n", failures), 1;
    std::puts("eye aim: ok");
    return 0;
}
