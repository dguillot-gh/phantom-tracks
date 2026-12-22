// Spirit Tracks's action prompt (st_prompt.hpp). Ported from LinkFarore's ST-PC-Recomp (commit 3c9ab82),
// runtime/src/assist_st.c.
#include "st_prompt.hpp"

#include <cmath>
#include <cstring>

namespace st::prompt {

namespace {
bool in_ram(uint32_t a) { return (a >= 0x02000000u && a < 0x02400000u) || (a >= 0x027E0000u && a < 0x027E4000u); }
float q12(uint32_t v) { return float(int32_t(v)) / 4096.0f; }
uint32_t half_at(const Peek& peek, uint32_t a) { return (peek(a & ~3u) >> (8 * (a & 2))) & 0xFFFF; }
constexpr uint32_t fcc(char a, char b, char c, char d) {
    return uint32_t(uint8_t(a)) << 24 | uint32_t(uint8_t(b)) << 16 | uint32_t(uint8_t(c)) << 8 | uint32_t(uint8_t(d));
}
constexpr uint32_t kTableMax = 1024;  // (entries walked at most in a manager's table)

// Link's position and facing (radians; 0 down the screen); false: not known, or a cutscene's records in use.
bool link_world(const Peek& peek, float& x, float& y, float& z, float& ang) {
    const uint32_t m = peek(kPlayers);
    if (!in_ram(m) || in_ram(peek(m + 0x3C))) return false;
    const uint32_t l = peek(m + 0x40);
    if (!in_ram(l)) return false;
    const uint32_t p = peek(l + 0x32C);
    if (!in_ram(p)) return false;
    x = q12(peek(p)), y = q12(peek(p + 4)), z = q12(peek(p + 8));
    ang = float(half_at(peek, p + 0x30)) * (6.2831853f / 65536.0f);
    return true;
}

// What Link carries (an actor marked grabbed, close above him), or 0.
uint32_t carried(const Peek& peek, float lx, float ly, float lz) {
    const uint32_t m = peek(kActorManager);
    if (!in_ram(m)) return 0;
    const uint32_t t0 = peek(m), t1 = peek(m + 4);
    for (uint32_t p = t0; in_ram(p) && p < t1 && p < t0 + 4 * kTableMax; p += 4) {
        const uint32_t a = peek(p);
        if (!in_ram(a) || (peek(a + 0x58) & 0x101) != 0x101) continue;
        const float dx = q12(peek(a + 4)) - lx, dy = q12(peek(a + 8)) - ly, dz = q12(peek(a + 12)) - lz;
        if (dx * dx + dz * dz < 1.0f && dy > 0.3f && dy < 3.0f) return a;
    }
    return 0;
}
}  // namespace

Release release_for(const std::string& game_code, int revision) {
    Release r;
    if (game_code == "BKIE" && revision == 0) r.person_vtable = kPersonUsa;
    else if (game_code == "BKIP" && revision == 0) r.person_vtable = kPersonEur;
    else if (game_code == "BKIP" && revision == 1) r.person_vtable = kPersonEur1;
    return r;
}

namespace {
Release g_release;
}
void set_release(const std::string& game_code, int revision) { g_release = release_for(game_code, revision); }
Release release() { return g_release; }

bool read_glb(const Peek& peek, Matrices& m) {
    for (uint32_t i = 0; i < 12; i++) m.c[i] = q12(peek(kG3dGlb + 0x4C + 4 * i));
    for (uint32_t i = 0; i < 16; i++) m.p[i] = q12(peek(kG3dGlb + 0x08 + 4 * i));
    const bool identity = std::fabs(m.c[0] - 1) < 0.01f && std::fabs(m.c[4] - 1) < 0.01f &&
                          std::fabs(m.c[8] - 1) < 0.01f &&
                          std::fabs(m.c[9]) + std::fabs(m.c[10]) + std::fabs(m.c[11]) < 0.01f;
    return !identity;
}

void Camera::note(const Peek& peek) {
    Matrices m;
    if (!read_glb(peek, m)) return;
    std::lock_guard<std::mutex> lock(mutex_);
    kept_ = m, have_ = true, age_ = 0;
}
void Camera::tick() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (age_ < 1000000) age_++;
}
bool Camera::get(const Peek& peek, Matrices& m) {
    if (read_glb(peek, m)) {
        std::lock_guard<std::mutex> lock(mutex_);
        kept_ = m, have_ = true, age_ = 0;
        return true;
    }
    std::lock_guard<std::mutex> lock(mutex_);
    if (!have_ || age_ > kNoteFrames + 1) return false;  // (tick runs once before the frame's get)
    m = kept_;
    return true;
}
void Camera::reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    have_ = false, age_ = 0;
}
Camera& camera() {
    static Camera c;
    return c;
}

