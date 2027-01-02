// Phantom Zelda's controls (frontend/src/st_zelda.cpp) on a made-up memory: the release gate, her path record and its
// search, the stick's way through the camera, the walk step's hooks, the icons, and the controls (Free move's hand
// over and walk, the call, Drawn path's pen, the line to a Warp eye, the Grab / Hit / Talk targets, hopping off her
// shield).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>

#include "st_zelda.hpp"
#include "st_zelda_hints.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

namespace z = st::zelda;
using z::fcc;

namespace {
uint32_t q(float v) { return uint32_t(int32_t(std::lround(v * 4096.0f))); }
float fq(uint32_t v) { return float(int32_t(v)) / 4096.0f; }

struct Ram {
    std::map<uint32_t, uint32_t> w;
    uint32_t get(uint32_t a) const {
        auto it = w.find(a & ~3u);
        return it == w.end() ? 0 : it->second;
    }
    void set(uint32_t a, uint32_t v) { w[a & ~3u] = v; }
    void pos(uint32_t a, float x, float y, float z) { set(a, q(x)), set(a + 4, q(y)), set(a + 8, q(z)); }
    z::Mem mem() {
        return {[this](uint32_t a) { return get(a); }, [this](uint32_t a, uint32_t v) { set(a, v); }};
    }
};

constexpr uint32_t kHer = 0x02150000, kPath = kHer + 0x1000;
constexpr uint32_t kM = 0x02100000, kL = 0x02100100, kLinkPos = 0x02100200;
constexpr uint32_t kAM = 0x02110000, kAT = 0x02110100, kOM = 0x02111000, kOT = 0x02111100;

void path_record(Ram& r, uint32_t p) {
    r.set(p + 0x10, z::kLand);
    r.set(p + 0x888, 100), r.set(p + 0xAF0, 100);
    r.set(p + 0x880, p + 0x3D0), r.set(p + 0x884, p + 0x3D0);
    r.set(p + 0xAE8, p + 0x890), r.set(p + 0xAEC, p + 0x890);
}
// Zelda at the origin with her path record; Link 4 units to the right; empty tables; a camera looking straight down.
void world(Ram& r) {
    r.set(z::kLand + 0x328, kHer);
    r.pos(kHer, 0, 0, 0);
    path_record(r, kPath);
    r.set(z::kPlayers, kM), r.set(kM + 0x40, kL), r.set(kL + 0x32C, kLinkPos);
    r.pos(kLinkPos, 4, 0, 0);
    r.set(z::kActors, kAM), r.set(kAM, kAT), r.set(kAM + 4, kAT);
    r.set(z::kMapObjs, kOM), r.set(kOM, kOT), r.set(kOM + 4, kOT);
    const float c[12] = {1, 0, 0, 0, 0, 1, 0, -1, 0, 0, 0, -10};
    float pr[16] = {};
    pr[0] = 1, pr[5] = 1, pr[10] = 1, pr[11] = -1;
    for (int i = 0; i < 12; i++) r.set(z::kG3dGlb + 0x4C + 4 * uint32_t(i), q(c[i]));
    for (int i = 0; i < 16; i++) r.set(z::kG3dGlb + 0x08 + 4 * uint32_t(i), q(pr[i]));
}
uint32_t actor(Ram& r, int n, uint32_t id, float x, float y, float zz, uint32_t flags) {
    const uint32_t a = 0x02120000 + 0x400 * uint32_t(n), prof = a + 0x300;
    r.pos(a + 4, x, y, zz), r.set(a + 0x58, flags), r.set(a + 0x90, prof), r.set(prof + 0x20, id);
    const uint32_t end = r.get(kAM + 4);
    r.set(end, a), r.set(kAM + 4, end + 4);
    return a;
}

// A map object (its +0x3C -> +0x10 the ID; +0x16 its state; +0x1C bit 0 on).
uint32_t mapobj(Ram& r, int n, uint32_t id, float x, float y, float zz, int state, bool on = true) {
    const uint32_t a = 0x02130000 + 0x200 * uint32_t(n), prof = a + 0x180;
    r.pos(a + 4, x, y, zz), r.set(a + 0x3C, prof), r.set(prof + 0x10, id);
    r.set(a + 0x14, uint32_t(uint16_t(state)) << 16), r.set(a + 0x1C, on ? 1u : 0u);
    const uint32_t end = r.get(kOM + 4);
    r.set(end, a), r.set(kOM + 4, end + 4);
    return a;
}
// The targets' words, in order ("Hit Talk").
std::string words(Ram& r, uint32_t kind) {
    z::Target tg[z::kMaxTargets];
    const char* verb = nullptr;
    const int n = z::line_targets(r.mem(), kind, tg, &verb);
    std::string w;
    for (int i = 0; i < n; i++) w += (i ? " " : "") + std::string(tg[i].verb ? tg[i].verb : "?");
    if (n && (!verb || std::string(verb) != tg[0].verb)) w += " (verb!)";
    if (!n && verb) w += "(verb!)";
    return w;
}

ntr::ObjRect obj(float x, float y, int w, int h, int shape, int size, int palette) {
    ntr::ObjRect o;
    o.x0 = x, o.y0 = y, o.x1 = x + float(w), o.y1 = y + float(h), o.palette = palette;
    o.a0 = uint16_t(shape << 14), o.a1 = uint16_t(size << 14);
    return o;
}
// The view icon (a face in a ring; the view on her when the face takes the ring's palette) and "Call" above it.
z::Icons icons(bool on_her, bool call) {
    std::vector<ntr::ObjRect> objs = {obj(12, 152, 32, 32, 0, 2, on_her ? 3 : 5), obj(8, 148, 16, 16, 0, 1, 3)};
    if (call) objs.push_back(obj(10, 120, 32, 16, 1, 2, 6));
    return z::find_icons(objs);
}

z::In field(Ram& r, bool on_her = false, bool call = false) {
    z::In in;
    in.on = true;
    in.icons = icons(on_her, call);
    z::read_camera(r.mem(), in.cam);
    return in;
}

// The first touched frame of the queue (stepping it to there); false if none.
bool first_touch(ntr::TouchSeq& seq, int& x, int& y) {
    while (seq.busy())
        if (seq.step(x, y)) return true;
    return false;
}
}  // namespace

