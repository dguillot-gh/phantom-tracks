// Spirit Tracks's action prompt (frontend/src/st_prompt.cpp): the releases' talk-part vtables, the camera and its
// projection, the verbs of actors and map objects, and the chooser (reach, floor, the steered way, holding a target,
// the third frame, carrying, cutscenes), on a made-up memory.
#include <cmath>
#include <cstdio>
#include <map>

#include "st_prompt.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

namespace p = st::prompt;
using p::Verb;

namespace {
constexpr uint32_t fcc(char a, char b, char c, char d) {
    return uint32_t(uint8_t(a)) << 24 | uint32_t(uint8_t(b)) << 16 | uint32_t(uint8_t(c)) << 8 | uint32_t(uint8_t(d));
}
uint32_t q(float v) { return uint32_t(int32_t(std::lround(v * 4096.0f))); }

struct Mem {
    std::map<uint32_t, uint32_t> w;
    uint32_t operator()(uint32_t a) const {
        auto it = w.find(a & ~3u);
        return it == w.end() ? 0 : it->second;
    }
    void set(uint32_t a, uint32_t v) { w[a] = v; }
    void half(uint32_t a, uint16_t v) {
        uint32_t& x = w[a & ~3u];
        const int sh = 8 * (a & 2);
        x = (x & ~(0xFFFFu << sh)) | uint32_t(v) << sh;
    }
    void pos(uint32_t a, float x, float y, float z) { set(a, q(x)), set(a + 4, q(y)), set(a + 8, q(z)); }
    p::Peek peek() const {
        return [this](uint32_t a) { return (*this)(a); };
    }
};

// A camera 10 units off, `pitch` down from level and turned by `yaw` (radians). Straight down, as it is by itself, +x is
// screen right and +z screen down.
void top_down(Mem& m, float pitch = 1.5707963f, float yaw = 0) {
    const float ps = std::sin(pitch), pc = std::cos(pitch), ys = std::sin(yaw), yc = std::cos(yaw);
    const float c[12] = {yc, -ys * ps, ys * pc, 0, pc, ps, -ys, -yc * ps, yc * pc, 0, 0, -10};
    float pr[16] = {};
    pr[0] = 1, pr[5] = 1, pr[10] = 1, pr[11] = -1;
    for (int i = 0; i < 12; i++) m.set(p::kG3dGlb + 0x4C + 4 * i, q(c[i]));
    for (int i = 0; i < 16; i++) m.set(p::kG3dGlb + 0x08 + 4 * i, q(pr[i]));
}
void identity_camera(Mem& m) {
    for (int i = 0; i < 12; i++) m.set(p::kG3dGlb + 0x4C + 4 * i, q(i == 0 || i == 4 || i == 8 ? 1.0f : 0.0f));
}

constexpr uint32_t kM = 0x02100000, kL = 0x02100100, kP = 0x02100200;
constexpr uint32_t kAM = 0x02110000, kAT = 0x02110100, kOM = 0x02111000, kOT = 0x02111100;

// Link at the origin facing down the screen, and empty actor and map-object tables.
void link(Mem& m) {
    m.set(p::kPlayers, kM), m.set(kM + 0x40, kL), m.set(kL + 0x32C, kP);
    m.pos(kP, 0, 0, 0), m.half(kP + 0x30, 0);
    m.set(p::kActorManager, kAM), m.set(kAM, kAT), m.set(kAM + 4, kAT);
    m.set(p::kMapObjManager, kOM), m.set(kOM, kOT), m.set(kOM + 4, kOT);
}
uint32_t actor(Mem& m, int n, uint32_t id, float x, float y, float z, uint32_t flags = 3, uint32_t vtable = 0) {
    const uint32_t a = 0x02120000 + 0x400 * n, prof = a + 0x300;
    m.pos(a + 4, x, y, z), m.set(a + 0x58, flags), m.set(a + 0x90, prof), m.set(prof + 0x20, id), m.set(a + 0x12C, vtable);
    const uint32_t end = m(kAM + 4);
    m.set(end, a), m.set(kAM + 4, end + 4);
    return a;
}
uint32_t object(Mem& m, int n, uint32_t id, float x, float y, float z, int16_t state = 0, uint32_t base = 0) {
    const uint32_t o = 0x02130000 + 0x400 * n, prof = o + 0x300;
    m.pos(o + 4, x, y, z), m.half(o + 0x16, uint16_t(state)), m.half(o + 0x1C, 1), m.set(o + 0x3C, prof);
    m.set(prof + 0x10, id), m.set(prof + 0x14, base);
    const uint32_t end = m(kOM + 4);
    m.set(end, o), m.set(kOM + 4, end + 4);
    return o;
}
const p::Release kUsa = p::release_for("BKIE", 0);

p::Shown run(p::Chooser& ch, const Mem& m, int frames, float sx = 0, float sy = 0, bool acts = true) {
    p::Matrices cam;
    p::read_glb(m.peek(), cam);
    p::Shown s;
    for (int i = 0; i < frames; i++) s = ch.frame(m.peek(), kUsa, cam, sx, sy, acts);
    return s;
}
}  // namespace

