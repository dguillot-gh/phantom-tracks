// The action prompt (ph_prompt.hpp). Ported from LinkFarore's PH-PC-Recomp (commit 4797c2a; the bomb flower,
// boss chest, desk book and height gates from v0.9.7, commit ae59405; the carry check from v0.9.6, opened chests and
// the desk book's place from v0.9.9), runtime/src/assist.c.
#include "ph_prompt.hpp"

#include <cmath>
#include <cstring>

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

struct Cand {
    Verb verb = Verb::None;
    uint32_t ref = 0;
    float x = 0, y = 0, z = 0, head = 0;
    int map_type = -1;
};

float score(const Cand& c, float px, float pz, float dx, float dz) {
    const float ox = c.x - px, oz = c.z - pz, d = std::sqrt(ox * ox + oz * oz);
    if (d > verb_reach(c.verb)) return -1;
    const float cosang = d > 0.01f ? (ox * dx + oz * dz) / d : 1;
    if (cosang < 0.25f && d > 0.9f) return -1;  // behind or beside (unless touching)
    float s = d * (1.7f - cosang);
    if (c.verb == Verb::Attack) s += 0.6f;  // talking or lifting beats a nearby enemy
    return s;
}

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
bool carrying(const Peek& peek) {
    const uint32_t pl = peek(kPlayerLink);
    if ((pl >> 24) != 0x02) return false;
    const uint32_t id = peek(pl + 0x3C);
    const int32_t idx = int32_t(peek(pl + 0x40));
    if (id == 0xFFFFFFFFu || idx < 0 || idx >= 1024) return false;
    const uint32_t am = peek(kActorManager), tab = in_ram(am) ? peek(am + 0x10) : 0;
    if (!in_ram(tab)) return true;  // (no table to look in: trust the record)
    const uint32_t a = peek(tab + 4 * uint32_t(idx));
    return in_ram(a) && byte_at(peek, a + 0x118) && peek(a + 8) == id;
}
}  // namespace

