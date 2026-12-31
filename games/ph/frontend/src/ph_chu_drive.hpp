// "Bombchu: Drive it" (off by default): with a controller or the keyboard the Bombchu goes off from Link's feet without its
// map, and the stick steers it, square by square. The game's own route is fed while it runs: the actor reads the next square
// from it each time it reaches one, and every square is added by the game's own function (EquipBombchu::func_ov058_02199498),
// which tests it as it tests a drawn one. So the game still does the moving, the walls, the holes and the explosion.
#pragma once

#include <cmath>
#include <cstdint>

struct NtrCpu;

namespace ph::chudrive {

constexpr int kRouteMax = 100;    // the squares the game holds
constexpr float kSteer = 0.4f;    // the stick pushed this far steers
constexpr int kEighth = 0x2000;   // an eighth of a turn (0x10000 a turn; 0 down the map, 0x4000 right)

// The way it goes next: the stick's nearest of eight, or straight on with the stick at rest. `way`: the way it goes now;
// `camera`: the way the camera looks. Near the border of two ways it keeps the one it has.
inline int steer(int way, float x, float y, int camera) {
    if (std::hypot(x, y) < kSteer) return way;
    const int want = (int(std::lround(std::atan2(x, y) * (65536.0 / 6.283185307179586))) + camera) & 0xFFFF;
    const int off = int(int16_t(uint16_t(want - way)));
    if (off > -(kEighth / 2 + 0x400) && off < kEighth / 2 + 0x400) return way;
    return ((want + kEighth / 2) / kEighth * kEighth) & 0xFFFF;
}
// The nearest of eight ways.
inline int eighth(int way) { return ((way + kEighth / 2) / kEighth * kEighth) & 0xFFFF; }
// One square that way (-1, 0 or 1 each).
inline int step_x(int way) { const double s = std::sin(way * (6.283185307179586 / 65536.0)); return s > 0.3 ? 1 : s < -0.3 ? -1 : 0; }
inline int step_z(int way) { const double s = std::cos(way * (6.283185307179586 / 65536.0)); return s > 0.3 ? 1 : s < -0.3 ? -1 : 0; }

void set_release(bool europe);
// Each frame, before the game runs. `free`: Link can move (no menu, no scene); `go`: send one off now (the Bombchu is his
// item); `blow`: explode it.
void set_input(bool free, bool go, bool blow, float stick_x, float stick_y);
bool running();  // one sent off this way is on its way (the stick is its, not Link's)

}  // namespace ph::chudrive

extern "C" void ph_chu_send(NtrCpu* c);   // after Link's update
extern "C" void ph_chu_steer(NtrCpu* c);  // before the Bombchu's own (r0: it)
