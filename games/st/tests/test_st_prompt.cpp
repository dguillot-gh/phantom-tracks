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

// A camera looking straight down from 10 units up: +x is screen right, +z screen down.
void top_down(Mem& m) {
    const float c[12] = {1, 0, 0, 0, 0, 1, 0, -1, 0, 0, 0, -10};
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

p::Shown run(p::Chooser& ch, const Mem& m, int frames, float sx = 0, float sy = 0) {
    p::Matrices cam;
    p::read_glb(m.peek(), cam);
    p::Shown s;
    for (int i = 0; i < frames; i++) s = ch.frame(m.peek(), kUsa, cam, sx, sy);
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
        const p::ActTarget t = p::act_target(m.peek(), kUsa, 0, 0, 0, 0);
        CHECK(t.on && t.object && t.ref == rock && t.verb == Verb::Lift);
        CHECK(std::fabs(t.tap_h - 0.4f) < 0.01f);
        CHECK(!p::act_target(m.peek(), kUsa, 0, 0, 0, 3.14159f).on);  // (facing away)
        const uint32_t far = object(m, 1, fcc('S', 'T', 'N', 'E'), 0, 0, 2.5f, 0);  // (past Lift's reach of 2)
        CHECK(p::act_target(m.peek(), kUsa, 0, 0, 0, 0).ref == rock);
        m.set(far + 12, q(1.2f));  // (nearer now: it wins)
        CHECK(p::act_target(m.peek(), kUsa, 0, 0, 0, 0).ref == far);
    }
    // A person (an actor) is a target too; an actor the verb tables do not cover is not (the pad's own aim
    // still handles those).
    {
        Mem m;
        link(m);
        const uint32_t person = actor(m, 0, fcc('N', 'P', 'C', '0'), 0, 0, 2, 3, 0x021131E4);
        const p::ActTarget t = p::act_target(m.peek(), kUsa, 0, 0, 0, 0);
        CHECK(t.on && !t.object && t.ref == person && t.verb == Verb::Speak);
        Mem m2;
        link(m2);
        actor(m2, 0, fcc('E', 'N', 'E', 'M'), 0, 0, 1);
        CHECK(!p::act_target(m2.peek(), kUsa, 0, 0, 0, 0).on);
    }
    // Zelda's spirit beside him only when nothing else is there; nothing on another floor.
    {
        Mem m;
        link(m);
        const uint32_t zelda = actor(m, 0, fcc('Z', 'L', 'S', 'L'), 0.3f, 0, 0.8f);
        CHECK(p::act_target(m.peek(), kUsa, 0, 0, 0, 0).ref == zelda);
        const uint32_t rock = object(m, 0, fcc('S', 'T', 'N', 'E'), 0, 0, 1.8f, 0);
        CHECK(p::act_target(m.peek(), kUsa, 0, 0, 0, 0).ref == rock);
        m.set(rock + 8, q(2.5f));
        CHECK(p::act_target(m.peek(), kUsa, 0, 0, 0, 0).ref == zelda);
    }
    // An enemy (no verb) comes first when it is nearer or straighter ahead than the target; not past it; and an actor
    // with a verb never does, the list has weighed it.
    {
        Mem m;
        link(m);
        const uint32_t rock = object(m, 0, fcc('S', 'T', 'N', 'E'), 1.8f, 0, 0.6f, 0);
        const uint32_t enemy = actor(m, 0, fcc('E', 'N', 'E', 'M'), 0, 0, 1);
        const uint32_t person = actor(m, 1, fcc('N', 'P', 'C', '0'), 0, 0, 1, 3, 0x021131E4);
        p::ActTarget t;
        CHECK(p::actor_first(m.peek(), kUsa, t, enemy, 0, 0, 0, 0));  // (no target)
        t.on = true, t.object = true, t.ref = rock, t.score = 1.9f * (1.7f - 0.316f);
        CHECK(p::actor_first(m.peek(), kUsa, t, enemy, 0, 0, 0, 0));
        CHECK(!p::actor_first(m.peek(), kUsa, t, person, 0, 0, 0, 0));
        t.score = 1.7f * 0.7f;  // (the rock straight ahead, past the enemy)
        CHECK(p::actor_first(m.peek(), kUsa, t, enemy, 0, 0, 0, 0));
        t.score = 0.9f * 0.7f;  // (before it: lifted)
        CHECK(!p::actor_first(m.peek(), kUsa, t, enemy, 0, 0, 0, 0));
        t.score = 1.7f * 0.7f, m.set(enemy + 8, q(3));  // (the enemy a floor up)
        CHECK(!p::actor_first(m.peek(), kUsa, t, enemy, 0, 0, 0, 0));
    }
    // Carrying: A throws, it does not act on a target - even with a rock in front.
    {
        Mem m;
        link(m);
        object(m, 0, fcc('S', 'T', 'N', 'E'), 0, 0, 1.5f, 0);
        actor(m, 0, fcc('T', 'S', 'U', 'B'), 0, 1.2f, 0, 0x103);
        CHECK(!p::act_target(m.peek(), kUsa, 0, 0, 0, 0).on);
    }

    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    else std::printf("test_st_prompt: all passed\n");
    return failures ? 1 : 0;
}
