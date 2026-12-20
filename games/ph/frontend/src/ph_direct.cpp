// The "new" controls: the hooks (ph_direct.hpp).
// Three parts: the game's addresses and helpers that read it or call into it (Guest, pick_actor, pick_tile, keep_lock,
// turn_items, look_for_chests, turn_view); the public functions of ph_direct.hpp, which only read the state `g`; and the
// extern "C" ph_direct_* hooks that config/<code>/hooks.txt places in PlayerControl and PlayerLink. Rules that need no
// game are in direct_rules.hpp. Depends on the recompiler's CPU (ntr/recomp.h: NtrCpu, ntr_rd*/ntr_wr*, ntr_call).
// Positions are the game's 20.12 fixed point (0x1000 = 1 unit, about a tile); angles 0x10000 a turn.
#include "ph_direct.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "ntr/recomp.h"
#include "ph_freecam.hpp"

namespace ph::direct {

// ---- the game ---------------------------------------------------------------------------------------------------------
namespace {

// Its variables (DTCM: the same in AZEE and AZEP; zeldaret/ph config/{usa,eur}/arm9/dtcm/symbols.txt).
constexpr uint32_t kMapManager = 0x027E0E60, kCamera = 0x027E0F64, kPlayerPos = 0x027E0F94, kPlayerAngle = 0x027E0FAC,
                   kItemManager = 0x027E0FB4, kPlayerControl = 0x027E0FB8, kPlayerLink = 0x027E0FC8,
                   kActorManager = 0x027E0FE4;
// PlayerControl's fields.
constexpr uint32_t kItemOut = 0x79, kMayMove = 0x7C, kFollowTried = 0x80, kFollowing = 0x81, kFollowRef = 0x84,
                   kFollowTile = 0x9C, kFollowObject = 0xA0, kFollowStuck = 0xA8;
// Actor's: its reference, position, whether it is there, drawn and to be touched, and what Link does with it.
constexpr uint32_t kRef = 0x08, kPos = 0x48, kVisible = 0xA4, kAlive = 0x118, kUntouchable = 0x11B, kKind = 0x12C;
constexpr uint32_t kEnemy = 2;
constexpr uint32_t kGame = 0x027E0D38, kPlace = 0x02078B40;  // UnkStruct_027e0d38::func_ov000_02078b40(): 2, at sea
constexpr uint32_t kScreenMode = 0x027E077C;  // 1: the field, the sea
constexpr uint32_t kPitch = 0x224, kYaw = 0x226;  // a camera's; where it goes to, 4 on: s16, 0x10000 all the way round
constexpr int kPitchLeast = -0x0AAB, kPitchMost = 0x0640;  // (up: as far as the stylus takes it)
constexpr float kTurnYaw = 270.0f, kTurnPitch = 110.0f;  // of them, a frame
constexpr uint32_t kHud = 0x027E103C, kHudBar = 0x28, kBarLoaded = 0x14E;  // the HUD's parts; the item bar's picture is loaded
constexpr uint32_t kMessages = 0x027E0C68, kTalkWindow = 0x28, kTalkThere = 0x15C, kTalkList = 0x164, kListCount = 0x16E;  // MessageManager
constexpr uint32_t kWhoMay = 0x027E0FCC, kMayActor = 0x74, kMayTile = 0x78;  // whom kActorKindOk and kTileKindOk ask, and what of its table
constexpr uint32_t kLinkGrab = 0x3C;  // PlayerLink's mGrabActor
constexpr uint32_t kNoRef = 0xFFFFFFFFu;

// Its functions, in AZEP; in AZEE overlay 0's are 0x60 lower (config/*/functions.txt: the same ones, by index and size).
constexpr uint32_t kTakesOrders = 0x020AF2D4;  // PlayerControl::func_ov00_020af2d4(which, bool): the stylus's are Link's now
constexpr uint32_t kActorKindOk = 0x020AFE88;  // PlayerControl::func_ov00_020afe88(kind, carrying)
constexpr uint32_t kTileKindOk = 0x020AFEEC;   // PlayerControl::func_ov00_020afeec(kind, carrying)
constexpr uint32_t kTileOf = 0x02083A1C;       // TilePos MapManager::func_ov00_02083a1c(Vec3p*)
constexpr uint32_t kObjectAt = 0x020840C4;     // MapManager::MapData_vfunc_78(TilePos*)
constexpr uint32_t kGetActor = 0x020C3674;     // ActorManager::GetActor(ActorRef*)
constexpr uint32_t kCameraOf = 0x0208B180;     // data_027e0f64->func_ov000_0208b180()
constexpr uint32_t kPlayerFlags = 0x020A8BA0;  // LinkStateBase::HasFlags_PlayerLinkBase_Unk48(u16)
constexpr uint32_t kOnGround = 0x020A8B80;     // LinkStateBase::func_ov00_020a8b80()
constexpr uint32_t kEquip = 0x020AE3A8;        // ItemManager::SetEquippedItem(item)
constexpr uint32_t kSound = 0x020D77E4;        // data_ov000_020eec9c.func_ov000_020d77e4(sound)
constexpr uint32_t kSounds = 0x020EEC9C;       // (AZEE: 0x60 lower too)
constexpr uint32_t kProject = 0x01FFE468;      // camera->func_01ffe468(Vec3p*, s32* x, s32* y, 0) (ITCM: both the same)
uint32_t g_ov0 = 0;  // what is taken from overlay 0's

// Everything the controls remember between the game's frames: the last Input, the moves pending, what the hooks learned of
// Link this frame (for the public functions), and the lock-on. One instance, `g`; `frame` counts frame() calls.
struct State {
    Input in;
    Pending moves;
    uint64_t frame = 0;
    uint64_t heard = 0;        // the frame the hooks were last called in
    bool control = false;
    bool asked = false;        // a talk waits for one of its choices
    bool at_sea = false;       // on the ship
    uint64_t view_frame = 0;   // the sea's view was last looked at
    uint16_t view_yaw = 0;     // how the camera is turned (a boss's arena turns it round Link): the stick's way is the screen's
    bool link_known = false;
    uint64_t link_frame = 0;
    int link_x = 0, link_y = 0;
    uint16_t angle = 0;
    bool carrying = false;
    int item = -1;
    bool item_out = false;
    bool caught = false;  // (the grappling hook has caught something)
    bool left_side = false;    // the next slash's side
    uint64_t slash_frame = 0;
    uint64_t away_since = 0, away_last = 0;  // (the stick pushed away from a post Link stands on: since when)
    bool pushed = false;       // the stick, last frame
    bool ours = false;         // Link goes to what Act or Target chose
    bool drag = false;         // what Act grabbed is in Link's hands while Act is held
    bool lock_held = false;    // the lock-on's button, last frame; what he is locked on to, or was last
    bool locked = false;
    uint32_t lock_ref[2] = {0xFFFFFFFFu, 0xFFFFFFFFu};
    uint64_t lock_left = 0;    // the frame it was let go
    uint32_t lock_actor = 0;
    float lock_far = 0;
    uint16_t lock_angle = 0;
    bool lock_seen = false;
    bool lock_hammer = false;  // what he is locked on to is the hammer's (Eox: a red bolt, or a catapult)
    float hammer_far = 0;      // and how far the hammer is from it (0: as near as it will get)
    uint32_t hammer_was[3] = {};
    int hammer_still = 0;
    int lock_x = 0, lock_y = 0, lock_top = 0;
    bool faced = false;        // Link looks at it (ph_direct_face), though he walks another way
    uint16_t face = 0, walk = 0;
    Rub rub;
    bool want_chests = false;
    int chest_row = 0;         // of the map, that is looked at next
    uint64_t chest_frame = 0;
    std::vector<ChestMark> chests, chests_found;
    bool near_thing = false, near_enemy = false;
    uint64_t looked = 0;
    uint64_t rub_asked = 0;    // the frame the game last asked whether the stylus rubs
    uint64_t drag_asked = 0;   // and what is grabbed, pushed or pulled (a statue's: while Link holds it)
    int let_go_tap = 0;        // frames of a tap on the ground by Link: a statue held lets go of it
    int items = 0;             // the items to turn to still
    uint64_t items_frame = 0;
} g;

// The PH_DIRECT_LOG environment variable set: what the controls do is written to stderr.
bool log_on() {
    static const bool on = std::getenv("PH_DIRECT_LOG") != nullptr;
    return on;
}

// A pointer into the DS's main RAM (0x02000000-0x023FFFFF); the game's 20.12 fixed point to units and back.
bool main_ram(uint32_t a) { return a >= 0x02000000u && a < 0x02400000u; }
float units(uint32_t q20) { return float(int32_t(q20)) / 4096.0f; }
uint32_t q20(float v) { return uint32_t(int32_t(std::lround(v * 4096.0f))); }

// The guest's functions, called in the middle of one of its own: its registers and flags as they were afterwards.
// Built in a hook, it saves the CPU, moves the stack pointer kRoom bytes down for scratch space, and restores r0-r15 and
// the flags when it goes out of scope.
class Guest {
public:
    explicit Guest(NtrCpu* c) : c_(c), kept_(*c) { c_->r[13] -= kRoom; }
    ~Guest() {
        for (int i = 0; i < 16; i++) c_->r[i] = kept_.r[i];
        c_->n = kept_.n, c_->z = kept_.z, c_->c = kept_.c, c_->v = kept_.v;
    }
    Guest(const Guest&) = delete;
    Guest& operator=(const Guest&) = delete;
    // A guest address in the scratch space, `at` bytes in (for the Vec3p, TilePos and outputs passed by pointer).
    uint32_t scratch(uint32_t at) const { return kept_.r[13] - kRoom + 0x10u + at; }  // (under it, a fifth argument's word)
    // The next call's fifth argument (on the stack, as the ARM calling convention has it).
    void fifth(uint32_t v) { ntr_wr32(c_, c_->r[13], v); }
    // Calls the game's function at `f` (an AZEP address; from 0x02000000 up, g_ov0 lower in AZEE) with r0-r3; returns r0.
    // call_at: `f` as it is in the running release.
    uint32_t call(uint32_t f, uint32_t r0, uint32_t r1 = 0, uint32_t r2 = 0, uint32_t r3 = 0) {
        return call_at(f < 0x02000000u ? f : f - g_ov0, r0, r1, r2, r3);
    }
    uint32_t call_at(uint32_t f, uint32_t r0, uint32_t r1 = 0, uint32_t r2 = 0, uint32_t r3 = 0) {  // (as it is, in this release)
        c_->r[0] = r0, c_->r[1] = r1, c_->r[2] = r2, c_->r[3] = r3;
        c_->r[14] = kept_.r[14];
        ntr_call(c_, f);
        c_->r[13] = kept_.r[13] - kRoom;
        return c_->r[0];
    }

private:
    static constexpr uint32_t kRoom = 0x80;
    NtrCpu* c_;
    NtrCpu kept_;
};

// A talk asks: the choices in its balloon. (The message manager's window, while it is there; its page's list of them.)
int choices(NtrCpu* c) {
    const auto there = [](uint32_t p) { return p >= 0x02000000u && p < 0x02400000u; };
    const uint32_t window = ntr_rd32(c, kMessages + kTalkWindow);
    if (!there(window) || int16_t(ntr_rd16(c, window + kTalkThere)) <= 0) return 0;
    const uint32_t list = ntr_rd32(c, window + kTalkList);
    return there(list) ? int(int16_t(ntr_rd16(c, list + kListCount))) : 0;
}

// Whether the stylus's orders are Link's now (kTakesOrders, asked of PlayerControl `control`).
bool takes_orders(NtrCpu* c, uint32_t control) {
    Guest guest(c);
    return guest.call(kTakesOrders, control, 1, 1) != 0;
}

// Link on foot: the one the game asks what may be done. On the ship there is none, and what is of the
// ground (its actors' kinds, its tiles, the moves) asks it all the same.
bool on_foot(NtrCpu* c) {
    if (g.at_sea) return false;
    const uint32_t link = ntr_rd32(c, kWhoMay), table = main_ram(link) ? ntr_rd32(c, link) : 0;
    if (!main_ram(table)) return false;
    for (const uint32_t at : {kMayActor, kMayTile})
        if (const uint32_t f = ntr_rd32(c, table + at); f < 0x01FF8000u || f >= 0x02400000u) return false;
    return true;
}

// The controls are on and the stick is out of its dead zone.
bool pushed() { return g.in.on && speed_of(g.in.x, g.in.y, g.in.dead) != 0; }

// Where the stick points, in the game's world: on the screen, turned as the camera is (PlayerControl's own way with the
// stylus, func_ov000_020b7924: the camera's yaw and the touch's angle, added).
uint16_t stick_angle() { return uint16_t(angle_of(g.in.x, g.in.y) + g.view_yaw); }
// The way Link is to look: where the stick points, else where he does; an attack goes to what he is locked on to.
uint16_t aim(NtrCpu* c) { return pushed() ? stick_angle() : ntr_rd16(c, kPlayerAngle); }
uint16_t aim_attack(NtrCpu* c) { return g.locked ? g.lock_angle : aim(c); }

// Where a place is from Link, in units: ahead of him, to his side and above, as he would face at `angle`.
struct Around {
    float forward, side, height;
};
// `pos`: a guest Vec3p (20.12) such as an actor's kPos; measured from kPlayerPos.
Around around(NtrCpu* c, uint32_t pos, uint16_t angle) {
    const float dx = units(ntr_rd32(c, pos) - ntr_rd32(c, kPlayerPos)), dy = units(ntr_rd32(c, pos + 4) - ntr_rd32(c, kPlayerPos + 4)),
                dz = units(ntr_rd32(c, pos + 8) - ntr_rd32(c, kPlayerPos + 8));
    const float a = float(angle) * (6.28318531f / 65536.0f), s = std::sin(a), k = std::cos(a);
    return {dx * s + dz * k, dx * k - dz * s, dy};
}

// Sends Link to an actor, or to a tile, as a tap on it would: PlayerControl's follow fields are set, and g.ours marks
// the errand as the controls'.
void go_to_actor(NtrCpu* c, uint32_t control, uint32_t actor) {
    ntr_wr32(c, control + kFollowRef, ntr_rd32(c, actor + kRef));
    ntr_wr32(c, control + kFollowRef + 4, ntr_rd32(c, actor + kRef + 4));
    ntr_wr8(c, control + kFollowTried, 0);
    ntr_wr8(c, control + kFollowing, 0);
    ntr_wr32(c, control + kFollowObject, 0);
    ntr_wr16(c, control + kFollowStuck, 15);
    g.ours = true;
}

void go_to_tile(NtrCpu* c, uint32_t control, uint16_t tile) {
    ntr_wr32(c, control + kFollowRef, kNoRef);
    ntr_wr32(c, control + kFollowRef + 4, kNoRef);
    ntr_wr16(c, control + kFollowTile, tile);
    ntr_wr8(c, control + kFollowing, 1);
    ntr_wr8(c, control + kFollowTried, 0);
    ntr_wr16(c, control + kFollowStuck, 15);
    g.ours = true;
}

// The actor Link would act on, or the enemy he would go for.
// Walks the ActorManager's list for live, visible, touchable actors of the kind wanted, scores each (act_score or
// target_score) and keeps the lowest that the game's kActorKindOk accepts. Returns its address (0: none); `best`: its score.
uint32_t pick_actor(NtrCpu* c, uint32_t control, bool enemies, float& best) {
    const uint32_t manager = ntr_rd32(c, kActorManager);
    best = -1;
    if (!main_ram(manager) || !on_foot(c)) return 0;
    const uint32_t list = ntr_rd32(c, manager + 0x10), count = ntr_rd32(c, manager + 4);
    if (!main_ram(list) || count > 1024) return 0;
    const uint16_t angle = aim(c);
    uint32_t found = 0;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t a = ntr_rd32(c, list + i * 4);
        if (!main_ram(a) || !ntr_rd8(c, a + kAlive) || ntr_rd8(c, a + kUntouchable) || !ntr_rd8(c, a + kVisible)) continue;
        const uint32_t kind = ntr_rd32(c, a + kKind);
        if (kind == 0 || (kind == kEnemy) != enemies) continue;
        const Around at = around(c, a + kPos, angle);
        const float score = enemies ? target_score(at.forward, at.side, at.height) : act_score(at.forward, at.side, at.height);
        if (score < 0 || (best >= 0 && score >= best)) continue;
        Guest guest(c);
        if (!guest.call(kActorKindOk, control, kind, 0)) continue;
        found = a, best = score;
    }
    return found;
}

// The thing of the map's (a sign, a pot, a chest) in the tiles before Link.
// Probes 12 points ahead (three directions, four distances), asks the MapManager for the object at each, and keeps the best
// act_score that kTileKindOk accepts. True: found; `tile` its TilePos, `best` its score.
bool pick_tile(NtrCpu* c, uint32_t control, uint16_t& tile, float& best) {
    const uint32_t map = ntr_rd32(c, kMapManager);
    best = -1;
    if (!main_ram(map) || !on_foot(c)) return false;
    const uint16_t angle = aim(c);
    bool found = false;
    Guest guest(c);
    const uint32_t vec = guest.scratch(0), out = guest.scratch(0x10);
    for (const float turn : {0.0f, -0.6f, 0.6f})
        for (const float far : {0.45f, 0.8f, 1.15f, 1.5f}) {
            const float a = float(angle) * (6.28318531f / 65536.0f) + turn;
            ntr_wr32(c, vec, ntr_rd32(c, kPlayerPos) + q20(std::sin(a) * far));
            ntr_wr32(c, vec + 4, ntr_rd32(c, kPlayerPos + 4));
            ntr_wr32(c, vec + 8, ntr_rd32(c, kPlayerPos + 8) + q20(std::cos(a) * far));
            guest.call(kTileOf, out, map, vec);
            const uint16_t at_tile = ntr_rd16(c, out);
            const uint32_t object = guest.call(kObjectAt, map, out);
            if (!main_ram(object) || !(ntr_rd32(c, object + 4) & 4)) continue;
            const uint32_t kind = uint32_t(int32_t(int8_t(ntr_rd8(c, object + 0x12))));
            if (kind == 0) continue;
            const Around at = around(c, object + 0x18, angle);
            const float score = act_score(at.forward, at.side, at.height);
            if (score < 0 || (best >= 0 && score >= best)) continue;
            if (!guest.call(kTileKindOk, control, kind, 0)) continue;
            found = true, tile = at_tile, best = score;
        }
    return found;
}

// The lock-on: whom, where that is, and whether it still is.
bool actor_there(NtrCpu* c, uint32_t a) { return main_ram(a) && ntr_rd8(c, a + kAlive) != 0; }
// Eox (Goron Island's boss) is beaten with the hammer: on one of the four catapults on the floor it sends Link up beside
// him, and from up there the hammer flies to his red bolts. Both are actors of a kind of their own; the bolts are up on him.
constexpr uint32_t kHammerPoint = 7, kEoxCourse = 47;
// The map loaded is Eox's arena (the MapManager's course, kEoxCourse).
bool at_eox(NtrCpu* c) {
    const uint32_t map = ntr_rd32(c, kMapManager), course = main_ram(map) ? ntr_rd32(c, map) : 0;
    return main_ram(course) && ntr_rd32(c, course) == kEoxCourse;
}
bool bolt(NtrCpu* c, uint32_t a) { return units(ntr_rd32(c, a + kPos + 4)) > 1.5f; }  // (a catapult: on the floor)
// Where a place is on the touch screen; false: not on it.
// `pos`: a guest Vec3p, projected by the game's own camera (kProject); x, y in DS pixels (256 x 192).
bool on_screen(NtrCpu* c, uint32_t pos, int& x, int& y) {
    Guest guest(c);
    const uint32_t scene = ntr_rd32(c, kCamera), camera = main_ram(scene) ? guest.call(kCameraOf, scene) : 0;
    if (!main_ram(camera)) return false;
    const uint32_t vec = guest.scratch(0), px = guest.scratch(0x10), py = guest.scratch(0x14);
    for (uint32_t k = 0; k < 12; k += 4) ntr_wr32(c, vec + k, ntr_rd32(c, pos + k));
    guest.fifth(0);
    if (!guest.call(kProject, camera, vec, px, py)) return false;
    x = int(int32_t(ntr_rd32(c, px))), y = int(int32_t(ntr_rd32(c, py)));
    return x >= 0 && x < 256 && y >= 0 && y < 192;
}
// A bolt or a catapult of Eox's, there, drawn and on the screen.
bool hammer_point_there(NtrCpu* c, uint32_t a) {
    int x, y;
    return actor_there(c, a) && ntr_rd32(c, a + kKind) == kHammerPoint && ntr_rd8(c, a + kVisible) && on_screen(c, a + kPos, x, y);
}
// Any of the bolts to be seen (`other`: not the last one, if there is another); none, the nearest catapult.
// (A bolt is picked at random.) True: found, and g.lock_ref is now its reference.
bool look_for_hammer_point(NtrCpu* c, bool other) {
    const uint32_t manager = ntr_rd32(c, kActorManager);
    if (!main_ram(manager)) return false;
    const uint32_t list = ntr_rd32(c, manager + 0x10), count = ntr_rd32(c, manager + 4);
    if (!main_ram(list) || count > 1024) return false;
    std::vector<uint32_t> bolts;
    uint32_t last = 0, catapult = 0;
    float nearest = 0;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t a = ntr_rd32(c, list + i * 4);
        if (!hammer_point_there(c, a)) continue;
        if (bolt(c, a)) {
            if (ntr_rd32(c, a + kRef) == g.lock_ref[0] && ntr_rd32(c, a + kRef + 4) == g.lock_ref[1]) last = a;
            bolts.push_back(a);
        } else {
            const Around at = around(c, a + kPos, 0);
            const float far = std::hypot(at.forward, at.side);
            if (!catapult || far < nearest) catapult = a, nearest = far;
        }
    }
    if (other && last && bolts.size() > 1) bolts.erase(std::find(bolts.begin(), bolts.end(), last));
    static uint32_t seed = 0x2545F491u;
    seed = seed * 1664525u + 1013904223u + uint32_t(g.frame);
    const uint32_t found = bolts.empty() ? catapult : bolts[(seed >> 8) % bolts.size()];
    if (!found) return false;
    g.lock_ref[0] = ntr_rd32(c, found + kRef), g.lock_ref[1] = ntr_rd32(c, found + kRef + 4);
    g.lock_hammer = true;
    return true;
}
// The enemy to lock on to: the lowest lock_score of the visible ones (`other`: not the one locked last). At Eox, a hammer
// point instead. True: found, and g.lock_ref is now its reference.
bool look_for_lock(NtrCpu* c, bool other) {
    if (at_eox(c)) return look_for_hammer_point(c, other);
    g.lock_hammer = false;
    const uint32_t manager = ntr_rd32(c, kActorManager);
    if (!main_ram(manager)) return false;
    const uint32_t list = ntr_rd32(c, manager + 0x10), count = ntr_rd32(c, manager + 4);
    if (!main_ram(list) || count > 1024) return false;
    const uint16_t angle = ntr_rd16(c, kPlayerAngle);
    uint32_t found = 0;
    float best = -1;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t a = ntr_rd32(c, list + i * 4);
        if (!actor_there(c, a) || !ntr_rd8(c, a + kVisible) || ntr_rd32(c, a + kKind) != kEnemy) continue;
        if (other && ntr_rd32(c, a + kRef) == g.lock_ref[0] && ntr_rd32(c, a + kRef + 4) == g.lock_ref[1]) continue;
        const Around at = around(c, a + kPos, angle);
        const float score = lock_score(at.forward, at.side, at.height);
        if (score >= 0 && (best < 0 || score < best)) found = a, best = score;
    }
    if (!found) return false;
    g.lock_ref[0] = ntr_rd32(c, found + kRef), g.lock_ref[1] = ntr_rd32(c, found + kRef + 4);
    return true;
}
// Once a frame of the game's, from ph_direct_frame: the lock-on while its button is held. A new press picks one (pressed
// again within 45 frames of letting go: the next one); one lost (gone, too far: kLockLost) is replaced while held. Then it
// fills g.lock_angle, g.lock_far, and its place on the screen (g.lock_x/y, g.lock_top; g.lock_seen), and at Eox how far
// the hammer still is from it (g.hammer_far).
void keep_lock(NtrCpu* c) {
    const bool began = g.in.lock && !g.lock_held;
    if (g.lock_held && !g.in.lock) g.lock_left = g.frame;
    g.lock_held = g.in.lock;
    g.lock_seen = false;
    if (!g.in.lock || !g.in.on || g.at_sea) {
        g.locked = false;
        return;
    }
    if (began) {  // (again at once: another one, if there is)
        const bool again = g.lock_left && g.frame - g.lock_left < 45;
        g.locked = (again && look_for_lock(c, true)) || look_for_lock(c, false);
    }
    Guest guest(c);
    const uint32_t actors = ntr_rd32(c, kActorManager), ref = guest.scratch(0x20);
    for (int tries = 0; tries < 2; tries++) {
        g.lock_actor = 0;
        if (g.locked && main_ram(actors)) {
            ntr_wr32(c, ref, g.lock_ref[0]), ntr_wr32(c, ref + 4, g.lock_ref[1]);
            g.lock_actor = guest.call(kGetActor, actors, ref);
        }
        if (g.locked && actor_there(c, g.lock_actor)) {
            const Around at = around(c, g.lock_actor + kPos, 0);  // (forward: down the screen; side: to the right)
            g.lock_far = std::hypot(at.forward, at.side);
            const bool keep = g.lock_hammer ? hammer_point_there(c, g.lock_actor) : g.lock_far < kLockLost && std::abs(at.height) < 3.5f;
            if (keep && g.lock_hammer && tries == 0 && !bolt(c, g.lock_actor) && look_for_hammer_point(c, false) &&
                (ntr_rd32(c, g.lock_actor + kRef) != g.lock_ref[0] || ntr_rd32(c, g.lock_actor + kRef + 4) != g.lock_ref[1]))
                continue;  // (on a catapult, and a bolt came to be seen: Link went up)
            if (keep) {
                if (g.lock_far > 0.05f) g.lock_angle = angle_of(at.side, at.forward);
                break;
            }
        }
        g.locked = tries == 0 && look_for_lock(c, false);  // (gone: the next one, while the button is held)
        if (!g.locked) return;
    }
    if (!g.locked) return;
    const uint32_t scene = ntr_rd32(c, kCamera), vec = guest.scratch(0), x = guest.scratch(0x10), y = guest.scratch(0x14);
    if (!main_ram(scene)) return;
    const uint32_t camera = guest.call(kCameraOf, scene);
    if (!main_ram(camera)) return;
    for (const float up : {g.lock_hammer ? 0.0f : 0.45f, 1.35f}) {  // (the hammer's: right on it)
        ntr_wr32(c, vec, ntr_rd32(c, g.lock_actor + kPos));
        ntr_wr32(c, vec + 4, ntr_rd32(c, g.lock_actor + kPos + 4) + q20(up));
        ntr_wr32(c, vec + 8, ntr_rd32(c, g.lock_actor + kPos + 8));
        guest.fifth(0);
        if (!guest.call(kProject, camera, vec, x, y)) return;
        if (up < 1) g.lock_x = int(int32_t(ntr_rd32(c, x))), g.lock_y = int(int32_t(ntr_rd32(c, y)));
        else g.lock_top = int(int32_t(ntr_rd32(c, y)));
    }
    g.lock_seen = true;
    g.hammer_far = 0;
    if (!g.lock_hammer) return;
    const uint32_t list = ntr_rd32(c, actors + 0x10), count = ntr_rd32(c, actors + 4);  // (the hammer: Ciela, "NAVI", flies it)
    for (uint32_t i = 0; main_ram(list) && i < count && i < 1024; i++) {
        const uint32_t a = ntr_rd32(c, list + i * 4);
        if (!main_ram(a) || ntr_rd32(c, a + 4) != 0x4E415649u) continue;
        float far = 0, moved = 0;  // (a catapult: from above it, the hammer flies over the floor; a bolt: to it)
        for (uint32_t k = 0; k < 12; k += 4) {
            const uint32_t at = ntr_rd32(c, a + kPos + k);
            if (k != 4 || bolt(c, g.lock_actor)) far += std::pow(units(at - ntr_rd32(c, g.lock_actor + kPos + k)), 2.0f);
            moved += std::pow(units(at - g.hammer_was[k / 4]), 2.0f);
            g.hammer_was[k / 4] = at;
        }
        // (it flies some 1.5 a frame; hardly moving, it is where it will go: stopped short by something in its way, or over a
        // bolt, which it follows as he moves)
        g.hammer_still = moved < 0.01f ? g.hammer_still + 1 : 0;
        g.hammer_far = g.hammer_still >= 2 ? 0 : std::sqrt(far);
        break;
    }
}

