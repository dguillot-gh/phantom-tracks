// Spirit Tracks' side of the direct Phantom control (backends/melonds/src/phantom_zelda_st.cpp) on a made-up memory:
// the context it reads, the memory each order writes, and that another release or a closed gate writes nothing. With
// the controller on top (engine/remaster) for the parts that need both.
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "phantom_zelda_st.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

namespace z = st::zelda;
using namespace ntr::remaster;
using z::fcc;
using K = PhantomTargetKind;

namespace {
uint32_t q(float v) { return uint32_t(int32_t(std::lround(v * 4096.0f))); }
float fq(uint32_t v) { return float(int32_t(v)) / 4096.0f; }

constexpr uint32_t kHer = 0x02150000, kPath = kHer + 0x1000, kM = 0x02100000, kLinkPos = 0x02100200;
constexpr uint32_t kAM = 0x02110000, kAT = 0x02110100, kOM = 0x02111000, kOT = 0x02111100;
constexpr uint32_t kStates = 0x02160000, kSm = 0x02160100, kData = 0x02160200, kList = 0x02160300, kRefs = 0x02160400;
constexpr uint32_t kUnder = 0x02160500;
constexpr uint32_t kTower = 0x022B3740, kTrain = 0x022C0D00, kByrne = 0x022C0B70;  // (the table of her forms: in the Tower, in the Demon Train's fight, in Byrne's: a plain Phantom's place there ends as a Wrecker's does in the Tower)

struct Game {
    std::map<uint32_t, uint32_t> w;
    int writes = 0;
    z::PhantomAdapter a;
    z::PhantomAdapter::Frame f;
    ntr::TouchSeq seq;

    uint32_t get(uint32_t at) const {
        const auto it = w.find(at & ~3u);
        return it == w.end() ? 0 : it->second;
    }
    void set(uint32_t at, uint32_t v) { w[at & ~3u] = v; }
    void pos(uint32_t at, float x, float y, float zz) { set(at, q(x)), set(at + 4, q(y)), set(at + 8, q(zz)); }
    z::Mem mem() {
        return {[this](uint32_t at) { return get(at); }, [this](uint32_t at, uint32_t v) { writes++, set(at, v); }};
    }

