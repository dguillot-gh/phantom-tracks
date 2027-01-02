// Spirit Tracks' side of the direct Phantom control (phantom_zelda_st.hpp).
#include "phantom_zelda_st.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace st::zelda {

namespace {
using ntr::remaster::PhantomForm;
using ntr::remaster::PhantomTargetKind;

constexpr uint32_t kStates = 0x027E0D8C;
constexpr uint32_t kRiding = 0x78, kPathTargets = 0xE4, kFlags = 0x104, kHer = 0x328;
constexpr uint32_t kViewHers = 0x20, kZeldaRef = 0x00010100;
constexpr uint32_t kHerFacing = 0x30, kHerForm = 0x84, kHerFollows = 0xE8, kPathIndex = 0xAF8;
constexpr uint32_t kTargetPoints = 0x24, kTargetPointsEnd = 0x2C;  // (in the list of her path's targets)
constexpr uint32_t kActorRef = 0x8C, kObjectRef = 0x38, kEnemyFlag = 0x40;
constexpr uint32_t kEyeOpen = 0xB8;  // (an eye: 0x10 while it is open)
constexpr int kStand = 0x02, kWalk = 0x06, kWalkTo = 0x07, kCome = 0x09, kGhost = 0x0C, kSwing = 0x0E, kGuard = 0x1F, kRollUp = 0x24, kRoll = 0x25,
              kUnroll = 0x28, kCarry = 0x3C, kCarryWalk = 0x3D, kLastStand = 0x56, kLastWalk = 0x57;  // (the last two: herself, in the last battle)
constexpr uint32_t kTableMax = 1024;

bool ram(uint32_t a) { return (a >= 0x02000000u && a < 0x02400000u) || (a >= 0x027E0000u && a < 0x027E4000u); }
float q12(uint32_t v) { return float(int32_t(v)) / 4096.0f; }

bool stands(int s) { return (s >= 0x00 && s <= 0x05) || s == kLastStand; }
bool on_her_feet(int s) { return (s >= 0x00 && s <= 0x0B) || s == kLastStand || s == kLastWalk; }
bool rolls(int s) { return s >= 0x24 && s <= 0x28; }
bool warps(int s) { return s >= 0x20 && s <= 0x23; }
bool carries(int s) { return s >= 0x3C && s <= 0x41; }
// Something is happening to her that no order can break into.
bool taken(int s) {
    return !(on_her_feet(s) || (s >= 0x0D && s <= 0x11) || s == kGuard || rolls(s) || (s >= 0x37 && s <= 0x46));
}

PhantomForm form_of(uint32_t id) {
    if (id == fcc('P', 'H', 'T', 'M')) return PhantomForm::Normal;
    if (id == fcc('P', 'M', 'T', 'B')) return PhantomForm::Torch;
    if (id == fcc('P', 'M', 'T', 'C')) return PhantomForm::Warp;
    if (id == fcc('P', 'M', 'T', 'D')) return PhantomForm::Wrecker;
    return PhantomForm::None;
}

// The Phantom she is in, from her own record: it holds on a floor without that Phantom's actor too (kind() does not).
PhantomForm her_form(const Mem& m) {
    if (herself(m)) return PhantomForm::Herself;
    // (an entry of the game's own table, 0x10 bytes each: a small thing's (size 4), two more, then the four Phantoms. The
    // table is loaded in another place for the Demon Train's fight than in the Tower, so its address says nothing.)
    constexpr PhantomForm kForms[] = {PhantomForm::Normal, PhantomForm::Torch, PhantomForm::Warp, PhantomForm::Wrecker};
    constexpr uint32_t kEntry = 0x10, kSize = 0x08, kSmall = 0x00040004, kBefore = 3;
    const uint32_t a = m.r32(kLand + kHer), e = ram(a) ? m.r32(a + kHerForm) : 0;
    if (!ram(e)) return PhantomForm::None;
    for (uint32_t i = 0; i < kBefore + 4; i++) {
        if (!ram(e - i * kEntry) || m.r32(e - i * kEntry + kSize) != kSmall) continue;
        return i >= kBefore ? kForms[i - kBefore] : PhantomForm::None;
    }
    return PhantomForm::None;
}

// The entries of a manager's table (actors, or map objects), with their IDs: the entry's `profile` -> `id`.
template <class F>
void each(const Mem& m, uint32_t manager, uint32_t profile, uint32_t id, F&& f) {
    const uint32_t mgr = m.r32(manager);
    if (!ram(mgr)) return;
    const uint32_t t = m.r32(mgr), e = m.r32(mgr + 4);
    for (uint32_t q = t; ram(q) && q < e && q < t + 4 * kTableMax; q += 4) {
        const uint32_t a = m.r32(q), pr = ram(a) ? m.r32(a + profile) : 0;
        if (ram(pr)) f(a, m.r32(pr + id));
    }
}
// An eye she can warp to. One she stands on, or has struck, is closed: sent there she would take the game down with her.
bool eye_open(const Mem& m, uint32_t a) { return (m.r32(a + 0x58) & 3) == 3 && (m.r32(a + kEyeOpen) & 0x10); }
}  // namespace

