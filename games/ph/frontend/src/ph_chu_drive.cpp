#include "ph_chu_drive.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#include "ntr/nitro.h"
#include "ph_pad_hooks.hpp"

#define R(n) (c->r[n])

namespace {

// The game's functions (the decomp's names are Europe's addresses). Those of overlay 58 are there only while the Bombchu is
// the chosen item.
struct Addresses {
    uint32_t item;    // -> EquipBombchu*
    uint32_t follow;  // func_ov014_0213ec40: the camera follows it
    uint32_t clear;   // func_ov014_0213eda0: an empty route, open to be drawn
    uint32_t usable;  // IsUsable(1): Link may use one now, and has one
    uint32_t send;    // func_ov058_02199400: makes it, takes one from the count (Thumb)
    uint32_t add;     // func_ov058_02199498(Vec3p*): one more square, tested (Thumb)
    uint32_t state;   // func_ov014_02124d98(actor, state): 2 explodes
};
constexpr Addresses kUsa = {0x0212421C, 0x0213EB9C, 0x0213ECFC, 0x021991E4, 0x02199360, 0x021993F8, 0x02124D18};
constexpr Addresses kEur = {0x0212429C, 0x0213EC40, 0x0213EDA0, 0x02199284, 0x02199400, 0x02199498, 0x02124D98};
const Addresses* A = &kUsa;

constexpr uint32_t kPlayerPos = 0x027E0F94, kPlayerAngle = 0x027E0FAC;
constexpr uint32_t kSendCode = 0xB08FB530, kAddCode = 0xB0FFB5F0;  // their first words
// EquipBombchu: its angle, its state (0 going, 1 being drawn: `add` makes it 1), the squares in the route, where the last one is. The actor: the square it goes to, its angle, its state.
constexpr uint32_t kAngle = 0x04, kMode = 0x14, kCount = 0x18, kLast = 0x2C;
constexpr uint32_t kIndex = 0x174, kActorAngle = 0x78, kState = 0x130;

constexpr int kPress = 4;    // frames a press waits for the game to look (it does so at 30 a second)
int g_go = 0, g_blow = 0;
float g_x = 0, g_y = 0;
int g_idle = 0;             // frames of play since it last moved
uint32_t g_actor = 0;       // the one sent off this way (0: none)
uint32_t g_count = 0;       // its route's squares as this left them
int g_way = 0;
int g_side = 0;              // the side it slides to along a wall (0: none)

bool ram(uint32_t a) { return a >= 0x02000000 && a < 0x02400000 && !(a & 3); }

// A call into the game that leaves every register as it was; its stack is clear of the caller's by `room`.
uint32_t call(NtrCpu* c, uint32_t target, uint32_t r0, uint32_t r1 = 0, uint32_t room = 0) {
    uint32_t saved[16];
    std::memcpy(saved, c->r, sizeof saved);
    const uint32_t flags[5] = {c->n, c->z, c->c, c->v, c->q};
    R(0) = r0, R(1) = r1, R(13) -= room, R(14) = saved[15];
    ntr_call(c, target);
    const uint32_t result = R(0);
    std::memcpy(c->r, saved, sizeof saved);
    c->n = flags[0], c->z = flags[1], c->c = flags[2], c->v = flags[3], c->q = flags[4];
    return result;
}

bool code_there(NtrCpu* c) { return ntr_rd32(c, A->send) == kSendCode && ntr_rd32(c, A->add) == kAddCode; }

// One more square of the route, `way` from x, z. Its height is 0, as the map gives it: the game finds the ground there
// itself, and refuses a point that is higher than 1.2.
bool add(NtrCpu* c, uint32_t equip, uint32_t x, uint32_t z, int way) {
    const uint32_t point = R(13) - 0x20, before = ntr_rd32(c, equip + kCount);
    ntr_wr32(c, point, x + uint32_t(ph::chudrive::step_x(way) * 0x1000));
    ntr_wr32(c, point + 4, 0);
    ntr_wr32(c, point + 8, z + uint32_t(ph::chudrive::step_z(way) * 0x1000));
    call(c, A->add | 1u, equip, point, 0x40);
    return ntr_rd32(c, equip + kCount) > before;
}

}  // namespace