    // The Phantom she is in, 0 to 3: plain, Torch, Warp, Wrecker (an entry of the game's table, after three others).
    void in(uint32_t i, uint32_t table = kTower) {
        for (uint32_t k = 0; k < 10; k++) set(table + 0x10 * k + 8, k ? 0x00080008 : 0x00040004);
        set(kHer + 0x84, table + 0x10 * (3 + i));
    }
    // Zelda at the origin in a plain Phantom, standing; Link 4 units to the right; a camera looking straight down.
    Game() {
        z::steer() = {};
        set(z::kLand + 0x328, kHer), set(z::kLand + 0x104, 0x10), set(z::kLand + 0xE4, kList), set(z::kLand + 0x32C, kLinkPos);
        pos(kHer, 0, 0, 0), set(kHer + 0x80, 1), in(0), set(kHer + 0xE8, 1), set(kHer + 0x90, 0);
        set(kPath + 0x10, z::kLand), set(kPath + 0x888, 100), set(kPath + 0xAF0, 100);
        set(kPath + 0x880, kPath + 0x3D0), set(kPath + 0x884, kPath + 0x3D0);
        set(kPath + 0xAE8, kPath + 0x890), set(kPath + 0xAEC, kPath + 0x890);
        set(z::kPlayers, kM), set(kM + 0x40, z::kLand);
        pos(kLinkPos, 4, 0, 0);
        set(z::kActors, kAM), set(kAM, kAT), set(kAM + 4, kAT);
        set(z::kMapObjs, kOM), set(kOM, kOT), set(kOM + 4, kOT);
        set(0x027E0D8C, kStates), set(kStates + 4, kSm), set(kSm + 0x24, 0x60), set(kSm + 0x30, kData);
        set(kList + 8, kRefs), set(kList + 0xC, kRefs), set(kList + 0x2C, kList + 0x24);
        be(0x01);
        const float c[12] = {1, 0, 0, 0, 0, 1, 0, -1, 0, 0, 0, -10};
        float pr[16] = {};
        pr[0] = 1, pr[5] = 1, pr[10] = 1, pr[11] = -1;
        for (int i = 0; i < 12; i++) set(z::kG3dGlb + 0x4C + 4 * uint32_t(i), q(c[i]));
        for (int i = 0; i < 16; i++) set(z::kG3dGlb + 0x08 + 4 * uint32_t(i), q(pr[i]));
        f.build_ok = f.on_foot = f.ui_free = true, f.scene = 19, f.room = 1;
        f.link_screen = true, f.link_x = 128, f.link_y = 96;
        z::read_camera(mem(), f.cam);
    }
    void be(int state) { set(kSm + 0x20, uint32_t(state)); }
    int pending() const { return int(get(kSm + 0x24)); }
    void took() { set(kSm + 0x20, get(kSm + 0x24)), set(kSm + 0x24, 0x60); }  // (her update ends)
    int points() { return z::points(mem(), kPath); }
    float px(int i) const { return fq(get(kPath + 0x3D0 + 12 * uint32_t(i))); }
    bool follows() const { return (get(kHer + 0xE8) & 0xFF) == 1; }
    int refs() const { return int(get(kList + 0xC) - kRefs) / 4; }
    int ref_points() const { return int(get(kList + 0x2C) - (kList + 0x24)) / 2; }  // (the list beside it)
    void ride(bool on) { set(z::kLand + 0x78, on ? kUnder : 0), set(kUnder, on ? 0x00010100 : 0); }
    void begin() { a.begin(mem(), f, seq); }
    void frame() { begin(), a.end(); }
};

uint32_t actor(Game& g, int n, uint32_t id, float x, float zz, uint32_t flags) {
    const uint32_t a = 0x02120000 + 0x400 * uint32_t(n), prof = a + 0x300, end = g.get(kAM + 4);
    g.pos(a + 4, x, 0, zz), g.set(a + 0x58, flags), g.set(a + 0x8C, 0x100u + uint32_t(n)), g.set(a + 0x90, prof), g.set(prof + 0x20, id);
    g.set(end, a), g.set(kAM + 4, end + 4);
    return a;
}

void reads() {
    Game g;
    g.begin();
    PhantomContext c = g.a.context();
    CHECK(can_control_phantom_now(c) && c.form == PhantomForm::Normal && !c.link_riding && !c.busy && !c.view_on_her);
    CHECK(std::fabs(c.link.x - 4) < 0.01f && c.scene == 19 && c.room == 1);
    const PhantomForm forms[] = {PhantomForm::Normal, PhantomForm::Torch, PhantomForm::Warp, PhantomForm::Wrecker};
    const uint32_t ids[] = {fcc('P', 'H', 'T', 'M'), fcc('P', 'M', 'T', 'B'), fcc('P', 'M', 'T', 'C'), fcc('P', 'M', 'T', 'D')};
    for (const uint32_t table : {kTower, kTrain, kByrne})
        for (uint32_t i = 0; i < 4; i++) {
            g.in(i, table);
            CHECK(g.a.context().form == forms[i] && phantom_gate(g.a.context()) == PhantomGate::Open);
            CHECK(z::kind(g.mem()) == ids[i]);
        }
    for (const uint32_t other : {kTower + 0x20, kTower + 0x70, 0xB0u}) {  // (an entry that is no Phantom's; no entry)
        g.set(kHer + 0x84, other);
        CHECK(phantom_gate(g.a.context()) == PhantomGate::NotInPhantom);
    }
    g.in(0);
    g.ride(true);
    CHECK(g.a.context().link_riding); g.ride(false);
    g.set(z::kLand + 0x104, 0x30);
    CHECK(g.a.context().view_on_her); g.set(z::kLand + 0x104, 0x10);
    g.be(0x0C);
    CHECK(!can_control_phantom_now(g.a.context()));  // her ghost
    g.be(0x2D);
    CHECK(!can_control_phantom_now(g.a.context()));  // going in
    g.set(kHer + 0x80, 0);  // asleep, far from the view: hers while she is on her feet, not as a ghost
    g.be(0x02);
    CHECK(can_control_phantom_now(g.a.context()));
    g.be(0x0C);
    CHECK(!can_control_phantom_now(g.a.context()));
    g.set(kHer + 0x80, 1);
    g.be(0x14);
    CHECK(g.a.context().busy);                       // stunned
    g.be(0x21), g.f.cutscene = true, g.begin();                  // warping: the stick stays hers
    CHECK(can_control_phantom_now(g.a.context()) && g.a.context().busy);
    g.be(0x01);
    CHECK(phantom_gate(g.a.context()) == PhantomGate::Cutscene);
    g.f.cutscene = false, g.begin();
    g.set(kM + 0x40, 0x02100100);
    CHECK(phantom_gate(g.a.context()) == PhantomGate::Loading);
    CHECK(g.writes == 0);
}

void herself() {  // in Hyrule Castle: she walks, draws, comes and stays, and there is nothing for her to use
    Game g;
    g.set(kHer + 0x84, 0x022BE6F0), g.set(kHer + 0x78, 0x1666), g.set(kHer + 0x7C, 0xC00);
    actor(g, 0, fcc('P', 'H', 'T', 'M'), 2, 0, 3);
    PhantomControlController p;
    PhantomInput in;
    const auto step = [&] {
        g.begin();
        const PhantomOutput o = p.step(g.a, in, true);
        g.a.end(), z::settle(z::steer());
        if (g.pending() != 0x60) g.took();
        return o;
    };
    PhantomOutput o = step();
    CHECK(o.state == PhantomState::LinkActive && o.form == PhantomForm::Herself && !o.has_marker);
    CHECK(g.a.companion().kind == CompanionKind::StZelda);
    in.swap = true, step(), in.swap = false, o = step();
    CHECK(o.state == PhantomState::ZeldaDirect && (g.get(z::kLand + 0x104) & 0x20));
    in.ly = 1, o = step();
    CHECK(o.takes_stick && !o.has_marker && g.points() == 3 && z::steer().push && z::steer().dz > 0.9f);
    in.ly = 0, step();
    for (const bool shield : {true, false}) {  // no sword, no shield
        in.shield = shield, in.attack = !shield, in.action = true;
        for (int i = 0; i < 12; i++) step();
        CHECK(int(g.get(kSm + 0x20)) <= 0x05);
    }
    in = {}, step();
    in.swap = true, step(), in.swap = false, step();
    CHECK(p.state() == PhantomState::LinkActive);
    in.swap = true, in.lx = 1;  // the path: its pen asks for the floor, and the view goes after it
    for (int i = 0; i < 200; i++) {
        o = step();
        z::steer().floor.got = true, z::steer().floor.at = 0.5f;
        g.f.cam.m.c[9] = -z::steer().view_x;
    }
    CHECK(o.state == PhantomState::ZeldaTacticalPath && g.px(g.points() - 1) > 20 && z::steer().view_x > 14);
    CHECK(std::fabs(fq(g.get(kPath + 0x3D0 + 12 * 20 + 4)) - 0.5f) < 1e-3f);
    in = {}, step();
    CHECK(g.get(z::kLand + 0x104) & 0x20);  // (walking out of the picture: the view goes with her, till Link moves)
    in.lx = 1, step();
    CHECK(!(g.get(z::kLand + 0x104) & 0x20));
    in = {}, in.call = true, step();
    g.be(0x56);  // (free in the last battle)
    CHECK(can_control_phantom_now(g.a.context()) && !g.a.context().busy);
    for (const int s : {0x0C, 0x51, 0x5A}) {  // (a spirit; the last battle)
        g.be(s);
        CHECK(!can_control_phantom_now(g.a.context()));
    }
}

// Byrne's claw: hers to grab while it is stuck in the floor and he is up; not in the air, nor with one of them in it, nor with
// him down. (The game's numbers, from his fight.)
void byrne() {
    Game g;
    const uint32_t him = actor(g, 1, fcc('B', 'D', 'E', 'A'), 5, -2, 0x140DB), claw = actor(g, 2, fcc('B', 'D', 'G', 'A'), 3, 1, 0x401B);
    std::vector<PhantomTarget> t;
    const auto grabs = [&] {
        t.clear(), g.begin(), g.a.targets(g.a.context(), t);
        int n = 0;
        for (const PhantomTarget& e : t) n += e.id == g.get(claw + 0x8C);
        z::Target l[z::kMaxTargets];
        const char* verb = nullptr;
        const int line = z::line_targets(g.mem(), fcc('P', 'H', 'T', 'M'), l, &verb);
        CHECK(line == n && (!line || (std::fabs(l[0].x - 3) < 0.01f && std::string(verb) == "Grab")));
        return n == 1;
    };
    g.pos(him + 4, 5, 4.4f, -2);
    CHECK(grabs());
    g.pos(claw + 4, 3, 1.7f, 1);
    CHECK(!grabs());
    g.pos(claw + 4, 3, 0.04f, 1);
    for (const uint32_t held : {0x411Bu, 0x421Bu}) {
        g.set(claw + 0x58, held);
        CHECK(!grabs());
    }
    g.set(claw + 0x58, 0x401B);
    CHECK(grabs());
    for (const PhantomTarget& e : t)
        if (e.id == g.get(claw + 0x8C)) { g.a.act_on(e); break; }
    g.a.end();
    CHECK(g.points() > 2 && g.refs() == 1 && g.get(kRefs) == g.get(claw + 0x8C));
    g.pos(him + 4, 1, 0, 0);
    CHECK(!grabs());

    // The camera of two halves, in turn: the touch screen's is the one kept.
    z::LowerHalf half;
    z::Camera low = g.f.cam, high = g.f.cam;
    for (int k = 0; k < 4; k++) high.m.p[4 * k + 1] -= 2.2f * high.m.p[4 * k + 3];  // (212 pixels further down)
    const auto at = [&](const z::Camera& c) {
        float sx = 0, sy = 0;
        CHECK(z::project(half.pick(c, 0, 0, 0), 0, 0, 0, sx, sy));
        return sy;
    };
    at(high), at(low);
    for (int i = 0; i < 6; i++) CHECK(std::fabs(at(i & 1 ? low : high) - 96) < 1);
}

// Her kind, wherever the game has put its table: right, or none at all - and with none no button does anything of a Phantom's.
void kinds() {
    const uint32_t ids[] = {fcc('P', 'H', 'T', 'M'), fcc('P', 'M', 'T', 'B'), fcc('P', 'M', 'T', 'C'), fcc('P', 'M', 'T', 'D')};
    for (uint32_t low = 0; low < 0x100; low += 0x10)  // (every end an entry's address can have)
        for (uint32_t i = 0; i < 4; i++) {
            Game g;
            g.in(i, 0x022D0000 + low);
            CHECK(z::body_kind(g.mem()) == ids[i] && z::kind(g.mem()) == ids[i]);
        }
    Game g;
    g.in(1);
    actor(g, 1, ids[3], 9, 9, 1);  // (a Wrecker further down the room, not shown)
    CHECK(z::kind(g.mem()) == ids[1]);
    Game u;  // (a table that is not the known one)
    for (uint32_t k = 0; k < 10; k++) u.set(kTower + 0x10 * k + 8, 0x00080008);
    CHECK(z::body_kind(u.mem()) == 0 && z::kind(u.mem()) == 0);
    PhantomControlController p;
    PhantomInput in;
    for (int i = 0; i < 60; i++) {
        in.swap = i == 3, in.attack = i > 10 && i % 9 < 5, in.shield = i > 40, in.lx = i > 20 ? 1.0f : 0.0f;
        u.begin();
        CHECK(p.step(u.a, in, true).state == PhantomState::Off);
        u.a.end();
    }
    CHECK(u.pending() == 0x60 && u.points() == 0);
}

void other_release() {
    Game g;
    g.f.build_ok = false;
    PhantomControlController p;
    PhantomInput in;
    in.lx = 1, in.attack = in.call = in.shield = in.swap = in.eyes = true;
    int reads = 0;
    const z::Mem m = {[&](uint32_t) { return reads++, 0u; }, [&](uint32_t, uint32_t) { g.writes++; }};
    for (int i = 0; i < 40; i++) {
        g.a.begin(m, g.f, g.seq);
        CHECK(p.step(g.a, in, true).state == PhantomState::Off);
    }
    CHECK(reads == 0 && g.writes == 0 && !g.seq.busy());
}

void walks() {
    Game g;
    g.begin(), g.a.steer(1, 0, 1), g.a.end();
    CHECK(g.points() == 3 && std::fabs(g.px(2) - 1.5f) < 0.01f && z::steer().push && !g.follows());
    CHECK(!g.seq.busy());  // no made-up stylus
    g.begin(), g.a.stop(), g.a.end();
    CHECK(g.points() == 0 && !z::steer().push);
    Game w;  // a Wrecker walks: the state first, then the path (the path alone would roll it)
    w.in(3);
    w.begin(), w.a.steer(1, 0, 1), w.a.end();
    CHECK(w.pending() == 0x06 && w.points() == 0);
    w.took(), w.begin(), w.a.steer(1, 0, 1), w.a.end();
    CHECK(w.points() == 3);
    w.begin(), w.a.roll(true), w.a.steer(1, 0, 1), w.a.end();
    CHECK(w.pending() == 0x24);
    w.took(), w.frame(), w.be(0x25), w.begin(), w.a.roll(false), w.a.end();
    CHECK(w.pending() == 0x28);
    Game own;  // a roll of the game's own is left alone
    own.in(3), own.be(0x25), own.frame();
    CHECK(own.pending() == 0x60);
}

void acts() {
    Game g;  // a swing asked for while she walks is asked for until she takes it, and only then is her path dropped
    g.be(0x06), g.begin(), g.a.draw_path({{1, 0, 0}, {2, 0, 0}}), g.a.end();
    g.begin(), g.a.attack(), g.a.end();
    CHECK(g.pending() == 0x0E && g.points() == 2);
    g.set(kSm + 0x24, 0x60), g.frame();  // (lost)
    CHECK(g.pending() == 0x0E);
    g.took(), g.frame();
    CHECK(g.points() == 0);
    g.set(kSm + 0x24, 0x60), g.frame();
    CHECK(g.pending() == 0x60);  // one swing
    Game s;
    s.begin(), s.a.shield(true), s.a.end();
    CHECK(s.pending() == 0x1F);
    s.took(), s.set(kData + 0x50, 3), s.frame();
    CHECK(s.get(kData + 0x50) == 30);  // kept up
    s.begin(), s.a.shield(false), s.a.end();
    CHECK(s.get(kData + 0x50) == 1);
    Game c;
    c.set(kHer + 0xE8, 0xABCD00), c.begin(), c.a.call(), c.a.end();
    CHECK(c.pending() == 0x09 && c.follows() && c.get(kHer + 0xE8) == 0xABCD01);
    c.took(), c.begin(), c.a.stop(), c.a.end();  // stay
    CHECK(c.pending() == 0x02 && !c.follows());
    // (Drawn path's and Free move's, without the controller)
    Game d;
    d.set(kHer + 0xE8, 0xABCD00);
    CHECK(!z::PhantomAdapter::order_call(d.mem(), true) && d.pending() == 0x09 && d.follows());
    d.took();
    CHECK(z::PhantomAdapter::order_call(d.mem(), false));
    CHECK(z::PhantomAdapter::can_stay(d.mem()));
    z::PhantomAdapter::order_stay(d.mem());
    CHECK(d.pending() == 0x02 && !d.follows() && !z::PhantomAdapter::can_stay(d.mem()));
    Game e;  // she follows him already, or nothing can reach her
    e.writes = 0;
    CHECK(z::PhantomAdapter::order_call(e.mem(), true) && e.writes == 0);
    CHECK(z::PhantomAdapter::can_stay(e.mem()));
    e.be(0x56);  // (the last battle)
    CHECK(!z::PhantomAdapter::can_stay(e.mem()));
    e.be(0x14), e.writes = 0;
    CHECK(!z::PhantomAdapter::can_stay(e.mem()));
    CHECK(z::PhantomAdapter::order_call(e.mem(), true));
    z::PhantomAdapter::order_stay(e.mem());
    CHECK(e.writes == 0);
    Game b;  // stunned: nothing reaches her
    b.be(0x14), b.writes = 0, b.begin(), b.a.attack(), b.a.call(), b.a.end();
    CHECK(b.writes == 0);
}

void big_key() {  // the Tower's: she lifts it, and then its closed door is what she is sent to
    Game g;
    const uint32_t key = actor(g, 1, fcc('K', 'E', 'Y', 'T'), 3, 0, 3), door = 0x02130000;
    g.pos(door + 4, -4, 0, 0), g.set(door + 0x1C, 1), g.set(door + 0x3C, door + 0x300), g.set(door + 0x310, fcc('D', 'R', 'T', 'K'));
    g.set(kOT, door), g.set(kOM + 4, kOT + 4);
    std::vector<PhantomTarget> t;
    g.begin(), g.a.targets(g.a.context(), t);
    CHECK(t.size() == 1 && t[0].kind == K::Key && t[0].id == g.get(key + 0x8C));
    actor(g, 3, fcc('N', 'Z', 'M', 'I'), -1, 0, 0x43);
    g.set(key + 0x58, 0x103), t.clear(), g.a.targets(g.a.context(), t);
    CHECK(t.size() == 1 && t[0].kind == K::Enemy);  // (a hand has it)
    g.pos(key + 4, 0.1f, 1.3f, 0), t.clear(), g.a.targets(g.a.context(), t);
    CHECK(t.size() == 1 && t[0].kind == K::Lock && std::fabs(t[0].pos.x + 4) < 0.01f);
    g.set(door + 0x14, 5u << 16), t.clear(), g.a.targets(g.a.context(), t);
    CHECK(t.empty());
}

void uses() {
    Game g;
    const uint32_t eye = actor(g, 1, fcc('P', 'H', 'E', 'Y'), 5, 0, 3);
    g.set(eye + 0xB8, 0x10);
    actor(g, 4, fcc('P', 'H', 'E', 'Y'), 0, 1, 3);  // closed
    actor(g, 2, fcc('P', 'H', 'T', 'M'), 0, 5, 1);  // the one she is in: not shown
    actor(g, 3, fcc('N', 'Z', 'M', 'I'), -3, 0, 0x43);
    std::vector<PhantomTarget> t;
    g.begin(), g.a.targets(g.a.context(), t);
    CHECK(t.size() == 1 && t[0].kind == K::Enemy);  // (an eye is a Warp Phantom's)
    t.clear(), g.in(2), g.a.targets(g.a.context(), t);
    CHECK(t.size() == 2 && t[0].kind == K::Eye && t[0].id == g.get(eye + 0x8C));
    const uint32_t ex = g.get(eye + 4);
    g.pos(eye + 4, -90, 0, 0), t.clear(), g.a.targets(g.a.context(), t);
    CHECK(!t[0].projected && t[0].sx < -800 && std::fabs(t[0].sy - 96) < 5);  // too far to place: the way it lies
    g.set(eye + 4, ex), t.clear(), g.a.targets(g.a.context(), t);
    if (t.empty()) return;
    g.a.warp_to(t[0]), g.a.end();
    CHECK(g.points() == 2 && std::fabs(g.px(1) - 5) < 0.01f && g.refs() == 1 && g.get(kRefs) == t[0].id);
    CHECK(g.ref_points() == 1 && (g.get(kList + 0x24) & 0xFFFF) == 1);  // (at the last point)
    Game shut;  // closed between the order and her taking it: she stays
    const uint32_t e2 = actor(shut, 1, fcc('P', 'H', 'E', 'Y'), 5, 0, 3);
    shut.begin(), shut.a.warp_to(t[0]), shut.a.end(), shut.frame();
    CHECK(shut.points() == 0 && shut.refs() == 0);
    shut.set(e2 + 0xB8, 0x10), shut.begin(), shut.a.warp_to(t[0]), shut.a.end();
    CHECK(shut.points() == 2 && shut.refs() == 1);
    t[0].kind = K::Switch;
    Game w;  // walking when it is asked for: she stands first
    w.be(0x06), w.begin(), w.a.act_on(t[0]), w.a.end();
    CHECK(w.pending() == 0x02 && w.refs() == 0);
    w.took(), w.frame();
    CHECK(w.refs() == 1 && w.points() > 2);
    w.begin(), w.a.steer(0, 1, 1), w.a.end();  // steered away: a bare path, no target
    Game l;  // an order she never gets to is dropped
    l.be(0x0E), l.begin(), l.a.act_on(t[0]);
    for (int i = 0; i < z::PhantomAdapter::kPatience + 1; i++) l.frame();
    l.be(0x01), l.frame();
    CHECK(l.refs() == 0 && l.points() == 0);
}

// The game's own check of her path's targets, every frame (func_ov093_0216c030), when the first is gone: out of the list,
// and its point out of the list beside it, what lies behind moved up until the end is met. False: it never is.
bool target_gone(Game& g) {
    g.set(kList + 0xC, g.get(kList + 0xC) - 4);
    const uint32_t end = g.get(kList + 0x2C) - 2;
    g.set(kList + 0x2C, end);
    uint32_t at = kList + 0x24;
    for (int i = 0; at != end; at += 2)
        if (++i > 4) return false;  // (room for 4)
    return true;
}

void target_lists() {  // as many points as targets, whatever was there before
    PhantomTarget enemy;
    enemy.id = 0x00194003, enemy.kind = K::Enemy, enemy.pos = {3, 0, 0};
    Game g;
    g.begin(), g.a.act_on(enemy), g.a.end();
    CHECK(g.refs() == 1 && g.ref_points() == 1 && int(g.get(kList + 0x24) & 0xFFFF) == g.points() - 1);
    CHECK(target_gone(g) && g.refs() == 0 && g.ref_points() == 0);  // beaten on her way there
    enemy.pos = {0.1f, 0, 0};  // right beside her
    g.begin(), g.a.act_on(enemy), g.a.end();
    CHECK(g.refs() == 1 && g.ref_points() == 1 && target_gone(g));
    g.begin(), g.a.act_on(enemy), g.a.end();
    g.begin(), g.a.walk_path({{1, 0, 0}, {2, 0, 0}}), g.a.end();  // a bare path after it: neither
    CHECK(g.points() == 2 && g.refs() == 0 && g.ref_points() == 0);
}

void ground() {
    Game g;
    g.begin();
    Vec3 v;
    float sx, sy;
    CHECK(z::project(g.f.cam, 2, 0, -3, sx, sy) && g.a.ground_at(sx, sy, v));
    CHECK(std::fabs(v.x - 2) < 0.05f && std::fabs(v.z + 3) < 0.05f);
    g.f.cam.ok = false, g.begin();
    CHECK(!g.a.ground_at(128, 96, v));
}

void rides() {
    Game g;
    g.begin(), g.a.focus(true);
    CHECK(g.get(z::kLand + 0x104) == 0x30 && !g.follows());
    g.a.focus(false);
    CHECK(g.get(z::kLand + 0x104) == 0x10);
    g.ride(true), g.be(0x3C);  // aboard, the view stays Link's: with it on her the game would not let him jump
    g.a.focus(true);
    CHECK(g.get(z::kLand + 0x104) == 0x10);
    g.a.steer(1, 0, 1), g.a.end();
    CHECK(g.points() == 3);
    g.begin(), g.a.stop(), g.a.end();
    CHECK(g.points() == 0);  // (a path left there would carry them off)
    g.begin(), g.a.hop_off(1, 0), g.a.end();
    CHECK(g.seq.busy());
    g.begin(), g.a.steer(1, 0, 1), g.a.end();
    CHECK(g.points() == 0);  // she stands still for the jump
    int said = 0;
    for (int i = 0; i < 100; i++) g.frame(), said += g.a.toast() != nullptr;
    CHECK(said == 1);  // still aboard: told once
    Game j;
    j.ride(true), j.be(0x3C), j.begin(), j.a.hop_off(1, 0), j.a.end(), j.ride(false);
    for (int i = 0; i < 100; i++) {
        j.frame();
        CHECK(!j.a.toast());
    }
}

// The two together: Link's stick and hers, and what is left when she is given up.
void together() {
    Game g;
    PhantomControlController p;
    PhantomInput in;
    const auto step = [&](int n) {
        PhantomOutput o;
        while (n--) g.begin(), o = p.step(g.a, in, true), g.a.end();
        return o;
    };
    in.lx = 1;
    g.writes = 0;
    CHECK(!step(5).takes_stick && g.writes == 0);  // Link walks: nothing of hers is touched
    in.lx = 0, in.swap = true, step(3), in.swap = false;
    CHECK(step(1).state == PhantomState::ZeldaDirect && (g.get(z::kLand + 0x104) & 0x20));
    in.lx = 1, step(1);
    CHECK(g.points() == 3);
    g.f.room = 2;
    CHECK(step(1).state != PhantomState::ZeldaDirect && !(g.get(z::kLand + 0x104) & 0x20) && !z::steer().push);
}
}  // namespace

int main() {
    reads();
    kinds();
    byrne();
    herself();
    other_release();
    walks();
    acts();
    uses();
    target_lists();
    big_key();
    ground();
    rides();
    together();
    if (!failures) std::printf("phantom zelda: ok\n");
    return failures ? 1 : 0;
}