uint32_t PhantomAdapter::states() const {
    const uint32_t h = m_.r32(kStates), s = ram(h) ? m_.r32(h + 4) : 0;
    return ram(s) ? s : 0;
}
int PhantomAdapter::state() const {
    const uint32_t s = states();
    const uint32_t v = s ? m_.r32(s + 0x20) : 0x60;
    return v < 0x60 ? int(v) : -1;
}
// A state she is to take whatever she does now. Her path stays until she has: cleared first, her own stop at its end
// would come in the same update and win.
void PhantomAdapter::want(int state) { want_ = state, want_wait_ = kWant, ask(state); }
void PhantomAdapter::ask(int state) {
    if (const uint32_t s = states()) m_.w32(s + 0x24, uint32_t(state));
}

PhantomAdapter::Context PhantomAdapter::context() {
    Context c;
    c.build_ok = f_.build_ok, c.on_foot = f_.on_foot, c.ui_free = f_.ui_free, c.cutscene = f_.cutscene;
    c.link_hurt = f_.link_hurt, c.scene = f_.scene, c.room = f_.room;
    if (!c.build_ok) return c;  // (another release: nothing of the game's is read)
    const uint32_t r = m_.r32(kPlayers);
    c.loading = !ram(r) || m_.r32(r + 0x40) != kLand;
    if (c.loading) return c;
    c.zelda = her_world(m_, c.her.x, c.her.y, c.her.z);
    const uint32_t l = m_.r32(kLand + 0x32C);
    if (ram(l)) {
        c.link = {q12(m_.r32(l)), q12(m_.r32(l + 4)), q12(m_.r32(l + 8))};
        const float a = float(m_.r16(l + kHerFacing)) * 3.14159265f / 32768.0f;
        c.link_dx = std::sin(a), c.link_dz = std::cos(a);
    }
    const int s = state();
    c.form = her_form(m_);
    // (Far from the view she is put to sleep, and the flag in_phantom reads is clear: her states on her feet and behind
    // the shield are only ever a Phantom's.)
    c.possessing = c.zelda && s >= 0 && s != kGhost && !(s >= 0x2C && s <= 0x30) &&
                   (in_phantom(m_) || herself(m_) || on_her_feet(s) || s == kGuard);
    if (c.form == PhantomForm::Herself && !on_her_feet(s)) c.possessing = false;  // (the last battle has her in scenes and blows of its own)
    const uint32_t on = m_.r32(kLand + kRiding);
    c.link_riding = c.possessing && ram(on) && m_.r32(on) == kZeldaRef;
    c.busy = taken(s);
    if (warps(s)) {  // (the game's own little scene, and hers: the stick is still hers after it)
        c.cutscene = false, c.possessing = c.zelda;
        if (c.form == PhantomForm::None) c.form = PhantomForm::Warp;
    }
    c.view_on_her = (m_.r32(kLand + kFlags) & kViewHers) != 0;
    return c;
}

