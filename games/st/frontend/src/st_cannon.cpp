// The train's cannon aimed for the player, and its view turned by the right stick (st_cannon.hpp): hooks in the game's
// own train code (frontend/config/bkip/hooks.txt). Europe, revision 0: every address here is that release's.
#include "st_cannon.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "ntr/recomp.h"
#include "st_hooks.hpp"

namespace {
bool europe0() { return st::train::cannon_supported(); }
// The view (st_train_look): the train's camera, its state while it turns back behind the train by itself (the game asks
// for it, 0x021419C8 bit 0; not turned by a touch then) and its targets' setters (they keep them in its bounds; the
// camera eases towards them, 0x02130928).
constexpr uint32_t kCameraState = 0x0C, kCameraRecentring = 0x021419A8;
constexpr uint32_t kCameraPitch = 0x66, kCameraYaw = 0x68;  // (s16) the targets
constexpr uint32_t kCameraSetPitch = 0x02130740, kCameraSetYaw = 0x02130780;
// The cannon (st_train_cannon).
constexpr uint32_t kCannonAim = 0x020E0224;   // (out: the target's handle, the touch screen object, the touch: a Vec2s,
                                              // out: the point aimed at): a tap on the picture made into a shot
constexpr uint32_t kCannonFire = 0x020E6F78;  // (the train, the point: a VecFx32, the target's handle): each car's weapon
constexpr uint32_t kTrainKind = 0x02106564;   // (0): 1 or 6 -> the cannon's range is 10 units, else 15 (as the aim)
constexpr uint32_t kActorManager = 0x027E0CE4;      // its actors: a vector of Actor*, + 0 to + 8
constexpr uint32_t kMapObjectManager = 0x027E0CE8;  // its map objects: an array of MapObject*, + 0 to + 4
constexpr uint32_t kCameraOwner = 0x027E09BC;       // *(+ 0x0C): the camera (its eye at + 0x34)
constexpr uint32_t kTouchTrain = 0x58;              // the touch screen object's train
// The train's models (*0x027E0D00 + 0xE4: four, the engine's, the cannon's, the passenger car's, the freight car's):
// each names its kind (+ 0x04, "Train/cann" for the cannon) and its train's part set (+ 0x98, 0..7: lord, wood, iron,
// bone, euro, fest, cute, gold, the table at 0x020D8484), which the cannon's sight is drawn after (st_cannon.hpp).
constexpr uint32_t kTrainModels = 0x027E0D00, kTrainModelList = 0xE4, kModelKind = 0x04, kModelSet = 0x98;
constexpr uint32_t kKindCannon = 0x020D845C;        // "Train/cann"

bool ram(uint32_t p) { return p - 0x02000000u < 0x400000u; }

// A call of the game's from a hook with up to four arguments, its stack at `sp` (below the hook's scratch).
uint32_t call_game_at(NtrCpu* c, uint32_t sp, uint32_t fn, uint32_t r0, uint32_t r1, uint32_t r2 = 0, uint32_t r3 = 0) {
    uint32_t saved[16];
    std::memcpy(saved, c->r, sizeof saved);
    c->r[13] = sp & ~7u;
    c->r[0] = r0, c->r[1] = r1, c->r[2] = r2, c->r[3] = r3;
    ntr_call(c, fn);
    const uint32_t ret = c->r[0];
    std::memcpy(c->r, saved, sizeof saved);
    return ret;
}

bool cannon_debug() {
    static const bool on = [] {
        const char* e = std::getenv("ST_CANNON_DEBUG");
        return e && *e && *e != '0';
    }();
    return on;
}
}  // namespace

// Overlay 26 0x02130690 (r0 = the train's camera, r1 = the touch: + 12 down, + 14 x, + 16 y), `instead`: the camera's
// touch handler, called by the train's touch screen code (0x020DE1C0) at each of its updates. While the picture is
// touched (and the camera is not turning back by itself) it turns the view's targets by the touch's distance from the
// screen's middle: the yaw by -5 * (x - 128), the pitch by 5 * (y - 96). Let go, the view stays where it was turned.
// The right stick (st_cannon.hpp, view_x / view_y) does it here as a touch that far out would, through the same setters:
// up to 100 across and 65 up and down, as far as the stick's touch reached before (to the left of the lever and the
// cord, below the timer, above the bar).
extern "C" int st_train_look(NtrCpu* c) {
    const int x = st::train::view_x.load(), y = st::train::view_y.load();
    if (!europe0() || (x == 0 && y == 0)) return 0;
    const uint32_t cam = c->r[0], touch = c->r[1];
    if (!ram(cam) || ntr_rd32(c, cam + kCameraState) == kCameraRecentring) return 0;
    if (ram(touch) && ntr_rd8(c, touch + 12) != 0) return 0;  // (a finger first)
    const int dx = x * 100 / 1000, dy = y * 65 / 1000;
    const int pitch = int16_t(ntr_rd16(c, cam + kCameraPitch)), yaw = int16_t(ntr_rd16(c, cam + kCameraYaw));
    const uint32_t sp = c->r[13] - 64;
    call_game_at(c, sp, kCameraSetPitch, cam, uint32_t(pitch + dy * 5));
    call_game_at(c, sp, kCameraSetYaw, cam, uint32_t(yaw + ((dx * -0x5000) >> 12)));
    return 1;
}