Verb map_verb(int type, uint32_t state) {
    switch (type) {
    case 31: case 35: return Verb::Read;               // signs
    case kNumberSign: return Verb::Read;               // the number sign (it opens the drawing panel, mode 54)
    case 2: case 3: case 14: case 53: return Verb::Lift;  // rock, pots, barrel (type 1 is grass: cut, not lifted)
    case 10: return state == 8 ? Verb::None : Verb::Open;  // a treasure chest (3 while closed, 8 once opened)
    case 36: return state == 2 ? Verb::Lift : Verb::None;  // a bomb flower with its bomb grown (0 once picked)
    case 91: return state == 3 ? Verb::Open : Verb::None;  // the big chest a boss leaves, closed (8 once opened;
                                                            // still rising, or opened, gets nothing)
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

Shown Chooser::frame(const Peek& peek, const mapobj::Typer& types, float stick_x, float stick_y, uint32_t cam) {
    Shown out;
    const float px = q12(peek(kPlayerPos)), py = q12(peek(kPlayerPos + 4)), pz = q12(peek(kPlayerPos + 8));
    if (carrying(peek)) {  // "Throw" above Link
        reset();
        if (project(peek, cam, px, py + 2.1f, pz, out.x, out.y)) out.on = true, out.verb = Verb::Throw;
        return out;
    }
    const int state = link_state(peek);
    if (state != 0 && state != 3) {  // (moving or following: not with an item out, rolling, hurt)
        reset();
        return out;
    }
    // the way the player steers (the stick), else the way Link faces
    float dx, dz;
    if (const float m = std::sqrt(stick_x * stick_x + stick_y * stick_y); m > 0.3f) {
        dx = stick_x / m, dz = stick_y / m;
    } else {
        const float f = float(half_at(peek, kPlayerAngle)) * (6.2831853f / 65536.0f);
        dx = std::sin(f), dz = std::cos(f);
    }
    Cand best;
    float best_s = 1e9f;
    const auto consider = [&](const Cand& c) {
        if (std::fabs(c.y - py) > 2.0f) return;  // (another floor)
        // A block is grabbed from beside it. Link standing on top of one (a block is a unit tall) was offered
        // "Grab" for what he stood on.
        if (c.verb == Verb::Grab && std::fabs(c.y - py) > 0.5f) return;
        // A sign is read standing beside it, not from a ledge above or below it (a ledge is 1.2 up). A desk
        // book is the exception: it lies on its desk, above the floor Link stands on.
        if (c.verb == Verb::Read && c.map_type != 115 && std::fabs(c.y - py) > 0.6f) return;
        if (c.map_type == 115 && (c.y - py < -0.3f || c.y - py > 1.4f)) return;
        float s = score(c, px, pz, dx, dz);
        if (s < 0) return;
        if (verb_ != Verb::None && ref_ == c.ref) s *= 0.7f;  // (the target held: no flicker between neighbours)
        if (s < best_s) best_s = s, best = c;
    };
    // actors
    if (const uint32_t am = peek(kActorManager); in_ram(am)) {
        const uint32_t n = half_at(peek, am), tab = peek(am + 0x10);
        for (uint32_t i = 0; in_ram(tab) && i < n && i < 512; i++) {
            const uint32_t a = peek(tab + 4 * i);
            if (!in_ram(a) || !byte_at(peek, a + 0x118) || !byte_at(peek, a + 0x11A) || peek(a + 0x88) == 0)
                continue;  // (alive, visible, with a hit cylinder: not scenery or effects)
            const uint32_t t = peek(a + 4);
            if (skip_type(t)) continue;
            Cand c;
            c.ref = a, c.verb = actor_verb(t, peek(a + 0x12C), c.head);
            if (c.verb == Verb::None) continue;
            c.x = q12(peek(a + 0x48)), c.y = q12(peek(a + 0x4C)), c.z = q12(peek(a + 0x50));
            consider(c);
        }
    }
    // map objects
    if (const uint32_t mgr = peek(mapobj::kObjManager); in_ram(mgr)) {
        const uint32_t arr = peek(mgr + 0xC), n = peek(mgr + 0x10);
        for (uint32_t i = 0; in_ram(arr) && i < n && i < 512; i++) {
            const uint32_t o = peek(arr + 4 * i);
            if (!in_ram(o)) continue;
            const int mt = types.type(o, peek);
            Cand c;
            c.ref = o, c.map_type = mt, c.verb = map_verb(mt, peek(o + 8));
            if (c.verb == Verb::None) continue;
            c.x = q12(peek(o + 0x18)), c.y = q12(peek(o + 0x1C)), c.z = q12(peek(o + 0x20));
            c.head = c.verb == Verb::Read ? 1.3f : c.verb == Verb::Open ? 1.1f : c.verb == Verb::Blow ? 1.9f : 0.9f;
            if (mt == 91) c.head = 1.6f;  // (twice a chest's size)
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
    frames_ = best.verb != Verb::None && best.ref == ref_ ? frames_ + 1 : 0;
    verb_ = best.verb, ref_ = best.ref;
    // the prompt: held two frames, never for an enemy (A attacks anyway)
    if (best.verb != Verb::None && best.verb != Verb::Attack && frames_ >= 2 &&
        project(peek, cam, best.x, best.y + best.head, best.z, out.x, out.y))
        out.on = true, out.verb = best.verb, out.map_type = best.map_type;
    return out;
}

ActTarget act_object(const Peek& peek, const mapobj::Typer& types, float px, float py, float pz, float facing) {
    ActTarget out;
    // Nothing where the prompt names nothing (Chooser::frame): with something over his head A throws it straight ahead,
    // and with an item out it is the item's tap - a pot in reach must not pull either one aside.
    if (carrying(peek)) return out;
    if (const int state = link_state(peek); state != 0 && state != 3) return out;
    const float dx = std::sin(facing), dz = std::cos(facing);
    Cand best;
    float best_s = 1e9f;
    const uint32_t mgr = peek(mapobj::kObjManager);
    if (!in_ram(mgr)) return out;
    const uint32_t arr = peek(mgr + 0xC), n = peek(mgr + 0x10);
    if (!in_ram(arr)) return out;
    for (uint32_t i = 0; i < n && i < 512; i++) {
        const uint32_t o = peek(arr + 4 * i);
        if (!in_ram(o)) continue;
        const int mt = types.type(o, peek);
        Cand c;
        c.ref = o, c.map_type = mt, c.verb = map_verb(mt, peek(o + 8));
        if (c.verb == Verb::None || c.verb == Verb::Blow) continue;  // (a tap is not a breath)
        c.x = q12(peek(o + 0x18)), c.y = q12(peek(o + 0x1C)), c.z = q12(peek(o + 0x20));
        c.head = c.verb == Verb::Read ? 1.3f : c.verb == Verb::Open ? 1.1f : 0.9f;
        if (mt == 91) c.head = 1.6f;  // (twice a chest's size)
        if (mt == 115) {
            // The book on its desk, as the prompt has it (Chooser::frame): the tap goes where the DS's reads it.
            float bd = 1.8f;
            for (uint32_t j = 0; j < n && j < 512; j++) {
                const uint32_t d = peek(arr + 4 * j);
                if (!in_ram(d) || types.type(d, peek) != kDesk) continue;
                const float ex = q12(peek(d + 0x18)), ez = q12(peek(d + 0x20));
                const float dd = std::sqrt((ex - c.x) * (ex - c.x) + (ez - c.z) * (ez - c.z));
                if (dd < bd) bd = dd, c.x = ex, c.z = ez, c.y = q12(peek(d + 0x1C)) + 0.3f, c.head = 0.7f;
            }
        }
        // (the prompt's floor gates, as Chooser::frame: another floor; a sign read from beside it, not from a
        // ledge; a book at its desk's height)
        if (std::fabs(c.y - py) > 2.0f) continue;
        if (c.verb == Verb::Read && mt != 115 && std::fabs(c.y - py) > 0.6f) continue;
        if (mt == 115 && (c.y - py < -0.3f || c.y - py > 1.4f)) continue;
        const float s = score(c, px, pz, dx, dz);
        if (s < 0) continue;
        if (s < best_s) best_s = s, best = c;
    }
    if (best.verb == Verb::None) return out;
    out.on = true, out.ref = best.ref, out.verb = best.verb, out.map_type = best.map_type;
    out.x = best.x, out.y = best.y, out.z = best.z, out.score = best_s;
    out.tap_h = 0.35f;  // (LinkFarore's tap height for a map object, tap_cand)
    return out;
}

bool object_first(const Peek& peek, const ActTarget& t, uint32_t actor, float px, float py, float pz, float facing) {
    if (!t.on) return false;
    if (std::fabs(q12(peek(actor + 0x4C)) - py) > 2.0f) return true;  // (another floor)
    float head = 0;
    const Verb v = actor_verb(peek(actor + 4), peek(actor + 0x12C), head);
    const float ox = q12(peek(actor + 0x48)) - px, oz = q12(peek(actor + 0x50)) - pz, d = std::sqrt(ox * ox + oz * oz);
    if (v != Verb::None && v != Verb::Attack && d > verb_reach(v)) return true;  // (the prompt would not name them)
    const float cosang = d > 0.01f ? (ox * std::sin(facing) + oz * std::cos(facing)) / d : 1.0f;
    return t.score < d * (1.7f - cosang);
}

}  // namespace ph::prompt