// The items: turned to the next one, as its bar does when one is tapped there.
void turn_items(NtrCpu* c, uint32_t control) {
    if (g.items == 0) return;
    if (g.frame - g.items_frame > 60) return void(g.items = 0);  // (he could not for a second: forgotten)
    const uint32_t items = ntr_rd32(c, kItemManager);
    if (!main_ram(items) || ntr_rd32(c, items + 8) != kNoRef) return;  // (made to have one)
    if (ntr_rd8(c, control + kItemOut) || ntr_rd16(c, items + 0x20) || !ntr_rd8(c, control + kMayMove) || !takes_orders(c, control)) return;
    const int now = int(int32_t(ntr_rd32(c, items)));
    Guest guest(c);
    if (guest.call(kPlace, ntr_rd32(c, kGame)) == 2) return;  // (at sea: no items there; and it comes before g.at_sea)
    const uint32_t equips = ntr_rd32(c, items + 0xAC);
    if (now >= 0 && now <= 10 && main_ram(equips)) {  // (one under way: a boomerang out)
        const uint32_t equip = ntr_rd32(c, equips + uint32_t(now) * 4), table = main_ram(equip) ? ntr_rd32(c, equip) : 0;
        if (main_ram(table) && guest.call_at(ntr_rd32(c, table + 0x24), equip)) return;
    }
    const int step = g.items > 0 ? 1 : -1, next = next_item(ntr_rd32(c, items + 0x128), now, step);
    g.items -= step;
    if (next == now || next < 0) return;
    guest.call(kSound, kSounds - g_ov0, 6);
    guest.call(kEquip, items, uint32_t(next));
    // (the item bar's: its big picture, the one of "Cancel", is not loaded yet)
    const uint32_t hud = ntr_rd32(c, kHud), parts = main_ram(hud) ? ntr_rd32(c, hud) : 0, bar = main_ram(parts) ? ntr_rd32(c, parts + kHudBar) : 0;
    if (main_ram(bar)) ntr_wr8(c, bar + kBarLoaded, 0);
    if (log_on()) std::fprintf(stderr, "direct: item %d -> %d\n", now, next);
}

