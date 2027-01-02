// "Bombchu: Drive it" (frontend/src/ph_chu_drive.hpp): which way the stick sends it.
#include <cstdio>

#include "ph_chu_drive.hpp"

static int failures = 0;
#define CHECK(x) ((x) ? void() : (std::fprintf(stderr, "line %d: %s\n", __LINE__, #x), void(failures++)))

int main() {
    using namespace ph::chudrive;
    const int down = 0, right = 0x4000, up = 0x8000, left = 0xC000;
    // The stick at rest, or barely pushed: straight on.
    CHECK(steer(up, 0, 0, 0) == up && steer(left, 0.2f, 0.2f, 0) == left);
    // The four ways and a slanting one; with the camera turned, as the screen shows it.
    CHECK(steer(up, 1, 0, 0) == right && steer(up, -1, 0, 0) == left && steer(up, 0, 1, 0) == down && steer(down, 0, -1, 0) == up);
    CHECK(steer(up, 0.7f, -0.7f, 0) == 0x6000);
    CHECK(steer(up, 0, -1, 0x4000) == left);
    // Near the border of two ways (22.5 degrees off) it keeps the one it has, from either side.
    CHECK(steer(up, 0.42f, -0.91f, 0) == up && steer(0x6000, 0.35f, -0.94f, 0) == 0x6000);
    CHECK(steer(up, 0.57f, -0.82f, 0) == 0x6000);
    // Link's facing to the nearest of eight, round the turn's end too.
    CHECK(eighth(0xFF00) == 0 && eighth(0x5F00) == 0x6000 && eighth(0xEFFF) == 0xE000);
    // One square each way.
    CHECK(step_x(down) == 0 && step_z(down) == 1 && step_x(up) == 0 && step_z(up) == -1);
    CHECK(step_x(right) == 1 && step_z(right) == 0 && step_x(left) == -1 && step_z(left) == 0);
    CHECK(step_x(0x6000) == 1 && step_z(0x6000) == -1 && step_x(0xE000) == -1 && step_z(0xE000) == 1);
    if (!failures) std::puts("test_chu_drive: ALL PASSED");
    return failures ? 1 : 0;
}