bool project(const Matrices& m, float wx, float wy, float wz, float& sx, float& sy) {
    float v[3], cl[4];
    for (int j = 0; j < 3; j++) v[j] = wx * m.c[j] + wy * m.c[3 + j] + wz * m.c[6 + j] + m.c[9 + j];
    for (int j = 0; j < 4; j++) cl[j] = v[0] * m.p[j] + v[1] * m.p[4 + j] + v[2] * m.p[8 + j] + m.p[12 + j];
    if (cl[3] < 0.01f) return false;
    sx = (cl[0] / cl[3] + 1.0f) * 128.0f;
    sy = (1.0f - cl[1] / cl[3]) * 96.0f;
    return sx > -512 && sx < 768 && sy > -512 && sy < 704;
}

float reach(Verb v) {
    switch (v) {
    case Verb::Speak: return 3.2f;
    case Verb::Read: case Verb::Stamp: case Verb::Grab: return 2.4f;
    case Verb::Check: return 2.6f;
    default: return 2.0f;
    }
}

Verb actor_verb(const Peek& peek, uint32_t a, const Release& rel, float& head, float& tap_h) {
    const uint32_t fl = peek(a + 0x58), prof = peek(a + 0x90);
    if ((fl & 3) != 3 || !in_ram(prof)) return Verb::None;  // (alive and shown)
    head = 1.55f, tap_h = 0.7f;
    if (fl & 0x100) return Verb::None;  // (grabbed: what Link carries)
    const uint32_t id = peek(prof + 0x20);
    if (id == fcc('P', 'O', 'S', 'T')) return head = 1.2f, tap_h = 0.5f, Verb::Check;  // a mailbox
    if (id == fcc('N', 'S', 'T', 'N') || id == fcc('N', 'T', 'U', 'B'))
        return head = 1.0f, tap_h = 0.4f, Verb::Lift;  // (a rock / pot set down)
    if (id == fcc('K', 'O', 'K', 'O')) return head = 0.9f, tap_h = 0.3f, Verb::Lift;   // cuccos
    if (id == fcc('Z', 'L', 'S', 'L')) return head = 1.7f, tap_h = 0.9f, Verb::Speak;  // Zelda's spirit, beside Link
    if (id == fcc('P', 'S', 'B', 'K')) return head = 1.3f, tap_h = 0.5f, Verb::Grab;   // a block to push (1x1)
    if (id == fcc('P', 'B', 'K', '2')) return head = 2.3f, tap_h = 1.0f, Verb::Grab;   // (2x2)
    if (rel.person_vtable && peek(a + 0x12C) == rel.person_vtable) return Verb::Speak;  // a person
    return Verb::None;
}