int main() {
    z::steer() = {};
    CHECK(z::usable("BKIE", 0));
    {  // LT as her key: only a pull begun while it is free, until it is let go
        z::TriggerKey k;
        CHECK(!k.step(0.4f, true) && k.step(0.6f, true) && k.step(0.4f, false) && !k.step(0.2f, true));
        CHECK(!k.step(1.0f, false) && !k.step(1.0f, true) && !k.step(0.0f, true) && k.step(1.0f, true));
    }
    CHECK(!z::usable("BKIP", 0) && !z::usable("BKIP", 1) && !z::usable("BKIE", 1));

    // The path record's shape, field by field; the search window around her actor.
    {
        Ram r;
        world(r);
        const z::Mem m = r.mem();
        CHECK(z::path_ok(m, kPath));
        const uint32_t fields[] = {0x10, 0x888, 0xAF0, 0x880, 0xAE8};
        for (uint32_t f : fields) {
            const uint32_t keep = r.get(kPath + f);
            r.set(kPath + f, keep + 4);
            CHECK(!z::path_ok(m, kPath));
            r.set(kPath + f, keep);
        }
        CHECK(z::find_path(m, 0) == kPath);
        Ram r2;
        world(r2);
        r2.w.erase(kPath + 0x10);
        path_record(r2, kHer - 0x2000);
        CHECK(z::find_path(r2.mem(), 0) == kHer - 0x2000);
        Ram r3;
        world(r3);
        r3.w.erase(kPath + 0x10);
        path_record(r3, kHer + 0x5FFC);
        CHECK(z::find_path(r3.mem(), 0) == kHer + 0x5FFC);
        Ram r4;
        world(r4);
        r4.w.erase(kPath + 0x10);
        path_record(r4, kHer + 0x6000);
        CHECK(z::find_path(r4.mem(), 0) == 0);
    }

    // The stick's way on the ground: with the top-down camera, right is +x and down the screen +z.
    {
        Ram r;
        world(r);
        z::Camera cam;
        CHECK(z::read_camera(r.mem(), cam));
        float dx, dz;
        z::stick_dir(cam, 1, 0, dx, dz);
        CHECK(std::fabs(dx - 1) < 1e-3f && std::fabs(dz) < 1e-3f);
        z::stick_dir(cam, 0, 1, dx, dz);
        CHECK(std::fabs(dx) < 1e-3f && std::fabs(dz - 1) < 1e-3f);
        z::stick_dir(z::Camera{}, 0, -1, dx, dz);  // (no camera: the screen's own way)
        CHECK(std::fabs(dx) < 1e-3f && std::fabs(dz + 1) < 1e-3f);
        float sx, sy;
        CHECK(z::project(cam, 0, 0, 0, sx, sy) && std::fabs(sx - 128) < 0.5f && std::fabs(sy - 96) < 0.5f);
    }

    // The walk step: Free move pushed keeps her point ahead (index n-2 at most), a light tilt halves her pace, a
    // Wrecker leads further; let go, her own spot is the last point; another's step, or the controls off: nothing.
    {
        Ram r;
        world(r);
        const z::Mem m = r.mem();
        z::set_points(m, kPath, 3);
        r.set(kPath + 0xAF8, 2);
        z::Steer s;
        s.on = true, s.mode = true, s.push = true, s.dx = 1, s.dz = 0, s.tilt = 1.0f;
        uint32_t r3 = 0x1000;
        z::step_pre(m, s, kPath, kHer, r3);
        CHECK((r.get(kPath + 0xAF8) & 0xFFFF) == 1 && r3 == 0x1000);
        const uint32_t p1 = kPath + 0x3D0 + 12;
        CHECK(std::fabs(fq(r.get(p1)) - 2.0f) < 1e-3f && std::fabs(fq(r.get(p1 + 8))) < 1e-3f);
        s.tilt = 0.4f, s.kind = fcc('P', 'M', 'T', 'D');
        z::step_pre(m, s, kPath, kHer, r3);
        CHECK(r3 == 0x800 && std::fabs(fq(r.get(p1)) - 6.0f) < 1e-3f);
        s.push = false;
        r3 = 0x1000;
        r.pos(kHer, 1.5f, 0, 0.5f);
        z::step_pre(m, s, kPath, kHer, r3);
        const uint32_t p2 = kPath + 0x3D0 + 24;
        CHECK((r.get(kPath + 0xAF8) & 0xFFFF) == 2 && std::fabs(fq(r.get(p2)) - 1.5f) < 1e-3f &&
              std::fabs(fq(r.get(p2 + 8)) - 0.5f) < 1e-3f);
        const auto before = r.w;
        z::step_pre(m, s, kPath, kHer + 0x40, r3);  // (not her)
        s.on = false;
        z::step_pre(m, s, kPath, kHer, r3);  // (the controls off: Europe)
        CHECK(r.w == before);
        // Handed back (halt): she stops where she is at her next step.
        s.on = true, s.mode = false, s.halt = 3, s.push = true;
        z::step_pre(m, s, kPath, kHer, r3);
        CHECK(!s.push && s.halt == 0);
        // While a path is drawn: she waits (index 0, no pace), and her facing comes back after the step.
        z::Steer d;
        d.on = true, d.drawing = true;
        r.set(kPath + 0xAF8, 5);
        r.set(kHer + 0x24, 0x1234);
        r3 = 0x1000;
        const z::StepHold h = z::step_pre(m, d, kPath, kHer, r3);
        CHECK(h.hold && r3 == 0 && (r.get(kPath + 0xAF8) & 0xFFFF) == 0);
        r.set(kHer + 0x24, 0x7777);
        z::step_post(m, h);
        CHECK((r.get(kHer + 0x24) & 0xFFFF) == 0x1234);
        // The DS's path line: left out only while the stick is hers.
        CHECK(z::skip_path_line(s) == false);
        s.mode = true;
        CHECK(z::skip_path_line(s));
        s.on = false;
        CHECK(!z::skip_path_line(s));
    }

    // The icons: a face in a ring (the view on her when the face takes the ring's palette); Call above; a message box
    // with no face is not one.
    {
        const z::Icons a = icons(false, true);
        CHECK(a.view && !a.on_her && a.call);
        CHECK(std::fabs(a.view_box.cx() - 26) < 0.5f && std::fabs(a.call_box.cy() - 128) < 0.5f);
        CHECK(icons(true, false).on_her && !icons(true, false).call);
        CHECK(!z::find_icons({obj(0, 150, 64, 32, 1, 3, 2)}).view);
        // A message's box lies over them; a floor's name at the top and the game's small labels do not.
        CHECK(z::covers_icons({16, 128, 240, 188}) && !z::covers_icons({40, 24, 216, 48}) && !z::covers_icons({8, 160, 90, 176}));
        // Sliding in from the left edge they are known by their pictures.
        ntr::ObjRect s = obj(-16, 156, 32, 32, 0, 2, 12);
        s.a2 = 0xC133;
        CHECK(z::icon_sprite(s));
        s.a2 = 0xC199;
        CHECK(!z::icon_sprite(s));
        s.a2 = 0xC133, s.x0 = 100, s.x1 = 132;
        CHECK(!z::icon_sprite(s));
        // The swirl at her feet, its shadow and her path's marks are on the floor; the hearts, her icons and a panel that
        // waits beside the screen are not.
        ntr::ObjRect w = obj(134, 100, 16, 16, 0, 1, 6);
        w.priority = 2, w.a2 = 0x6999;
        CHECK(z::floor_sprite(w));
        for (const uint16_t a2 : {0xA995, 0xA999, 0xA99D, 0x7950, 0x7954, 0xC9A1, 0xC9A2}) {
            w.a2 = a2;
            CHECK(z::floor_sprite(w));
        }
        w.a2 = 0x0837;
        CHECK(!z::floor_sprite(w) && !z::floor_sprite(s));
        w.a2 = 0x6100, w.priority = 0;
        CHECK(!z::floor_sprite(w));
    }

    // Free move: a press hands the stick to her (the view turned to her); pushed, a short path starts her walk and
    // Link stands; a press hands it back.
    {
        Ram r;
        world(r);
        z::steer() = {}, z::steer().on = true;
        z::Controller c;
        ntr::TouchSeq seq;
        z::In in = field(r);
        in.free_move = true;
        in.key = true;
        for (int i = 0; i < 3; i++) c.frame(r.mem(), in, seq);
        CHECK(!z::steer().mode);
        in.key = false;
        z::Out o = c.frame(r.mem(), in, seq);
        CHECK(z::steer().mode && o.link_stands && o.steering == 1);
        CHECK(!o.aboard && z::items_wait(o));  // (Link stands elsewhere)
        int x = 0, y = 0;
        CHECK(first_touch(seq, x, y) && x == 26 && y == 166);  // (the view icon tapped)
        in = field(r, true);
        in.free_move = true;
        in.sx = 1;
        o = c.frame(r.mem(), in, seq);
        CHECK(z::steer().push && std::fabs(z::steer().dx - 1) < 1e-3f && o.link_stands);
        CHECK(z::points(r.mem(), kPath) == 3);
        in.sx = 0, in.key = true;
        c.frame(r.mem(), in, seq);
        in.key = false;
        o = c.frame(r.mem(), in, seq);
        CHECK(!z::steer().mode && z::steer().halt == z::Controller::kHalt && o.steering == 0);
    }
    // Call and stay, in Drawn path and Free move: by their own buttons, once a press; the key with them is no tap, and alone
    // it never calls.
    for (const bool free_move : {false, true}) {
        Ram r;
        world(r);
        z::steer() = {}, z::steer().on = true;
        z::Controller c;
        ntr::TouchSeq seq;
        z::In in = field(r, false, true);
        in.free_move = free_move, in.key = true;
        for (int i = 0; i < 3 * z::Controller::kHold; i++) c.frame(r.mem(), in, seq);
        int x = 0, y = 0;
        CHECK(!seq.busy());
        in.call = true;
        CHECK(!c.frame(r.mem(), in, seq).stay);
        CHECK(first_touch(seq, x, y) && x == 26 && y == 128);
        seq.cancel();
        c.frame(r.mem(), in, seq);
        CHECK(!seq.busy());  // (held: once)
        in.call = false, in.key = false;
        c.frame(r.mem(), in, seq);
        CHECK(!seq.busy() && !z::steer().mode);
        in.key = true, in.call = true;  // (a short press with the D-pad: no swap, no view)
        c.frame(r.mem(), in, seq);
        seq.cancel();
        in.key = in.call = false;
        c.frame(r.mem(), in, seq);
        CHECK(!seq.busy() && !z::steer().mode);
        in.stay = true;  // (Shift + G: no key)
        CHECK(c.frame(r.mem(), in, seq).stay && !seq.busy());
        CHECK(!c.frame(r.mem(), in, seq).stay);
        in.stay = false;
        in.icons = icons(false, false), in.call = true;  // (at his side: no "Call" to tap, she is told)
        CHECK(c.frame(r.mem(), in, seq).call);
        CHECK(!c.frame(r.mem(), in, seq).call);
        in.call = false, in.icons = icons(false, true);
        c.frame(r.mem(), in, seq);
        CHECK(!seq.busy());
        in.on = false, in.call = true;  // (pressed in a message: not taken up after it)
        c.frame(r.mem(), in, seq);
        in.on = true;
        c.frame(r.mem(), in, seq);
        CHECK(!seq.busy());
    }
    // ...with the view on her: it comes back to Link, then the call.
    {
        Ram r;
        world(r);
        z::steer() = {}, z::steer().on = true;
        z::Controller c;
        ntr::TouchSeq seq;
        z::In in = field(r, true);
        in.call = true;
        c.frame(r.mem(), in, seq);
        int x = 0, y = 0;
        CHECK(first_touch(seq, x, y) && x == 26 && y == 166);
        seq.cancel();
        in.icons = {}, in.call = false;  // (no icons while the camera is on its way: the call is kept)
        for (int i = 0; i < z::Controller::kCool + 10; i++) CHECK(!c.frame(r.mem(), in, seq).call && !seq.busy());
        in.icons = icons(false, true);
        for (int i = 0; i <= z::Controller::kCool && !seq.busy(); i++) c.frame(r.mem(), in, seq);
        CHECK(first_touch(seq, x, y) && x == 26 && y == 128);
    }
    // ...and with the key still held after it while her icons are gone for a moment: letting go is no tap.
    for (const bool free_move : {false, true}) {
        Ram r;
        world(r);
        z::steer() = {}, z::steer().on = true;
        z::Controller c;
        ntr::TouchSeq seq;
        z::In in = field(r, false, true);
        in.free_move = free_move, in.key = in.call = true;
        c.frame(r.mem(), in, seq);
        seq.cancel();
        in.call = false, in.icons = {};
        for (int i = 0; i < 5; i++) c.frame(r.mem(), in, seq);
        in.icons = icons(false, true);
        for (int i = 0; i < 5; i++) c.frame(r.mem(), in, seq);
        in.key = false;
        for (int i = 0; i < 3; i++) c.frame(r.mem(), in, seq);
        CHECK(!seq.busy() && !z::steer().mode);
    }
    // ...and not while the stick is hers, nor while her path is drawn.
    for (const bool free_move : {false, true}) {
        Ram r;
        world(r);
        z::steer() = {}, z::steer().on = true;
        z::Controller c;
        ntr::TouchSeq seq;
        z::In in = field(r, free_move, !free_move);
        in.free_move = free_move, in.key = true;
        if (free_move) c.frame(r.mem(), in, seq), in.key = false, c.frame(r.mem(), in, seq);
        else in.sx = 1, c.frame(r.mem(), in, seq);
        seq.cancel();
        in.call = true;
        c.frame(r.mem(), in, seq);
        in.call = false, in.stay = true;
        CHECK(!c.frame(r.mem(), in, seq).stay && !seq.busy());
        CHECK(free_move ? z::steer().mode : z::steer().drawing);
    }
    // Where the D-pad cannot call (it is the key): the key held while "Call" shows does (no hand over).
    {
        Ram r;
        world(r);
        z::steer() = {}, z::steer().on = true;
        z::Controller c;
        ntr::TouchSeq seq;
        z::In in = field(r, false, true);
        in.free_move = true, in.key = in.hold_calls = true;
        for (int i = 0; i < z::Controller::kHold; i++) c.frame(r.mem(), in, seq);
        int x = 0, y = 0;
        CHECK(first_touch(seq, x, y) && x == 26 && y == 128);
        in.key = false;
        c.frame(r.mem(), in, seq);
        CHECK(!z::steer().mode);
    }
    // Free move: a Warp Phantom's eye in view gets its word, and A draws the line to it (29 frames, from her swirl).
    {
        Ram r;
        world(r);
        actor(r, 0, fcc('P', 'M', 'T', 'C'), 9, 0, 9, 1);  // (the Phantom she is in: alive, not shown)
        actor(r, 1, fcc('P', 'H', 'E', 'Y'), 2, 0, 1, 3);
        z::steer() = {}, z::steer().on = true, z::steer().mode = true;
        z::Controller c;
        ntr::TouchSeq seq;
        z::In in = field(r, true);
        in.free_move = true;
        z::Out o = c.frame(r.mem(), in, seq);
        CHECK(o.marker && o.verb && std::string(o.verb) == "Warp" && o.mx > 128 && o.my < 106);
        CHECK(!seq.busy());
        in.action = true;
        o = c.frame(r.mem(), in, seq);
        CHECK(seq.frames_left() == 29 && z::steer().warp == z::Controller::kWarp);
        int x = 0, y = 0;
        CHECK(first_touch(seq, x, y) && x == 128 && y == 98);
    }
    // Her line's other targets (ST-PC-Recomp v0.9.2 / v0.9.5). Crystal switches: "Hit" in a Phantom with a sword, not
    // once struck (+0x16 1), nor in a Wrecker, which has none; the line ends on the switch's base (0.3 up).
    {
        const uint32_t PHTM = fcc('P', 'H', 'T', 'M'), PMTB = fcc('P', 'M', 'T', 'B'), PMTD = fcc('P', 'M', 'T', 'D');
        Ram r;
        world(r);
        mapobj(r, 0, fcc('S', 'W', 'H', 'T'), 2, 0, 1, 0);
        mapobj(r, 1, fcc('S', 'W', 'H', 'T'), -2, 0, 1, 1);  // (struck)
        mapobj(r, 2, fcc('S', 'W', 'H', 'T'), 0, 0, 3, 0, false);  // (off)
        CHECK(words(r, PHTM) == "Hit" && words(r, PMTB) == "Hit" && words(r, fcc('P', 'M', 'T', 'C')) == "Hit");
        CHECK(words(r, PMTD) == "");
        z::Target tg[z::kMaxTargets];
        const char* verb = nullptr;
        CHECK(z::line_targets(r.mem(), PHTM, tg, &verb) == 1 && std::fabs(tg[0].x - 2) < 1e-3f &&
              std::fabs(tg[0].y - 0.3f) < 1e-3f && std::fabs(tg[0].z - 1) < 1e-3f);
        // Her kind unknown (after a stair or a save state's load, no actor for her Phantom): her actor's +0x80 says
        // she is in one, and "Hit" still shows; out of any Phantom, nothing.
        CHECK(words(r, 0) == "");
        r.set(kHer + 0x80, 1);
        CHECK(z::in_phantom(r.mem()) && words(r, 0) == "Hit");
    }
    // As herself (Hyrule Castle): in no Phantom, and her line has nothing to end on. Her pen goes past the picture with the
    // view after it, and up and down with the floor, as a Phantom's does.
    for (const bool self : {true, false}) {
        Ram r;
        world(r);
        mapobj(r, 0, fcc('S', 'W', 'H', 'T'), 2, 0, 1, 0);
        mapobj(r, 1, fcc('D', 'R', 'T', 'W'), 2, 0, 3, 0);
        r.set(kHer + 0x80, 1), r.set(kHer + 0x78, self ? 0x1666 : 0x1800), r.set(kHer + 0x7C, self ? 0xC00 : 0x1000);
        CHECK(z::herself(r.mem()) == self && z::in_phantom(r.mem()) == !self);
        CHECK(words(r, 0) == (self ? "" : "Grab Hit"));
        z::Steer& s = z::steer();
        s = {}, s.on = true;
        z::Controller c;
        ntr::TouchSeq seq;
        z::In in = field(r, false);
        in.key = true, in.sx = 1;
        const auto x = [&](int i) { return fq(r.get(kPath + 0x3D0 + 12 * uint32_t(i))); };
        const auto y = [&](int i) { return fq(r.get(kPath + 0x3D0 + 12 * uint32_t(i) + 4)); };
        const auto run = [&](int frames, bool inside) {
            for (int i = 0; i < frames; i++) {
                c.frame(r.mem(), in, seq), z::settle(s);
                CHECK(s.floor.ask);
                s.floor.got = true, s.floor.inside = inside, s.floor.at = s.floor.x > 4 ? 1.0f : 0.0f;  // (a step up)
                in.cam.m.c[9] = -s.view_x, in.cam.m.c[10] = s.view_z;  // (the camera moved)
            }
        };
        run(200, true);
        int n = z::points(r.mem(), kPath);
        CHECK(s.drawing && x(n - 1) > 20.0f);
        CHECK(s.view_x > 14 && std::fabs(s.view_z) < 0.1f);
        CHECK(std::fabs(y(4)) < 1e-3f && std::fabs(y(n - 1) - 1.0f) < 1e-3f);
        for (int i = 1; i < n; i++) CHECK(std::fabs(y(i) - y(i - 1)) < 0.6f);
        run(60, false);  // (the room's end stops the pen)
        const int end = z::points(r.mem(), kPath);
        CHECK(x(end - 1) < x(n - 1) + 1.0f);
        n = end;
        in.key = false, in.sx = 0;
        c.frame(r.mem(), in, seq), z::settle(s);
        int tx = 0, ty = 0;
        CHECK(first_touch(seq, tx, ty));  // (the view goes to her, as she walks out of the picture)
        for (int i = 0; i < 90; i++) c.frame(r.mem(), in, seq), z::settle(s);  // let go: she walks it, and the view goes back
        CHECK(!s.drawing && z::points(r.mem(), kPath) == n && s.view_x == 0 && s.view_z == 0);
    }
    // A Phantom's path ended on a switch far past the picture: once she stands, the points drawn are hers again, with the switch
    // (its +0x38) in the path's list of things at the last of them. A new press (1), stay (2) or call (3) before that: nothing is left of it.
    for (const int again : {0, 1, 2, 3}) {
        constexpr uint32_t kHerStates = 0x02140000, kThings = 0x02141000;
        Ram r;
        world(r);
        r.set(kHer + 0x80, 1), r.set(0x027E0D8C, kHerStates), r.set(kHerStates + 4, kHerStates + 0x100), r.set(kHerStates + 0x120, 6);
        r.set(z::kLand + 0xE4, kThings), r.set(kThings + 8, kThings + 0x80), r.set(kThings + 0xC, kThings + 0x80);
        r.set(kThings + 0x2C, kThings + 0x24);
        r.set(mapobj(r, 0, fcc('S', 'W', 'H', 'T'), 20, 0, 0, 0) + 0x38, 0x1234);
        z::Steer& s = z::steer();
        s = {}, s.on = true;
        z::Controller c;
        ntr::TouchSeq seq;
        z::In in = field(r, false);
        in.key = true, in.sx = 1;
        bool on = false;
        for (int i = 0; i < 250 && !on; i++) {
            on = c.frame(r.mem(), in, seq).marker, z::settle(s);
            s.floor.got = s.floor.inside = true, s.floor.at = 0;
            in.cam.m.c[9] = -s.view_x, in.cam.m.c[10] = s.view_z;
        }
        const int n = z::points(r.mem(), kPath);
        CHECK(on && n > 25);
        in.key = false, in.sx = 0;
        c.frame(r.mem(), in, seq);
        CHECK(z::points(r.mem(), kPath) == 0 && r.get(kThings + 0xC) == kThings + 0x80);
        if (again > 1) (again == 2 ? in.stay : in.call) = true, c.frame(r.mem(), in, seq), in.stay = in.call = false;
        if (again == 1) in.key = true, in.sx = 1, seq = {}, c.frame(r.mem(), in, seq), in.key = false, in.sx = 0;
        r.set(kHerStates + 0x120, 2), c.frame(r.mem(), in, seq), c.frame(r.mem(), in, seq);
        CHECK((z::points(r.mem(), kPath) == n) == !again && (r.get(kThings + 0x80) == 0x1234) == !again);
        if (!again) CHECK(r.get(kThings + 0xC) == kThings + 0x84 && r.get(kThings + 0x2C) == kThings + 0x26 && int(r.get(kThings + 0x24) & 0xFFFF) == n - 1);
    }
    // A path ends at 99 points, and so does her pen.
    {
        Ram r;
        world(r);
        r.set(kHer + 0x80, 1), r.set(kHer + 0x78, 0x1666), r.set(kHer + 0x7C, 0xC00);
        z::steer() = {}, z::steer().on = true;
        z::Controller c;
        ntr::TouchSeq seq;
        z::In in = field(r, false);
        in.key = true, in.sx = 1;
        for (int i = 0; i < 900; i++) {
            c.frame(r.mem(), in, seq), z::settle(z::steer()), z::steer().floor.got = true;
            in.cam.m.c[9] = -z::steer().view_x;
        }
        CHECK(z::points(r.mem(), kPath) == 99 && z::steer().floor.x < 60);  // (at full speed 0.6 from point to point)
    }
    // Far from Link she is asleep (+0x80 0: in no Phantom, it seems) till the view he had gets to her: her pen goes past the
    // picture all the same. With the room's end close by it is stopped there while the view is still on its way, and goes along it.
    for (const float wall : {-60.0f, -2.0f}) {
        Ram r;
        world(r);
        r.pos(kLinkPos, 40, 0, 0);
        z::Steer& s = z::steer();
        s = {}, s.on = true;
        z::Controller c;
        ntr::TouchSeq seq;
        z::In in = field(r, false);
        in.cam.m.c[9] = -40, in.key = true, in.sx = -1;
        for (int i = 0; i < 240; i++) {
            if (i == 6) r.set(kHer + 0x80, 1), in.icons = icons(true, false);
            if (wall > -10 && i == 120) in.sx = 0, in.sy = 1;
            c.frame(r.mem(), in, seq), z::settle(s);
            if (s.floor.ask) s.floor.ask = false, s.floor.got = true, s.floor.inside = s.floor.x > wall, s.floor.at = 0;
            in.cam.m.c[9] = -(40.0f * std::max(0.0f, 1.0f - float(i) / 20.0f) + s.view_x);
        }
        const int n = z::points(r.mem(), kPath);
        const float x = fq(r.get(kPath + 0x3D0 + 12 * uint32_t(n - 1))), zz = fq(r.get(kPath + 0x3D0 + 12 * uint32_t(n - 1) + 8));
        if (wall < -10) CHECK(x < -24 && std::fabs(zz) < 0.1f);
        else CHECK(x > wall - 0.2f && zz > 8);
    }
    // The other Phantoms: "Talk" over each one shown (1.0 up), not the one she is in (alive, not shown); in any Phantom
    // but a Wrecker. A switch and a Phantom in one room: each keeps its own word.
    {
        const uint32_t PHTM = fcc('P', 'H', 'T', 'M');
        Ram r;
        world(r);
        actor(r, 0, PHTM, 9, 0, 9, 1);  // (the Phantom she is in)
        actor(r, 1, fcc('P', 'M', 'T', 'D'), -3, 0, 2, 3);
        actor(r, 2, fcc('P', 'H', 'E', 'Y'), 3, 0, 2, 3);  // (a Warp eye: no Talk, and no Warp outside a Warp Phantom)
        CHECK(words(r, PHTM) == "Talk");
        CHECK(words(r, fcc('P', 'M', 'T', 'D')) == "");
        z::Target tg[z::kMaxTargets];
        const char* verb = nullptr;
        CHECK(z::line_targets(r.mem(), PHTM, tg, &verb) == 1 && std::fabs(tg[0].x + 3) < 1e-3f &&
              std::fabs(tg[0].y - 1.0f) < 1e-3f);
        mapobj(r, 0, fcc('S', 'W', 'H', 'T'), 2, 0, 1, 0);
        CHECK(words(r, PHTM) == "Hit Talk");
        CHECK(words(r, fcc('P', 'M', 'T', 'C')) == "Warp Hit Talk");
    }
    // The Tower's big key: "Lift" on it, "Place" on its closed door once she carries it.
    {
        const uint32_t PHTM = fcc('P', 'H', 'T', 'M'), KEYT = fcc('K', 'E', 'Y', 'T'), DRTK = fcc('D', 'R', 'T', 'K');
        for (const bool held : {false, true})
            for (const int state : {0, 5}) {
                Ram r;
                world(r);
                float hx, hy, hz;
                CHECK(z::her_world(r.mem(), hx, hy, hz));
                actor(r, 1, KEYT, held ? hx : -3, held ? hy + 1.3f : 0, held ? hz : 2, held ? 0x103 : 3);
                mapobj(r, 0, DRTK, 2, 0, 1, state);
                CHECK(words(r, PHTM) == (!held ? "Lift" : state == 0 ? "Place" : ""));
            }
    }
    // The Tower's two-ringed doors: "Grab" on a free ring (+0x16 0), only when there is no Warp eye or torch.
    {
        Ram r;
        world(r);
        mapobj(r, 0, fcc('D', 'R', 'T', 'W'), 2, 0, 1, 0);
        mapobj(r, 1, fcc('D', 'R', 'T', 'W'), -2, 0, 1, 1);  // (held)
        CHECK(words(r, fcc('P', 'M', 'T', 'D')) == "Grab");
        CHECK(words(r, fcc('P', 'M', 'T', 'B')) == "Grab");
        mapobj(r, 2, fcc('S', 'K', 'D', 'I'), 0, 0, 3, 0);  // (an unlit torch)
        CHECK(words(r, fcc('P', 'M', 'T', 'B')) == "Light");
    }
    // Free move: the target's own word shows over it. A crystal switch mid-view and another Phantom off to the side:
    // "Hit" over the switch, and A draws her line to it.
    {
        Ram r;
        world(r);
        actor(r, 0, fcc('P', 'H', 'T', 'M'), 9, 0, 9, 1);
        actor(r, 1, fcc('P', 'H', 'T', 'M'), -6, 0, -5, 3);
        mapobj(r, 0, fcc('S', 'W', 'H', 'T'), 2, 0, 1, 0);
        z::steer() = {}, z::steer().on = true, z::steer().mode = true;
        z::Controller c;
        ntr::TouchSeq seq;
        z::In in = field(r, true);
        in.free_move = true;
        z::Out o = c.frame(r.mem(), in, seq);
        CHECK(o.marker && o.verb && std::string(o.verb) == "Hit" && o.mx > 128);
        in.action = true;
        o = c.frame(r.mem(), in, seq);
        CHECK(seq.busy() && z::steer().warp == z::Controller::kWarp);
    }
    // Drawn path: nothing at all without the key; the key held with the stick lays her path (a point every half unit)
    // while she waits; let go, she walks it; a quick press turns the view to her.
    {
        Ram r;
        world(r);
        z::steer() = {}, z::steer().on = true;
        z::Controller c;
        ntr::TouchSeq seq;
        z::In in = field(r);
        in.sx = 1, in.action = true;
        z::Out o = c.frame(r.mem(), in, seq);
        CHECK(o.active && !o.link_stands && !seq.busy() && o.steering == 2);
        CHECK(!z::items_wait(o));
        in.action = false, in.key = true;
        for (int i = 0; i < 40; i++) o = c.frame(r.mem(), in, seq);
        const int n = z::points(r.mem(), kPath);
        CHECK(o.link_stands && o.steering == 3 && z::steer().drawing && n >= 3 && n < 99);
        CHECK(!o.aboard && z::items_wait(o));
        const uint32_t last = kPath + 0x3D0 + 12u * uint32_t(n - 1);
        CHECK(fq(r.get(last)) > 1.0f && std::fabs(fq(r.get(last + 8))) < 1e-3f);
        in.key = false, in.sx = 0;
        o = c.frame(r.mem(), in, seq);
        CHECK(!z::steer().drawing && z::points(r.mem(), kPath) == n && !seq.busy());
        in.key = true;
        c.frame(r.mem(), in, seq);
        in.key = false;
        c.frame(r.mem(), in, seq);
        int x = 0, y = 0;
        CHECK(first_touch(seq, x, y) && x == 26 && y == 166);
    }
    // A message over the field (Link holding up an item): no hint while its box is up, and afterwards the stick is still
    // hers (Free move), however long it was read and with the icons a moment late.
    {
        Ram r;
        world(r);
        z::steer() = {}, z::steer().on = true, z::steer().mode = true;
        z::Controller c;
        ntr::TouchSeq seq;
        z::In in = field(r, true);
        in.free_move = true, in.sx = 1;
        z::Out o = c.frame(r.mem(), in, seq);
        CHECK(o.active && o.steering == 1 && z::steer().push);
        z::In message = in;
        message.on = false, message.icons = {};
        for (int i = 0; i < 600; i++) o = c.frame(r.mem(), message, seq);
        CHECK(!o.active && !o.link_stands && !o.icons.view && !o.marker && z::steer().mode && !z::steer().push && !seq.busy());
        z::In late = in;
        late.icons = {};
        for (int i = 0; i < 20; i++) c.frame(r.mem(), late, seq);
        o = c.frame(r.mem(), in, seq);
        CHECK(o.active && o.steering == 1 && o.icons.view && o.link_stands && z::steer().mode && z::steer().push);
    }
    // ... and Drawn path: the points drawn before it stay, and a key let go under the message is no part of the next press.
    {
        Ram r;
        world(r);
        z::steer() = {}, z::steer().on = true;
        z::Controller c;
        ntr::TouchSeq seq;
        z::In in = field(r, true);
        in.key = true, in.sx = 1;
        for (int i = 0; i < 15; i++) c.frame(r.mem(), in, seq);
        CHECK(z::steer().drawing);
        const int n = z::points(r.mem(), kPath);
        CHECK(n > 1);
        z::In message = in;
        message.on = false, message.icons = {};
        CHECK(!c.frame(r.mem(), message, seq).active && !z::steer().drawing);
        message.key = false, message.sx = 0;
        for (int i = 0; i < 60; i++) c.frame(r.mem(), message, seq);
        CHECK(z::points(r.mem(), kPath) == n && !seq.busy());
        in = field(r);
        z::Out o = c.frame(r.mem(), in, seq);
        CHECK(o.active && o.steering == 2 && o.icons.view && !seq.busy());
        in.key = true;
        for (int i = 0; i < 10; i++) c.frame(r.mem(), in, seq);
        in.key = false;
        c.frame(r.mem(), in, seq);
        int x = 0, y = 0;
        CHECK(first_touch(seq, x, y) && x == 26 && y == 166);  // (a press: the view to her)
    }
    // Off the field, or with no Zelda: nothing.
    {
        Ram r;
        world(r);
        z::steer() = {}, z::steer().on = true;
        z::Controller c;
        ntr::TouchSeq seq;
        z::In in = field(r);
        in.on = false, in.key = true;
        CHECK(!c.frame(r.mem(), in, seq).active);
        r.set(z::kLand + 0x328, 0);
        in.on = true;
        CHECK(!c.frame(r.mem(), in, seq).active && !seq.busy());
    }
    // Aboard her shield (no icons): A with the stick pushed hops off that way, a double tap 56 pixels from Link.
    {
        Ram r;
        world(r);
        r.pos(kLinkPos, 0.2f, 1.6f, 0);
        z::steer() = {}, z::steer().on = true;
        z::Controller c;
        ntr::TouchSeq seq;
        z::In in;
        in.on = true;
        z::read_camera(r.mem(), in.cam);
        in.link_screen = true, in.link_x = 128, in.link_y = 96;
        in.sx = 1, in.action = true;
        z::Out o = c.frame(r.mem(), in, seq);
        CHECK(o.active && o.steering == 4 && o.link_stands);
        CHECK(o.aboard && !z::items_wait(o));  // (his items are his while he rides)
        int x = 0, y = 0;
        CHECK(first_touch(seq, x, y) && x == 184 && y == 96);
        CHECK(seq.busy());  // (the second tap of the two)
    }

    // The hints for call and stay: the names of the controls in use, and no order promised that the controls cannot give.
    {
        const auto is = [](const z::OrderHint& h, const char* key, const char* word) { return h.key == key && h.word == word; };
        z::HintControls c;
        c.g = c.shift = true, c.g_name = "G", c.shift_name = "Shift";
        CHECK(is(z::call_hint(c), "G", "call") && is(z::stay_hint(c), "Shift", "+ G: stay"));
        c.shift = false;  // (the Shift has another job)
        CHECK(is(z::call_hint(c), "G", "call") && is(z::stay_hint(c), "", ""));
        c.shift = true, c.g = false;
        CHECK(is(z::call_hint(c), "", "") && is(z::stay_hint(c), "", ""));
        c.pad = c.lt = c.down = c.up = true, c.key = "ZL";
        CHECK(is(z::call_hint(c), "ZL", "+ Down: call") && is(z::stay_hint(c), "ZL", "+ Up: stay"));
        c.down_icon = "<d>", c.up_icon = "<u>";
        CHECK(is(z::call_hint(c), "ZL", "+ <d>: call") && is(z::stay_hint(c), "ZL", "+ <u>: stay"));
        c.down = false;  // (D-pad Down remapped: held it calls, and Up is still hers)
        CHECK(is(z::call_hint(c), "ZL", "hold: call") && is(z::stay_hint(c), "ZL", "+ <u>: stay"));
        c.down = true, c.up = false;
        CHECK(is(z::call_hint(c), "ZL", "+ <d>: call") && is(z::stay_hint(c), "", ""));
        c.up = true, c.lt = false, c.key = "Up";  // (no stick, or LT a DS button: D-pad Up is the key)
        CHECK(is(z::call_hint(c), "Up", "hold: call") && is(z::stay_hint(c), "", ""));
        ntr::set_ui_spanish(true);
        c.lt = true, c.key = "LT", c.down_icon = c.up_icon = "";
        CHECK(is(z::call_hint(c), "LT", "+ Abajo: llamar") && is(z::stay_hint(c), "LT", "+ Arriba: quedarse"));
        c.pad = false, c.g = true;
        CHECK(is(z::call_hint(c), "G", "llamar") && is(z::stay_hint(c), "Shift", "+ G: quedarse"));
        ntr::set_ui_spanish(false);
    }
    // ...when stay's shows: Link has the stick and the view, she would stay, and "Call" is not there.
    {
        z::Out o;
        o.active = true, o.steering = 2;
        CHECK(z::stay_hint_shows(o, false, true));
        CHECK(!z::stay_hint_shows(o, true, true) && !z::stay_hint_shows(o, false, false));
        for (const int s : {-1, 0, 1, 2, 3, 4}) {
            o.steering = s;
            CHECK(z::stay_hint_shows(o, false, true) == (s == 0 || s == 2));
        }
        o.steering = 0, o.viewed = true;
        CHECK(!z::stay_hint_shows(o, false, true));
        o.viewed = false, o.aboard = true;
        CHECK(!z::stay_hint_shows(o, false, true));
        o.aboard = o.active = false;
        CHECK(!z::stay_hint_shows(o, false, true));
    }

    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    else std::printf("test_st_zelda: all passed\n");
    return failures ? 1 : 0;
}