void PhantomAdapter::targets(const Context& c, std::vector<Target>& out) {
    const auto add = [&](uint32_t a, uint32_t ref, PhantomTargetKind k, float up) {
        Target t;
        t.id = m_.r32(a + ref), t.kind = k;
        t.pos = {q12(m_.r32(a + 4)), q12(m_.r32(a + 8)), q12(m_.r32(a + 12))};
        t.projected = project(f_.cam, t.pos.x, t.pos.y + up, t.pos.z, t.sx, t.sy);
        if (!t.projected && f_.cam.ok) {  // (too far off the picture to place: only the way it lies from her)
            const float* v = f_.cam.m.c;
            const float x = t.pos.x - c.her.x, z = t.pos.z - c.her.z;
            const float px = x * v[0] + z * v[6], py = -(x * v[1] + z * v[7]), d = std::max(std::hypot(px, py), 1e-3f);
            t.sx = 128.0f + px / d * 1000.0f, t.sy = 96.0f + py / d * 1000.0f;
        }
        out.push_back(t);
    };
    if (c.form == PhantomForm::Herself) return;
    if (carries_key(m_)) {  // (...and takes it to its door: nothing else is of use with it in her hands)
        each(m_, kMapObjs, 0x3C, 0x10, [&](uint32_t a, uint32_t id) {
            if (id == fcc('D', 'R', 'T', 'K') && int16_t(m_.r16(a + 0x16)) == 0 && (m_.r16(a + 0x1C) & 1))
                add(a, kObjectRef, PhantomTargetKind::Lock, 0.4f);
        });
        return;
    }
    each(m_, kActors, 0x90, 0x20, [&](uint32_t a, uint32_t id) {
        const uint32_t fl = m_.r32(a + 0x58);
        if ((fl & 3) != 3) return;  // (alive and shown: not the Phantom she is in)
        if (id == fcc('P', 'H', 'E', 'Y')) {
            if (c.form == PhantomForm::Warp && eye_open(m_, a)) add(a, kActorRef, PhantomTargetKind::Eye, 0.5f);
            return;
        }
        if (id == fcc('K', 'E', 'Y', 'T')) {  // (the Tower's big key: she lifts it)
            if (!(fl & 0x100)) add(a, kActorRef, PhantomTargetKind::Key, 0.5f);
            return;
        }
        if (form_of(id) != PhantomForm::None) add(a, kActorRef, PhantomTargetKind::Phantom, 1.0f);
        else if (fl & kEnemyFlag) add(a, kActorRef, PhantomTargetKind::Enemy, 0.5f);
    });
    if (const uint32_t claw = stuck_claw(m_)) add(claw, kActorRef, PhantomTargetKind::Door, 0.0f);  // (a "Grab", as a door's ring)
    each(m_, kMapObjs, 0x3C, 0x10, [&](uint32_t a, uint32_t id) {
        const int16_t st = int16_t(m_.r16(a + 0x16));
        if (!(m_.r16(a + 0x1C) & 1)) return;
        if (id == fcc('S', 'K', 'D', 'I') && c.form == PhantomForm::Torch && st != 1)
            add(a, kObjectRef, PhantomTargetKind::Torch, 0.6f);
        else if (id == fcc('D', 'R', 'T', 'W') && st == 0) add(a, kObjectRef, PhantomTargetKind::Door, 0.7f);
        else if (id == fcc('S', 'W', 'H', 'T') && st == 0 && c.form != PhantomForm::Wrecker)
            add(a, kObjectRef, PhantomTargetKind::Switch, 0.3f);
    });
}

