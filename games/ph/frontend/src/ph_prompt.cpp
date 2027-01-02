// The action prompt (ph_prompt.hpp). Ported from LinkFarore's PH-PC-Recomp (commit 4797c2a; the bomb flower,
// boss chest, desk book and height gates from v0.9.7, commit ae59405; the carry check from v0.9.6, opened chests and
// the desk book's place from v0.9.9), runtime/src/assist.c.
#include "ph_prompt.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <vector>

namespace ph::prompt {

namespace {
bool in_ram(uint32_t a) { return a >= 0x02000000u && a < 0x02400000u; }
float q12(uint32_t v) { return float(int32_t(v)) / 4096.0f; }
uint32_t byte_at(const Peek& peek, uint32_t a) { return (peek(a & ~3u) >> (8 * (a & 3))) & 0xFF; }
uint32_t half_at(const Peek& peek, uint32_t a) { return (peek(a & ~3u) >> (8 * (a & 2))) & 0xFFFF; }

bool skip_type(uint32_t t) {  // Link himself and the fairies that follow him
    static const char* const kSkip[] = {"NAVI", "FCNV", "WSNV", "PLYR"};
    const char s[5] = {char(t >> 24), char(t >> 16), char(t >> 8), char(t), 0};
    for (const char* k : kSkip)
        if (std::strcmp(s, k) == 0) return true;
    return false;
}

// What Link has set down lit, thrown or shot: labelled, but A has never been for it (ph_pad_hooks.cpp, aim_type).
bool shot_type(uint32_t t) {
    for (const uint32_t id : {0x424F4D42u, 0x424D5459u, 0x41525257u, 0x504C444Du, 0x4E554C4Cu})  // BOMB BMTY ARRW PLDM NULL
        if (t == id) return true;
    return false;
}

Verb actor_verb(uint32_t type, uint32_t category, float& head) {
    head = 1.5f;
    if (type == 0x504F5354u) return head = 1.2f, Verb::Check;  // 'POST': a mailbox
    switch (category) {
    case 5: return Verb::Speak;
    case 4: return head = 0.9f, Verb::Lift;
    case 3: return head = 1.2f, Verb::Grab;
    case 2: return head = 1.0f, Verb::Attack;
    default: return Verb::None;
    }
}

// The chests two units wide: a dungeon's big one (the Temple of Courage's Bow) and the one a boss leaves.
constexpr int kBigChest = 90, kBossChest = 91;
constexpr int kCrystal = 16;  // a crystal switch: hit, it is lit
constexpr int kWallEye = 62;  // an eye high on a wall: shot, it shuts for good
bool wide_chest(int map_type) { return map_type == kBigChest || map_type == kBossChest; }

// A pull handle, a unit up its wall: that is where a tap takes hold of it (LinkFarore's kObjectTap and this much more).
constexpr int kPullHandle = 71;
constexpr float kHandleUp = 0.55f;

constexpr int kPost = 25;  // (a post's map object type; the ones by Gleeok are 144)

constexpr float kChestFar = 3.0f, kChestTouch = 1.3f;  // (from a small chest's middle)

float verb_reach(Verb v) {
    switch (v) {
    case Verb::Speak: return 3.2f;
    case Verb::Read: return 2.4f;
    case Verb::Attack: return 2.6f;
    case Verb::Check: return 2.6f;
    case Verb::Blow: return 2.2f;  // (the game's breath reaches about that far, the way Link faces)
    default: return 2.0f;
    }
}

}  // namespace

// Link's state (gLinkState among gLinkStates): 0 move, ... 6 scene; -1 not known.
int link_state(const Peek& peek) {
    const uint32_t cur = peek(kLinkState), tab = peek(kLinkStates);
    if (!in_ram(cur) || !in_ram(tab)) return -1;
    for (uint32_t i = 0; i < 7; i++)
        if (peek(tab + 4 * i) == cur) return int(i);
    return -1;
}

// Link holds something over his head (a pot, a rock, the Boss Key). His record keeps the held actor's reference
// (+0x3C its id, +0x40 its index in the actor table), and the game looks it up the way ActorManager::GetActor does:
// the actor at that index, alive (+0x118), with that id (+8). The reference can outlive the actor: a bomb that goes
// off in his hands while he walks leaves it set, and "Throw" stayed over Link for good (with no other prompt) until
// he lifted something else. So the actor itself is checked, as the game does.
uint32_t carried(const Peek& peek) {
    const uint32_t pl = peek(kPlayerLink);
    if ((pl >> 24) != 0x02) return 0;
    const uint32_t id = peek(pl + 0x3C);
    const int32_t idx = int32_t(peek(pl + 0x40));
    if (id == 0xFFFFFFFFu || idx < 0 || idx >= 1024) return 0;
    const uint32_t am = peek(kActorManager), tab = in_ram(am) ? peek(am + 0x10) : 0;
    if (!in_ram(tab)) return 1;  // (no table to look in: trust the record)
    const uint32_t a = peek(tab + 4 * uint32_t(idx));
    return in_ram(a) && byte_at(peek, a + 0x118) && peek(a + 8) == id ? a : 0;
}
bool carrying(const Peek& peek) { return carried(peek) != 0; }

Verb map_verb(int type, uint32_t state) {
    switch (type) {
    case kPullHandle: return Verb::Grab;               // the red handle on a wall or a block's side
    case 31: case 35: return Verb::Read;               // signs
    case kNumberSign: return Verb::Read;               // the number sign (it opens the drawing panel, mode 54)
    case 2: case 3: case 14: case 53: return Verb::Lift;  // rock, pots, barrel (type 1 is grass: cut, not lifted)
    case 10: return state == 8 ? Verb::None : Verb::Open;  // a treasure chest (3 while closed, 8 once opened)
    case 36: return state == 2 ? Verb::Lift : Verb::None;  // a bomb flower with its bomb grown (0 once picked)
    case kBigChest: case kBossChest:
        return state == 3 ? Verb::Open : Verb::None;  // closed (8 once opened; still rising, or opened, gets nothing)
    case 115: return Verb::Read;                       // a book open on a desk in a house
    case 6: return state == 1 ? Verb::Blow : Verb::None;   // a candle, burning
    case 18: return state != 2 ? Verb::Blow : Verb::None;  // a windmill not yet set turning for good
    default: return Verb::None;
    }
}

bool project(const Peek& peek, uint32_t cam, float wx, float wy, float wz, float& sx, float& sy) {
    if (!in_ram(cam)) return false;
    const float t = std::tan(float(int16_t(half_at(peek, cam + 4))) * (6.2831853f / 65536.0f));
    const float asp = q12(peek(cam + 8));
    if (t <= 0.01f || asp <= 0.01f) return false;
    const float d[3] = {wx - q12(peek(cam + 0x260)), wy - q12(peek(cam + 0x264)), wz - q12(peek(cam + 0x268))};
    float v[3];
    for (int j = 0; j < 3; j++) {
        v[j] = 0;
        for (int i = 0; i < 3; i++) v[j] += q12(peek(cam + 0x1C + 12 * uint32_t(i) + 4 * uint32_t(j))) * d[i];
    }
    if (v[2] > -0.05f) return false;  // behind the camera
    // (the half width is 96 * aspect DS pixels: a wide aspect's picture runs past 0 and 256)
    sx = 128.0f - 96.0f * v[0] / v[2] / t;
    sy = (v[1] / v[2] / t + 1.0f) * (4096.0f / 42.0f);
    return true;
}

bool link_at(const Peek& peek, uint32_t cam, float& sx, float& sy) {
    return project(peek, cam, q12(peek(kPlayerPos)), q12(peek(kPlayerPos + 4)) + 0.7f, q12(peek(kPlayerPos + 8)), sx, sy);
}

namespace {
std::atomic<uint32_t> g_held{0};
}
uint32_t held_target() { return g_held; }
void Chooser::reset() { g_held = ref_ = 0, frames_ = 0; }

Shown Chooser::frame(const Peek& peek, const mapobj::Typer& types, float stick_x, float stick_y, uint32_t cam,
                     bool acts) {
    Shown out;
    const float px = q12(peek(kPlayerPos)), py = q12(peek(kPlayerPos + 4)), pz = q12(peek(kPlayerPos + 8));
    const bool steered = std::hypot(stick_x, stick_y) > 0.3f;
    // the way the player steers (the stick), else the way Link faces
    const float facing = steered ? std::atan2(stick_x, stick_y)
                                 : float(half_at(peek, kPlayerAngle)) * (6.2831853f / 65536.0f);
    if (const uint32_t held = carried(peek)) {  // "Place" above where it goes, else "Throw" above Link
        reset();
        Place p;
        if (place_by(peek, held, px, py, pz, facing, p)) {
            out.on = project(peek, cam, p.x, p.y + 1.1f, p.z, out.x, out.y) && out.y > 8 && out.y < 184;
            if (!out.on) out.on = project(peek, cam, px, py + 2.1f, pz, out.x, out.y);
            if (out.on) out.verb = Verb::Place;
            return out;
        }
        if (project(peek, cam, px, py + 2.1f, pz, out.x, out.y)) out.on = true, out.verb = Verb::Throw;
        return out;
    }
    const int state = link_state(peek);
    if (state != 0 && state != 3) {  // (moving or following: not with an item out, rolling, hurt)
        reset();
        return out;
    }
    if (acts && steered && enemy_near(peek, px, py, pz)) {  // (A rolls)
        reset();
        return out;
    }
    const ActTarget t = choose(peek, types, px, py, pz, facing, ref_, acts).target;
    frames_ = t.on && t.ref == ref_ ? frames_ + 1 : 0;
    g_held = ref_ = t.ref;
    // the prompt: held two frames, never for an enemy (A attacks anyway)
    if (t.on && t.verb != Verb::Attack && frames_ >= 2 && project(peek, cam, t.x, t.y + t.head, t.z, out.x, out.y))
        out.on = true, out.verb = t.verb, out.map_type = t.map_type;
    return out;
}

namespace {
// Calls back with each free place of what he holds: a Force Gem's pedestal (class 21), the Boss Key's lock (33). Asked of the
// object's class as the game's own check does (func_ov017_0215e338, func_ov017_0215dff0): the function at +0x1C of its table,
// "mov r0, #type; bx lr". So neither release needs the map files for it. A place is free while its state (+8) is 0 (4: a gem
// is set; 5: the lock is open); a pedestal also names no gem (+0x64) and has none lying on it.
template <class F>
void each_place(const Peek& peek, uint32_t held, F&& found) {
    constexpr uint32_t kForceGem = 0x464F5243, kBossKey = 0x424B4559;  // 'FORC', 'BKEY'
    const uint32_t what = in_ram(held) ? peek(held + 4) : 0;
    if (what != kForceGem && what != kBossKey) return;
    const uint32_t type = what == kForceGem ? 21 : 33;
    const uint32_t am = peek(kActorManager);
    const uint32_t n = in_ram(am) ? half_at(peek, am) : 0, tab = in_ram(am) ? peek(am + 0x10) : 0;
    const uint32_t mgr = peek(mapobj::kObjManager);
    const uint32_t arr = in_ram(mgr) ? peek(mgr + 0xC) : 0, count = in_ram(mgr) ? peek(mgr + 0x10) : 0;
    for (uint32_t i = 0; in_ram(arr) && i < count && i < 512; i++) {
        const uint32_t o = peek(arr + 4 * i), table = in_ram(o) ? peek(o) : 0, fn = in_ram(table) ? peek(table + 0x1C) : 0;
        if (!in_ram(fn) || (fn & 3) || peek(fn) != (0xE3A00000u | type) || peek(fn + 4) != 0xE12FFF1Eu) continue;
        const Place p{q12(peek(o + 0x18)), q12(peek(o + 0x1C)), q12(peek(o + 0x20))};
        bool taken = peek(o + 8) != 0 || (what == kForceGem && peek(o + 0x64) != 0xFFFFFFFFu);
        for (uint32_t k = 0; what == kForceGem && in_ram(tab) && k < n && k < 512 && !taken; k++) {
            const uint32_t a = peek(tab + 4 * k);
            if (!in_ram(a) || a == held || !byte_at(peek, a + 0x118) || peek(a + 4) != kForceGem) continue;
            taken = std::hypot(q12(peek(a + 0x48)) - p.x, q12(peek(a + 0x50)) - p.z) < 0.8f;
        }
        if (!taken) found(p);
    }
}
// How near a place is by him: whichever way he faces (LinkFarore's, and about the game's own for a tap, 3.0), and when he
// faces it. That is what the last pedestal needs from between the two in front of it (4.2).
constexpr float kPlaceReach = 3.4f, kPlaceAhead = 5.0f, kPlaceAheadCos = 0.7f;
constexpr float kPlaceHigh = 2.5f;  // (up or down)
}  // namespace

bool place_by(const Peek& peek, uint32_t held, float px, float py, float pz, float facing, Place& out) {
    const float fx = std::sin(facing), fz = std::cos(facing);
    float best = 1e9f;
    each_place(peek, held, [&](const Place& p) {
        const float d = std::hypot(p.x - px, p.z - pz);
        const float ahead = d > 0.05f ? ((p.x - px) * fx + (p.z - pz) * fz) / d : 1.0f;
        if (std::fabs(p.y - py) > kPlaceHigh || d > (ahead >= kPlaceAheadCos ? kPlaceAhead : kPlaceReach)) return;
        if (const float score = d * (1.6f - ahead); score < best) best = score, out = p;
    });
    return best < 1e9f;
}

bool place_at(const Peek& peek, uint32_t held, float px, float py, float pz, float x, float z, Place& out) {
    float best = 1.5f;  // (the block it stands on, not only its top)
    each_place(peek, held, [&](const Place& p) {
        if (std::fabs(p.y - py) > kPlaceHigh || std::hypot(p.x - px, p.z - pz) > kPlaceAhead) return;
        if (const float d = std::hypot(p.x - x, p.z - z); d < best) best = d, out = p;
    });
    return best < 1.5f;
}

bool throw_target(const Peek& peek, uint32_t thrown, float px, float py, float pz, float facing, float& dx, float& dz) {
    const float fx = std::sin(facing), fz = std::cos(facing);
    const uint32_t am = peek(kActorManager);
    const uint32_t n = in_ram(am) ? half_at(peek, am) : 0, tab = in_ram(am) ? peek(am + 0x10) : 0;
    const auto actor = [&](uint32_t i) { const uint32_t a = peek(tab + 4 * i); return in_ram(a) && byte_at(peek, a + 0x118) ? a : 0u; };
    float best = 1e9f;
    for (uint32_t i = 0; in_ram(tab) && i < n && i < 512; i++) {
        const uint32_t a = actor(i);
        if (!a || a == thrown || !byte_at(peek, a + 0x11A) || peek(a + 0x12C) != 2 || shot_type(peek(a + 4)) ||
            int32_t(peek(a + 0x88)) <= 0) continue;
        const float x = q12(peek(a + 0x48)) - px, z = q12(peek(a + 0x50)) - pz, d = std::hypot(x, z);
        if (std::fabs(q12(peek(a + 0x4C)) - py) > 2.5f || d > 7.0f || d < 1.0f || (x * fx + z * fz) / d < 0.87f) continue;
        if (d < best) best = d, dx = x, dz = z;  // (30 degrees each side)
    }
    return best < 1e9f;
}

bool is_post(const Peek& peek, uint32_t at) { return in_ram(at) && byte_at(peek, at + 0x12) == 13; }

uint32_t post_ahead(const Peek& peek, float px, float py, float pz, float facing, float reach) {
    const uint32_t mgr = peek(mapobj::kObjManager);
    const uint32_t arr = in_ram(mgr) ? peek(mgr + 0xC) : 0, n = in_ram(mgr) ? peek(mgr + 0x10) : 0;
    uint32_t found = 0;
    for (uint32_t i = 0; in_ram(arr) && i < n && i < 512; i++) {
        const uint32_t o = peek(arr + 4 * i);
        if (!is_post(peek, o) || std::fabs(q12(peek(o + 0x1C)) - py) > 0.5f) continue;
        const float x = q12(peek(o + 0x18)) - px, z = q12(peek(o + 0x20)) - pz, d = std::hypot(x, z);
        if (d < 0.3f || d > reach || (x * std::sin(facing) + z * std::cos(facing)) / d < 0.8f) continue;
        found = o, reach = d;
    }
    return found;
}

bool on_post(const Peek& peek) { return link_state(peek) == 3 && peek(peek(kLinkState) + 4) == 10; }

bool is_enemy(const Peek& peek, uint32_t actor) { return peek(actor + 0x12C) == 2 && !shot_type(peek(actor + 4)); }

void world_entities(const Peek& peek, const mapobj::Typer& types, uint32_t cam, int wide_extra, std::vector<PhWorldEntity>& out, Here& link,
                    ntr::TargetMotion* motion, ntr::TargetLead lead, float top) {
    constexpr float kHigh = 2.5f;  // (up or down)
    out.clear();
    link = {q12(peek(kPlayerPos)), q12(peek(kPlayerPos + 4)), q12(peek(kPlayerPos + 8)),
            float(half_at(peek, kPlayerAngle)) * (6.2831853f / 65536.0f)};
    const auto add = [&](PhWorldEntity e, uint32_t ref, uint32_t at, float up, float size, float over = 0.0f) {
        e.stable_id = ref;
        e.world_x = q12(peek(at)), e.world_y = q12(peek(at + 4)), e.world_z = q12(peek(at + 8));
        if (std::fabs(e.world_y - link.y) > kHigh) return;
        // (an enemy that walks is aimed at where it will be; the mark stays on it)
        float ax = e.world_x, az = e.world_z;
        if (motion && !e.is_map_object) motion->ahead(ref, std::hypot(ax - link.x, az - link.z), lead, ax, az);
        float tx = 0, ty = 0;
        e.on_screen = project(peek, cam, e.world_x, e.world_y + up, e.world_z, e.screen_x, e.screen_y) &&
                      project(peek, cam, e.world_x, e.world_y + up + size, e.world_z, tx, ty) &&
                      project(peek, cam, ax, link.y + kThrowLevel, az, e.level_x, e.level_y) &&
                      e.screen_x >= -float(wide_extra) + 4 && e.screen_x < 252.0f + float(wide_extra) && e.screen_y >= top - over && e.screen_y < 188.0f;
        e.radius_px = std::clamp(std::fabs(e.screen_y - ty) * 1.2f, 8.0f, 26.0f);
        if (!e.on_screen && e.is_map_object && project(peek, cam, e.world_x, e.world_y + up, e.world_z, e.screen_x, e.screen_y) &&
            project(peek, cam, e.world_x, link.y + kThrowLevel, e.world_z, e.level_x, e.level_y)) {
            const float x = std::clamp(e.screen_x, 10.0f - float(wide_extra), 246.0f + float(wide_extra)), y = std::clamp(e.screen_y, 12.0f, 180.0f);
            e.at_edge = std::fabs(e.level_x - 128) < 128 + ntr::kOffPicture && std::fabs(e.level_y - 96) < 96 + ntr::kOffPicture;
            e.screen_x = x, e.screen_y = y, e.radius_px = 10.0f;
        }
        if (e.on_screen || e.is_map_object) out.push_back(e);  // (an orb off the picture can still be in the boomerang's way)
    };
    if (motion) motion->begin();
    if (const uint32_t am = peek(kActorManager); in_ram(am)) {
        const uint32_t n = half_at(peek, am), tab = peek(am + 0x10);
        for (uint32_t i = 0; in_ram(tab) && i < n && i < 512; i++) {
            const uint32_t a = peek(tab + 4 * i);
            if (!in_ram(a) || !byte_at(peek, a + 0x118) || !byte_at(peek, a + 0x11A) || int32_t(peek(a + 0x88)) <= 0) continue;
            const bool enemy = is_enemy(peek, a);
            const PhTargetRule* r = ph_find_target_rule(peek(a + 4), false);
            if (!enemy && !r) continue;
            PhWorldEntity e;
            e.is_enemy = enemy, e.type_id = peek(a + 4);
            const float middle = std::clamp(q12(peek(a + 0x80)), 0.25f, 2.0f);  // (its hit cylinder's, as A aims at it)
            add(e, a, a + 0x48, middle, std::max(middle, 0.4f), r && r->boss_part ? 20.0f : 0.0f);  // (a boss's part rises over the edge)
        }
    }
    if (const uint32_t mgr = peek(mapobj::kObjManager); in_ram(mgr)) {
        const uint32_t arr = peek(mgr + 0xC), n = peek(mgr + 0x10);
        for (uint32_t i = 0; in_ram(arr) && i < n && i < 512; i++) {
            const uint32_t o = peek(arr + 4 * i);
            if (!in_ram(o)) continue;
            const int type = is_post(peek, o) ? kPost : types.type(o, peek);  // (a post by its kind: in Europe too)
            const PhTargetRule* r = type >= 0 ? ph_find_target_rule(uint32_t(type), true) : nullptr;
            if (!r) continue;
            PhWorldEntity e;
            e.is_map_object = true, e.type_id = uint32_t(type);
            if (type == kCrystal) e.done = half_at(peek, o + 0x24) == 2;  // (3 until it is lit)
            if (type == kWallEye) e.done = peek(o + 8) == 2;              // (0 while it is open)
            // (under its wall the camera shows only the eye's lower half, its middle above the screen)
            add(e, o, o + 0x18, r->aim_height, 0.5f, type == kWallEye ? 16.0f : 0.0f);
        }
    }
}

bool enemy_near(const Peek& peek, float px, float py, float pz) {
    const uint32_t am = peek(kActorManager);
    if (!in_ram(am)) return false;
    const uint32_t n = half_at(peek, am), tab = peek(am + 0x10);
    for (uint32_t i = 0; in_ram(tab) && i < n && i < 512; i++) {
        const uint32_t a = peek(tab + 4 * i);
        if (!in_ram(a) || !byte_at(peek, a + 0x118) || !byte_at(peek, a + 0x11A)) continue;
        const float size = q12(peek(a + 0x88));
        if (size <= 0 || peek(a + 0x12C) != 2 || shot_type(peek(a + 4))) continue;
        if (std::fabs(q12(peek(a + 0x4C)) - py) > 2.0f) continue;
        const float d = std::hypot(q12(peek(a + 0x48)) - px, q12(peek(a + 0x50)) - pz);
        if (d - size <= ntr::prompt::kEnemyNear) return true;
    }
    return false;
}

Choice choose(const Peek& peek, const mapobj::Typer& types, float px, float py, float pz, float facing, uint32_t held,
              bool foes) {
    Choice out;
    // Nothing where the prompt names nothing (Chooser::frame): with something over his head, which A throws straight
    // ahead, and with an item out, where only the pads' own aim is left.
    if (carrying(peek)) return out;
    if (const int state = link_state(peek); state != 0 && state != 3) return out;
    const float dx = std::sin(facing), dz = std::cos(facing);
    const auto place = [&](float x, float z, float& d, float& cosine) {  // (flat, from Link)
        const float ox = x - px, oz = z - pz;
        d = std::sqrt(ox * ox + oz * oz), cosine = d > 0.01f ? (ox * dx + oz * dz) / d : 1.0f;
    };
    std::vector<ntr::prompt::Foe> near;
    ActTarget& best = out.target;
    float lost = 1e9f;  // (the best target an enemy came before)
    const auto consider = [&](ActTarget c) {
        if (std::fabs(c.y - py) > 2.0f) return;  // (another floor)
        // A block is grabbed from beside it. Link standing on top of one (a block is a unit tall) was offered
        // "Grab" for what he stood on.
        if (c.verb == Verb::Grab && std::fabs(c.y - (c.map_type == kPullHandle ? kHandleUp : 0.0f) - py) > 0.5f) return;
        // A sign is read standing beside it, not from a ledge above or below it (a ledge is 1.2 up). A desk
        // book is the exception: it lies on its desk, above the floor Link stands on.
        if (c.verb == Verb::Read && c.map_type != 115 && std::fabs(c.y - py) > 0.6f) return;
        if (c.verb == Verb::Climb && std::fabs(c.y - py) > 0.5f) return;  // (the one he stands on, or another floor)
        if (c.map_type == 115 && (c.y - py < -0.3f || c.y - py > 1.4f)) return;
        float d, cosine;
        place(c.x, c.z, d, cosine);
        // (Link stands further from a wide chest's middle than from a small one's)
        const float wide = wide_chest(c.map_type) ? 1.0f : 0.0f;
        const bool chest = c.verb == Verb::Open, level = std::fabs(c.y - py) <= 0.6f;
        // A chest a step further off is his too, on his level and more or less ahead: he walks up to it, as after a tap.
        const bool walk_up = chest && level && cosine >= 0.7f && d <= kChestFar + wide;
        if (d > verb_reach(c.verb) + wide && !walk_up) return;
        // Behind or beside (unless touching: a chest's own size keeps him a unit from its middle, so there it is further,
        // and only beside: pushed away from it, he rolls).
        const bool at_chest = chest && level && cosine >= -0.1f && d <= kChestTouch + wide;
        if (cosine < 0.25f && d > 0.9f && !at_chest) return;
        c.score = ntr::prompt::ahead_score(d, cosine);
        if (c.verb == Verb::Attack) c.score += 0.6f;  // talking or lifting beats a nearby enemy
        const bool kept = held && c.ref == held;
        if (kept) c.score *= 0.7f;  // (the target held: no flicker between neighbours)
        // Each target against the enemies by itself: one that loses to an enemy must not hide one that does not.
        if (const uint32_t enemy = ntr::prompt::enemy_before(near, c.score, cosine, kept)) {
            if (c.score < lost) lost = c.score, out.enemy = enemy;
        } else if (!best.on || c.score < best.score) {
            best = c, best.on = true;
        }
    };
    // actors: the enemies first, when they are A's to strike, then everyone else
    if (const uint32_t am = peek(kActorManager); in_ram(am)) {
        const uint32_t n = half_at(peek, am), tab = peek(am + 0x10);
        for (const bool enemies : {true, false}) {
            for (uint32_t i = 0; in_ram(tab) && i < n && i < 512; i++) {
                const uint32_t a = peek(tab + 4 * i);
                if (!in_ram(a) || !byte_at(peek, a + 0x118) || !byte_at(peek, a + 0x11A) || peek(a + 0x88) == 0)
                    continue;  // (alive, visible, with a hit cylinder: not scenery or effects)
                const uint32_t t = peek(a + 4);
                if (skip_type(t) || (foes && shot_type(t))) continue;
                ActTarget c;
                c.ref = a, c.verb = actor_verb(t, peek(a + 0x12C), c.head);
                if (c.verb == Verb::None || (foes && c.verb == Verb::Attack) != enemies) continue;
                c.x = q12(peek(a + 0x48)), c.y = q12(peek(a + 0x4C)), c.z = q12(peek(a + 0x50));
                if (!enemies) {
                    consider(c);
                    continue;
                }
                ntr::prompt::Foe f;
                f.ref = a, f.size = q12(peek(a + 0x88));
                place(c.x, c.z, f.d, f.cosine);
                if (std::fabs(c.y - py) <= 2.0f && ntr::prompt::in_aim(f)) near.push_back(f);
            }
        }
    }
    // map objects
    if (const uint32_t mgr = peek(mapobj::kObjManager); in_ram(mgr)) {
        const uint32_t arr = peek(mgr + 0xC), n = peek(mgr + 0x10);
        for (uint32_t i = 0; in_ram(arr) && i < n && i < 512; i++) {
            const uint32_t o = peek(arr + 4 * i);
            if (!in_ram(o)) continue;
            const int mt = types.type(o, peek);
            ActTarget c;
            c.ref = o, c.map_type = mt, c.verb = map_verb(mt, peek(o + 8));
            // (known by its kind, not its type: in Europe too, where the types are not)
            if (is_post(peek, o)) c.map_type = kPost, c.verb = Verb::Climb;
            if (mt == kPullHandle && link_state(peek) == 3) continue;  // (one is held: pulled, or let go with B)
            if (c.verb == Verb::None) continue;
            c.x = q12(peek(o + 0x18)), c.y = q12(peek(o + 0x1C)), c.z = q12(peek(o + 0x20));
            c.head = c.verb == Verb::Read ? 1.3f : c.verb == Verb::Open ? 1.1f : c.verb == Verb::Blow ? 1.9f : c.verb == Verb::Climb ? 1.4f : 0.9f;
            if (mt == kPullHandle) c.y += kHandleUp, c.head = 0.6f;
            if (wide_chest(mt)) c.head = 1.6f;  // (twice a chest's size)
            if (mt == 115) {
                // The book is drawn on its desk (type 51), not where its object stands (beside the desk, by the
                // stool): in Molida's hideaway the prompt floated over the stool. It goes on the nearest desk's top
                // instead, where a tap on the DS reads it.
                float bd = 1.8f;
                for (uint32_t j = 0; j < n && j < 512; j++) {
                    const uint32_t d = peek(arr + 4 * j);
                    if (!in_ram(d) || types.type(d, peek) != kDesk) continue;
                    const float ex = q12(peek(d + 0x18)), ez = q12(peek(d + 0x20));
                    const float dd = std::sqrt((ex - c.x) * (ex - c.x) + (ez - c.z) * (ez - c.z));
                    if (dd < bd) bd = dd, c.x = ex, c.z = ez, c.y = q12(peek(d + 0x1C)) + 0.3f, c.head = 0.7f;
                }
            }
            consider(c);
        }
    }
    if (best.on) out.enemy = 0;
    return out;
}

}  // namespace ph::prompt