// The chests of a dungeon's floor, a few rows of its map a time: its objects of their kind (both sizes, and those that come
// when something is done) that Link could open; an open one could not be, nor one that has not come yet.
void look_for_chests(NtrCpu* c, uint32_t control) {
    constexpr int kWide = 64, kHigh = 48, kRows = 4;
    constexpr uint32_t kChest = 4;
    const uint32_t map = ntr_rd32(c, kMapManager);
    if (g.frame - g.chest_frame > 20) g.chests.clear(), g.chests_found.clear(), g.chest_row = 0;  // (another place was loaded)
    g.chest_frame = g.frame;
    if (!g.want_chests || !main_ram(map) || ntr_rd32(c, kScreenMode) != 1 || !ntr_rd8(c, control + kMayMove)) return;
    Guest guest(c);
    if (guest.call(kPlace, ntr_rd32(c, kGame)) != 1) {
        g.chests.clear(), g.chests_found.clear(), g.chest_row = 0;
        return;
    }
    const uint32_t tile = guest.scratch(0);
    for (int row = 0; row < kRows; row++) {
        for (int x = 0; x < kWide; x++) {
            ntr_wr8(c, tile, uint8_t(x)), ntr_wr8(c, tile + 1, uint8_t(g.chest_row));
            const uint32_t object = guest.call(kObjectAt, map, tile);
            if (!main_ram(object) || ntr_rd8(c, object + 0x12) != kChest || !(ntr_rd32(c, object + 4) & 4)) continue;
            const ChestMark mark{(units(ntr_rd32(c, object + 0x18)) + 32.0f) * 4.0f, (units(ntr_rd32(c, object + 0x20)) + 24.0f) * 4.0f};
            const auto same = [&](const ChestMark& m) { return m.x == mark.x && m.y == mark.y; };  // (a big one is in several tiles)
            if (g.chests_found.size() < 64 && std::none_of(g.chests_found.begin(), g.chests_found.end(), same)) g.chests_found.push_back(mark);
        }
        if (++g.chest_row < kHigh) continue;
        g.chests.swap(g.chests_found);
        g.chests_found.clear(), g.chest_row = 0;
        break;
    }
}