Verb obj_verb(const Peek& peek, uint32_t o, float& head, float& tap_h) {
    const uint32_t prof = peek(o + 0x3C), fl = half_at(peek, o + 0x1C);
    if (!(fl & 1) || !in_ram(prof)) return Verb::None;
    const uint32_t id = peek(prof + 0x10), base = peek(prof + 0x14);
    const int st = int(int16_t(half_at(peek, o + 0x16)));
    tap_h = 0.4f;
    if (id == fcc('K', 'N', 'B', 'N')) return head = 1.35f, Verb::Read;   // a sign
    if (id == fcc('S', 'P', 'T', 'B')) return head = 1.35f, Verb::Stamp;  // a stamp station
    if (id == fcc('S', 'T', 'N', 'E') && st == 0) return head = 1.0f, Verb::Lift;  // a rock
    if (id == fcc('T', 'S', 'U', 'B') && st == 0) return head = 0.9f, Verb::Lift;  // a pot
    // a Crested Door, closed (examined, it asks for a symbol to be drawn)
    if (id == fcc('D', 'O', 'P', 'A') && peek(o + 0x50) == 0) return head = 2.4f, tap_h = 1.2f, Verb::Check;
    // treasure chests (TRES and its kinds by their base ID, TRLS too): closed in states 2 and 3, 8 opened
    // (MapObjectChestBase::func_ov031_021037d0)
    const bool chest = id == fcc('T', 'R', 'E', 'S') || base == fcc('T', 'R', 'E', 'S') || id == fcc('T', 'R', 'L', 'S') ||
                       base == fcc('T', 'R', 'L', 'S');
    if (chest && (st == 2 || st == 3)) return head = 1.15f, tap_h = 0.5f, Verb::Open;
    return Verb::None;
}

Shown Chooser::frame(const Peek& peek, const Release& rel, const Matrices& cam, float stick_x, float stick_y) {
    Shown out;
    float lx, ly, lz, la;
    float lsx, lsy;
    if (!link_world(peek, lx, ly, lz, la) || !project(cam, lx, ly + 0.45f, lz, lsx, lsy)) {
        reset();
        return out;
    }
    // Carrying: "Throw" above Link.
    if (carried(peek, lx, ly, lz)) {
        reset();
        if (project(cam, lx, ly + 2.3f, lz, out.x, out.y)) out.on = true, out.verb = Verb::Throw;
        return out;
    }
    // The way on the screen: the stick, else the way Link faces as the screen shows it.
    float sdx = 0, sdy = 1;
    if (const float m = std::sqrt(stick_x * stick_x + stick_y * stick_y); m > 0.3f) {
        sdx = stick_x / m, sdy = stick_y / m;
    } else if (float fx, fy; project(cam, lx + std::sin(la) * 0.8f, ly + 0.45f, lz + std::cos(la) * 0.8f, fx, fy)) {
        const float dx = fx - lsx, dy = fy - lsy, m2 = std::sqrt(dx * dx + dy * dy);
        if (m2 > 0.5f) sdx = dx / m2, sdy = dy / m2;
    }
    struct Cand {
        Verb verb = Verb::None;
        uint32_t ref = 0;
        float x = 0, y = 0, z = 0, head = 0;
    } best;
    float best_s = 1e9f;
    for (int k = 0; k < 2; k++) {
        const uint32_t m = peek(k ? kMapObjManager : kActorManager);
        if (!in_ram(m)) continue;
        const uint32_t t0 = peek(m), t1 = peek(m + 4);
        for (uint32_t p = t0; in_ram(p) && p < t1 && p < t0 + 4 * kTableMax; p += 4) {
            const uint32_t a = peek(p);
            if (!in_ram(a)) continue;
            Cand c;
            float tap_h = 0;
            c.ref = a;
            c.verb = k ? obj_verb(peek, a, c.head, tap_h) : actor_verb(peek, a, rel, c.head, tap_h);
            if (c.verb == Verb::None) continue;
            c.x = q12(peek(a + 4)), c.y = q12(peek(a + 8)), c.z = q12(peek(a + 12));
            if (std::fabs(c.y - ly) > 2.0f) continue;  // (another floor)
            const float ox = c.x - lx, oz = c.z - lz, d = std::sqrt(ox * ox + oz * oz);
            if (d > reach(c.verb)) continue;
            float sx, sy;  // (the direction as the player sees it: on the screen, from Link)
            if (!project(cam, c.x, c.y + 0.45f, c.z, sx, sy)) continue;
            const float vx = sx - lsx, vy = sy - lsy, vm = std::sqrt(vx * vx + vy * vy);
            const float cosang = vm > 2 ? (vx * sdx + vy * sdy) / vm : 1;
            if (cosang < 0.25f && d > 0.9f) continue;  // (behind or beside, unless touching)
            float s = d * (1.7f - cosang);
            if (!k && peek(peek(a + 0x90) + 0x20) == fcc('Z', 'L', 'S', 'L')) s += 3.0f;  // (Zelda at his side: others first)
            if (verb_ != Verb::None && ref_ == a) s *= 0.7f;  // (the target held: no flicker between neighbours)
            if (s < best_s) best_s = s, best = c;
        }
    }
    frames_ = best.verb != Verb::None && best.ref == ref_ ? frames_ + 1 : 0;
    verb_ = best.verb, ref_ = best.ref;
    if (best.verb != Verb::None && frames_ >= 2 && project(cam, best.x, best.y + best.head, best.z, out.x, out.y))
        out.on = true, out.verb = best.verb, out.ref = best.ref;
    return out;
}