// The spot at her height the camera shows at (px, py): two linear equations in x and z.
bool PhantomAdapter::ground_at(float px, float py, Vec3& out) {
    float hx, hy, hz;
    if (!f_.cam.ok || !her_world(m_, hx, hy, hz)) return false;
    if (pen_) hy = pen_y_;
    const prompt::Matrices& k = f_.cam.m;
    // clip = x * a + z * b + c
    float a[4], b[4], c[4];
    for (int j = 0; j < 4; j++) {
        const auto row = [&](const float* v) { return v[0] * k.p[j] + v[1] * k.p[4 + j] + v[2] * k.p[8 + j]; };
        a[j] = row(&k.c[0]), b[j] = row(&k.c[6]), c[j] = hy * row(&k.c[3]) + row(&k.c[9]) + k.p[12 + j];
    }
    const float nx = px / 128.0f - 1.0f, ny = 1.0f - py / 96.0f;
    const float a1 = a[0] - nx * a[3], b1 = b[0] - nx * b[3], c1 = nx * c[3] - c[0];
    const float a2 = a[1] - ny * a[3], b2 = b[1] - ny * b[3], c2 = ny * c[3] - c[1];
    const float det = a1 * b2 - a2 * b1;
    if (std::fabs(det) < 1e-6f) return false;
    out = {(c1 * b2 - c2 * b1) / det, hy, (a1 * c2 - a2 * c1) / det};
    return a[3] * out.x + b[3] * out.z + c[3] > 0.01f && std::hypot(out.x - hx, out.z - hz) < 40.0f;  // (not the sky)
}

// She follows Link (called), or stays where she is put.
void PhantomAdapter::follow(bool on) {
    const uint32_t a = m_.r32(kLand + kHer);
    if (!ram(a)) return;
    const uint32_t v = m_.r32(a + kHerFollows);
    if (((v & 0xFF) == 1) != on) m_.w32(a + kHerFollows, (v & ~0xFFu) | (on ? 1u : 0u));
}

void PhantomAdapter::clear_path() {
    Steer& s = zelda::steer();
    s.path = find_path(m_, s.path);
    if (!s.path) return;
    m_.w16(s.path + kPathIndex, 0);
    set_points(m_, s.path, 0);
}

bool PhantomAdapter::write_path(const std::vector<Vec3>& points, uint32_t target) {
    Steer& s = zelda::steer();
    const uint32_t p = s.path = find_path(m_, s.path);
    if (!p || points.empty()) return false;
    const int n = int(std::min<size_t>(points.size(), 99));
    for (int i = 0; i < n; i++) set_point(m_, p, i, points[size_t(i)].x, points[size_t(i)].y, points[size_t(i)].z);
    m_.w16(p + kPathIndex, 0);
    set_points(m_, p, n);
    const uint32_t list = m_.r32(kLand + kPathTargets), data = ram(list) ? m_.r32(list + 8) : 0;
    if (ram(data)) {
        // Two lists side by side: the things, and the path's point each is at (the last one). The game takes a thing that
        // is gone (an enemy beaten) out of both: with the second left empty it would run on through all of the memory.
        if (target) m_.w32(data, target), m_.w16(list + kTargetPoints, uint16_t(n - 1));
        m_.w32(list + 0xC, data + (target ? 4 : 0));
        m_.w32(list + kTargetPointsEnd, list + kTargetPoints + (target ? 2 : 0));
    }
    return true;
}

void PhantomAdapter::steer(float dx, float dz, float tilt) {
    Steer& s = zelda::steer();
    order_.wait = 0;
    follow(false);
    steered_ = true;
    if (want_wait_ > 0 || hop_ > Controller::kHopWait - Controller::kHopStill) return;  // (he is about to jump: she stands still)
    s.mode = true, s.drawing = false, s.push = true, s.dx = dx, s.dz = dz, s.tilt = tilt;
    s.kind = rolling_ ? fcc('P', 'M', 'T', 'D') : 0;  // (a roll's point runs farther ahead)
    const uint32_t p = s.path = find_path(m_, s.path);
    const int st = state();
    if (!p || st < 0) return;
    const bool wrecker = her_form(m_) == PhantomForm::Wrecker;
    if (st == kCome) return clear_path(), ask(kStand);  // (she was coming to Link)
    if (rolls(st) && !rolling_) return void(s.push = false);  // (she unrolls first: end())
    if (st == kWalk && rolling_) return ask(kRollUp);
    if (points(m_, p) > 0) return;  // walking: the step's hook keeps the point ahead of her
    if (wrecker && !rolling_ && stands(st)) return ask(kWalk);  // (with a path already there she would roll)
    if (!(stands(st) || st == kWalk || st == kLastWalk || st == kCarry || st == kCarryWalk)) return;
    float x, y, z;
    if (!her_world(m_, x, y, z)) return;
    std::vector<Vec3> ahead;
    for (int i = 1; i <= 3; i++) ahead.push_back({x + dx * 0.5f * float(i), y, z + dz * 0.5f * float(i)});
    write_path(ahead, 0);
}