// At sea the stick turns the view, as the stylus drawn across it does.
void turn_view(NtrCpu* c) {
    const float push = std::min(1.0f, std::hypot(g.in.x, g.in.y));
    const uint64_t frames = std::min<uint64_t>(g.frame - g.view_frame, 4);  // (the sea's is not every frame)
    g.view_frame = g.frame;
    if (push <= g.in.dead || !g.at_sea || ntr_rd32(c, kScreenMode) != 1) return;
    const uint32_t scene = ntr_rd32(c, kCamera), camera = main_ram(scene) ? ntr_rd32(c, scene + 4) : 0;
    if (!main_ram(camera)) return;
    const float t = (push - g.in.dead) / (1.0f - g.in.dead), by = (0.1f + 0.9f * t * t) * float(frames) / push;
    const int yaw = int(std::lround(-g.in.x * by * kTurnYaw)), pitch = int(std::lround(g.in.y * by * kTurnPitch));
    // (where it is and where it goes: the second alone, it would follow at its own slow pace)
    const uint16_t to = uint16_t(ntr_rd16(c, camera + kYaw) + yaw);
    const int was = int16_t(ntr_rd16(c, camera + kPitch)), up = std::clamp(was + pitch, std::min(was, kPitchLeast), std::max(was, kPitchMost));
    if (yaw != 0) ntr_wr16(c, camera + kYaw, to), ntr_wr16(c, camera + kYaw + 4, to);
    if (pitch != 0) ntr_wr16(c, camera + kPitch, uint16_t(int16_t(up))), ntr_wr16(c, camera + kPitch + 4, uint16_t(int16_t(up)));
}

}  // namespace

