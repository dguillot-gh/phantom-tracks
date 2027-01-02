// Letting go of a two-ringed door's ring (st_door.hpp).
#include <cstdio>

#include "st_door.hpp"

static int g_failed = 0;
#define CHECK(c) do { if (!(c)) std::printf("FAIL %d: %s\n", __LINE__, #c), g_failed++; } while (0)

using st::door::Box;
using st::door::Hold;

int main() {
    std::vector<ntr::ObjRect> objs;
    std::vector<Box> avoid;
    Hold::In held;
    held.held = held.link = held.place = true, held.lx = 128, held.ly = 86, held.objs = &objs, held.avoid = &avoid;
    const auto settle = [&](Hold& h, Hold::In in) { for (int i = 0; i < Hold::kFresh; i++) CHECK(!h.frame(in).touch); };
    {  // no ring: nothing
        Hold h;
        Hold::In in = held;
        in.held = false, in.b = true;
        const auto o = h.frame(in);
        CHECK(!o.active && !o.hint && !o.touch);
    }
    for (const bool b : {false, true}) {  // A or B: a tap on the floor behind him
        Hold h;
        settle(h, held);
        Hold::In in = held;
        (b ? in.b : in.a) = true;
        const auto o = h.frame(in);
        CHECK(o.active && o.touch && o.x > 126 && o.x < 130 && o.y > 110);
        for (int i = 1; i < Hold::kTryEvery; i++) CHECK(!h.frame(held).touch);
        const auto again = h.frame(held);  // (he holds on: another spot)
        CHECK(again.touch && (again.x < 120 || again.x > 136));
    }
    {  // the A that took the ring, mashed, does not drop it
        Hold h;
        Hold::In in = held;
        in.a = true;
        CHECK(!h.frame(in).touch);
    }
    {  // Zelda is steered: her B, and her stick, let nothing go - nor the stick still held after it
        Hold h;
        settle(h, held);
        Hold::In in = held;
        in.link = false, in.b = true, in.sy = 1;
        for (int i = 0; i < 60; i++) { const auto o = h.frame(in); CHECK(!o.active && !o.touch); }
        in.link = true, in.b = false;
        for (int i = 0; i < 60; i++) CHECK(!h.frame(in).touch);
        in.sy = 0, h.frame(in), in.sy = 1;  // (at rest, then away)
        int at = -1;
        for (int i = 0; i < 60 && at < 0; i++) if (h.frame(in).touch) at = i;
        CHECK(at == Hold::kAway - 1);
    }
    {  // towards the door or along it: he holds on; a slip away too
        for (const auto& [x, y] : {std::pair{0.f, -1.f}, {1.f, 0.f}, {0.f, 0.5f}}) {
            Hold h;
            settle(h, held);
            Hold::In in = held;
            in.sx = x, in.sy = y;
            for (int i = 0; i < 60; i++) CHECK(!h.frame(in).touch);
        }
        Hold h;
        settle(h, held);
        Hold::In in = held;
        in.sy = 1;
        for (int i = 0; i < Hold::kAway - 1; i++) CHECK(!h.frame(in).touch);
        CHECK(!h.frame(held).touch);
    }
    {  // Zelda right behind him, a button to one side: neither is tapped
        avoid.push_back({112, 90, 144, 140});
        ntr::ObjRect r{};
        r.x0 = 80, r.y0 = 90, r.x1 = 111, r.y1 = 140;
        objs.push_back(r);
        int k = 0, n = 0;
        float x, y;
        while (st::door::release_spot(k, 128, 86, 0, -1, objs, avoid, x, y)) {
            n++;
            CHECK(!(x >= 112 && x < 144 && y >= 90 && y < 140) && !(x >= 78 && x < 113 && y >= 88 && y < 142));
        }
        CHECK(n > 0);
    }
    if (!g_failed) std::printf("st door: ok\n");
    return g_failed != 0;
}
