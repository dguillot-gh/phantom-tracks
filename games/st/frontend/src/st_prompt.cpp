// Spirit Tracks's action prompt (st_prompt.hpp). Ported from LinkFarore's ST-PC-Recomp (commit 3c9ab82),
// runtime/src/assist_st.c.
#include "st_prompt.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <vector>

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

namespace {
// A boss's room that is one view over both screens (Stagnox's) has a camera for each half, side by side in memory: the same eye,
// the lower one turned further down. The touch screen's is the lower one, whichever was noted. 0: no such pair.
uint32_t lower_half(const Peek& peek, uint32_t view) {
    constexpr uint32_t kCameraSize = 0x5BC;
    const auto c = [&](uint32_t v, uint32_t i) { return q12(peek(v + 0x58 + 4 * i)); };
    const auto eye = [&](uint32_t v, uint32_t j) { return -(c(v, 9) * c(v, 3 * j) + c(v, 10) * c(v, 3 * j + 1) + c(v, 11) * c(v, 3 * j + 2)); };
    for (const uint32_t v : {view - kCameraSize, view + kCameraSize}) {
        if (!in_ram(v) || peek(v) != peek(view)) continue;
        if (std::fabs(eye(v, 0) - eye(view, 0)) + std::fabs(eye(v, 1) - eye(view, 1)) + std::fabs(eye(v, 2) - eye(view, 2)) > 0.5f) continue;
        const float down = c(v, 5) - c(view, 5);
        if (std::fabs(down) > 0.2f) return down > 0 ? v : view;
    }
    return 0;
}
}  // namespace