// The release running: AZEP (Europe) as the addresses above are, or AZEE, whose overlay 0 is 0x60 lower.
void set_release(bool europe) { g_ov0 = europe ? 0u : 0x60u; }

// Takes this frame's Input before the game's frame: the moves pressed become pending (kept kKept frames), the rub is
// measured, and Act let go of a statue held becomes a short tap. Off, the pending moves and the stick are cleared.
void frame(const Input& in) {
    g.frame++;
    g.moves.frame();
    const bool was = g.in.on, held = g.in.act_held;
    g.in = in;
    // (a statue held, still, lets go only of a stylus put down elsewhere: Act let go is that)
    if (held && !in.act_held && g.frame - g.drag_asked < 10) g.let_go_tap = 3;
    if (in.items) g.items = std::clamp(g.items + in.items, -6, 6), g.items_frame = g.frame;
    if (!in.on) {
        if (was) g.moves.clear();
        g.in.x = g.in.y = 0;
        g.in.act_held = g.in.lock = false;
        return;
    }
    g.rub.frame(in.x, in.y, in.rx, in.ry, in.pressed != 0);
    g.moves.press(in.pressed);
}

bool hooked() { return g.heard != 0 && g.frame - g.heard < 60; }
bool in_control() { return g.control && hooked(); }
bool asked() { return g.asked && hooked(); }
void want_chests(bool on) { g.want_chests = on; }
void forget_chests() { g.chests.clear(), g.chests_found.clear(), g.chest_row = 0; }
const std::vector<ChestMark>& chests() {
    static const std::vector<ChestMark> none;
    return g.frame - g.chest_frame < 120 ? g.chests : none;
}
bool at_sea() { return g.at_sea && hooked(); }
bool carrying() { return g.carrying; }
bool let_go_tap() { return g.let_go_tap > 0 && g.let_go_tap--; }
bool near_thing() { return g.near_thing && hooked(); }
bool near_enemy() { return g.near_enemy && hooked(); }
bool rubbing() { return g.in.on && g.rub_asked != 0 && g.frame - g.rub_asked < 12; }
int item_at_hand() { return g.item; }
bool item_out() { return g.item_out && hooked(); }
bool hook_caught() { return g.caught && hooked(); }
bool hammer_locked() { return g.locked && g.lock_seen && g.lock_hammer && hooked(); }
bool hammer_going() { return g.locked && g.lock_seen && g.lock_hammer && g.hammer_far > 0.8f && hooked(); }
bool locked_at(int& x, int& y, int& top) {
    if (!g.locked || !g.lock_seen || !hooked()) return false;
    x = g.lock_x, y = g.lock_y, top = g.lock_top;
    return true;
}
bool link_at(int& x, int& y, uint16_t& angle) {
    if (!g.link_known || g.frame - g.link_frame > 8) return false;
    x = g.link_x, y = g.link_y, angle = g.angle;
    return true;
}

}  // namespace ph::direct

