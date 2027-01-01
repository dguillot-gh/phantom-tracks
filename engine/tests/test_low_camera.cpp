// The low camera's math (frontend/src/low_camera.hpp): Link keeps his size through the wider lens, the top of the picture
// stays below the horizon, and what is in the way brings the camera up or nearer, never through a wall.
#include "low_camera.hpp"

#include <cstdio>

using namespace ntr::lowcam;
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
// A wall from (x0, z0) to (x1, z1), `h` high.
static void wall(Walls& w, float x0, float z0, float x1, float z1, float h) {
    w.add({x0, 0, z0}, {x1, 0, z1}, {x1, h, z1});
    w.add({x0, 0, z0}, {x1, h, z1}, {x0, h, z0});
}
// Spirit Tracks's: 43 degrees down, 28.9 away, half the lens 6 degrees.
static Shot game(Vec link) {
    const Vec look = link + Vec{0, 0.3f, 0};
    return {look + back(43 * kDeg, 0) * 28.9f, look, 6 * kDeg};
}
static Shot settle(LowCamera& cam, const Walls& w, Vec link, float turn, float h, float weight, int n = 300) {
    Shot out;
    for (int i = 0; i < n; i++) CHECK(cam.step(game(link), link, turn, h, weight, w, out));
    return out;
}
static float pitch(const Shot& s) { return std::asin((s.pos.y - s.look.y) / len(s.pos - s.look)); }

int main() {
    const Vec link{5, 0, -3};
    const Walls open;
    {  // no weight: nothing to change
        LowCamera cam;
        Shot out;
        CHECK(!cam.step(game(link), link, 0, 0, 0, open, out));
    }
    {  // the open: 25 degrees, 20 with the stick down; as tall as before; the horizon not in the picture
        LowCamera cam;
        const Shot s = settle(cam, open, link, 0, 0, 1);
        CHECK(near(pitch(s), 25 * kDeg) && near(s.half_lens, kHalfLens, 0.001f));
        CHECK(near(len(s.pos - s.look) * std::tan(s.half_lens), 28.9f * std::tan(6 * kDeg), 0.02f));
        CHECK(near(s.look.x, link.x) && near(s.look.y, link.y + kFocusUp) && near(s.look.z, link.z));
        const Shot low = settle(cam, open, link, 0, -1, 1);
        CHECK(near(pitch(low), 20 * kDeg) && near(pitch(settle(cam, open, link, 0, 1, 1)), kPitchHigh));
        CHECK(kPitchLow >= kHalfLens - 1.01f * kDeg);
    }
    {  // on the way in it starts from the game's own shot
        LowCamera cam;
        Shot out;
        CHECK(cam.step(game(link), link, 0, 0, 0.002f, open, out));
        CHECK(len(out.pos - game(link).pos) < 0.3f && near(out.half_lens, 6 * kDeg, 0.001f));
    }
    {  // turned a quarter: it stands on +x
        LowCamera cam;
        const Shot s = settle(cam, open, link, 90 * kDeg, 0, 1);
        CHECK(s.pos.x > link.x + 5 && near(s.pos.z, link.z));
    }
    {  // a low wall behind him: looked over, not come nearer
        Walls w;
        wall(w, 0, 0, 10, 0, 3.5f);
        LowCamera cam;
        const Shot s = settle(cam, w, link, 0, 0, 1);
        CHECK(pitch(s) > 30 * kDeg && w.free_part(link + Vec{0, kHeadUp, 0}, s.pos) == 1.0f);
    }
    {  // a cliff behind him: nearer, and on his side of it
        Walls w;
        wall(w, -20, 1, 30, 1, 30);
        LowCamera cam;
        const Shot s = settle(cam, w, link, 0, 0, 1);
        CHECK(s.pos.z < 1 && len(s.pos - s.look) >= kNearest - 0.01f);
        CHECK(w.free_part(link + Vec{0, kHeadUp, 0}, s.pos) == 1.0f);
        // the cliff gone from behind him (he walked on): out again, slowly
        Shot out;
        const float before = len(s.pos - s.look);
        CHECK(cam.step(game(link), link, 0, 0, 1, open, out) && len(out.pos - out.look) < before + 0.5f);
        CHECK(len(settle(cam, open, link, 0, 0, 1).pos - s.look) > 7);
        // and a wall come between: soon in front of it, without a jump
        const float far_off = len(out.pos - out.look);
        CHECK(cam.step(game(link), link, 0, 0, 1, w, out) && len(out.pos - out.look) > 0.7f * far_off);
        CHECK(settle(cam, w, link, 0, 0, 1, 60).pos.z < 1);
    }
    {  // seen from either side alike, and a wall in front of him is no matter
        Walls w;
        wall(w, 10, 0, 0, 0, 30);
        CHECK(w.free_part({5, 1, -3}, {5, 1, 3}) < 1 && near(w.free_part({5, 1, 3}, {5, 1, -3}), 0.5f));
        CHECK(w.free_part({5, 1, -3}, {5, 1, -9}) == 1.0f && w.free_part({5, 31, -3}, {5, 31, 3}) == 1.0f);
    }
    {  // another place: there at once
        LowCamera cam;
        settle(cam, open, link, 0, 0, 1);
        const Vec there{-20, 3, 10};
        const Shot s = settle(cam, open, there, 0, 0, 1, 1);
        CHECK(near(s.look.x, there.x) && near(s.look.y, there.y + kFocusUp));
    }
    {  // the matrix: looking along -z from above
        int32_t m[12];
        CHECK(matrix({{0, 0, 10}, {0, 0, 0}, 0.3f}, m));
        CHECK(m[0] == 4096 && m[4] == 4096 && m[8] == 4096 && m[11] == -40960 && m[1] == 0);
        CHECK(!matrix({{0, 9, 0}, {0, 0, 0}, 0.3f}, m));
    }
    if (failures) return std::fprintf(stderr, "%d failed\n", failures), 1;
    std::puts("low camera: ok");
    return 0;
}