void PhantomAdapter::stop() {
    Steer& s = zelda::steer();
    order_.wait = 0, want_wait_ = 0;
    follow(false);
    s.mode = s.push = s.drawing = false, s.halt = Controller::kHalt;
    const int st = state();
    if (st == kCome || st == kWalkTo) clear_path(), ask(kStand);
    else if (stands(st) || (carries(st) && st != kCarryWalk)) clear_path();
}

void PhantomAdapter::order_stay(const Mem& m) {
    PhantomAdapter a;
    a.m_ = m;
    if (const int st = a.state(); st >= 0 && !taken(st)) a.stop();
}

bool PhantomAdapter::can_stay(const Mem& m) {
    PhantomAdapter a;
    a.m_ = m;
    const uint32_t her = m.r32(kLand + kHer);
    const int st = a.state();
    return ram(her) && st >= 0 && !taken(st) && st != kLastStand && st != kLastWalk && (m.r32(her + kHerFollows) & 0xFF) == 1;
}

bool PhantomAdapter::order_call(const Mem& m, bool first) {
    PhantomAdapter a;
    a.m_ = m;
    const uint32_t her = m.r32(kLand + kHer);
    const int st = a.state();
    if (!ram(her) || !on_her_feet(st) || st == kLastStand || st == kLastWalk) return true;
    if (first && (m.r32(her + kHerFollows) & 0xFF) == 1) return true;  // (she follows him already)
    if (st == kCome) return a.clear_path(), true;
    a.follow(true), a.ask(kCome);
    return false;
}

void PhantomAdapter::draw_path(const std::vector<Vec3>& points) {
    Steer& s = zelda::steer();
    order_.wait = 0;
    s.mode = s.push = false, s.halt = 0, s.drawing = true;
    if (const int st = state(); on_her_feet(st) && st != kCome) write_path(points, 0);
    else if (st == kCome) ask(kStand);
}

void PhantomAdapter::follow_pen(Vec3& pen, bool start) {
    reach(zelda::steer(), f_.cam, start, pen.x, pen.y, pen.z);
    pen_ = true, pen_y_ = pen.y;
}

void PhantomAdapter::walk_path(const std::vector<Vec3>& points) {
    follow(false), order_ = {kPatience, points, 0, false};
    if (pen_ && far_pen(zelda::steer())) focus(true);  // (past the picture: the view goes with her, till Link moves)
}

void PhantomAdapter::act_on(const Target& t) {
    float x, y, z;
    if (!her_world(m_, x, y, z)) return;
    std::vector<Vec3> line;
    const float d = std::hypot(t.pos.x - x, t.pos.z - z);
    const int n = t.kind == PhantomTargetKind::Eye ? 2 : std::clamp(int(d / 0.5f) + 1, 2, 99);
    for (int i = 1; i <= n; i++) {
        const float k = float(i) / float(n);
        line.push_back({x + (t.pos.x - x) * k, y, z + (t.pos.z - z) * k});
    }
    follow(false);
    if (pen_ && far_pen(zelda::steer())) focus(true);
    order_ = {kPatience, std::move(line), t.id, t.kind == PhantomTargetKind::Eye};
}

void PhantomAdapter::attack() {
    const int st = state();
    if (!on_her_feet(st)) return;
    Steer& s = zelda::steer();
    order_.wait = 0;
    s.mode = s.push = s.drawing = false, s.halt = 0;
    want(kSwing);
}

void PhantomAdapter::shield(bool on) {
    shield_ = on;
    if (on) {
        order_.wait = 0;
        Steer& s = zelda::steer();
        s.mode = s.push = s.drawing = false, s.halt = 0;
        want_wait_ = 0;
    } else if (const uint32_t s = states(); s && state() == kGuard) {
        if (const uint32_t d = m_.r32(s + 0x30); ram(d)) m_.w32(d + 0x50, 1);
    }
}