using namespace ph::direct;

// ---- the hooks (config/<code>/hooks.txt) ------------------------------------------------------------------------------
// Each is given the guest CPU with the hooked function's arguments in r0-r3 (r0: `this`; a PlayerControl for its methods). "before"
// hooks return nothing; "instead" hooks return 0 to let the game's own body run, or 1 having put its answer in r0 (and
// any outputs through its pointers).

// PlayerLink::func_ov014_0213f37c, after all of Link's update: locked on, he looks at what he is locked on to, and the way he
// walks is kept for the next (ph_direct_frame).
extern "C" void ph_direct_face(NtrCpu* c) {
    if (!g.in.on || !g.locked || !g.control || g.carrying || g.ours || g.item_out) return;
    g.walk = ntr_rd16(c, kPlayerAngle), g.face = g.lock_angle, g.faced = true;
    ntr_wr16(c, kPlayerAngle, g.face);
}

// PlayerControl::func_ov00_020af538(bool, u8): its update, every frame of the game's.
// Here the state the public functions read is gathered (control, at sea, the camera's yaw, the lock-on, what is near, the
// item, the hook's rope, what he carries, where he is on the screen), and a fresh push of the stick cancels his errand.
extern "C" void ph_direct_frame(NtrCpu* c) {
    g.heard = g.frame;
    const uint32_t control = c->r[0];
    // (the way he walks, again: where he looked was for the eye. At rest he stays looking there.)
    if (g.faced && pushed() && ntr_rd16(c, kPlayerAngle) == g.face) ntr_wr16(c, kPlayerAngle, g.walk);
    g.faced = false;
    if (control == ntr_rd32(c, kPlayerControl)) turn_items(c, control), look_for_chests(c, control);
    if (!g.in.on || control != ntr_rd32(c, kPlayerControl)) {
        g.control = g.asked = g.link_known = g.locked = g.lock_held = false;
        return;
    }
    {
        Guest guest(c);
        g.at_sea = guest.call(kPlace, ntr_rd32(c, kGame)) == 2;
        const uint32_t scene = ntr_rd32(c, kCamera), camera = main_ram(scene) ? guest.call(kCameraOf, scene) : 0;
        // (the free camera leaves the game's own angle as it is and adds its turn where that is read: here too)
        g.view_yaw = main_ram(camera)
                         ? uint16_t(ntr_rd16(c, camera + kYaw) + ph::freecam::game_angle(ph::freecam::applied_yaw()))
                         : 0;
    }
    g.control = ntr_rd8(c, control + kMayMove) != 0 && takes_orders(c, control);
    g.asked = !g.control && choices(c) > 0;
    if (g.control) turn_view(c);
    keep_lock(c);
    if (!g.in.look || !g.control || g.carrying || g.at_sea) {
        g.near_thing = g.near_enemy = false;
    } else if (g.frame - g.looked >= 15) {
        g.looked = g.frame;
        float near = -1;
        uint16_t tile = 0;
        g.near_enemy = pick_actor(c, control, true, near) != 0;
        g.near_thing = pick_actor(c, control, false, near) != 0 || pick_tile(c, control, tile, near);
    }
    g.angle = aim_attack(c);
    g.item_out = ntr_rd8(c, control + kItemOut) != 0;
    const uint32_t items = ntr_rd32(c, kItemManager);
    // (ItemManager::GetEquippedItem: the one it is made to have, else the one at hand)
    g.item = main_ram(items) ? int(int32_t(ntr_rd32(c, items + 8) != kNoRef ? ntr_rd32(c, items + 8) : ntr_rd32(c, items))) : -1;
    // (the grappling hook, EquipRope: ItemManager's equips, its sixth; its rope, a ref. The rope's two ends, at +0x18 and
    // +0x34, each with how it is, +0x16: 4 thrown, 2 fast to something. Only the first fast: he holds the rope, stretched.
    // Both: it is tied, post to post, and his hands are free: the button is let go.)
    constexpr uint32_t kEquips = 0xAC, kHook = 6, kRope = 0x10, kOtherEnd = 0x34 + 0x16, kFast = 2;
    const uint32_t equips = main_ram(items) ? ntr_rd32(c, items + kEquips) : 0, hook = main_ram(equips) ? ntr_rd32(c, equips + kHook * 4) : 0;
    g.caught = g.item == int(kHook) && g.item_out && main_ram(hook) && ntr_rd32(c, hook + kRope) != kNoRef && ntr_rd8(c, hook + kOtherEnd) != kFast;

    {
        Guest guest(c);
        const uint32_t link = ntr_rd32(c, kPlayerLink), actors = ntr_rd32(c, kActorManager);
        g.carrying = !g.at_sea && main_ram(link) && main_ram(actors) && guest.call(kGetActor, actors, link + kLinkGrab) != 0;
        // Where he is on the screen, as the game itself works it out.
        const uint32_t vec = guest.scratch(0), x = guest.scratch(0x10), y = guest.scratch(0x14), scene = ntr_rd32(c, kCamera);
        g.link_known = false;
        if (main_ram(scene)) {
            for (uint32_t i = 0; i < 12; i += 4) ntr_wr32(c, vec + i, ntr_rd32(c, kPlayerPos + i));
            const uint32_t camera = guest.call(kCameraOf, scene);
            guest.fifth(0);
            if (main_ram(camera) && guest.call(kProject, camera, vec, x, y)) {
                g.link_x = int(int32_t(ntr_rd32(c, x))), g.link_y = int(int32_t(ntr_rd32(c, y)));
                g.link_known = true, g.link_frame = g.frame;
            }
        }
    }

    if (log_on()) {
        static uint64_t s_next = 0;
        if (g.frame >= s_next) {
            s_next = g.frame + (g.item_out ? 4 : 60);
            std::fprintf(stderr, "direct: f%llu at %.2f %.2f %.2f angle %04x screen %d,%d control %d asked %d carrying %d item %d out %d follow %08x %d\n",
                         (unsigned long long)g.frame, double(units(ntr_rd32(c, kPlayerPos))), double(units(ntr_rd32(c, kPlayerPos + 4))),
                         double(units(ntr_rd32(c, kPlayerPos + 8))), unsigned(g.angle), g.link_known ? g.link_x : -1,
                         g.link_known ? g.link_y : -1, int(g.control), choices(c), int(g.carrying), g.item, int(g.item_out), ntr_rd32(c, control + kFollowRef),
                         int(ntr_rd8(c, control + kFollowing)));
        }
    }

    // The stick, pushed anew, takes Link off what he was going to (as the stylus put down anew does). So does an item that is
    // done with, off what its own stylus tapped: its tile, or the ground.
    const bool now = pushed();
    if ((now && !g.pushed) || (g.in.stop && !g.ours)) {
        ntr_wr32(c, control + kFollowRef, kNoRef);
        ntr_wr32(c, control + kFollowRef + 4, kNoRef);
        ntr_wr8(c, control + kFollowing, 0);
        ntr_wr32(c, control + kFollowObject, 0);
    }
    if (ntr_rd32(c, control + kFollowRef) == kNoRef && !ntr_rd8(c, control + kFollowing)) g.ours = false;
    g.pushed = now;
    if (!g.in.act_held) g.drag = false;
}

