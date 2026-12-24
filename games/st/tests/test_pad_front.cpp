// The A tap in front of Link (frontend/src/st_pad_front.hpp): 30 pixels exactly the way he faces on the
// screen. The eight facings land on the facing ray; a sum past a full turn wraps (the pickup bug: the
// patch's octant compared heading + yaw unwrapped); between the octants the point is the true one, not
// the snapped one.
#include <cmath>
#include <cstdint>
#include <cstdio>

#include "st_pad_front.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

int main() {
    // The eight facings: on the ray, 30 pixels out.
    static const struct {
        uint32_t angle;
        int dx, dy;
    } kWays[] = {{0x0000, 0, 30},   {0x2000, 21, 21},  {0x4000, 30, 0},   {0x6000, 21, -21},
                 {0x8000, 0, -30},  {0xA000, -21, -21}, {0xC000, -30, 0},  {0xE000, -21, 21}};
    for (const auto& w : kWays) {
        int dx = 0, dy = 0;
        st::front_tap_offset(w.angle, dx, dy);
        CHECK(dx == w.dx && dy == w.dy);
        const double r = double(w.angle) * (6.283185307179586 / 65536.0);
        CHECK(std::abs(dx * std::cos(r) - dy * std::sin(r)) < 1.0);        // (on the facing ray)
        CHECK(std::abs(std::hypot(double(dx), double(dy)) - 30.0) < 1.0);  // (30 pixels out)
    }
    // The wrap: heading + yaw past a full turn lands where the wrapped angle does.
    for (uint32_t a = 0; a < 0x10000; a += 0x1000) {
        int dx1 = 0, dy1 = 0, dx2 = 0, dy2 = 0;
        st::front_tap_offset(a, dx1, dy1);
        st::front_tap_offset(a + 0x10000, dx2, dy2);
        CHECK(dx1 == dx2 && dy1 == dy2);
    }
    // Between the octants: 0x1000 (22.5 degrees) is the true point, not a snapped cardinal or diagonal.
    {
        int dx = 0, dy = 0;
        st::front_tap_offset(0x1000, dx, dy);
        CHECK(dx == 11 && dy == 28);
    }
    // A throw: 80 pixels that way, nearer where that leaves the touch screen or meets a corner's button.
    {
        int x = 0, y = 0;
        st::throw_tap_point(128, 96, 1, 0, x, y);
        CHECK(x == 208 && y == 96);
        st::throw_tap_point(128, 120, 0, 1, x, y);
        CHECK(x == 128 && y == 176);
        st::throw_tap_point(200, 96, 1, 0, x, y);
        CHECK(x == 240 && y == 96);
        st::throw_tap_point(180, 80, 0.70711f, -0.70711f, x, y);  // (the item's button, top right)
        CHECK(x <= 211 || y >= 40);
        st::throw_tap_point(240, 96, 1, 0, x, y);  // (never nearer than 24: a tap by him is a drop)
        CHECK(x == 255 && y == 96);
    }
    if (failures) std::fprintf(stderr, "test_pad_front: %d failures\n", failures);
    return failures ? 1 : 0;
}