// Overlay 26 0x020E01C0 (r0 = the train's touch screen object), `before`: the game's own, each frame on the train while
// a car carries a weapon (0x020E7E34, the cannon), where it looks for a tap on the picture: a tap is made into a shot
// by its aim (0x020E0224: the actors with + 0x58 bit 0, + 0x4A and a hit sphere at + 0x34, and the map objects with
// + 0x1C bits 0 and 9 and a collision at + 0x10, within its range of the camera, under the touch; the nearest) and its
// fire (0x020E6F78). Here (the Cannon aim setting) the same things, in range and on the picture, are looked at
// through the game's world-to-screen, and the one nearest the middle of the picture, within the aim's zone
// (st::train::kAimRadius), is the target, shown by the frontend; the right trigger fires at its middle, as the aim would have it. With
// none, it fires as a tap on the middle does.
extern "C" void st_train_cannon(NtrCpu* c) {
    if (!europe0() || !st::train::cannon_aim.load()) {
        st::train::target_on = false;
        return;
    }
    const uint32_t touch = c->r[0], train = ntr_rd32(c, touch + kTouchTrain);
    const uint32_t owner = ntr_rd32(c, kCameraOwner);
    const uint32_t cam = ram(owner) ? ntr_rd32(c, owner + 0x0C) : 0;
    if (!ram(train) || !ram(cam)) return;
    st::train::cannon_frame = st::pad_frame();
    {
        int kind = -1;
        if (const uint32_t models = ntr_rd32(c, kTrainModels); ram(models))
            for (uint32_t k = 0; k < 4; k++) {
                const uint32_t m = ntr_rd32(c, models + kTrainModelList + k * 4);
                if (ram(m) && ntr_rd32(c, m + kModelKind) == kKindCannon && ntr_rd32(c, m + kModelSet) < 8)
                    kind = int(ntr_rd32(c, m + kModelSet));
            }
        // (debugging: ST_CANNON_KIND=0..7 shows that part set's sight whatever the train)
        static const int forced = [] {
            const char* e = std::getenv("ST_CANNON_KIND");
            return e && *e ? std::atoi(e) : -1;
        }();
        st::train::cannon_kind = forced >= 0 && forced < 8 ? forced : kind;
    }
    // (scratch below the hook's stack: the world-to-screen's out and point, a collision's offset, the aim's out)
    const uint32_t base = (c->r[13] - 0x100u) & ~7u;
    const uint32_t screen = base, point = base + 0x10, offset = base + 0x20, handle_out = base + 0x40,
                   tap = base + 0x48, aimed = base + 0x50;
    const double range = [&] {
        const uint32_t kind = call_game_at(c, base, kTrainKind, 0, 0);
        return (kind == 1 || kind == 6) ? 10.0 : 15.0;
    }();
    const double eye[3] = {double(int32_t(ntr_rd32(c, cam + 0x34))) / 4096.0,
                           double(int32_t(ntr_rd32(c, cam + 0x38))) / 4096.0,
                           double(int32_t(ntr_rd32(c, cam + 0x3C))) / 4096.0};
    const int extra = st::train::view_extra.load();
    struct Best {
        uint32_t handle = 0;
        int32_t p[3] = {};
        int x = 0, y = 0;
        double score = 1e30;
    } best;
    static uint64_t log_frame = 0;
    const bool log = cannon_debug() && st::pad_frame() >= log_frame + 30;
    if (log) log_frame = st::pad_frame();
    // One candidate: its middle (world, fx32) in range and on the picture.
    auto consider = [&](const char* kind, uint32_t obj, uint32_t handle, const int32_t p[3]) {
        const double dx = p[0] / 4096.0 - eye[0], dy = p[1] / 4096.0 - eye[1], dz = p[2] / 4096.0 - eye[2];
        const double dist = std::sqrt(dx * dx + dy * dy + dz * dz);
        if (dist > range) return;
        for (int k = 0; k < 3; k++) ntr_wr32(c, point + uint32_t(k) * 4, uint32_t(p[k]));
        ntr_wr32(c, screen, 0);
        const bool front = call_game_at(c, base, st::addresses().pad_world_to_screen, cam, screen, point, 1) != 0;
        const int x = int16_t(ntr_rd16(c, screen)), y = int16_t(ntr_rd16(c, screen + 2));
        const bool shown = front && x >= -extra && x < 256 + extra && y >= 0 && y < 192;
        if (log)
            std::fprintf(stderr, "cannon: %s %08X (vtable %08X) at %.2f %.2f %.2f, %.2f units, screen %d,%d%s\n", kind,
                         obj, ntr_rd32(c, obj), p[0] / 4096.0, p[1] / 4096.0, p[2] / 4096.0, dist, x, y,
                         shown ? "" : " (off the picture)");
        if (!shown) return;
        const double score = double(x - 128) * (x - 128) + double(y - 96) * (y - 96);
        if (score > double(st::train::kAimRadius) * st::train::kAimRadius || score >= best.score) return;
        best.handle = handle, best.x = x, best.y = y, best.score = score;
        std::memcpy(best.p, p, sizeof best.p);
    };
    if (const uint32_t mgr = ntr_rd32(c, kActorManager); ram(mgr)) {
        const uint32_t begin = ntr_rd32(c, mgr), end = ntr_rd32(c, mgr + 8);
        for (uint32_t s = begin; ram(s) && s < end && s < begin + 4 * 1024; s += 4) {
            const uint32_t a = ntr_rd32(c, s);
            if (!ram(a) || !(ntr_rd32(c, a + 0x58) & 1) || !ntr_rd8(c, a + 0x4A)) continue;
            const uint32_t sphere = ntr_rd32(c, a + 0x34);
            if (!ram(sphere)) continue;
            int32_t p[3];
            for (int k = 0; k < 3; k++)
                p[k] = int32_t(ntr_rd32(c, a + 4 + uint32_t(k) * 4)) + int32_t(ntr_rd32(c, sphere + uint32_t(k) * 4));
            consider("actor", a, ntr_rd32(c, a + 0x8C), p);
        }
    }
    if (const uint32_t mgr = ntr_rd32(c, kMapObjectManager); ram(mgr)) {
        const uint32_t begin = ntr_rd32(c, mgr), end = ntr_rd32(c, mgr + 4);
        for (uint32_t s = begin; ram(s) && s < end && s < begin + 4 * 1024; s += 4) {
            const uint32_t o = ntr_rd32(c, s);
            if (!ram(o)) continue;
            const uint32_t flags = ntr_rd16(c, o + 0x1C), collision = ntr_rd32(c, o + 0x10);
            if (!(flags & 1) || !(flags & 0x200) || !ram(collision)) continue;
            const uint32_t vtable = ntr_rd32(c, collision);
            if (!ram(vtable)) continue;
            for (uint32_t k = 0; k < 16; k += 4) ntr_wr32(c, offset + k, 0);
            call_game_at(c, base, ntr_rd32(c, vtable + 0x10), collision, offset);  // (its middle, from its place)
            int32_t p[3];
            for (int k = 0; k < 3; k++)
                p[k] = int32_t(ntr_rd32(c, o + 4 + uint32_t(k) * 4)) + int32_t(ntr_rd32(c, offset + uint32_t(k) * 4));
            consider("map object", o, ntr_rd32(c, o + 0x38), p);
        }
    }
    st::train::target_x = best.x, st::train::target_y = best.y;
    st::train::target_on = best.score < 1e30;
    if (!st::train::fire.exchange(false)) return;
    if (best.score < 1e30) {
        for (int k = 0; k < 3; k++) ntr_wr32(c, point + uint32_t(k) * 4, uint32_t(best.p[k]));
        if (cannon_debug()) std::fprintf(stderr, "cannon: fire at %d,%d (handle %08X)\n", best.x, best.y, best.handle);
        call_game_at(c, base, kCannonFire, train, point, best.handle);
        return;
    }
    // (nothing to aim at: as a tap on the middle of the picture)
    ntr_wr32(c, handle_out, 0);
    ntr_wr16(c, tap, 128);
    ntr_wr16(c, tap + 2, 96);
    call_game_at(c, base, kCannonAim, handle_out, touch, tap, aimed);
    if (cannon_debug()) std::fprintf(stderr, "cannon: fire ahead (handle %08X)\n", ntr_rd32(c, handle_out));
    call_game_at(c, base, kCannonFire, train, aimed, ntr_rd32(c, handle_out));
}

namespace st::train {
bool cannon_supported() { return st::addresses().camera_planes == 0x020764C0; }  // (BKIP revision 0's)
bool cannon_ready() {
    const uint64_t at = cannon_frame.load();
    return at != 0 && st::pad_frame() <= at + 2;
}
}  // namespace st::train