// PlayerControl::UpdateAimWorld(Vec3p* aim): where the hammer is to fly, the stylus's (on the floor; at Eox, on him).
// Locked on to one of the hammer's (Eox): there, while the stylus is down. (Its mAimWorld, +0xBC, kept the same.)
extern "C" int ph_direct_aim_world(NtrCpu* c) {
    // (A bolt: the game's own, from the stylus on it, is on him where it is to be seen, not inside him.)
    if (!g.in.on || !g.locked || !g.lock_hammer || !actor_there(c, g.lock_actor) || bolt(c, g.lock_actor)) return 0;
    const uint32_t control = c->r[0], aim = c->r[1];
    if (int16_t(ntr_rd16(c, control + 0x60)) < 0) return 0;  // (the stylus up: its mTouchDuration)
    for (uint32_t k = 0; k < 12; k += 4) {
        const uint32_t v = ntr_rd32(c, g.lock_actor + kPos + k);
        ntr_wr32(c, aim + k, v), ntr_wr32(c, control + 0xBC + k, v);
    }
    c->r[0] = 1;
    return 1;
}

// PlayerControl::GetTouchAngle(): the way Link is to go.
extern "C" int ph_direct_angle(NtrCpu* c) {
    if (!pushed() || g.at_sea) return 0;
    c->r[0] = uint32_t(int32_t(int16_t(stick_angle())));
    return 1;
}

// PlayerControl::func_ov00_020b034c(): and how fast, of 0x1000.
extern "C" int ph_direct_speed(NtrCpu* c) {
    if (!pushed() || g.at_sea) return 0;
    if (!takes_orders(c, c->r[0])) return 0;
    uint32_t v = speed_of(g.in.x, g.in.y, g.in.dead);
    if (g.locked && apart(stick_angle(), g.lock_angle) > 0x2800) v = v * 4 / 5;  // (sideways and back: not at a run)
    c->r[0] = v;
    return 1;
}

// PlayerControl::func_ov00_020b0b0c(s16* angle, ItemFlag* equip, unk32* stroke, bool* fast): what was just drawn, if it
// was an attack. The strokes: 1 and 2 to a side, 3 outwards, 5 and 6 all the way round.
extern "C" int ph_direct_attack(NtrCpu* c) {
    if (!g.in.on || g.at_sea) return 0;
    const bool slash = g.moves.has(Move::Slash), thrust = g.moves.has(Move::Thrust), spin = g.moves.has(Move::Spin);
    if (!slash && !thrust && !spin) return 0;
    if (!takes_orders(c, c->r[0])) return 0;
    const uint32_t angle = c->r[1], equip = c->r[2], stroke = c->r[3], fast = ntr_rd32(c, c->r[13]);
    uint32_t kind = 0;
    if (spin) {
        kind = g.left_side ? 6 : 5;
    } else if (thrust) {
        kind = 3;
    } else {
        // (one after another, from one side and the other)
        g.left_side = g.frame - g.slash_frame < 45 ? !g.left_side : false;
        g.slash_frame = g.frame;
        kind = g.left_side ? 2 : 1;
    }
    g.moves.take(Move::Slash), g.moves.take(Move::Thrust), g.moves.take(Move::Spin);
    ntr_wr16(c, angle, aim_attack(c));
    ntr_wr32(c, equip, 0);  // (the sword)
    ntr_wr32(c, stroke, kind);
    if (fast) ntr_wr8(c, fast, kind <= 2 ? 1 : 0);
    if (log_on()) std::fprintf(stderr, "direct: stroke %u angle %04x\n", kind, unsigned(ntr_rd16(c, angle)));
    c->r[0] = 1;
    return 1;
}

// PlayerControl::func_ov00_020b12d0(s16* angle): a roll was drawn.
extern "C" int ph_direct_roll(NtrCpu* c) {
    if (!g.in.on || g.at_sea || !g.moves.has(Move::Roll) || !takes_orders(c, c->r[0])) return 0;
    g.moves.take(Move::Roll);
    ntr_wr16(c, c->r[1], aim(c));
    if (log_on()) std::fprintf(stderr, "direct: roll\n");
    c->r[0] = 1;
    return 1;
}

// A bomb, out of its bag, in his hands (LinkStateItem's, not a thing he grabbed).
bool bomb_held() { return g.item_out && g.item == 4; }

// PlayerControl::func_ov00_020af778(): what was tapped, and Link sent to it. True: something was.
extern "C" int ph_direct_tap(NtrCpu* c) {
    if (!g.in.on || g.at_sea) return 0;
    const bool act = g.moves.has(Move::Act), target = g.moves.has(Move::Target), thrust = g.moves.has(Move::Thrust);
    if ((!act && !target && !thrust) || g.carrying || bomb_held()) return 0;
    const uint32_t control = c->r[0];
    if (!takes_orders(c, control)) return 0;
    if (target && g.locked && actor_there(c, g.lock_actor) && ntr_rd32(c, g.lock_actor + kKind) == kEnemy) {
        g.moves.take(Move::Target);
        go_to_actor(c, control, g.lock_actor);
        if (log_on()) std::fprintf(stderr, "direct: at the locked %08x, %.2f\n", g.lock_actor, double(g.lock_far));
        c->r[0] = 1;
        return 1;
    }
    float near = -1, near_tile = -1;
    if (thrust) {  // (a jump, at one a little away; else ph_direct_attack's)
        uint32_t enemy = g.locked && actor_there(c, g.lock_actor) && ntr_rd32(c, g.lock_actor + kKind) == kEnemy ? g.lock_actor : 0;
        if (!g.locked) enemy = pick_actor(c, control, true, near);
        if (enemy) {
            const Around at = around(c, enemy + kPos, 0);
            if (jumps_at(std::hypot(at.forward, at.side), g.locked)) {
                g.moves.take(Move::Thrust);
                go_to_actor(c, control, enemy);
                if (log_on()) std::fprintf(stderr, "direct: at enemy %08x, %.2f\n", enemy, double(std::hypot(at.forward, at.side)));
                c->r[0] = 1;
                return 1;
            }
        }
        if (!act && !target) return 0;
    }
    if (target) {
        g.moves.take(Move::Target);
        if (const uint32_t enemy = pick_actor(c, control, true, near)) {
            go_to_actor(c, control, enemy);
            if (log_on()) std::fprintf(stderr, "direct: at enemy %08x, %.2f\n", enemy, double(near));
            c->r[0] = 1;
            return 1;
        }
        g.moves.press(move_bit(Move::Thrust));  // (nobody there: straight ahead)
        return 0;
    }
    g.moves.take(Move::Act);
    const uint32_t actor = pick_actor(c, control, false, near);
    uint16_t tile = 0;
    const bool on_tile = pick_tile(c, control, tile, near_tile);
    if (log_on()) std::fprintf(stderr, "direct: act: actor %08x %.2f, tile %04x %.2f\n", actor, double(near), tile, double(near_tile));
    if (!actor && !on_tile) {
        g.moves.press(move_bit(Move::Roll));  // (nothing there)
        return 0;
    }
    if (actor && (!on_tile || near <= near_tile)) go_to_actor(c, control, actor);
    else go_to_tile(c, control, tile);
    g.drag = true;
    c->r[0] = 1;
    return 1;
}