namespace ph::chudrive {

void set_release(bool europe) { A = europe ? &kEur : &kUsa; }

void set_input(bool free, bool go, bool blow, float stick_x, float stick_y) {
    g_go = go ? kPress : std::max(0, g_go - 1), g_blow = blow ? kPress : std::max(0, g_blow - 1), g_x = stick_x, g_y = stick_y;
    if (g_actor && free && ++g_idle > 10) g_actor = 0;  // (gone: exploded, or the room is another)
}

bool running() { return g_actor != 0; }

}  // namespace ph::chudrive

extern "C" void ph_chu_send(NtrCpu* c) {
    if (!g_go) return;
    g_go = 0;
    if (g_actor || !code_there(c)) return;
    const uint32_t equip = call(c, A->item, 0);
    if (!ram(equip) || !(call(c, A->usable, equip, 1) & 0xFF)) return;
    const int facing = int(ntr_rd16(c, kPlayerAngle)) & 0xFFFF;
    g_way = ph::chudrive::eighth(facing);
    call(c, A->clear | 1u, equip);
    const bool first = add(c, equip, ntr_rd32(c, kPlayerPos), ntr_rd32(c, kPlayerPos + 8), g_way);
    if (!first) {  // (a wall at his nose: none is used up)
        if (ph::padhooks::debug()) std::fprintf(stderr, "bombchu: no room to go off that way\n");
        call(c, A->clear | 1u, equip);
        return;
    }
    ntr_wr16(c, equip + kAngle, uint32_t(facing));
    const uint32_t actor = call(c, A->send | 1u, equip);
    if (!ram(actor)) return;
    ntr_wr16(c, actor + kActorAngle, uint32_t(facing));
    call(c, A->follow, equip);
    g_actor = actor, g_idle = 0, g_side = 0, g_count = ntr_rd32(c, equip + kCount);
    if (ph::padhooks::debug()) std::fprintf(stderr, "bombchu: off, way %04x\n", unsigned(g_way));
}

extern "C" void ph_chu_steer(NtrCpu* c) {
    if (!g_actor || R(0) != g_actor || !code_there(c)) return;
    const uint32_t actor = R(0), equip = call(c, A->item, 0);
    if (!ram(equip)) return;
    const uint32_t count = ntr_rd32(c, equip + kCount), index = ntr_rd32(c, actor + kIndex);
    // (another route than the one this made - a save state, one drawn on the map: that one is left alone)
    if (count != g_count || index > count || ntr_rd32(c, actor + kState) != 0) {
        g_actor = 0;
        return;
    }
    g_idle = 0;
    if (g_blow) {
        g_blow = 0;
        call(c, A->state, actor, 2);
        return;
    }
    const int camera = ph::padhooks::last_camera();
    const int want = ph::chudrive::steer(g_way, g_x, g_y, camera < 0 ? 0 : camera);
    if (index < count || count >= uint32_t(ph::chudrive::kRouteMax)) return;
    const uint32_t x = ntr_rd32(c, equip + kLast), z = ntr_rd32(c, equip + kLast + 8);
    // That way, or the two beside it; with the stick at rest only straight on (it runs into the wall, as a drawn one does).
    const int turn = ph::chudrive::kEighth;
    const bool pushed = std::hypot(g_x, g_y) >= ph::chudrive::kSteer;
    for (const int side : {0, 1, -1}) {
        if (side && (!pushed || side == -g_side)) continue;  // (along a wall it keeps to one side, not to and fro)
        const int way = (want + side * turn) & 0xFFFF;
        if (!add(c, equip, x, z, way)) continue;
        g_way = way, g_side = side;
        break;
    }
    ntr_wr32(c, equip + kMode, 0);  // (still going: the camera only follows it so)
    g_count = ntr_rd32(c, equip + kCount);
}