int main() {
    // The person's talk-part vtable per release (zeldaret/st data_ov031_021131e4, one load each); others none.
    CHECK(p::release_for("BKIE", 0).person_vtable == 0x021131E4);
    CHECK(p::release_for("BKIP", 0).person_vtable == 0x02113204);
    CHECK(p::release_for("BKIP", 1).person_vtable == 0x02113344);
    CHECK(p::release_for("BKIE", 1).person_vtable == 0);
    CHECK(p::release_for("BKIJ", 0).person_vtable == 0);
    p::set_release("BKIP", 1);
    CHECK(p::release().person_vtable == 0x02113344);

    // The camera: the identity is not one; the top-down one puts Link mid-screen and +x right, +z down.
    {
        Mem m;
        p::Matrices cam;
        identity_camera(m);
        CHECK(!p::read_glb(m.peek(), cam));
        top_down(m);
        CHECK(p::read_glb(m.peek(), cam));
        float x, y;
        CHECK(p::project(cam, 0, 0, 0, x, y) && std::fabs(x - 128) < 0.5f && std::fabs(y - 96) < 0.5f);
        CHECK(p::project(cam, 1, 0, 1, x, y) && x > 128 && y > 96);
        CHECK(!p::project(cam, 0, 20, 0, x, y));  // (above the camera: behind it)
    }
    // The kept copy: used for kNoteFrames+1 ticks (one frame's tick comes before its get) after Link's control saw it, then not; a reset forgets it.
    {
        Mem m;
        p::Camera c;
        p::Matrices out;
        top_down(m);
        c.note(m.peek());
        identity_camera(m);
        for (int i = 0; i < p::Camera::kNoteFrames + 1; i++) {
            c.tick();
            CHECK(c.get(m.peek(), out));
        }
        c.tick();
        CHECK(!c.get(m.peek(), out));
        top_down(m);
        c.note(m.peek());
        c.reset();
        identity_camera(m);
        CHECK(!c.get(m.peek(), out));
        top_down(m);
        CHECK(c.get(m.peek(), out));  // (the real one, whatever was kept)
    }

    // One view over two screens, a camera for each half side by side with one eye: the lower half's, whichever was noted and
    // whichever was drawn last; also while the Whirlwind's drawing leaves no camera.
    for (const int step : {0, 1, -1}) {  // (where the lower one is: the noted one itself, after it, before it)
        constexpr uint32_t noted = 0x02264184, size = 0x5BC;
        for (const float other_eye : {0.0f, 3.0f}) {  // (another eye: no pair, the noted one stays)
            Mem m;
            p::Camera c;
            p::Matrices out;
            const auto view = [&](uint32_t at, float pitch, float ey, float ez) {
                top_down(m, pitch);
                m.set(at, 0x020B2494);
                for (uint32_t i = 0; i < 9; i++) m.set(at + 0x58 + 4 * i, m(p::kG3dGlb + 0x4C + 4 * i));
                const float s = std::sin(pitch), k = std::cos(pitch);
                m.set(at + 0x7C, q(0)), m.set(at + 0x80, q(-(ey * k - ez * s))), m.set(at + 0x84, q(-(ey * s + ez * k)));
            };
            view(noted + (step ? step : 1) * int(size), step ? 0.62f : 0.16f, 8.2f + other_eye, 16.7f);
            view(noted, step ? 0.16f : 0.62f, 8.2f, 16.7f);
            const float want = std::sin(other_eye == 0 || !step ? 0.62f : 0.16f);
            top_down(m, 0.16f);  // (the upper half drawn last)
            c.note(m.peek(), noted);
            if (other_eye == 0) CHECK(c.get(m.peek(), out) && std::fabs(out.c[5] - std::sin(0.62f)) < 0.01f);  // (the upper one is still the drawn one)
            identity_camera(m);
            if (other_eye == 0) CHECK(c.get(m.peek(), out) && std::fabs(out.c[5] - std::sin(0.62f)) < 0.01f);
            c.note(m.peek(), noted);
            CHECK(c.get(m.peek(), out) && std::fabs(out.c[5] - want) < 0.01f);
        }
    }

    // Actors' verbs.
    {
        Mem m;
        link(m);
        float head, tap;
        const uint32_t person = actor(m, 0, fcc('N', 'P', 'C', '0'), 0, 0, 1, 3, 0x021131E4);
        CHECK(p::actor_verb(m.peek(), person, kUsa, head, tap) == Verb::Speak);
        CHECK(p::actor_verb(m.peek(), person, p::release_for("BKIP", 0), head, tap) == Verb::None);
        CHECK(p::actor_verb(m.peek(), person, p::Release{}, head, tap) == Verb::None);
        CHECK(p::actor_verb(m.peek(), actor(m, 1, fcc('P', 'O', 'S', 'T'), 0, 0, 1), kUsa, head, tap) == Verb::Check);
        CHECK(p::actor_verb(m.peek(), actor(m, 2, fcc('K', 'O', 'K', 'O'), 0, 0, 1), kUsa, head, tap) == Verb::Lift);
        CHECK(p::actor_verb(m.peek(), actor(m, 3, fcc('P', 'S', 'B', 'K'), 0, 0, 1), kUsa, head, tap) == Verb::Grab);
        CHECK(p::actor_verb(m.peek(), actor(m, 4, fcc('K', 'O', 'K', 'O'), 0, 0, 1, 0x103), kUsa, head, tap) == Verb::None);
        CHECK(p::actor_verb(m.peek(), actor(m, 5, fcc('K', 'O', 'K', 'O'), 0, 0, 1, 1), kUsa, head, tap) == Verb::None);
    }
    // Map objects' verbs.
    {
        Mem m;
        link(m);
        float head, tap;
        CHECK(p::obj_verb(m.peek(), object(m, 0, fcc('K', 'N', 'B', 'N'), 0, 0, 1), head, tap) == Verb::Read);
        CHECK(p::obj_verb(m.peek(), object(m, 1, fcc('S', 'P', 'T', 'B'), 0, 0, 1), head, tap) == Verb::Stamp);
        CHECK(p::obj_verb(m.peek(), object(m, 2, fcc('S', 'T', 'N', 'E'), 0, 0, 1, 0), head, tap) == Verb::Lift);
        CHECK(p::obj_verb(m.peek(), object(m, 3, fcc('S', 'T', 'N', 'E'), 0, 0, 1, 1), head, tap) == Verb::None);
        CHECK(p::obj_verb(m.peek(), object(m, 4, fcc('T', 'R', 'E', 'S'), 0, 0, 1, 2), head, tap) == Verb::Open);
        CHECK(p::obj_verb(m.peek(), object(m, 5, fcc('T', 'R', 'E', 'S'), 0, 0, 1, 3), head, tap) == Verb::Open);
        CHECK(p::obj_verb(m.peek(), object(m, 6, fcc('T', 'R', 'E', 'S'), 0, 0, 1, 8), head, tap) == Verb::None);
        CHECK(p::obj_verb(m.peek(), object(m, 7, fcc('T', 'R', 'B', 'X'), 0, 0, 1, 2, fcc('T', 'R', 'E', 'S')), head,
                          tap) == Verb::Open);
        // (a rail map on its altar: there to take in state 3; being taken, and taken, not)
        CHECK(p::obj_verb(m.peek(), object(m, 10, fcc('G', 'E', 'L', 'G'), 0, 0, 1, 3), head, tap) == Verb::Grab);
        CHECK(std::fabs(tap - 0.5f) < 0.01f);
        CHECK(p::obj_verb(m.peek(), object(m, 11, fcc('G', 'E', 'L', 'G'), 0, 0, 1, 7), head, tap) == Verb::None);
        CHECK(p::obj_verb(m.peek(), object(m, 12, fcc('G', 'E', 'L', 'G'), 0, 0, 1, 8), head, tap) == Verb::None);
        // a two-ringed door's ring: free (0), held (1), open (5)
        CHECK(p::obj_verb(m.peek(), object(m, 13, fcc('D', 'R', 'T', 'W'), 0, 0, 1, 0), head, tap) == Verb::Grab);
        CHECK(tap == 0.7f);
        CHECK(p::obj_verb(m.peek(), object(m, 14, fcc('D', 'R', 'T', 'W'), 0, 0, 1, 1), head, tap) == Verb::None);
        CHECK(p::obj_verb(m.peek(), object(m, 15, fcc('D', 'R', 'T', 'W'), 0, 0, 1, 5), head, tap) == Verb::None);
        const uint32_t door = object(m, 8, fcc('D', 'O', 'P', 'A'), 0, 0, 1);
        CHECK(p::obj_verb(m.peek(), door, head, tap) == Verb::Check);
        m.set(door + 0x50, 1);
        CHECK(p::obj_verb(m.peek(), door, head, tap) == Verb::None);
        const uint32_t gone = object(m, 9, fcc('K', 'N', 'B', 'N'), 0, 0, 1);
        m.half(gone + 0x1C, 0);
        CHECK(p::obj_verb(m.peek(), gone, head, tap) == Verb::None);
    }

    // The chooser: a person in front shows on the third frame, above them.
    {
        Mem m;
        top_down(m), link(m);
        const uint32_t a = actor(m, 0, fcc('N', 'P', 'C', '0'), 0, 0, 2, 3, 0x021131E4);
        p::Chooser ch;
        CHECK(!run(ch, m, 1).on);
        CHECK(!run(ch, m, 1).on);
        const p::Shown s = run(ch, m, 1);
        CHECK(s.on && s.verb == Verb::Speak && s.ref == a);
        CHECK(std::fabs(s.x - 128) < 1 && s.y > 96);
        ch.reset();
        CHECK(!run(ch, m, 1).on);
    }
    // Out of reach, on another floor, or behind Link: nothing.
    {
        Mem m;
        top_down(m), link(m);
        actor(m, 0, fcc('N', 'P', 'C', '0'), 0, 0, 3.5f, 3, 0x021131E4);
        actor(m, 1, fcc('N', 'P', 'C', '0'), 0, 2.5f, 1, 3, 0x021131E4);
        actor(m, 2, fcc('N', 'P', 'C', '0'), 0, 0, -2, 3, 0x021131E4);
        p::Chooser ch;
        CHECK(!run(ch, m, 5).on);
    }
    // A rail map: from the top of its altar's stairs, standing or walking at it, with Zelda beside him; not once taken.
    {
        Mem m;
        top_down(m), link(m);
        const uint32_t map = object(m, 0, fcc('G', 'E', 'L', 'G'), 0, 0, 2, 3);
        actor(m, 0, fcc('Z', 'L', 'S', 'L'), 0.5f, 0, 0.5f);
        p::Chooser ch;
        p::Shown s = run(ch, m, 3);
        CHECK(s.on && s.ref == map && s.verb == Verb::Grab);
        s = run(ch, m, 3, 0, 1);
        CHECK(s.on && s.ref == map);
        const p::ActTarget t = p::choose(m.peek(), kUsa, 0, 0, 0, 0, 0, true).target;
        CHECK(t.on && t.object && t.ref == map);
        CHECK(p::choose(m.peek(), kUsa, 0, 0, 0, 3.1415927f, 0, true).target.ref != map);  // (his back to it)
        m.half(map + 0x16, 8);
        CHECK(p::choose(m.peek(), kUsa, 0, 0, 0, 0, 0, true).target.ref != map);
    }
    // The stick picks the way: right, then left.
    {
        Mem m;
        top_down(m), link(m);
        const uint32_t r = object(m, 0, fcc('K', 'N', 'B', 'N'), 2, 0, 0);
        const uint32_t l = object(m, 1, fcc('K', 'N', 'B', 'N'), -2, 0, 0);
        p::Chooser ch;
        p::Shown s = run(ch, m, 3, 1, 0);
        CHECK(s.on && s.ref == r && s.verb == Verb::Read);
        s = run(ch, m, 1, -1, 0);
        CHECK(!s.on);  // (a new target waits its three frames)
        s = run(ch, m, 2, -1, 0);
        CHECK(s.on && s.ref == l);
    }
    // ... as it moves Link, whatever the camera: turned with it, and not foreshortened by its tilt.
    for (const float pitch : {0.7f, 1.2f})
        for (const float yaw : {0.0f, 0.6f, -2.0f})
            for (int way = 0; way < 8; way++) {
                Mem m;
                top_down(m, pitch, yaw), link(m);
                const float a = float(way) * 0.7853982f;
                uint32_t sign[3];
                for (int i = 0; i < 3; i++) {
                    const float at = a + yaw + float(i - 1) * 0.3f;
                    sign[i] = object(m, i, fcc('K', 'N', 'B', 'N'), 2 * std::sin(at), 0, 2 * std::cos(at));
                }
                p::Chooser ch;
                CHECK(run(ch, m, 3, std::sin(a), std::cos(a)).ref == sign[1]);
            }
    // A target is held against a slightly nearer one, not a much nearer one.
    {
        Mem m;
        top_down(m), link(m);
        const uint32_t far = object(m, 0, fcc('K', 'N', 'B', 'N'), 0, 0, 2);
        p::Chooser ch;
        CHECK(run(ch, m, 3).ref == far);
        const uint32_t mid = object(m, 1, fcc('K', 'N', 'B', 'N'), 0.3f, 0, 1.8f);
        CHECK(run(ch, m, 3).ref == far);
        m.set(mid + 4, q(0.1f)), m.set(mid + 12, q(1.1f));
        CHECK(run(ch, m, 3).ref == mid);
    }
    // Zelda at Link's side comes after others.
    {
        Mem m;
        top_down(m), link(m);
        actor(m, 0, fcc('Z', 'L', 'S', 'L'), 0, 0, 1);
        const uint32_t person = actor(m, 1, fcc('N', 'P', 'C', '0'), 0, 0, 3, 3, 0x021131E4);
        p::Chooser ch;
        CHECK(run(ch, m, 3).ref == person);
    }
    // Carrying: "Throw" above Link at once; a cutscene: nothing.
    {
        Mem m;
        top_down(m), link(m);
        object(m, 0, fcc('K', 'N', 'B', 'N'), 0, 0, 1);
        actor(m, 0, fcc('T', 'S', 'U', 'B'), 0, 1.2f, 0, 0x103);
        p::Chooser ch;
        p::Shown s = run(ch, m, 1);
        CHECK(s.on && s.verb == Verb::Throw && std::fabs(s.x - 128) < 1 && s.y < 96 + 0.1f);
        m.set(kAT, 0), m.set(kAM + 4, kAT);  // (set down)
        m.set(kM + 0x3C, 0x02140000);        // (a cutscene's records)
        CHECK(!run(ch, m, 5).on);
    }
    // The Boss Key by its closed door: "Place" above the door, from any side in reach, farther when he faces it. Not at
    // another door, an open one, one out of reach or a floor away, nor for a pot.
    for (const uint32_t what : {fcc('K', 'E', 'Y', 'B'), fcc('T', 'S', 'U', 'B')}) {
        const uint32_t own = fcc('D', 'R', 'B', 'K'), other = fcc('D', 'R', 'T', 'K');
        const bool key = what != fcc('T', 'S', 'U', 'B');
        const auto by = [&](uint32_t door, float x, float y, float z, int state) {
            Mem m;
            top_down(m), link(m);
            object(m, 0, door, x, y, z, state);
            const uint32_t held = actor(m, 0, what, 0, 1.2f, 0, 0x103);
            p::Chooser ch;
            const p::Shown s = run(ch, m, 1);
            p::Place at;
            const bool place = p::place_by(m.peek(), held, 0, at);
            CHECK(s.on && s.verb == (place ? Verb::Place : Verb::Throw));
            CHECK(!place || (at.x == x && std::fabs(at.y - y) < 0.001f && at.z == z));
            return place;
        };
        CHECK(by(own, 0, 0, 1.5f, 0) == key && by(own, 3, 0, 0, 0) == key && by(own, -2, 0, -2, 0) == key);
        CHECK(by(own, 0, 0.6f, 4.5f, 0) == key);
        CHECK(!by(other, 0, 0, 1.5f, 0) && !by(own, 0, 0, 1.5f, 5) && !by(own, 0, 0, 1.5f, 1));
        CHECK(!by(own, 0, 0, 5.5f, 0) && !by(own, 0, 0, -4, 0) && !by(own, 0, 1, 1.5f, 0));
    }
    // No player at all: nothing, and no crash.
    {
        Mem m;
        top_down(m);
        p::Chooser ch;
        CHECK(!run(ch, m, 3).on);
    }

    // A acts on the prompt's list: a ground rock (a map object) in front is a target, at its tap height; the
    // nearer of two wins; behind Link, or past the verb's reach, is nothing.
    {
        Mem m;
        link(m);
        const uint32_t rock = object(m, 0, fcc('S', 'T', 'N', 'E'), 0, 0, 1.5f, 0);
        const p::ActTarget t = p::choose(m.peek(), kUsa, 0, 0, 0, 0).target;
        CHECK(t.on && t.object && t.ref == rock && t.verb == Verb::Lift);
        CHECK(std::fabs(t.tap_h - 0.4f) < 0.01f);
        CHECK(!p::choose(m.peek(), kUsa, 0, 0, 0, 3.14159f).target.on);  // (facing away)
        const uint32_t far = object(m, 1, fcc('S', 'T', 'N', 'E'), 0, 0, 2.5f, 0);  // (past Lift's reach of 2)
        CHECK(p::choose(m.peek(), kUsa, 0, 0, 0, 0).target.ref == rock);
        m.set(far + 12, q(1.2f));  // (nearer now: it wins)
        CHECK(p::choose(m.peek(), kUsa, 0, 0, 0, 0).target.ref == far);
    }
    // A person (an actor) is a target too; an actor the verb tables do not cover is not (the pad's own aim
    // still handles those).
    {
        Mem m;
        link(m);
        const uint32_t person = actor(m, 0, fcc('N', 'P', 'C', '0'), 0, 0, 2, 3, 0x021131E4);
        const p::ActTarget t = p::choose(m.peek(), kUsa, 0, 0, 0, 0).target;
        CHECK(t.on && !t.object && t.ref == person && t.verb == Verb::Speak);
        Mem m2;
        link(m2);
        actor(m2, 0, fcc('E', 'N', 'E', 'M'), 0, 0, 1);
        CHECK(!p::choose(m2.peek(), kUsa, 0, 0, 0, 0).target.on);
    }
    // Zelda's spirit beside him only when nothing else is there; nothing on another floor.
    {
        Mem m;
        link(m);
        const uint32_t zelda = actor(m, 0, fcc('Z', 'L', 'S', 'L'), 0.3f, 0, 0.8f);
        CHECK(p::choose(m.peek(), kUsa, 0, 0, 0, 0).target.ref == zelda);
        const uint32_t rock = object(m, 0, fcc('S', 'T', 'N', 'E'), 0, 0, 1.8f, 0);
        CHECK(p::choose(m.peek(), kUsa, 0, 0, 0, 0).target.ref == rock);
        m.set(rock + 8, q(2.5f));
        CHECK(p::choose(m.peek(), kUsa, 0, 0, 0, 0).target.ref == zelda);
    }
    // An enemy he faces keeps A from a pot off to his side, and the prompt then shows nothing. (`who` at `ed` units, `ea`
    // degrees to the one side; the pot at `pd`, `pa` to the other.) Returns whether the enemy has A.
    {
        const auto at = [](Mem& m, uint32_t where, float d, float deg, float y = 0) {
            m.pos(where, d * std::sin(deg * 0.0174533f), y, d * std::cos(deg * 0.0174533f));
        };
        const auto someone = [at](Mem& m, int n, uint32_t id, float d, float deg, float y = 0, float size = 0.4f) {
            const uint32_t a = actor(m, n, id, 0, 0, 0);
            at(m, a + 4, d, -deg, y), m.set(a + 0x30, a + 0x380), m.set(a + 0x38C, q(size));
            if (id == fcc('E', 'N', 'E', 'M')) m.set(a + 0x58, 0x43);  // (an enemy's mark)
            return a;
        };
        const uint32_t enem = fcc('E', 'N', 'E', 'M');
        const auto fought = [](const Mem& m, uint32_t enemy, uint32_t pot) {
            p::Chooser ch;
            const p::Choice c = p::choose(m.peek(), kUsa, 0, 0, 0, 0);
            const p::Shown s = run(ch, m, 3);
            CHECK(c.target.on != (c.enemy != 0) && (c.enemy == 0 || c.enemy == enemy) && (!c.target.on || c.target.ref == pot));
            CHECK(s.on == c.target.on && s.ref == c.target.ref);  // (the prompt is the press's)
            ch.reset();
            // (a touch still lifts it: without Button actions the label stays)
            CHECK(run(ch, m, 3, 0, 0, false).ref == pot);
            ch.reset();
            return c.enemy != 0;
        };
        for (const bool as_actor : {false, true}) {
            const auto scene = [&](float ed, float ea, float pd, float pa, float ey = 0, float size = 0.4f) {
                Mem m;
                top_down(m), link(m);
                const uint32_t pot = as_actor ? actor(m, 0, fcc('N', 'T', 'U', 'B'), 0, 0, 0)
                                              : object(m, 0, fcc('T', 'S', 'U', 'B'), 0, 0, 0);
                at(m, pot + 4, pd, pa);
                return fought(m, ed > 0 ? someone(m, 1, enem, ed, ea, ey, size) : 0, pot);
            };
            // The four places measured in play (at the first two the pot took A).
            CHECK(scene(2.3f, 5, 1.2f, 67) && scene(2.3f, 13, 0.9f, 57));
            CHECK(scene(1.7f, 0, 1.5f, 67) && scene(1.4f, 0, 0.85f, 82));
            CHECK(scene(1.0f, 0, 1.7f, 0));   // (the pot past the enemy)
            CHECK(!scene(2.3f, 0, 1.0f, 15));  // (he faces both: the nearer)
            // The rule's ends: half a step of his eight ways, and 3.5 units to its edge. Past them, the nearer.
            CHECK(scene(2.3f, 0, 0.9f, 23.5f) && !scene(2.3f, 0, 0.9f, 21.5f));
            CHECK(scene(3.85f, 0, 1.0f, 60) && !scene(3.95f, 0, 1.0f, 60) && scene(3.95f, 0, 1.0f, 60, 0, 0.6f));
            CHECK(!scene(2.3f, 5, 1.2f, 67, 2.5f));     // (on another floor)
            CHECK(!scene(2.3f, 5, 1.2f, 67, 0, 0.0f));  // (nothing there to strike)
            CHECK(!scene(0.001f, 0, 1.2f, 67));         // (where he stands himself)
            for (const float a : {0.0f, 41.0f, 44.0f, 59.0f, 67.0f}) CHECK(!scene(0, 0, 1.2f, a));  // (no enemy)
        }
        // What lies about or flies is no enemy, nor is one he has hold of.
        for (const char* id : {"RUPE", "HERT", "SPAR", "SPBM", "SPDR", "SPTR", "NITF", "BOMB", "BLST", "AROW", "ITBM", "ITTD",
                               "ITWP", "EVIC", "NAVI", "KEYN", "KEYB", "KEYT", "SZKU", "RLST", "ENEM"}) {
            Mem m;
            top_down(m), link(m);
            const uint32_t pot = object(m, 0, fcc('T', 'S', 'U', 'B'), 0, 0, 0);
            at(m, pot + 4, 1.2f, 25);
            const uint32_t it = someone(m, 1, fcc(id[0], id[1], id[2], id[3]), 0.9f, 0);
            const bool enemy = id[0] == 'E' && id[1] == 'N';
            CHECK(fought(m, it, pot) == enemy);
            m.set(it + 0x58, 0x103);
            CHECK(!fought(m, it, pot));
        }
        // Each target against the enemy by itself: a pot at his side, the better of two but for the enemy, does not
        // cost him the one in front.
        {
            Mem m;
            top_down(m), link(m);
            const uint32_t front = object(m, 0, fcc('T', 'S', 'U', 'B'), 0, 0, 0), side = object(m, 1, fcc('T', 'S', 'U', 'B'), 0, 0, 0);
            at(m, front + 4, 1.25f, 10), at(m, side + 4, 0.65f, 60);
            CHECK(p::choose(m.peek(), kUsa, 0, 0, 0, 0).target.ref == side);
            const uint32_t enemy = someone(m, 1, enem, 3.0f, 0);
            const p::Choice c = p::choose(m.peek(), kUsa, 0, 0, 0, 0);
            CHECK(c.target.ref == front && c.enemy == 0);
            at(m, front + 4, 0.65f, 60), at(m, side + 4, 1.25f, 10);  // (the other way round in the table)
            CHECK(p::choose(m.peek(), kUsa, 0, 0, 0, 0).target.ref == side);
            at(m, side + 4, 1.25f, 60);  // (both lose: the enemy)
            CHECK(p::choose(m.peek(), kUsa, 0, 0, 0, 0).enemy == enemy);
        }
        // Not one across the room, however little the target has for it: Zelda at his side, a person at the edge of reach.
        {
            Mem m;
            top_down(m), link(m);
            const uint32_t zelda = actor(m, 0, fcc('Z', 'L', 'S', 'L'), 0, 0, 0), enemy = someone(m, 1, enem, 6.2f, 0);
            at(m, zelda + 4, 0.85f, 80);
            CHECK(p::choose(m.peek(), kUsa, 0, 0, 0, 0).target.ref == zelda);
            at(m, zelda + 4, 1.0f, 15), at(m, enemy + 4, 2.0f, 0);  // (one in reach comes before her, as others do)
            CHECK(p::choose(m.peek(), kUsa, 0, 0, 0, 0).enemy == enemy);
            const uint32_t nearer = someone(m, 3, enem, 1.6f, 0);  // (of two enemies, the nearer)
            CHECK(p::choose(m.peek(), kUsa, 0, 0, 0, 0).enemy == nearer);
            at(m, nearer + 4, 2.4f, 0);
            CHECK(p::choose(m.peek(), kUsa, 0, 0, 0, 0).enemy == enemy);
            m.set(nearer + 0x58, 0);
            const uint32_t person = actor(m, 2, fcc('N', 'P', 'C', '0'), 0, 0, 0, 3, 0x021131E4);
            at(m, person + 4, 3.1f, 75), at(m, zelda + 4, 9, 0), at(m, enemy + 4, 6.0f, 0);
            CHECK(p::choose(m.peek(), kUsa, 0, 0, 0, 0).target.ref == person);
        }
        // An enemy swaying about either end of the rule: the label is there or not, and does not flicker.
        for (const bool angle : {true, false}) {
            Mem m;
            top_down(m), link(m);
            const uint32_t pot = object(m, 0, fcc('T', 'S', 'U', 'B'), 0, 0, 0), enemy = someone(m, 1, enem, 2.3f, 0);
            at(m, pot + 4, 1.0f, angle ? 23.5f : 60.0f);
            p::Chooser ch;
            int changes = 0;
            bool was = false;
            for (int i = 0; i < 120; i++) {
                const float sway = std::sin(float(i) * 0.314f);
                at(m, enemy + 4, angle ? 2.3f : 3.9f + 0.05f * sway, angle ? 2 * sway : 0.0f);
                if (const bool on = run(ch, m, 1).on; on != was) was = on, changes++;
            }
            CHECK(changes <= 2 && was);
            at(m, enemy + 4, 1.5f, -8), at(m, pot + 4, 1.0f, 60);  // (well past it: the enemy)
            CHECK(!run(ch, m, 1).on);
        }
    }
    // The nearer of a person and a pot, and the prompt with it; and a person the list has weighed is no enemy.
    {
        Mem m;
        top_down(m), link(m);
        const uint32_t person = actor(m, 0, fcc('N', 'P', 'C', '0'), 0, 0, 2, 3, 0x021131E4);
        m.set(person + 0x30, person + 0x380), m.set(person + 0x38C, q(0.4f));
        const uint32_t pot = object(m, 0, fcc('T', 'S', 'U', 'B'), 0.2f, 0, 1.2f, 0);
        p::Chooser ch;
        CHECK(p::choose(m.peek(), kUsa, 0, 0, 0, 0).target.ref == pot && run(ch, m, 3).ref == pot);
        m.pos(person + 4, 0.2f, 0, 2.29f), m.pos(pot + 4, -0.755f, 0, 0.49f);  // (faced, the pot aside)
        CHECK(p::choose(m.peek(), kUsa, 0, 0, 0, 0).target.ref == pot && run(ch, m, 3).ref == pot);
        m.pos(person + 4, 0, 0, 0.8f);
        CHECK(p::choose(m.peek(), kUsa, 0, 0, 0, 0).target.ref == person && run(ch, m, 5).ref == person);
    }
    // The target the prompt holds is the press's too, between two as good as each other; a reset lets go of it.
    {
        Mem m;
        top_down(m), link(m);
        const uint32_t a = object(m, 0, fcc('K', 'N', 'B', 'N'), 0.3f, 0, 1.8f);
        p::Chooser ch;
        CHECK(run(ch, m, 3).ref == a && p::held_target() == a);
        const uint32_t b = object(m, 1, fcc('K', 'N', 'B', 'N'), 0, 0, 1.7f);
        CHECK(run(ch, m, 3).ref == a);
        CHECK(p::choose(m.peek(), kUsa, 0, 0, 0, 0, p::held_target()).target.ref == a);
        ch.reset();
        CHECK(p::held_target() == 0 && p::choose(m.peek(), kUsa, 0, 0, 0, 0, p::held_target()).target.ref == b);
    }
    // Carrying: A throws, it does not act on a target - even with a rock in front.
    {
        Mem m;
        link(m);
        object(m, 0, fcc('S', 'T', 'N', 'E'), 0, 0, 1.5f, 0);
        actor(m, 0, fcc('T', 'S', 'U', 'B'), 0, 1.2f, 0, 0x103);
        CHECK(!p::choose(m.peek(), kUsa, 0, 0, 0, 0).target.on);
    }

    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    else std::printf("test_st_prompt: all passed\n");
    return failures ? 1 : 0;
}