// PlayerControl::func_ov00_020b049c(Vec3p* out, bool): thrown there; func_ov00_020b05e8(Vec3p* out): put down there.
// From Link, in the game's units.
namespace {
// Both, from Act (`thrown` units away) or Roll (`put` away), the way he aims; thrown with a lock-on, as far as it is
// (1.3 to 5). Writes the Vec3p offset (20.12, y 0) to r1's.
int drop(NtrCpu* c, float thrown, float put) {
    const bool act = g.moves.has(Move::Act), roll = g.moves.has(Move::Roll);
    if (!g.in.on || g.at_sea || (!act && !roll) || !takes_orders(c, c->r[0])) return 0;
    g.moves.take(Move::Act), g.moves.take(Move::Roll);
    float far = roll ? put : thrown;
    const bool at_locked = g.locked && act && !roll && thrown > 1.0f;  // (thrown at what he is locked on to)
    if (at_locked) far = std::clamp(g.lock_far, 1.3f, 5.0f);
    const float a = float(at_locked ? g.lock_angle : aim(c)) * (6.28318531f / 65536.0f);
    const uint32_t out = c->r[1];
    ntr_wr32(c, out, q20(std::sin(a) * far));
    ntr_wr32(c, out + 4, 0);
    ntr_wr32(c, out + 8, q20(std::cos(a) * far));
    if (log_on()) std::fprintf(stderr, "direct: %s\n", far > 1.0f ? "throw" : "put down");
    c->r[0] = 1;
    return 1;
}
}  // namespace
extern "C" int ph_direct_throw(NtrCpu* c) { return drop(c, 3.0f, 0.6f); }
extern "C" int ph_direct_put(NtrCpu* c) {
    if (bomb_held() && !g.moves.has(Move::Roll)) return 0;  // (a bomb is asked both: whether it is put down first)
    return drop(c, 0.8f, 0.8f);
}

// LinkStateInteract::vfunc_20(s32): whether Link is to do something with what he has in his hands, or before him. With Roll's
// button, what he carries is put down, as the game has it put down what cannot be thrown (its step 5: where, from him).
extern "C" int ph_direct_hands(NtrCpu* c) {
    if (!g.in.on || !g.carrying || !g.moves.has(Move::Roll) || c->r[1] != 0) return 0;
    const uint32_t state = c->r[0], control = ntr_rd32(c, kPlayerControl);
    if (!main_ram(state) || !main_ram(control) || !takes_orders(c, control)) return 0;
    {   // (as the function itself begins: not in the air, nor busy)
        Guest guest(c);
        if (guest.call(kPlayerFlags, state, 2) || !guest.call(kOnGround, state)) return 0;
    }
    g.moves.take(Move::Roll);
    const float a = float(aim(c)) * (6.28318531f / 65536.0f);
    ntr_wr32(c, state + 0x18, q20(std::sin(a) * 0.75f));
    ntr_wr32(c, state + 0x1C, 0);
    ntr_wr32(c, state + 0x20, q20(std::cos(a) * 0.75f));
    ntr_wr8(c, control + kItemOut, 0);
    ntr_wr8(c, control + 0x7B, 0);
    ntr_wr32(c, state + 4, 5);
    if (log_on()) std::fprintf(stderr, "direct: laid down\n");
    c->r[0] = 1;
    return 1;
}

// PlayerControl::IsTouchingFast(): the stylus rubs, so that what holds Link lets him go. (It is asked only while something does.)
extern "C" int ph_direct_rub(NtrCpu* c) {
    if (log_on() && g.frame - g.rub_asked > 30) std::fprintf(stderr, "direct: asks whether it rubs\n");
    g.rub_asked = g.frame;
    if (!g.in.on || !g.rub.fast()) return 0;
    if (log_on()) std::fprintf(stderr, "direct: rubs\n");
    {
        Guest guest(c);
        guest.call(kSound, kSounds - g_ov0, 0x17);  // (its own sound)
    }
    c->r[0] = 1;
    return 1;
}

// PlayerControl::CheckTouchFast(which): the stylus goes fast. What holds on to Link asks it (an enemy round him), and so does he
// (with one on him, whether to shake it off; and how long he does); but so do the sword's strokes, which are none of it (a stick
// held would be one).
extern "C" int ph_direct_fast(NtrCpu* c) {
    const uint32_t from = c->r[14];
    const bool enemy = from >= 0x02120000u, himself = from >= 0x02107100u && from < 0x02108200u;  // (ov005's, in both releases)
    if (!enemy && !himself) return 0;
    if (log_on() && g.in.on && g.frame - g.rub_asked > 30) std::fprintf(stderr, "direct: asks whether it goes fast, from %08x\n", from);
    g.rub_asked = g.frame;
    if (!g.in.on || !g.rub.fast()) return 0;
    c->r[0] = 1;
    return 1;
}

// PlayerControl::CheckNotTouching(): what is grabbed is let go.
extern "C" int ph_direct_let_go(NtrCpu* c) {
    if (!g.in.on || !g.drag || !g.in.act_held) return 0;
    c->r[0] = 0;
    return 1;
}

// PlayerControl::func_ov00_020b13c4(): the stylus held away from Link for a while. Standing on a post (LinkStateFollow),
// it is how he jumps down from it, the way it points: the stick, pushed some frames. (A push to the next post hops.)
extern "C" int ph_direct_away(NtrCpu* c) {
    if (!pushed() || g.at_sea) return 0;
    if (!takes_orders(c, c->r[0])) return 0;
    if (g.frame - g.away_last > 6) g.away_since = g.frame;  // (it is asked every few frames)
    g.away_last = g.frame;
    c->r[0] = g.frame - g.away_since >= 8 ? 1 : 0;
    return 1;
}

// PlayerControl::func_ov00_020b0778(Vec3p* at, u32 angle, q20* out): what is grabbed is pushed (1), pulled (-1) or just
// held (0) along its angle.
extern "C" int ph_direct_drag(NtrCpu* c) {
    g.drag_asked = g.frame;
    if (!g.in.on || !g.drag || !g.in.act_held) return 0;
    uint32_t way = 0;
    if (pushed()) {
        const int d = apart(stick_angle(), uint16_t(c->r[2]));
        if (d < 0x2800) way = 0x1000;
        else if (d > 0x5800) way = uint32_t(-0x1000);
    }
    ntr_wr32(c, c->r[3], way);
    c->r[0] = 1;
    return 1;
}