ActTarget act_target(const Peek& peek, const Release& rel, float lx, float ly, float lz, float facing) {
    ActTarget out;
    if (carried(peek, lx, ly, lz)) return out;  // (carrying: A throws, it does not act on a target)
    const float dx = std::sin(facing), dz = std::cos(facing);
    float best_s = 1e9f;
    for (int k = 0; k < 2; k++) {
        const uint32_t m = peek(k ? kMapObjManager : kActorManager);
        if (!in_ram(m)) continue;
        const uint32_t t0 = peek(m), t1 = peek(m + 4);
        for (uint32_t p = t0; in_ram(p) && p < t1 && p < t0 + 4 * kTableMax; p += 4) {
            const uint32_t a = peek(p);
            if (!in_ram(a)) continue;
            float head = 0, tap_h = 0;
            const Verb v = k ? obj_verb(peek, a, head, tap_h) : actor_verb(peek, a, rel, head, tap_h);
            if (v == Verb::None) continue;
            const float x = q12(peek(a + 4)), y = q12(peek(a + 8)), z = q12(peek(a + 12));
            if (std::fabs(y - ly) > 2.0f) continue;  // (another floor, as the chooser)
            const float ox = x - lx, oz = z - lz, d = std::sqrt(ox * ox + oz * oz);
            if (d > reach(v)) continue;
            const float cosang = d > 0.01f ? (ox * dx + oz * dz) / d : 1.0f;
            if (cosang < 0.25f && d > 0.9f) continue;  // (behind or beside, unless touching, as the chooser)
            float s = d * (1.7f - cosang);
            if (!k && peek(peek(a + 0x90) + 0x20) == fcc('Z', 'L', 'S', 'L')) s += 3.0f;  // (Zelda at his side)
            if (s < best_s) {
                best_s = s;
                out.on = true, out.object = k != 0, out.ref = a, out.verb = v;
                out.x = x, out.y = y, out.z = z, out.tap_h = tap_h, out.score = s;
            }
        }
    }
    return out;
}

bool actor_first(const Peek& peek, const Release& rel, const ActTarget& t, uint32_t actor, float lx, float ly, float lz,
                 float facing) {
    if (!t.on) return true;
    float head = 0, tap_h = 0;
    if (actor_verb(peek, actor, rel, head, tap_h) != Verb::None || std::fabs(q12(peek(actor + 8)) - ly) > 2.0f) return false;
    const float ox = q12(peek(actor + 4)) - lx, oz = q12(peek(actor + 12)) - lz, d = std::sqrt(ox * ox + oz * oz);
    const float cosang = d > 0.01f ? (ox * std::sin(facing) + oz * std::cos(facing)) / d : 1.0f;
    return d * (1.7f - cosang) < t.score;
}

bool link_heading(const Peek& peek, float& facing) {
    float x, y, z, ang;
    if (!link_world(peek, x, y, z, ang)) return false;
    facing = ang;
    return true;
}

}  // namespace st::prompt