void Camera::note(const Peek& peek, uint32_t view) {
    Matrices m;
    const bool drawn = read_glb(peek, m);
    const uint32_t lower = in_ram(view) ? lower_half(peek, view) : 0;
    if (!drawn && !in_ram(view)) return;
    std::lock_guard<std::mutex> lock(mutex_);
    pair_ = lower != 0;
    if (drawn) kept_ = m, have_ = true;
    if (!have_) return;
    if (!drawn || lower) {
        const uint32_t from = lower ? lower : view;
        for (uint32_t i = 0; i < 12; i++) kept_.c[i] = q12(peek(from + 0x58 + 4 * i));
    }
    age_ = 0;
}
void Camera::tick() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (age_ < 1000000) age_++;
}
bool Camera::get(const Peek& peek, Matrices& m) {
    if (read_glb(peek, m)) {
        std::lock_guard<std::mutex> lock(mutex_);
        // (two halves: what was drawn last may be the upper one's, and Link's control saw the lower one's)
        if (pair_ && have_ && age_ <= kNoteFrames + 1) return m = kept_, true;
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
    have_ = pair_ = false, age_ = 0;
}
Camera& camera() {
    static Camera c;
    return c;
}

Camera& aim_camera() {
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

bool way_to(const Matrices& m, float x, float y, float z, float sx, float sy, float& way) {
    // clip = A (x, z, 1) on that level; the point's own two equations, for x and z
    const auto clip = [&](float wx, float wz, int j) {
        float v[3];
        for (int i = 0; i < 3; i++) v[i] = wx * m.c[i] + y * m.c[3 + i] + wz * m.c[6 + i] + m.c[9 + i];
        return v[0] * m.p[j] + v[1] * m.p[4 + j] + v[2] * m.p[8 + j] + m.p[12 + j];
    };
    const float nx = sx / 128.0f - 1.0f, ny = 1.0f - sy / 96.0f;
    const auto e = [&](float wx, float wz, int j, float n) { return clip(wx, wz, j) - n * clip(wx, wz, 3); };
    const float a0 = e(x, z, 0, nx), b0 = e(x, z, 1, ny);
    const float ax = e(x + 1, z, 0, nx) - a0, az = e(x, z + 1, 0, nx) - a0, bx = e(x + 1, z, 1, ny) - b0, bz = e(x, z + 1, 1, ny) - b0;
    const float det = ax * bz - az * bx;
    if (std::fabs(det) < 1e-9f) return false;
    const float dx = (az * b0 - bz * a0) / det, dz = (bx * a0 - ax * b0) / det;
    if (std::hypot(dx, dz) < 0.05f || clip(x + dx, z + dz, 3) < 0.01f) return false;  // (on him; or above the horizon)
    way = std::atan2(dx, dz);
    return true;
}

void cannon_targets(const Peek& peek, const Matrices& cam, int wide_extra, std::vector<ntr::CannonTarget>& out) {
    constexpr float kFar = 36.0f;  // (the cannon's reach, from the camera, which rides just behind the train)
    constexpr auto id = [](const char* s) {
        return uint32_t(uint8_t(s[0])) << 24 | uint32_t(uint8_t(s[1])) << 16 | uint32_t(uint8_t(s[2])) << 8 | uint32_t(uint8_t(s[3]));
    };
    out.clear();
    const uint32_t m = peek(kActorManager);
    if (!in_ram(m)) return;
    const uint32_t t0 = peek(m), t1 = peek(m + 4);
    const float* c = cam.c;
    const float hx = -(c[9] * c[0] + c[10] * c[1] + c[11] * c[2]), hz = -(c[9] * c[6] + c[10] * c[7] + c[11] * c[8]);
    for (uint32_t p = t0; in_ram(p) && p < t1 && p < t0 + 4 * kTableMax; p += 4) {
        const uint32_t a = peek(p);
        if (!in_ram(a) || (peek(a + 0x58) & 3) != 3) continue;  // (alive and shown)
        const uint32_t prof = peek(a + 0x90);
        if (!in_ram(prof)) continue;
        const uint32_t kind = peek(prof + 0x20), type = half_at(peek, a + 0x6C);
        const bool rabbit = kind == id("RB1T");
        if (!rabbit && ((peek(prof + 0x14) >> 16 & 0xFF) != 2 || kind == id("TRSP") || kind == id("SPID") || kind == id("TBRD"))) continue;  // (TBRD: the white birds by the track)
        if ((kind == id("PCTG") || kind == id("STTG")) && type == 2) continue;  // (a balloon or a sign with a Goron's face)
        if (kind == id("SPTG") && std::abs(int(int16_t(half_at(peek, a + 0x68)))) > 0x3000) continue;  // (a board, its Goron side)
        const float x = q12(peek(a + 4)), y = q12(peek(a + 8)), z = q12(peek(a + 12));
        if (y < -1000.0f || std::hypot(x - hx, z - hz) > kFar) continue;
        // (the range's targets stand off their spot, and a net is thrown at a rabbit's body; else low, at the ground)
        const bool high = rabbit || kind == id("STTG") || kind == id("SPTG") || kind == id("PCTG");
        ntr::CannonTarget t;
        t.id = a;
        if (!project(cam, x, y + (rabbit ? 0.2f : 0.45f), z, t.x, t.y) || !project(cam, x, y + (high ? 0.6f : 0.1f), z, t.tap_x, t.tap_y)) continue;
        const float side = 250.0f + float(wide_extra);
        if (t.tap_x < 256.0f - side || t.tap_x > side || t.tap_y < 6.0f || t.tap_y > 186.0f) continue;
        out.push_back(t);
    }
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
    // a rail map over its altar, at the top of the Tower's sections (d_main rooms 2, 6, 11 and 15): a chest to the game
    // (MapObjectUnkGELG, on MapObjectChestBase: 3 there to take, 8 taken), under an ID of its own. Its picture floats a unit up.
    if (id == fcc('G', 'E', 'L', 'G') && st == 3) return head = 2.2f, tap_h = 0.5f, Verb::Grab;
    return Verb::None;
}

namespace {
// An actor to strike, of this size: alive and shown, not grabbed, with a sphere a hit finds, and flag 0x40. That flag is
// measured, not named in zeldaret/st: in 22 dungeon rooms and 23 saves the ChuChus, Keese, rats, Octoroks and the like all
// had it, and no person, talk spot, door or the room's own unseen logic did (which lies in the middle of a room, "shown" and
// with a sphere: A went for it before the person beside it). An enemy without it is still the pad's own aim's, with no
// target near. Less what lies about, rolls or flies: drops, bombs, boulders and Link's own shots (their IDs in
// ActorTable.inl).
bool strikeable(const Peek& peek, uint32_t a, const Release& rel, float& size) {
    static constexpr uint32_t kThings[] = {
        fcc('R', 'U', 'P', 'E'), fcc('H', 'E', 'R', 'T'), fcc('S', 'P', 'A', 'R'), fcc('S', 'P', 'B', 'M'),
        fcc('S', 'P', 'D', 'R'), fcc('S', 'P', 'T', 'R'), fcc('N', 'I', 'T', 'F'), fcc('B', 'O', 'M', 'B'),
        fcc('B', 'L', 'S', 'T'), fcc('A', 'R', 'O', 'W'), fcc('I', 'T', 'B', 'M'), fcc('I', 'T', 'T', 'D'),
        fcc('I', 'T', 'W', 'P'), fcc('E', 'V', 'I', 'C'), fcc('N', 'A', 'V', 'I'), fcc('K', 'E', 'Y', 'N'),
        fcc('K', 'E', 'Y', 'B'), fcc('K', 'E', 'Y', 'T'), fcc('S', 'Z', 'K', 'U'), fcc('R', 'L', 'S', 'T')};
    const uint32_t prof = peek(a + 0x90), sphere = peek(a + 0x30);
    if ((peek(a + 0x58) & 0x143) != 0x43 || !in_ram(prof) || !in_ram(sphere)) return false;
    const uint32_t id = peek(prof + 0x20);
    for (const uint32_t t : kThings)
        if (id == t) return false;
    float head, tap_h;
    if (actor_verb(peek, a, rel, head, tap_h) != Verb::None) return false;
    size = q12(peek(sphere + 0xC));
    return size > 0;
}

std::atomic<uint32_t> g_held{0};
}

bool world_entities(const Peek& peek, const Release& rel, const Matrices& cam, int wide_extra, std::vector<StWorldEntity>& out, Here& link,
                    ntr::TargetMotion* motion, ntr::TargetLead lead) {
    constexpr float kHigh = 2.5f;  // (up or down)
    out.clear();
    if (!link_world(peek, link.x, link.y, link.z, link.facing)) return false;
    const auto add = [&](StWorldEntity e, uint32_t at, float up, float size, float over = 0.0f) {
        e.stable_id = at;
        e.world_x = q12(peek(at + 4)), e.world_y = q12(peek(at + 8)), e.world_z = q12(peek(at + 12));
        if (std::fabs(e.world_y - link.y) > kHigh) return;
        // (an enemy that walks is aimed at where it will be; the mark stays on it)
        float ax = e.world_x, az = e.world_z;
        if (motion && !e.is_map_object) motion->ahead(at, std::hypot(ax - link.x, az - link.z), lead, ax, az);
        float tx = 0, ty = 0;
        e.on_screen = project(cam, e.world_x, e.world_y + up, e.world_z, e.screen_x, e.screen_y) &&
                      project(cam, e.world_x, e.world_y + up + size, e.world_z, tx, ty) &&
                      project(cam, ax, link.y + kThrowLevel, az, e.level_x, e.level_y) &&
                      e.screen_x >= -float(wide_extra) + 4 && e.screen_x < 252.0f + float(wide_extra) && e.screen_y >= 4 - over && e.screen_y < 188.0f;
        e.radius_px = std::clamp(std::fabs(e.screen_y - ty) * 1.2f, 8.0f, 26.0f);
        if (!e.on_screen && e.is_map_object && project(cam, e.world_x, e.world_y + up, e.world_z, e.screen_x, e.screen_y) &&
            project(cam, e.world_x, link.y + kThrowLevel, e.world_z, e.level_x, e.level_y)) {
            const float x = std::clamp(e.screen_x, 10.0f - float(wide_extra), 246.0f + float(wide_extra)), y = std::clamp(e.screen_y, 12.0f, 180.0f);
            e.at_edge = std::fabs(e.level_x - 128) < 128 + ntr::kOffPicture && std::fabs(e.level_y - 96) < 96 + ntr::kOffPicture;
            e.screen_x = x, e.screen_y = y, e.radius_px = 10.0f;
        }
        if (e.on_screen || e.is_map_object) out.push_back(e);  // (an orb off the picture can still be in the boomerang's way)
    };
    if (motion) motion->begin();
    for (const bool object : {false, true}) {
        const uint32_t m = peek(object ? kMapObjManager : kActorManager);
        if (!in_ram(m)) continue;
        const uint32_t t0 = peek(m), t1 = peek(m + 4);
        for (uint32_t p = t0; in_ram(p) && p < t1 && p < t0 + 4 * kTableMax; p += 4) {
            const uint32_t a = peek(p);
            if (!in_ram(a)) continue;
            StWorldEntity e;
            e.is_map_object = object;
            if (!object) {
                float size;
                if (!strikeable(peek, a, rel, size)) continue;
                e.is_enemy = true, e.type_id = peek(peek(a + 0x90) + 0x20);
                const StTargetRule* r = st_find_target_rule(e.type_id, false);
                add(e, a, std::clamp(size, 0.25f, 1.5f), std::clamp(size, 0.25f, 1.5f), r && r->boss_part ? 20.0f : 0.0f);  // (a boss's part rises over the edge)
            } else {
                const uint32_t prof = peek(a + 0x3C);
                if (!(half_at(peek, a + 0x1C) & 1) || !in_ram(prof)) continue;
                e.type_id = peek(prof + 0x10), e.done = e.type_id != kStTorch && half_at(peek, a + 0x16) != 0;  // (a torch, lit or not)
                if (const StTargetRule* r = st_find_target_rule(e.type_id, true)) add(e, a, r->aim_height, 0.5f);
            }
        }
    }
    return true;
}
namespace {
Foe foe_at(const Peek& peek, uint32_t a) {
    const uint32_t sphere = peek(a + 0x30);
    return {a, q12(peek(a + 4)), q12(peek(a + 8)), q12(peek(a + 12)), in_ram(sphere) ? std::clamp(q12(peek(sphere + 4)), 0.25f, 2.0f) : 0.5f};
}
template <class F> void each_actor(const Peek& peek, const F& f) {
    const uint32_t m = peek(kActorManager);
    if (!in_ram(m)) return;
    const uint32_t t0 = peek(m), t1 = peek(m + 4);
    for (uint32_t p = t0; in_ram(p) && p < t1 && p < t0 + 4 * kTableMax; p += 4)
        if (const uint32_t a = peek(p); in_ram(a)) f(a);
}
}  // namespace

bool foes(const Peek& peek, const Release& rel, Here& link, std::vector<Foe>& out) {
    out.clear();
    if (!link_world(peek, link.x, link.y, link.z, link.facing)) return false;
    each_actor(peek, [&](uint32_t a) {
        if (float size; strikeable(peek, a, rel, size)) out.push_back(foe_at(peek, a));
    });
    return true;
}

bool foe_alive(const Peek& peek, uint32_t ref, Foe& out) {
    bool found = false;
    each_actor(peek, [&](uint32_t a) { found = found || a == ref; });
    if (!found || !(peek(ref + 0x58) & 1)) return false;
    out = foe_at(peek, ref);
    return true;
}

uint32_t held_target() { return g_held; }
void Chooser::reset() { g_held = ref_ = 0, frames_ = 0; }

Shown Chooser::frame(const Peek& peek, const Release& rel, const Matrices& cam, float stick_x, float stick_y, bool acts) {
    Shown out;
    float lx, ly, lz, la;
    float lsx, lsy;
    if (!link_world(peek, lx, ly, lz, la) || !project(cam, lx, ly + 0.45f, lz, lsx, lsy)) {
        reset();
        return out;
    }
    // The way the player steers, in the world: the stick's turned by the camera's, as st_stick.cpp turns it. Else the way
    // Link faces, which is the press's.
    float facing = la;
    const float rx = cam.c[0], rz = cam.c[6];  // (the camera's right, on the ground; down the screen is (-rz, rx))
    if (stick_x * stick_x + stick_y * stick_y > 0.09f && std::hypot(rx, rz) > 0.01f)
        facing = std::atan2(stick_x * rx - stick_y * rz, stick_x * rz + stick_y * rx);
    // Carrying: "Place" above the door it opens, else "Throw" above Link.
    if (const uint32_t held = carried(peek, lx, ly, lz)) {
        reset();
        if (Place p; acts && place_by(peek, held, facing, p)) {
            out.on = project(cam, p.x, p.y + Place::label, p.z, out.x, out.y) && out.y > 8 && out.y < 184;
            if (!out.on) out.on = project(cam, lx, ly + 2.3f, lz, out.x, out.y);
            if (out.on) out.verb = Verb::Place;
            return out;
        }
        if (project(cam, lx, ly + 2.3f, lz, out.x, out.y)) out.on = true, out.verb = Verb::Throw;
        return out;
    }
    if (acts && stick_x * stick_x + stick_y * stick_y > 0.09f && enemy_near(peek, rel, lx, ly, lz)) {  // (A rolls)
        reset();
        return out;
    }
    const ActTarget t = choose(peek, rel, lx, ly, lz, facing, ref_, acts).target;
    frames_ = t.on && t.ref == ref_ ? frames_ + 1 : 0;
    g_held = ref_ = t.on ? t.ref : 0;
    if (t.on && frames_ >= 2 && project(cam, t.x, t.y + t.head, t.z, out.x, out.y))
        out.on = true, out.verb = t.verb, out.ref = t.ref;
    return out;
}

bool place_by(const Peek& peek, uint32_t held, float facing, Place& out) {
    float lx, ly, lz, la;
    if (!link_world(peek, lx, ly, lz, la)) return false;
    constexpr float kReach = 3.4f, kAhead = 5.0f, kAheadCos = 0.7f;  // (whichever way he faces, or facing it)
    constexpr float kHigh = 0.7f;  // (lower on the Ocean Temple's stairs the game does not take it: a throw, as ever)
    const uint32_t prof = in_ram(held) ? peek(held + 0x90) : 0, m = peek(kMapObjManager);
    if (!in_ram(prof) || peek(prof + 0x20) != fcc('K', 'E', 'Y', 'B') || !in_ram(m)) return false;
    const uint32_t t0 = peek(m), t1 = peek(m + 4);
    float best = 1e9f;
    for (uint32_t p = t0; in_ram(p) && p < t1 && p < t0 + 4 * kTableMax; p += 4) {
        const uint32_t o = peek(p), op = in_ram(o) ? peek(o + 0x3C) : 0;
        if (!in_ram(op) || peek(op + 0x10) != fcc('D', 'R', 'B', 'K') || !(half_at(peek, o + 0x1C) & 1)) continue;
        if (half_at(peek, o + 0x16) != 0) continue;  // (0 closed; the key going in, opening, 5 open)
        const Place at{q12(peek(o + 4)), q12(peek(o + 8)), q12(peek(o + 12))};
        const float dx = at.x - lx, dz = at.z - lz, d = std::hypot(dx, dz);
        const float ahead = d > 0.05f ? (dx * std::sin(facing) + dz * std::cos(facing)) / d : 1.0f;
        if (std::fabs(at.y - ly) > kHigh || d > (ahead >= kAheadCos ? kAhead : kReach)) continue;
        if (const float score = d * (1.6f - ahead); score < best) best = score, out = at;
    }
    return best < 1e9f;
}

bool enemy_near(const Peek& peek, const Release& rel, float lx, float ly, float lz) {
    const uint32_t m = peek(kActorManager);
    if (!in_ram(m)) return false;
    const uint32_t t0 = peek(m), t1 = peek(m + 4);
    for (uint32_t p = t0; in_ram(p) && p < t1 && p < t0 + 4 * kTableMax; p += 4) {
        const uint32_t a = peek(p);
        float size;
        if (!in_ram(a) || !strikeable(peek, a, rel, size) || std::fabs(q12(peek(a + 8)) - ly) > 2.0f) continue;
        if (std::hypot(q12(peek(a + 4)) - lx, q12(peek(a + 12)) - lz) - size <= ntr::prompt::kEnemyNear) return true;
    }
    return false;
}

Choice choose(const Peek& peek, const Release& rel, float lx, float ly, float lz, float facing, uint32_t held, bool foes) {
    Choice out;
    if (carried(peek, lx, ly, lz)) return out;  // (carrying: A throws, it does not act on a target)
    const float dx = std::sin(facing), dz = std::cos(facing);
    const auto each = [&peek](uint32_t manager, const auto& f) {
        const uint32_t m = peek(manager);
        if (!in_ram(m)) return;
        const uint32_t t0 = peek(m), t1 = peek(m + 4);
        for (uint32_t p = t0; in_ram(p) && p < t1 && p < t0 + 4 * kTableMax; p += 4)
            if (const uint32_t a = peek(p); in_ram(a)) f(a);
    };
    const auto place = [&](float x, float z, float& d, float& cosine) {  // (flat, from Link)
        const float ox = x - lx, oz = z - lz;
        d = std::sqrt(ox * ox + oz * oz), cosine = d > 0.01f ? (ox * dx + oz * dz) / d : 1.0f;
    };
    std::vector<ntr::prompt::Foe> near;
    if (foes) each(kActorManager, [&](uint32_t a) {
        ntr::prompt::Foe f;
        f.ref = a;
        if (!strikeable(peek, a, rel, f.size) || std::fabs(q12(peek(a + 8)) - ly) > 2.0f) return;
        place(q12(peek(a + 4)), q12(peek(a + 12)), f.d, f.cosine);
        if (ntr::prompt::in_aim(f)) near.push_back(f);
    });
    ActTarget& best = out.target;
    float lost = 1e9f;  // (the best target an enemy came before)
    for (const bool object : {false, true}) {
        each(object ? kMapObjManager : kActorManager, [&](uint32_t ref) {
            ActTarget c;
            c.on = true, c.object = object, c.ref = ref;
            c.verb = object ? obj_verb(peek, ref, c.head, c.tap_h) : actor_verb(peek, ref, rel, c.head, c.tap_h);
            if (c.verb == Verb::None) return;
            c.x = q12(peek(ref + 4)), c.y = q12(peek(ref + 8)), c.z = q12(peek(ref + 12));
            if (std::fabs(c.y - ly) > 2.0f) return;  // (another floor)
            float d, cosine;
            place(c.x, c.z, d, cosine);
            if (d > reach(c.verb)) return;
            if (cosine < 0.25f && d > 0.9f) return;  // (behind or beside, unless touching)
            const bool kept = held && ref == held;
            c.score = ntr::prompt::ahead_score(d, cosine) * (kept ? 0.7f : 1.0f);  // (no flicker between neighbours)
            if (!object && peek(peek(ref + 0x90) + 0x20) == fcc('Z', 'L', 'S', 'L')) c.score += 3.0f;  // (Zelda at his side: others first)
            // Each target against the enemies by itself: one that loses to an enemy must not hide one that does not.
            if (const uint32_t enemy = ntr::prompt::enemy_before(near, c.score, cosine, kept)) {
                if (c.score < lost) lost = c.score, out.enemy = enemy;
            } else if (!best.on || c.score < best.score) {
                best = c;
            }
        });
    }
    if (best.on) out.enemy = 0;
    return out;
}

uint32_t link_heading_at(const Peek& peek) {
    float x, y, z, ang;
    return link_world(peek, x, y, z, ang) ? peek(peek(peek(kPlayers) + 0x40) + 0x32C) + 0x30 : 0;
}

bool link_heading(const Peek& peek, float& facing) {
    float x, y, z, ang;
    if (!link_world(peek, x, y, z, ang)) return false;
    facing = ang;
    return true;
}

}  // namespace st::prompt