void PhantomAdapter::call() {
    order_.wait = 0;
    if (const int st = state(); !on_her_feet(st) || st == kLastStand || st == kLastWalk) return;  // (no coming to him in the last battle)
    Steer& s = zelda::steer();
    s.mode = s.push = s.drawing = false, s.halt = 0;
    follow(true), want(kCome);
}

void PhantomAdapter::hop_off(float sx, float sy) {
    stop();
    if (!seq_ || seq_->busy() || !f_.link_screen) return;
    const int x = int(std::lround(std::clamp(f_.link_x + sx * 56, 6.0f, 249.0f)));
    const int y = int(std::lround(std::clamp(f_.link_y + sy * 56, 6.0f, 185.0f)));
    seq_->wait(2), seq_->press(x, y, 3), seq_->wait(3), seq_->press(x, y, 3), seq_->wait(4);
    hop_ = Controller::kHopWait;
}

void PhantomAdapter::focus(bool hers) {
    bool on_her = hers;
    if (!f_.build_ok) return;
    const uint32_t r = m_.r32(kPlayers);
    if (!ram(r) || m_.r32(r + 0x40) != kLand) return;
    // (Aboard, the view stays Link's: they are in one place, and with it on her the game would not let him jump off.)
    if (const uint32_t on = m_.r32(kLand + kRiding); on_her && ram(on) && m_.r32(on) == kZeldaRef) on_her = false;
    const uint32_t v = m_.r32(kLand + kFlags), w = on_her ? v | kViewHers : v & ~kViewHers;
    if (w != v) m_.w32(kLand + kFlags, w);
    if (hers) follow(false);
}

void PhantomAdapter::end() {
    Steer& s = zelda::steer();
    pen_ = pen_ && s.looking;
    if (s.halt > 0) s.halt--;
    toast_ = nullptr;
    if (hop_ > 0) {  // (the game lets him jump only right at a ledge)
        const uint32_t on = m_.r32(kLand + kRiding);
        if (!ram(on) || m_.r32(on) != kZeldaRef) hop_ = 0;
        else if (--hop_ == 0) toast_ = "No jump from here: bring Zelda right up to a ledge";
    }
    const int st = state();
    if (st < 0) return;
    if (want_wait_ > 0) {
        want_wait_--;
        if (st == want_) clear_path(), want_wait_ = 0;
        else if (on_her_feet(st)) ask(want_);
        return;
    }
    if (st == kRoll && !rolling_ && was_rolling_) clear_path(), ask(kUnroll);
    if (!rolls(st)) was_rolling_ = false;
    if (rolling_) was_rolling_ = true;
    if (shield_) {
        if (st == kGuard) {
            clear_path();
            if (const uint32_t d = m_.r32(states() + 0x30); ram(d)) m_.w32(d + 0x50, 30);
        } else if (on_her_feet(st)) {
            ask(kGuard);
        }
        return;
    }
    if (rolling_ && !steered_) {  // (held with the stick at rest: the way she faces)
        const float a = float(m_.r16(m_.r32(kLand + kHer) + kHerFacing)) * 3.14159265f / 32768.0f;
        steer(std::sin(a), std::cos(a), 1.0f);
        return;
    }
    if (order_.wait > 0 && order_.eye) {  // (closed while the order waited: dropped)
        bool open = false;
        each(m_, kActors, 0x90, 0x20, [&](uint32_t a, uint32_t id) {
            open |= id == fcc('P', 'H', 'E', 'Y') && m_.r32(a + kActorRef) == order_.target && eye_open(m_, a);
        });
        if (!open) order_.wait = 0;
    }
    if (order_.wait > 0) {
        s.mode = s.push = s.drawing = false, s.halt = 0;
        order_.wait--;
        // A bare path replaces the one she walks; a thing to use is taken up from standing only.
        if (stands(st) || (!order_.target && (st == kWalk || st == kLastWalk || carries(st)))) {
            write_path(order_.path, order_.target);
            order_.wait = 0;
        } else if (on_her_feet(st)) {
            clear_path(), ask(kStand);
        }
    }
}

}  // namespace st::zelda
