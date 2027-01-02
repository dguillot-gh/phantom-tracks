// Phantom Zelda's controls (st_zelda.hpp). Ported from LinkFarore's ST-PC-Recomp (commit 3c9ab82),
// runtime/src/assist_st.c.
#include "st_zelda.hpp"

#include <algorithm>
#include <cmath>

namespace st::zelda {

namespace {
bool in_ram(uint32_t a) { return (a >= 0x02000000u && a < 0x02400000u) || (a >= 0x027E0000u && a < 0x027E4000u); }
bool main_ram(uint32_t a) { return a >= 0x02000000u && a < 0x02400000u; }
float q12(uint32_t v) { return float(int32_t(v)) / 4096.0f; }
uint32_t fx(float v) { return uint32_t(int32_t(std::lround(v * 4096.0f))); }
constexpr uint32_t kTableMax = 1024;  // (entries walked at most in a manager's table)

// Path record offsets.
constexpr uint32_t kBack = 0x10, kPts = 0x880, kPtsEnd = 0x884, kPtsRoom = 0x888, kPtsStore = 0x3D0;
constexpr uint32_t kOffs = 0xAE8, kOffsEnd = 0xAEC, kOffsRoom = 0xAF0, kOffsStore = 0x890, kIndex = 0xAF8;
constexpr uint32_t kHer = 0x328;   // (land record: her actor)
constexpr uint32_t kFace = 0x24;   // (her actor: the facing, u16)
constexpr uint32_t kTall = 0x78, kWide = 0x7C, kTallHerself = 0x1666, kWideHerself = 0xC00;  // (her size; a Phantom's: 0x1800, 0x1000)
constexpr float kRise = 0.1f;  // (the height a line may gain or lose in a frame, as the DS's: stairs, not walls)
// The part of the touch screen the pen moves in with the view at rest, and how fast the view follows it out of there.
constexpr float kZoneX0 = 64, kZoneX1 = 192, kZoneY0 = 56, kZoneY1 = 136, kFollow = 0.01f, kFollowMax = 0.2f;
}  // namespace

void Mem::w16(uint32_t a, uint16_t v) const {
    const uint32_t w = rd(a & ~3u);
    const int sh = int(8 * (a & 2));
    wr(a & ~3u, (w & ~(0xFFFFu << sh)) | uint32_t(v) << sh);
}

bool usable(const std::string& game_code, int revision) { return game_code == "BKIE" && revision == 0; }

bool path_ok(const Mem& m, uint32_t p) {
    return main_ram(p) && m.r32(p + kBack) == kLand && m.r32(p + kPtsRoom) == 100 && m.r32(p + kOffsRoom) == 100 &&
           m.r32(p + kPts) == p + kPtsStore && m.r32(p + kOffs) == p + kOffsStore;
}

uint32_t find_path(const Mem& m, uint32_t hint) {
    if (path_ok(m, hint)) return hint;
    const uint32_t a = m.r32(kLand + kHer);
    if (!main_ram(a)) return 0;
    const uint32_t base = a & ~3u, from = base >= 0x02004000u ? base - 0x2000 : base;
    for (uint32_t p = from; p < base + 0x6000 && p < 0x023FF000u; p += 4)
        if (path_ok(m, p)) return p;
    return 0;
}

int points(const Mem& m, uint32_t p) { return int(m.r32(p + kPtsEnd) - m.r32(p + kPts)) / 12; }

void set_point(const Mem& m, uint32_t p, int i, float x, float y, float z) {
    const uint32_t q = m.r32(p + kPts) + 12u * uint32_t(i), o = m.r32(p + kOffs) + 6u * uint32_t(i);
    m.w32(q, fx(x)), m.w32(q + 4, fx(y)), m.w32(q + 8, fx(z));
    m.w16(o, 0), m.w16(o + 2, 0), m.w16(o + 4, 0);
}

void set_points(const Mem& m, uint32_t p, int n) {
    m.w32(p + kPtsEnd, m.r32(p + kPts) + 12u * uint32_t(n));
    m.w32(p + kOffsEnd, m.r32(p + kOffs) + 6u * uint32_t(n));
}

bool her_world(const Mem& m, float& x, float& y, float& z) {
    const uint32_t a = m.r32(kLand + kHer);
    if (!main_ram(a)) return false;
    x = q12(m.r32(a)), y = q12(m.r32(a + 4)), z = q12(m.r32(a + 8));
    return true;
}

bool link_world(const Mem& m, float& x, float& y, float& z) {
    const uint32_t r = m.r32(kPlayers);
    if (!in_ram(r) || in_ram(m.r32(r + 0x3C))) return false;
    const uint32_t l = m.r32(r + 0x40);
    if (!in_ram(l)) return false;
    const uint32_t p = m.r32(l + 0x32C);
    if (!in_ram(p)) return false;
    x = q12(m.r32(p)), y = q12(m.r32(p + 4)), z = q12(m.r32(p + 8));
    return true;
}

bool riding(float lx, float ly, float lz, float hx, float hy, float hz) {
    const float dx = lx - hx, dz = lz - hz, dy = ly - hy;
    return dx * dx + dz * dz < 0.9f * 0.9f && dy > 0.9f && dy < 3.0f;
}

uint32_t body_kind(const Mem& m) {
    // (an entry of the game's own table, 0x10 bytes each: a small thing's (size 4), two more, then the four Phantoms. The
    // table is loaded in another place in the boss scenes than in the Tower, so its address says nothing.)
    constexpr uint32_t kKinds[] = {fcc('P', 'H', 'T', 'M'), fcc('P', 'M', 'T', 'B'), fcc('P', 'M', 'T', 'C'), fcc('P', 'M', 'T', 'D')};
    constexpr uint32_t kEntry = 0x10, kSize = 0x08, kSmall = 0x00040004, kBefore = 3;
    const uint32_t a = m.r32(kLand + kHer), e = main_ram(a) ? m.r32(a + 0x84) : 0;
    if (!main_ram(e)) return 0;
    for (uint32_t i = 0; i < kBefore + 4; i++) {
        if (!main_ram(e - i * kEntry) || m.r32(e - i * kEntry + kSize) != kSmall) continue;
        return i >= kBefore ? kKinds[i - kBefore] : 0;
    }
    return 0;
}

uint32_t kind(const Mem& m) {
    // (her record first: the boss scenes have no actor of her Phantom, and a Tower floor may hide another one than hers)
    if (const uint32_t k = in_phantom(m) ? body_kind(m) : 0) return k;
    const uint32_t mgr = m.r32(kActors);
    if (!in_ram(mgr)) return 0;
    const uint32_t t = m.r32(mgr), e = m.r32(mgr + 4);
    for (uint32_t q = t; in_ram(q) && q < e && q < t + 4 * kTableMax; q += 4) {
        const uint32_t a = m.r32(q), pr = in_ram(a) ? m.r32(a + 0x90) : 0;
        if (!in_ram(pr)) continue;
        const uint32_t id = m.r32(pr + 0x20);
        if (id != fcc('P', 'H', 'T', 'M') && id != fcc('P', 'M', 'T', 'B') && id != fcc('P', 'M', 'T', 'C') &&
            id != fcc('P', 'M', 'T', 'D'))
            continue;
        if ((m.r32(a + 0x58) & 3) == 1) return id;  // (alive, not shown: the one she is in)
    }
    return 0;
}

bool in_phantom(const Mem& m) {
    const uint32_t a = m.r32(kLand + kHer);
    return main_ram(a) && (m.r32(a + 0x80) & 0xFF) == 1 && !herself(m);
}

bool herself(const Mem& m) {
    const uint32_t a = m.r32(kLand + kHer);
    if (!main_ram(a) || m.r32(a + kTall) != kTallHerself || m.r32(a + kWide) != kWideHerself) return false;
    if ((m.r32(a + 0x80) & 0xFF) == 1) return true;
    // (far from the view she is put to sleep and +0x80 is 0, as a spirit's: then her state says it, on her feet)
    const uint32_t h = m.r32(0x027E0D8C), s = in_ram(h) ? m.r32(h + 4) : 0;
    return in_ram(s) && m.r32(s + 0x20) <= 0x0B;
}

namespace {
// The map objects of one kind (its ID, the object's +0x3C -> +0x10), each with `pick` saying whether it counts.
template <class Pick>
void map_targets(const Mem& m, uint32_t id, float up, const char* verb, Target* out, int& n, Pick&& pick) {
    const uint32_t mgr = m.r32(kMapObjs);
    if (!in_ram(mgr)) return;
    const uint32_t t = m.r32(mgr), e = m.r32(mgr + 4);
    for (uint32_t q = t; in_ram(q) && q < e && q < t + 4 * kTableMax && n < kMaxTargets; q += 4) {
        const uint32_t a = m.r32(q), pr = in_ram(a) ? m.r32(a + 0x3C) : 0;
        if (!in_ram(pr) || m.r32(pr + 0x10) != id || !pick(a)) continue;
        out[n++] = {q12(m.r32(a + 4)), q12(m.r32(a + 8)) + up, q12(m.r32(a + 12)), verb, m.r32(a + 0x38)};
    }
}
// The actors whose ID (the actor's +0x90 -> +0x20) `pick` takes, shown (+0x58 & 3 == 3: alive and drawn).
template <class Pick>
void actor_targets(const Mem& m, float up, const char* verb, Target* out, int& n, Pick&& pick) {
    const uint32_t mgr = m.r32(kActors);
    if (!in_ram(mgr)) return;
    const uint32_t t = m.r32(mgr), e = m.r32(mgr + 4);
    for (uint32_t q = t; in_ram(q) && q < e && q < t + 4 * kTableMax && n < kMaxTargets; q += 4) {
        const uint32_t a = m.r32(q), pr = in_ram(a) ? m.r32(a + 0x90) : 0;
        if (!in_ram(pr) || (m.r32(a + 0x58) & 3) != 3 || !pick(m.r32(pr + 0x20), a)) continue;
        out[n++] = {q12(m.r32(a + 4)), q12(m.r32(a + 8)) + up, q12(m.r32(a + 12)), verb, m.r32(a + 0x8C)};
    }
}
bool phantom_id(uint32_t id, uint32_t) {
    return id == fcc('P', 'H', 'T', 'M') || id == fcc('P', 'M', 'T', 'B') || id == fcc('P', 'M', 'T', 'C') ||
           id == fcc('P', 'M', 'T', 'D');
}
constexpr uint32_t kBigKey = fcc('K', 'E', 'Y', 'T');

// The thing at the path's last point (as PhantomAdapter::write_path): two lists side by side, the things and the path's
// point each is at.
void set_path_target(const Mem& m, uint32_t ref, int n) {
    const uint32_t list = m.r32(kLand + 0xE4), data = in_ram(list) ? m.r32(list + 8) : 0;
    if (!in_ram(data)) return;
    m.w32(data, ref), m.w16(list + 0x24, uint16_t(n - 1));
    m.w32(list + 0xC, data + 4), m.w32(list + 0x2C, list + 0x26);
}
bool stands(const Mem& m) {
    const uint32_t h = m.r32(0x027E0D8C), s = in_ram(h) ? m.r32(h + 4) : 0;
    return in_ram(s) && m.r32(s + 0x20) <= 0x05;
}
}  // namespace

bool carries_key(const Mem& m) {
    float x, y, z;
    if (!her_world(m, x, y, z)) return false;
    Target t[kMaxTargets];
    int n = 0;
    actor_targets(m, 0, nullptr, t, n, [&m](uint32_t id, uint32_t a) { return id == kBigKey && (m.r32(a + 0x58) & 0x100); });
    return n && std::hypot(t[0].x - x, t[0].z - z) < 1.0f && t[0].y > y + 0.3f;  // (+0x58 0x100: carried, over her head)
}

uint32_t stuck_claw(const Mem& m) {
    float x, y, z;
    const uint32_t mgr = m.r32(kActors);
    if (!in_ram(mgr) || !her_world(m, x, y, z)) return 0;
    const uint32_t t = m.r32(mgr), e = m.r32(mgr + 4);
    uint32_t claw = 0;
    bool up = false;
    for (uint32_t q = t; in_ram(q) && q < e && q < t + 4 * kTableMax; q += 4) {
        const uint32_t a = m.r32(q), pr = in_ram(a) ? m.r32(a + 0x90) : 0, id = in_ram(pr) ? m.r32(pr + 0x20) : 0;
        const float over = id ? q12(m.r32(a + 8)) - y : 0;
        if (id == fcc('B', 'D', 'E', 'A')) up = over > 2.0f;
        // (+0x58 0x300: it has hold of one of them, or she of it)
        else if (id == fcc('B', 'D', 'G', 'A') && (m.r32(a + 0x58) & 0x303) == 3 && std::fabs(over) < 0.35f) claw = a;
    }
    return up ? claw : 0;
}

int line_targets(const Mem& m, uint32_t k, Target* out, const char** verb) {
    int n = 0;
    *verb = nullptr;
    if (herself(m)) return 0;
    const bool in = k != 0 || in_phantom(m);
    if (in && carries_key(m)) {  // (the big key in her hands: its door, and nothing else)
        map_targets(m, fcc('D', 'R', 'T', 'K'), 0.4f, "Place", out, n, [&m](uint32_t a) {
            return int16_t(m.r16(a + 0x16)) == 0 && (m.r16(a + 0x1C) & 1);
        });
        if (n) *verb = out[0].verb;
        return n;
    }
    if (k == fcc('P', 'M', 'T', 'C')) {  // a Warp Phantom: its eyes
        actor_targets(m, 0.5f, "Warp", out, n, [](uint32_t id, uint32_t) { return id == fcc('P', 'H', 'E', 'Y'); });
    } else if (k == fcc('P', 'M', 'T', 'B')) {  // a Torch Phantom: unlit torches
        map_targets(m, fcc('S', 'K', 'D', 'I'), 0.6f, "Light", out, n, [&m](uint32_t a) {
            return int16_t(m.r16(a + 0x16)) != 1 && (m.r16(a + 0x1C) & 1);
        });
    }
    if (n == 0)  // the Tower's two-ringed doors: a free ring (Link holds the other, or will)
        map_targets(m, fcc('D', 'R', 'T', 'W'), 0.7f, "Grab", out, n, [&m](uint32_t a) {
            return int16_t(m.r16(a + 0x16)) == 0 && (m.r16(a + 0x1C) & 1);
        });
    if (in && k != fcc('P', 'M', 'T', 'D'))  // crystal switches, struck with a Phantom's sword (+0x16: 1 struck)
        map_targets(m, fcc('S', 'W', 'H', 'T'), 0.3f, "Hit", out, n, [&m](uint32_t a) {
            return int16_t(m.r16(a + 0x16)) == 0 && (m.r16(a + 0x1C) & 1);
        });
    if (in && k != fcc('P', 'M', 'T', 'D'))  // the other Phantoms (the one she is in is not shown)
        actor_targets(m, 1.0f, "Talk", out, n, phantom_id);
    if (const uint32_t a = in && n < kMaxTargets ? stuck_claw(m) : 0)
        out[n++] = {q12(m.r32(a + 4)), q12(m.r32(a + 8)), q12(m.r32(a + 12)), "Grab", m.r32(a + 0x8C)};
    if (in)  // the Tower's big key
        actor_targets(m, 0.5f, "Lift", out, n, [&m](uint32_t id, uint32_t a) { return id == kBigKey && !(m.r32(a + 0x58) & 0x100); });
    if (n) *verb = out[0].verb;
    return n;
}

bool read_camera(const Mem& m, Camera& cam) {
    cam.ok = prompt::read_glb([&m](uint32_t a) { return m.r32(a); }, cam.m);
    return cam.ok;
}

bool project(const Camera& cam, float x, float y, float z, float& sx, float& sy) {
    return cam.ok && prompt::project(cam.m, x, y, z, sx, sy);
}

Camera LowerHalf::pick(const Camera& now, float x, float y, float z) {
    float sx, a = 0, b = 0;
    if (!now.ok) return now;
    if (last_.ok && project(now, x, y, z, sx, a) && project(last_, x, y, z, sx, b) && std::fabs(a - b) > 96.0f) upper_ = a > b;
    last_ = now;
    if (!upper_) return age_ = 0, lower_ = now;
    return lower_.ok && ++age_ <= 4 ? lower_ : now;
}

void stick_dir(const Camera& cam, float sx, float sy, float& dx, float& dz) {
    float c0 = 1, c1 = 0, c6 = 0, c7 = 0;
    if (cam.ok) c0 = cam.m.c[0], c1 = cam.m.c[1], c6 = cam.m.c[6], c7 = cam.m.c[7];
    const float det = c0 * c7 - c6 * c1, vx = sx, vy = -sy;
    float x, z;
    if (std::fabs(det) < 1e-4f) x = sx, z = sy;
    else x = (vx * c7 - c6 * vy) / det, z = (c0 * vy - c1 * vx) / det;
    float mag = std::sqrt(x * x + z * z);
    if (mag < 1e-4f) x = 0, z = 1, mag = 1;
    dx = x / mag, dz = z / mag;
}

Icons find_icons(const std::vector<ntr::ObjRect>& objs) {
    Icons out;
    Box v{999, 999, -999, -999}, c{999, 999, -999, -999};
    int nv = 0, nc = 0, face = -1, ring = -2;
    for (const ntr::ObjRect& o : objs) {
        if (o.x1 <= 6 || o.x0 >= 56 || o.y1 <= 112 || o.y0 >= 192) continue;  // (the bottom left)
        const bool lower = o.y0 >= 144;
        if (lower) {  // (the view icon: a 32x32 face in a ring of arrows; the face takes the ring's palette while it
                      // shows Link, i.e. while the view is on her)
            const int shape = (o.a0 >> 14) & 3, size = (o.a1 >> 14) & 3;
            if (shape == 0 && size == 2) face = o.palette;
            else ring = o.palette;
        }
        Box& u = lower ? v : c;
        (lower ? nv : nc)++;
        u.x0 = std::min(u.x0, o.x0), u.y0 = std::min(u.y0, o.y0);
        u.x1 = std::max(u.x1, o.x1), u.y1 = std::max(u.y1, o.y1);
    }
    // (a face in a ring, not a message box; whole boxes, not the opaque pixels ST-PC-Recomp measured: a little room)
    out.view = nv && face >= 0 && ring >= 0 && v.x0 >= -4 && v.x1 <= 64 && v.x1 - v.x0 >= 20 && v.y1 - v.y0 >= 20;
    out.call = out.view && nc && c.x0 >= -4 && c.x1 - c.x0 >= 20 && c.y1 - c.y0 >= 12;
    if (out.view) out.view_box = v, out.call_box = c, out.on_her = face == ring;
    return out;
}

bool covers_icons(const Box& text) { return text.x1 - text.x0 >= 160.0f && text.y1 > 112.0f; }

bool icon_sprite(const ntr::ObjRect& o) {
    if (o.x1 > 64 || o.y0 < 112) return false;
    const int tile = o.a2 & 0x3FF;
    return tile == 0x133 || (tile >= 0x170 && tile <= 0x17F) || (tile >= 0x1A3 && tile <= 0x1B6);  // the face, Call, the ring
}

bool floor_sprite(const ntr::ObjRect& o) {
    const int tile = o.a2 & 0x3FF;
    return o.priority == 2 && o.mode == 0 && ((tile >= 0x150 && tile <= 0x15F) || (tile >= 0x195 && tile <= 0x1A2));
}

Steer& steer() {
    static Steer s;
    return s;
}

StepHold step_pre(const Mem& m, Steer& s, uint32_t p, uint32_t pos, uint32_t& r3) {
    StepHold h;
    if (!s.on) return h;
    const uint32_t her = m.r32(kLand + kHer);
    const bool hers = main_ram(pos) && pos == her && path_ok(m, p);
    if (s.drawing && hers) {  // (her path is being drawn: she waits, as on the DS, unturned)
        h.hold = true, h.pos = pos, h.face = m.r16(pos + kFace);
        m.w16(p + kIndex, 0);
        r3 = 0;
    }
    if ((s.mode || s.halt) && !s.warp && hers) {
        if (!s.mode) s.push = false;  // (just handed back to Link: she stops where she is)
        s.halt = 0;
        const int n = points(m, p);
        int i = m.r16(p + kIndex);
        s.path = p, s.steps++;
        const float x = q12(m.r32(pos)), y = q12(m.r32(pos + 4)), z = q12(m.r32(pos + 8));
        if (n >= 2 && i < n) {
            if (s.push) {  // the point she heads for stays ahead of her, the way the stick points
                if (i > n - 2) i = n - 2, m.w16(p + kIndex, uint16_t(i));
                const float lead = s.kind == fcc('P', 'M', 'T', 'D') ? 6.0f : 2.0f;  // (a Wrecker rolls on)
                set_point(m, p, i, x + s.dx * lead, y, z + s.dz * lead);
                if (s.tilt < 0.55f) r3 = uint32_t(int32_t(r3) / 2);  // (a light tilt: half her pace)
            } else {  // let go: her own spot is the last point, and the game ends the walk there
                m.w16(p + kIndex, uint16_t(n - 1));
                set_point(m, p, n - 1, x, y, z);
            }
        }
    }
    return h;
}

void step_post(const Mem& m, const StepHold& h) {
    if (h.hold) m.w16(h.pos + kFace, h.face);
}

bool skip_path_line(const Steer& s) { return s.on && s.mode; }

void reach(Steer& s, const Camera& cam, bool start, float& x, float& y, float& z, bool view) {
    Steer::Floor& f = s.floor;
    if (start) f = {}, s.good_x = x, s.good_z = z;
    if (f.got) {
        y += std::clamp(f.at - y, -kRise, kRise);
        if (f.inside) s.good_x = f.x, s.good_z = f.z;
        else x = s.good_x, z = s.good_z;
    }
    float sx = 0, sy = 0;
    const bool seen = project(cam, x, y, z, sx, sy);
    if (s.still && view && !start && !(seen && sx >= 10 && sx <= 246 && sy >= 10 && sy <= 182)) x = s.good_x, z = s.good_z;
    f.got = false, f.ask = true, f.x = x, f.y = y, f.z = z;
    s.looking = true;
    if (!seen || s.still || !view) return;
    const float over[2] = {sx - std::clamp(sx, kZoneX0, kZoneX1), sy - std::clamp(sy, kZoneY0, kZoneY1)};
    for (int i = 0; i < 2; i++) {
        float dx, dz;
        stick_dir(cam, i ? 0.0f : 1.0f, i ? 1.0f : 0.0f, dx, dz);
        const float by = std::clamp(over[i] * kFollow, -kFollowMax, kFollowMax);
        s.view_x += dx * by, s.view_z += dz * by;
    }
}

bool far_pen(const Steer& s) { return std::hypot(s.view_x, s.view_z) > 1.0f; }

void settle(Steer& s) {
    if (!s.looking) {
        s.floor = {};
        s.view_x *= 0.88f, s.view_z *= 0.88f;
        if (std::fabs(s.view_x) + std::fabs(s.view_z) < 0.02f) s.view_x = s.view_z = 0;
    }
    s.looking = false;
}

void Controller::reset() {
    *this = Controller{};
    steer() = Steer{};
}

void Controller::tap_view(ntr::TouchSeq& seq) {
    if (!icons_.view) return;  // (no icon: Link rides her shield)
    seq.tap(int(std::lround(icons_.view_box.cx())), int(std::lround(icons_.view_box.cy())));
    cool_ = kCool;
}

void Controller::line_to(ntr::TouchSeq& seq, float zx, float zy, float bx, float by) {
    const int x0 = int(std::lround(zx)), y0 = int(std::lround(zy)), x1 = int(std::lround(bx)), y1 = int(std::lround(by));
    seq.wait(2);
    seq.press(x0, y0 + 2, 4);
    seq.drag(x0, y0 + 2, x1, y1, 16);
    seq.press(x1, y1, 4);
    seq.wait(3);
}

bool Controller::pen_seen(const In& in, float x, float y, float z, float hx, float hz) const {
    float sx, sy;
    // (the view on her while the camera at hand is still Link's: she is off the screen in it, and the view follows
    // her as it does him, so the point goes as far from Link as it is from her)
    if (icons_.on_her && !(project(in.cam, hx, y, hz, sx, sy) && sx >= 0 && sx <= 256 && sy >= 0 && sy <= 192)) {
        if (!link_ok_) return true;
        x += link_wx_ - hx, z += link_wz_ - hz;
    }
    return project(in.cam, x, y, z, sx, sy) && sx >= 10 && sx <= 246 && sy >= 10 && sy <= 182;
}

bool Controller::drawn(const Mem& m, const In& in, ntr::TouchSeq& seq, float mag, float wx, float wy, float wz,
                       Out& out) {
    Steer& s = steer();
    s.mode = false, s.push = false;
    const uint32_t p = s.path = find_path(m, s.path);
    if (in.key) {
        hold_++;
        if (!pen_.on && mag > 0.3f && p && !called_ && !seq.busy()) {  // the pen goes down on her swirl
            pen_.on = true, pen_.n = 1, pen_.target = -1, pen_.far = false, pen_.reached = false, order_ = {};
            pen_.cx = pen_.lx = wx, pen_.cy = wy, pen_.cz = pen_.lz = wz;
            set_point(m, p, 0, wx, wy, wz);
            m.w16(p + kIndex, 0);
            set_points(m, p, 1);
            // (off the screen: the view goes to her while it is drawn, and back after)
            if (!icons_.on_her && !cool_ && !pen_seen(in, wx, wy, wz, wx, wz)) tap_view(seq), pen_.back = true;
        }
        if (pen_.on && p) {
            // (far from the view she is asleep, in no Phantom by her flag; she wakes as the view gets to her)
            pen_.far = pen_.far || herself(m) || in_phantom(m);
            if (mag > 0.3f) {
                float dx, dz;
                stick_dir(in.cam, in.sx / mag, in.sy / mag, dx, dz);
                const float t = (mag - 0.3f) / 0.7f, step = 0.03f + 0.09f * t * t;  // (about 7 units a second)
                // (the pen stays on the screen, as the stylus does: a way off it is kept only along the edge)
                if (pen_.far && pen_.n < 99) pen_.cx += dx * step, pen_.cz += dz * step;  // (reach has the view follow it)
                for (int k = 0; k < 3 && !pen_.far; k++) {
                    const float nx = pen_.cx + (k != 2 ? dx * step : 0), nz = pen_.cz + (k != 1 ? dz * step : 0);
                    if (pen_seen(in, nx, pen_.cy, nz, wx, wz)) {
                        pen_.cx = nx, pen_.cz = nz;
                        break;
                    }
                }
            }
            if (pen_.far) {  // (asked about from the first: a pen past the wall by the time the view is there would stay there)
                reach(s, in.cam, !pen_.reached, pen_.cx, pen_.cy, pen_.cz, !cool_);
                if (!pen_.reached) pen_.reached = true, s.good_x = wx, s.good_z = wz;
            }
            if (mag > 0.3f) {
                const float ex = pen_.cx - pen_.lx, ez = pen_.cz - pen_.lz;
                if (ex * ex + ez * ez >= 0.25f && pen_.n < 99) {  // (a point every half unit, as the DS lays them)
                    set_point(m, p, pen_.n, pen_.cx, pen_.cy, pen_.cz);
                    pen_.n++;
                    pen_.lx = pen_.cx, pen_.lz = pen_.cz;
                    m.w16(p + kIndex, 0);
                    set_points(m, p, pen_.n);
                }
            }
            // (the pen on a thing her line can be drawn to: its word, and letting go draws the line to it)
            Target tg[kMaxTargets];
            const char* verb = nullptr;
            const int nt = line_targets(m, s.kind, tg, &verb);
            pen_.target = -1;
            for (int i = 0; i < nt; i++) {
                const float dx = tg[i].x - pen_.cx, dz = tg[i].z - pen_.cz;
                float sx, sy;
                if (dx * dx + dz * dz < 1.2f * 1.2f && project(in.cam, tg[i].x, tg[i].y, tg[i].z, sx, sy)) {
                    pen_.target = i, pen_.tx = sx, pen_.ty = sy, pen_.ref = tg[i].ref;
                    out.marker = true, out.verb = tg[i].verb, out.mx = sx, out.my = sy - 12;
                    break;
                }
            }
            s.drawing = true;
            return true;  // (the stick is the pen: Link stands)
        }
        if (in.hold_calls && hold_ == kHold && !used_ && icons_.call && !icons_.on_her && !seq.busy()) {
            seq.tap(int(std::lround(icons_.call_box.cx())), int(std::lround(icons_.call_box.cy())));
            called_ = true;
        }
        return true;
    }
    s.drawing = false;
    if (prev_key_) {
        const bool drew = pen_.on;
        pen_.on = false;  // let go: she walks what was drawn
        const bool past = drew && pen_.far && far_pen(s);
        if (past) {  // (past the picture: the view is hers, till Link moves)
            pen_.back = false, view_ours_ = true;
            if (!icons_.on_her && !cool_ && !seq.busy()) tap_view(seq);
        }
        float zx, zy;
        if (past && pen_.target >= 0) {
            if (const uint32_t p0 = find_path(m, s.path); p0 && pen_.ref) set_points(m, p0, 0), order_ = {60, pen_.n, pen_.ref};
            pen_.target = -1;
        } else if (drew && pen_.target >= 0 && project(in.cam, wx, wy, wz, zx, zy)) {  // (ended on a thing: the line to it)
            if (const uint32_t p0 = find_path(m, s.path)) set_points(m, p0, 0);
            line_to(seq, zx, zy, pen_.tx, pen_.ty);
            pen_.target = -1;
        }
        if (!drew && !called_ && !used_ && hold_ < kHold && !seq.busy()) {  // a press: the view to her and back
            view_ours_ = !icons_.on_her;
            tap_view(seq);
        }
        hold_ = 0, called_ = used_ = false;
        if (!drew) return true;
    }
    if (order_.wait > 0 && (--order_.wait, stands(m))) {
        if (const uint32_t p0 = find_path(m, s.path)) {
            m.w16(p0 + kIndex, 0);
            set_points(m, p0, order_.n), set_path_target(m, order_.ref, order_.n);
        }
        order_ = {};
    }
    if (pen_.back && icons_.on_her && !cool_ && !seq.busy() && !in.touching) {  // (then back to Link)
        pen_.back = false;
        tap_view(seq);
        return true;
    }
    if (pen_.back && !icons_.on_her && !cool_) pen_.back = false;
    // (Link moves while the view is hers by the key: it comes back to him first; the view the player turned by the
    // icon itself is left as on the DS)
    const bool act = (in.action && !prev_action_) || (in.slash && !prev_slash_);
    if (view_ours_ && icons_.on_her && !cool_ && !seq.busy() && !in.touching && (mag > 0.3f || act)) {
        view_ours_ = false;
        tap_view(seq);
        return true;
    }
    if (!icons_.on_her && !cool_) view_ours_ = false;
    return false;
}

// Call and stay, while the stick is Link's: each once a press.
void Controller::orders(const In& in, ntr::TouchSeq& seq, bool aboard, Out& out) {
    if (in.key && (in.call || in.stay)) used_ = true;
    const bool call = in.call && !prev_call_, stay = in.stay && !prev_stay_;
    if (aboard || pen_.on || (in.free_move && steer().mode)) {
        call_ = 0, call_back_ = false;
        return;
    }
    if (call || stay) order_ = {};  // (a path's end still to be given would send her off again)
    if (stay) call_ = 0, out.stay = true;
    else if (call) call_ = kCall, call_back_ = false;
    if (call_ > 0) call_--;
    if (call_ == 0) {
        call_back_ = false;
        return;
    }
    if (cool_ || seq.busy() || in.touching) return;
    if (icons_.on_her) {  // (the view is hers, where "Call" is not shown: it comes back to Link first)
        view_ours_ = pen_.back = false;
        tap_view(seq), call_back_ = true;
        return;
    }
    if (call_back_ && !icons_.view) return;  // (the game shows no icons while its camera is on the way)
    if (icons_.call) seq.tap(int(std::lround(icons_.call_box.cx())), int(std::lround(icons_.call_box.cy())));
    else out.call = true;  // (she is at his side, or comes already)
    call_ = 0, call_back_ = false;
}

Out Controller::frame(const Mem& m, const In& in, ntr::TouchSeq& seq) {
    Out out;
    Steer& s = steer();
    const bool key_up = !in.key && prev_key_;
    auto finish = [&]() {
        prev_key_ = in.key, prev_action_ = in.action, prev_slash_ = in.slash;
        prev_call_ = in.call, prev_stay_ = in.stay;
        return out;
    };
    if (!in.on) {  // (not a field now: her mode is kept through a message or a menu)
        icons_ = {}, s.push = false, s.drawing = false, pen_.on = false, call_ = call_back_ && call_ > 0 ? call_ - 1 : 0;
        if (!in.key) hold_ = 0, called_ = used_ = false;  // (a press let go meanwhile is over: the next one starts afresh)
        return finish();
    }
    if (in.icons.view) icons_ = in.icons;
    else icons_.view = icons_.call = false;
    gone_ = in.icons.view ? 0 : gone_ + 1;
    float wx = 0, wy = 0, wz = 0;
    const bool her = her_world(m, wx, wy, wz);
    bool up = (in.icons.view || ((s.mode || pen_.on || pen_.back || call_back_ || view_ours_ || order_.wait > 0) && gone_ < kGone)) && her;
    float lx = 0, ly = 0, lz = 0;
    const bool link = link_world(m, lx, ly, lz);
    link_ok_ = link, link_wx_ = lx, link_wz_ = lz;
    if (hop_wait_ > 0) {  // a hop asked for: he jumps, or he stays aboard (the game jumps only right at a ledge)
        const bool on = link && her && riding(lx, ly, lz, wx, wy, wz);
        if (!on) hop_wait_ = 0, s.mode = false, s.push = false;
        else if (--hop_wait_ == 0 && std::fabs(lx - hop_x_) + std::fabs(lz - hop_z_) < 0.3f)
            out.toast = "No jump from here: bring Zelda right up to a ledge";
    }
    bool aboard = false;
    if (!up && her && link && riding(lx, ly, lz, wx, wy, wz)) up = aboard = true;  // (aboard: no icons, she still moves)
    else if (up) aboard = link && riding(lx, ly, lz, wx, wy, wz);
    if (!up) {
        const bool used = in.key && (used_ || called_ || hold_ >= kHold);
        *this = Controller{};  // (finish keeps what is held)
        used_ = used;  // (her icons go while he calls her: the key let go after that is no tap)
        s.mode = false, s.push = false, s.drawing = false, s.halt = 0, s.warp = 0;
        return finish();
    }
    out.active = true, out.aboard = aboard;
    if (cool_ > 0) cool_--;
    if (s.halt > 0) s.halt--;
    const float mag = std::sqrt(in.sx * in.sx + in.sy * in.sy);
    s.kind = kind(m);
    out.viewed = icons_.on_her;
    out.icons = icons_;
    // Aboard: A with the stick pushed hops off that way (the DS's double tap where he should land).
    if (aboard && in.action && !prev_action_ && mag > 0.3f && !seq.busy() && !in.key && in.link_screen) {
        float hx = in.sx / mag, hy = in.sy / mag;
        hop_x_ = lx, hop_z_ = lz, hop_wait_ = kHopWait, hop_still_ = kHopStill;
        const int px = int(std::lround(std::clamp(in.link_x + hx * 56, 6.0f, 249.0f)));
        const int py = int(std::lround(std::clamp(in.link_y + hy * 56, 6.0f, 185.0f)));
        seq.wait(2), seq.press(px, py, 3), seq.wait(3), seq.press(px, py, 3), seq.wait(4);
        s.push = false, s.halt = kHalt;
        out.link_stands = true, out.steering = 4;
        return finish();
    }
    if (hop_still_ > 0) {
        hop_still_--;
        if (aboard) {
            s.push = false, out.link_stands = true, out.steering = 4;
            return finish();
        }
    }
    orders(in, seq, aboard, out);
    if (!in.free_move) {
        out.link_stands = drawn(m, in, seq, mag, wx, wy, wz, out);
        out.steering = aboard && !icons_.view ? 4 : pen_.on ? 3 : 2;
        return finish();
    }
    // Free move: a press hands the stick over (Zelda <-> Link).
    if (in.key) {
        hold_++;
        if (in.hold_calls && hold_ == kHold && !used_ && !s.mode && icons_.call && !icons_.on_her && !seq.busy()) {
            seq.tap(int(std::lround(icons_.call_box.cx())), int(std::lround(icons_.call_box.cy())));
            called_ = true;
        }
    } else if (key_up) {
        if (!called_ && !used_ && hold_ < kHold) {
            s.mode = !s.mode, s.push = false, s.halt = s.mode ? 0 : kHalt;  // (handed back: she stops at her next step)
            if (s.mode != icons_.on_her && !seq.busy()) tap_view(seq);  // the view goes with the stick
        }
        hold_ = 0, called_ = used_ = false;
    }
    const bool act = (in.action && !prev_action_) || (in.slash && !prev_slash_);
    if (!s.mode) {
        s.push = false;
        out.steering = aboard && !icons_.view ? 4 : 0;
        if (icons_.on_her && !cool_ && !seq.busy() && !in.touching && (mag > 0.3f || act)) {
            tap_view(seq);  // (Link moved while the view was hers: it comes back to him first)
            out.link_stands = true;
            return finish();
        }
        out.link_stands = in.key;
        return finish();
    }
    // Zelda has the stick.
    out.link_stands = true;
    out.steering = aboard && !icons_.view ? 4 : 1;
    if (!icons_.on_her && !cool_ && !seq.busy()) tap_view(seq);
    if (s.warp > 0) {  // (a line to a thing followed: hands off while she walks to it; the stick takes her back)
        const uint32_t p = find_path(m, s.path);
        if (--s.warp == 0 && p && points(m, p) > 0 && mag <= 0.3f && lwait_ < 600) s.warp = 1, lwait_++;
        if (s.warp > 0 && !(mag > 0.3f && lwait_ > 0)) {
            s.push = false;
            return finish();
        }
        s.warp = 0;
    }
    lwait_ = 0;
    {  // a thing in view her line can be drawn to: A draws it (the one the stick points to, else mid-view)
        Target tg[kMaxTargets];
        const char* verb = nullptr;
        float zx = 0, zy = 0, bx = 0, by = 0, best_s = 1e9f;
        int best = -1;
        const int nt = line_targets(m, s.kind, tg, &verb);
        const bool seen = nt && project(in.cam, wx, wy, wz, zx, zy);
        for (int i = 0; seen && i < nt; i++) {
            float sx, sy;
            if (!project(in.cam, tg[i].x, tg[i].y, tg[i].z, sx, sy) || sx < 4 || sx > 252 || sy < 4 || sy > 188) continue;
            const float vx = sx - zx, vy = sy - zy, vm = std::sqrt(vx * vx + vy * vy);
            float sc = (sx - 128) * (sx - 128) + (sy - 96) * (sy - 96);
            if (mag > 0.3f && vm > 1) sc = vm * (1.8f - (vx * in.sx + vy * in.sy) / (vm * mag)) * 40;
            if (sc < best_s) best_s = sc, best = i, bx = sx, by = sy;
        }
        if (best >= 0 && !seq.busy()) {
            out.marker = true, out.verb = tg[best].verb, out.mx = bx, out.my = by - 12;
            if (in.action && !prev_action_) {
                line_to(seq, zx, zy, bx, by);
                s.warp = kWarp, s.push = false;
                return finish();
            }
        }
    }
    s.push = mag > 0.3f;
    if (s.push) {
        stick_dir(in.cam, in.sx / mag, in.sy / mag, s.dx, s.dz);
        s.tilt = mag;
        const uint32_t p = s.path = find_path(m, s.path);
        if (p && points(m, p) == 0) {  // standing: a short path ahead starts a walk (her standing state walks it)
            for (int k = 0; k < 3; k++)
                set_point(m, p, k, wx + s.dx * 0.5f * float(k + 1), wy, wz + s.dz * 0.5f * float(k + 1));
            m.w16(p + kIndex, 0);
            set_points(m, p, 3);
        }
    }
    return finish();
}

}  // namespace st::zelda
