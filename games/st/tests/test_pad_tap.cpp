// A's tap in Spirit Tracks (frontend/src/st_pad.cpp, st_pad_a_tap): the hook itself, on fake memory, with the three
// game functions it calls stood in for. What the game relies on: every register as it was (the hook runs inside
// func_ov017_020be44c, on its stack), one touch per press, one field update long, and none at all later.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <unordered_map>
#include <utility>
#include <vector>

#include "ntr/recomp.h"
#include "st_outfit.hpp"
#include "st_hooks.hpp"
#include "st_prompt.hpp"
#include "st_stick.hpp"

extern "C" void st_pad_field(NtrCpu* c);
extern "C" int st_pad_a_tap(NtrCpu* c);
extern "C" int st_pad_action(NtrCpu* c);
extern "C" int st_pad_roll(NtrCpu* c);
extern "C" int st_pad_move(NtrCpu* c);

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

static int outfit_updates = 0;
void st::outfit::update(NtrCpu*) { outfit_updates++; }  // (st_outfit_hook.cpp's)

// The guest's memory: every page missing, so each access takes the runtime's slow path, here.
static std::unordered_map<uint32_t, uint8_t> memory;
static uint32_t rd(uint32_t a, int n) {
    uint32_t v = 0;
    for (int i = 0; i < n; i++)
        if (const auto f = memory.find(a + uint32_t(i)); f != memory.end()) v |= uint32_t(f->second) << (8 * i);
    return v;
}
static void wr(uint32_t a, uint32_t v, int n) {
    for (int i = 0; i < n; i++) memory[a + uint32_t(i)] = uint8_t(v >> (8 * i));
}
extern "C" {
uint32_t ntr_read32_slow(NtrCpu*, uint32_t a) { return rd(a, 4); }
uint32_t ntr_read16_slow(NtrCpu*, uint32_t a) { return rd(a, 2); }
uint32_t ntr_read8_slow(NtrCpu*, uint32_t a) { return rd(a, 1); }
void ntr_write32_slow(NtrCpu*, uint32_t a, uint32_t v) { wr(a, v, 4); }
void ntr_write16_slow(NtrCpu*, uint32_t a, uint32_t v) { wr(a, v, 2); }
void ntr_write8_slow(NtrCpu*, uint32_t a, uint32_t v) { wr(a, v, 1); }
}

static st::Addresses addrs;
const st::Addresses& st::addresses() { return addrs; }

constexpr uint32_t kTouch = 0x02300000, kLink = 0x02301000, kCamera = 0x02302000, kStack = 0x02303000;
constexpr uint32_t kActorAt = 0x02310000, kObjectAt = 0x02311000;
constexpr int kLinkX = 128, kLinkY = 96, kPixels = 16;  // (Link at the middle, 16 pixels to a unit, no camera yaw)
static int link_y = kLinkY;

// The game's functions, as far as the hook sees them; each leaves the caller-saved registers and the stack below its own
// sp in ruins, as a real call may, so a register not put back, or a word of the hook's kept there, shows.
static int touches = 0;  // TouchControl::UpdateFlags(2) calls: without one the game never sees the touch
extern "C" void ntr_call(NtrCpu* c, uint32_t target) {
    uint32_t r0 = 0;
    for (uint32_t i = 4; i <= 64; i += 4) wr(c->r[13] - i, 0xDEADBEEF, 4);
    if (target == addrs.pad_touch_update && c->r[0] == kTouch && c->r[1] == 2) touches++;
    if (target == addrs.pad_world_to_screen && c->r[0] == kCamera) {
        const auto at = [&](uint32_t o) { return double(int32_t(rd(c->r[2] + o, 4))) / 4096.0; };
        wr(c->r[1], uint32_t(kLinkX + int(std::lround(at(0) * kPixels))) & 0xFFFF, 2);
        wr(c->r[1] + 2, uint32_t(link_y + int(std::lround((at(8) - at(4)) * kPixels))) & 0xFFFF, 2);
        r0 = 1;
    }
    for (int i : {1, 2, 3, 12, 14}) c->r[i] = 0xDEAD0000u + uint32_t(i);
    c->r[0] = r0;
}

static uint32_t fcc(const char* s) {
    return uint32_t(uint8_t(s[0])) << 24 | uint32_t(uint8_t(s[1])) << 16 | uint32_t(uint8_t(s[2])) << 8 | uint8_t(s[3]);
}
static void manager(uint32_t global, uint32_t at, uint32_t entry) {
    wr(global, at, 4), wr(at, at + 0x100, 4), wr(at + 4, at + 0x104, 4), wr(at + 0x100, entry, 4);
}
// Something 1.5 units in front of Link (down the screen) and 0.5 to his left: a set-down pot, or a ground rock.
static void add_actor(const char* id = "NTUB") {
    manager(0x027E0CE4, 0x02320000, kActorAt);
    wr(kActorAt + 4, uint32_t(-2048), 4), wr(kActorAt + 12, 6144, 4), wr(kActorAt + 0x58, 3, 4);
    wr(kActorAt + 0x90, kActorAt + 0x200, 4), wr(kActorAt + 0x220, fcc(id), 4);
}
static void place(uint32_t at, double x, double z) {
    wr(at + 4, uint32_t(int32_t(x * 4096)), 4), wr(at + 12, uint32_t(int32_t(z * 4096)), 4);
}
// An enemy: an actor with a hit sphere (its middle half a unit up) and no verb of the prompt's.
static void add_enemy(double x, double z) {
    add_actor("ENEM"), place(kActorAt, x, z), wr(kActorAt + 0x58, 0x43, 4);
    wr(kActorAt + 0x30, kActorAt + 0x300, 4), wr(kActorAt + 0x304, 2048, 4), wr(kActorAt + 0x30C, 1024, 4);
}
static void add_object() {
    manager(0x027E0CE8, 0x02330000, kObjectAt);
    wr(kObjectAt + 4, uint32_t(-2048), 4), wr(kObjectAt + 12, 6144, 4), wr(kObjectAt + 0x1C, 1, 2);
    wr(kObjectAt + 0x3C, kObjectAt + 0x200, 4), wr(kObjectAt + 0x210, fcc("STNE"), 4);
}

struct Tap {
    bool down = false;
    int x = 0, y = 0;
};
// One field update of the touch movement (the game reads the stylus, up here, then the hook runs), then its result.
static Tap update(bool controls = true) {
    static uint8_t* pages[1 << 20] = {};
    NtrCpu c = {};
    c.read_pages = c.write_pages = pages;
    c.r[2] = controls;
    st_pad_field(&c);
    wr(kTouch + 0x0C, 0, 1);
    if (!controls) return {};  // (func_ov017_020be44c returns before the hook then)
    for (uint32_t i = 0; i < 16; i++) c.r[i] = 0x1000u + i;
    c.r[0] = c.r[8] = kCamera, c.r[4] = kTouch, c.r[5] = kLink, c.r[13] = kStack, c.r[1] = 0;
    for (uint32_t i = 0; i < 64; i += 4) wr(kStack + i, 0x5AFE0000 + i, 4);  // (the interrupted function's own words)
    NtrCpu was = c;
    touches = 0;
    st_pad_a_tap(&c);
    for (uint32_t i = 0; i < 64; i += 4) CHECK(rd(kStack + i, 4) == 0x5AFE0000 + i);
    const Tap t{rd(kTouch + 0x0C, 1) != 0, int(int16_t(rd(kTouch + 0x0E, 2))), int(int16_t(rd(kTouch + 0x10, 2)))};
    CHECK(touches == (t.down ? 1 : 0));
    was.r[1] = t.down;  // (the one register the hook sets: the touch the function had just read)
    for (int i = 0; i < 16; i++) CHECK(c.r[i] == was.r[i]);
    return t;
}
constexpr uint32_t kA = 0x001, kB = 0x002, kRight = 0x010, kDown = 0x080;
static void buttons(uint32_t held, uint32_t pressed) {  // (a field update is two frames)
    st::set_buttons(held, pressed), st::set_buttons(held, 0);
}
static void start() {
    memory.clear();
    st::set_pad_active(true), st::set_pad_play(true);
    for (int i = 0; i < 10; i++) buttons(0, 0), update();
}
static std::vector<Tap> rest(int n) {
    std::vector<Tap> out;
    for (int i = 0; i < n; i++) buttons(0, 0), out.push_back(update());
    return out;
}
static Tap press() {
    buttons(kA, kA);
    return update();
}
static bool lands(const Tap& t, int x, int y) { return t.down && std::abs(t.x - x) <= 1 && std::abs(t.y - y) <= 1; }
static bool none(const std::vector<Tap>& v) {
    for (const Tap& t : v)
        if (t.down) return false;
    return true;
}
// The stylus's test (st_pad_action), asked from a return address: -1 the game's own code answers.
static int asked(uint32_t ret) {
    static uint8_t* pages[1 << 20] = {};
    NtrCpu c = {};
    c.read_pages = c.write_pages = pages;
    c.r[0] = kTouch, c.r[14] = ret;
    return st_pad_action(&c) ? int(c.r[0]) : -1;
}

// Whether a B just pressed is a sword stroke.
static bool slashes() {
    static uint8_t* pages[1 << 20] = {};
    addrs.pad_action_ret = 0x02088964;
    NtrCpu c = {};
    c.read_pages = c.write_pages = pages;
    c.r[0] = kTouch, c.r[14] = 0x02088964;
    return st_pad_action(&c) && c.r[4] != 0;
}

// Rubbing to get Link free: asked by anyone but the slash, a mashed button answers yes; the slash never hears of it.
static void test_rub() {
    constexpr uint32_t kSlashRet = 0x02088964, kFrozenRet = 0x020DAF00, kPatchRet = 0x02044CC0;
    addrs.pad_action_ret = kSlashRet;
    start();
    for (int i = 0; i < 10; i++) buttons(0, 0);
    CHECK(!st::rub_asked());
    st::set_rub(true);  // (a press before the game asks is not a rub)
    CHECK(asked(kFrozenRet) == -1 && st::rub_asked());
    st::set_rub(false);
    CHECK(asked(kFrozenRet) == -1);  // (no press: the stylus alone)
    for (const bool active : {true, false}) {
        st::set_pad_active(active);
        int yes = 0;
        for (int f = 0; f < 60; f++) {  // one press, then nothing: a third of a second of rubbing
            st::set_rub(f == 0);
            buttons(0, 0);
            yes += asked(kFrozenRet) == 1;
        }
        CHECK(yes >= 9 && yes <= 10);  // (an update every second frame)
        yes = 0;
        for (int f = 0; f < 60; f++) st::set_rub(f % 5 == 0), buttons(0, 0), yes += asked(kFrozenRet) == 1;
        CHECK(yes == 60);  // (mashed, six a second: all the way)
    }
    st::set_pad_active(true);
    st::set_rub(true);
    CHECK(asked(kSlashRet) == 0);  // (no slash comes of it)
    for (int i = 0; i < 10; i++) buttons(0, 0);
    CHECK(!st::rub_asked());
    asked(kSlashRet);
    CHECK(!st::rub_asked());
    st::set_pad_patched(true);  // (the patch's own call for a slash is not rubbing either)
    CHECK(asked(kPatchRet) == -1 && !st::rub_asked());
    st::set_pad_patched(false);
}

// Whether the roll is asked for now (st_pad_roll), and whether the buttons walk Link (st_pad_move).
static bool rolls() {
    static uint8_t* pages[1 << 20] = {};
    NtrCpu c = {};
    c.read_pages = c.write_pages = pages;
    c.r[7] = 0x02304000;
    st_pad_roll(&c);
    return (c.r[12] & 2) != 0;
}
static bool walks() {
    static uint8_t* pages[1 << 20] = {};
    NtrCpu c = {};
    c.read_pages = c.write_pages = pages;
    c.r[4] = kTouch, c.r[8] = kCamera, c.r[13] = kStack, c.r[14] = addrs.pad_move_ret;
    return st_pad_move(&c) != 0;
}
struct Pressed {
    int roll = -1, tap = -1, walk = -1, x = 0, y = 0;  // the update it first happened on; the tap's place
};
// Down held for a while, then A too.
static Pressed walk_and_press(int updates = 65, uint32_t turned = kDown, int turn_at = 1000) {
    Pressed p;
    for (int i = 0; i < 10; i++) {
        buttons(kDown, 0), update();
        CHECK(walks());
    }
    for (int i = 0; i < updates; i++) {
        buttons((i >= turn_at ? turned : kDown) | (i < 4 ? kA : 0u), i == 0 ? kA : 0u);
        const Tap t = update();
        if (t.down && p.tap < 0) p.tap = i, p.x = t.x, p.y = t.y;
        if (rolls() && p.roll < 0) p.roll = i;
        if (walks() && i > 0 && p.walk < 0) p.walk = i;
    }
    return p;
}
// A second stroke or roll pressed during the first is kept until the game takes it.
static void test_kept() {
    // B again so many updates after the first (an update is two frames): both strokes come, the second no sooner than the
    // game can chain it.
    for (const int later : {2, 5, 9}) {
        start(), rest(20);
        buttons(kB, kB);
        CHECK(slashes());
        int second = -1, count = 0;
        for (int i = 1; i < 25; i++) {
            buttons(i == later ? kB : 0u, i == later ? kB : 0u);
            if (slashes()) second = i, count++;
        }
        CHECK(count == 1 && second >= 7 && second <= 9);
    }
    // A near the end of a roll: the next begins when it is over. Early in it: nothing, as ever.
    for (const int later : {16, 13}) {
        start(), rest(20);
        for (int i = 0; i < 10; i++) {
            buttons(kDown, 0), update();
            CHECK(!rolls());
        }
        buttons(kDown | kA, kA);
        CHECK(rolls());
        int first = -1, count = 0;
        for (int i = 1; i < 40; i++) {
            buttons(kDown | (i == later ? kA : 0u), i == later ? kA : 0u);
            if (rolls()) first = first < 0 ? i : first, count++;
        }
        CHECK(count == 1 && first == 19);
    }
    // (the stick let go meanwhile: no roll)
    start(), rest(20);
    buttons(kDown | kA, kA);
    CHECK(rolls());
    for (int i = 1; i < 40; i++) {
        buttons((i <= 16 ? kDown : 0u) | (i == 16 ? kA : 0u), i == 16 ? kA : 0u);
        CHECK(!rolls());
    }
}
static void test_walking() {
    addrs.pad_move_ret = 0x4000;
    start();
    Pressed p = walk_and_press();
    CHECK(p.roll == 0 && p.tap < 0 && p.walk == 1);
    // A rock or a pot ahead: he stands, the tap is on it, no roll, and the direction has him back in the end.
    for (const bool object : {true, false}) {
        start(), object ? add_object() : add_actor();
        p = walk_and_press();
        CHECK(p.roll < 0 && p.tap == 4 && p.x == kLinkX - 8 && std::abs(p.y - (kLinkY + 24 - 6)) <= 1);
        CHECK(p.walk > 45 && p.walk < 55);
    }
    // Behind him, or with an enemy near: a roll.
    start(), add_object(), place(kObjectAt, 0, -1.5);
    CHECK(walk_and_press().roll == 0);
    for (const auto& [x, z] : {std::pair{0.0, 3.0}, {3.0, 0.0}, {0.0, -3.0}}) {
        start(), add_object(), add_enemy(x, z);
        p = walk_and_press();
        CHECK(p.roll == 0 && p.tap < 0);
    }
    start(), add_object(), add_enemy(0, -6);
    CHECK(walk_and_press().roll < 0);
    // Turned back: the direction has him at once, with no tap.
    start(), add_object();
    p = walk_and_press(20, 0x040, 2);
    CHECK(p.walk == 2 && p.tap < 0 && p.roll < 0);
    start();
}

int main() {
    // The stick's three speeds: a walk, a jog, a run.
    CHECK(st::stick_distance(0.25f) == 96.0f && st::stick_distance(0.44f) == 96.0f);
    CHECK(st::stick_distance(0.5f) == 112.0f && st::stick_distance(0.69f) == 112.0f);
    CHECK(st::stick_distance(0.7f) == 1520.0f && st::stick_distance(1.0f) == 1520.0f);
    addrs.camera_yaw = 0x1000, addrs.pad_world_to_screen = 0x2000, addrs.pad_touch_update = 0x3000;

    test_rub();

    // A new outfit goes on only while the player controls Link: never in a cutscene or a conversation.
    const int updates = outfit_updates;
    update(false);
    CHECK(outfit_updates == updates);
    update(true);
    CHECK(outfit_updates == updates + 1);

    // Nothing near: one tap 30 pixels in front of him, for one update (a longer one is a stylus to walk to).
    start();
    buttons(kA, kA);
    Tap t = update();
    CHECK(t.down && t.x == kLinkX && t.y == kLinkY + 30);
    CHECK(none(rest(6)));

    // A ground rock (a map object) and a set-down pot (an actor): the tap lands on it, 0.4 units up, once.
    for (const bool object : {true, false}) {
        start();
        object ? add_object() : add_actor();
        buttons(kA, kA);
        t = update();
        CHECK(t.down && t.x == kLinkX - 8 && std::abs(t.y - (kLinkY + 24 - 6)) <= 1);
        CHECK(none(rest(6)));
    }

    // The press starts a conversation, or the field stops: nothing is left over to tap him again afterwards.
    start(), add_object();
    buttons(kA, kA);
    CHECK(update().down);
    for (int i = 0; i < 4; i++) buttons(0, 0), update(false);
    CHECK(none(rest(6)));
    start(), add_object();
    buttons(kA, kA);
    CHECK(update().down);
    for (int i = 0; i < 100; i++) buttons(0, 0);
    CHECK(none(rest(6)));

    // A direction right after the press has the next update to itself; a second press is a second tap.
    start(), add_object();
    buttons(kA, kA);
    CHECK(update().down);
    buttons(kDown, kDown);
    CHECK(!update().down);
    start(), add_object();
    buttons(kA, kA);
    CHECK(update().down);
    CHECK(none(rest(1)));
    buttons(kA, kA);
    CHECK(update().down);
    CHECK(none(rest(6)));

    // Carrying a pot, the rock in front: straight ahead, where he throws it.
    start(), add_object(), add_actor();
    wr(kActorAt + 4, 0, 4), wr(kActorAt + 8, 4915, 4), wr(kActorAt + 12, 0, 4), wr(kActorAt + 0x58, 0x103, 4);
    buttons(kA, kA);
    t = update();
    CHECK(lands(t, kLinkX, kLinkY + 80));
    CHECK(none(rest(6)));
    // (B: by his feet, once, and no sword stroke)
    buttons(kB, kB);
    CHECK(lands(update(), kLinkX, kLinkY + 12));
    CHECK(!slashes());
    CHECK(none(rest(6)));
    // (with the stick or the D-pad: he stands a moment, the tap is that way, and he does not roll)
    for (const uint32_t b : {kA, kB}) {
        int taps = 0;
        for (int i = 0; i < 10; i++) buttons(kRight, 0), update(), walks();
        for (int i = 0; i < 20; i++) {
            buttons(kRight | (i < 4 ? b : 0u), i == 0 ? b : 0u);
            const Tap at = update();
            CHECK(!rolls());
            if (!at.down) continue;
            CHECK(i == 4 && lands(at, kLinkX + (b == kA ? 80 : 12), kLinkY));
            taps++;
        }
        CHECK(taps == 1);
        CHECK(none(rest(6)));
    }
    // (the Boss Key by its closed door: on the lock, whichever way he faces or goes; B still puts it down, an open door is a
    // throw, and a pot is thrown past it)
    for (const char* what : {"KEYB", "TSUB"}) {
        const bool key = what[0] == 'K';
        start(), add_object(), add_actor(what);
        place(kObjectAt, 2, 1), wr(kObjectAt + 0x210, fcc("DRBK"), 4);
        wr(st::prompt::kPlayers, 0x02340000, 4), wr(0x02340040, 0x02341000, 4), wr(0x0234132C, 0x02342000, 4);
        wr(kActorAt + 4, 0, 4), wr(kActorAt + 8, 4915, 4), wr(kActorAt + 12, 0, 4), wr(kActorAt + 0x58, 0x103, 4);
        CHECK(key ? lands(press(), kLinkX + 32, kLinkY) : lands(press(), kLinkX, kLinkY + 80));
        CHECK(none(rest(6)));
        int taps = 0;
        for (int i = 0; i < 10; i++) buttons(kDown, 0), update(), walks();
        for (int i = 0; i < 20; i++) {
            buttons(kDown | (i < 4 ? kA : 0u), i == 0 ? kA : 0u);
            const Tap at = update();
            if (!at.down) continue;
            CHECK(key ? lands(at, kLinkX + 32, kLinkY) : lands(at, kLinkX, kLinkY + 80));
            taps++;
        }
        CHECK(taps == 1 && none(rest(6)));
        buttons(kB, kB);
        CHECK(lands(update(), kLinkX, kLinkY + 12) && none(rest(6)));
        wr(kObjectAt + 0x16, 5, 2);
        CHECK(lands(press(), kLinkX, kLinkY + 80));
    }
    // (nor at an enemy off to one side)
    start(), add_enemy(0.8, 1.2);
    const uint32_t pot = kActorAt + 0x800;
    wr(0x02320004, 0x02320108, 4), wr(0x02320104, pot, 4);
    wr(pot + 8, 4915, 4), wr(pot + 0x58, 0x103, 4);
    t = press();
    CHECK(lands(t, kLinkX, kLinkY + 80));

    // Between two as good as each other, the one the prompt holds.
    start(), add_object(), place(kObjectAt, 0.5, 1.5);
    const auto q12 = [](double v) { return uint32_t(int32_t(v * 4096)); };
    wr(st::prompt::kPlayers, 0x02340000, 4), wr(0x02340040, 0x02341000, 4), wr(0x0234132C, 0x02342000, 4);
    const double cam[12] = {1, 0, 0, 0, 0, 1, 0, -1, 0, 0, 0, -10}, proj[4] = {1, 1, 1, -1};  // (straight down on Link)
    for (uint32_t i = 0; i < 12; i++) wr(st::prompt::kG3dGlb + 0x4C + 4 * i, q12(cam[i]), 4);
    for (uint32_t i = 0; i < 4; i++) wr(st::prompt::kG3dGlb + 8 + (i < 3 ? 20 * i : 44), q12(proj[i]), 4);
    const auto peek = [](uint32_t a) { return rd(a, 4); };
    st::prompt::Matrices m;
    st::prompt::Chooser prompt;
    CHECK(st::prompt::read_glb(peek, m));
    prompt.frame(peek, st::prompt::release(), m, 0, 0, true);
    CHECK(st::prompt::held_target() == kObjectAt);
    add_actor(), place(kActorAt, -0.4, 1.4);
    CHECK(lands(press(), kLinkX + 8, kLinkY + 24 - 6));
    prompt.reset();
    CHECK(none(rest(3)));
    CHECK(lands(press(), kLinkX - 6, kLinkY + 22 - 6));

    // Held with a direction A is a roll, not a tap, with nothing there.
    start();
    buttons(kA | kDown, kA);
    CHECK(!update().down);
    test_walking();
    test_kept();

    // An enemy alone: the pad's own aim, on its middle. In front of him it keeps A from a pot off to his side; a pot
    // in front of him is lifted with the enemy past it.
    start(), add_enemy(0, 1);
    CHECK(lands(press(), kLinkX, kLinkY + 16 - 8));
    start(), add_enemy(0, 1), add_object(), place(kObjectAt, 1.8, 0.6);
    CHECK(lands(press(), kLinkX, kLinkY + 16 - 8));
    start(), add_enemy(0, 1), add_object(), place(kObjectAt, 0, 1.7);
    CHECK(lands(press(), kLinkX, kLinkY + 16 - 8));
    // (two places measured in play: 2.3 off at 5 and 13 degrees, the pot at 67 and 57 on the other side)
    start(), add_enemy(-0.2, 2.29), add_object(), place(kObjectAt, 1.105, 0.469);
    CHECK(lands(press(), kLinkX - 3, kLinkY + 37 - 8));
    start(), add_enemy(-0.517, 2.241), add_object(), place(kObjectAt, 0.755, 0.49);
    CHECK(lands(press(), kLinkX - 8, kLinkY + 36 - 8));
    // (the pot set down there, an actor the pad's own aim would take for the nearer)
    start(), add_enemy(-0.2, 2.29);
    const uint32_t set_down = kActorAt + 0x800;
    wr(0x02320004, 0x02320108, 4), wr(0x02320104, set_down, 4);
    for (uint32_t i = 0; i < 0x400; i += 4) wr(set_down + i, rd(kActorAt + i, 4), 4);
    place(set_down, 0.755, 0.49), wr(set_down + 0x90, set_down + 0x200, 4), wr(set_down + 0x220, fcc("NTUB"), 4);
    CHECK(lands(press(), kLinkX - 3, kLinkY + 37 - 8));
    start(), add_enemy(0, 2.5), add_object(), place(kObjectAt, 0, 1);
    CHECK(lands(press(), kLinkX, kLinkY + 16 - 6));

    // His own angle, where the prompt reads it, not the touch control's old one: the rock is to his right, he faces it.
    start(), add_object(), place(kObjectAt, 1.5, 0);
    CHECK(lands(press(), kLinkX, kLinkY + 30));  // (facing down the screen: not at it)
    wr(st::prompt::kPlayers, 0x02340000, 4), wr(0x02340040, 0x02341000, 4), wr(0x0234132C, 0x02342000, 4);
    wr(0x02342030, 0x4000, 2);
    CHECK(none(rest(3)));
    CHECK(lands(press(), kLinkX + 24, kLinkY - 6));
    // (and the enemy to his right, the rock past it)
    CHECK(none(rest(3)));
    add_enemy(1, 0);
    CHECK(lands(press(), kLinkX + 16, kLinkY - 8));

    // A rupee lying in front is not what A is for with a pot nearly there; alone, the pad's own aim walks to it.
    start(), add_enemy(0, 1), wr(kActorAt + 0x220, fcc("RUPE"), 4), add_object(), place(kObjectAt, 0.6, 1.2);
    CHECK(lands(press(), kLinkX + 10, kLinkY + 19 - 6));
    start(), add_enemy(0, 1), wr(kActorAt + 0x220, fcc("RUPE"), 4);
    CHECK(lands(press(), kLinkX, kLinkY + 16 - 8));

    // The room's own unseen logic, in front of him: not an enemy before the pot beside it, and alone nothing to walk to.
    start(), add_enemy(0, 0.6), wr(kActorAt + 0x220, fcc("MLCK"), 4), wr(kActorAt + 0x58, 0x401B, 4);
    add_object(), place(kObjectAt, 1.1, 1.0);
    CHECK(lands(press(), kLinkX + 18, kLinkY + 16 - 6));
    start(), add_enemy(0, 0.6), wr(kActorAt + 0x220, fcc("MLCK"), 4), wr(kActorAt + 0x58, 0x401B, 4);
    CHECK(lands(press(), kLinkX, kLinkY + 30));
    // An enemy without the mark is still struck when there is nothing else.
    start(), add_enemy(0, 1), wr(kActorAt + 0x58, 3, 4);
    CHECK(lands(press(), kLinkX, kLinkY + 16 - 8));

    // An enemy against his side or his back is struck; not one a step off there, on another level or without the mark. One
    // ahead of him, as near, comes first, and so does a pot in front of him.
    for (const auto& [x, z] : {std::pair{1.2, 0.0}, {-1.2, 0.0}, {0.0, -1.2}}) {
        const int px = kLinkX + int(std::lround(x * kPixels)), py = kLinkY + int(std::lround(z * kPixels));
        start(), add_enemy(x, z);
        CHECK(lands(press(), px, py - 8));
        start(), add_enemy(x * 1.6, z * 1.6);
        CHECK(lands(press(), kLinkX, kLinkY + 30));
        start(), add_enemy(x, z), wr(kActorAt + 8, uint32_t(-6144), 4);
        CHECK(lands(press(), kLinkX, kLinkY + 30));
        start(), add_enemy(x, z), wr(kActorAt + 0x58, 3, 4);
        CHECK(lands(press(), kLinkX, kLinkY + 30));
        start(), add_enemy(x, z), add_object(), place(kObjectAt, 0, 1);
        CHECK(lands(press(), kLinkX, kLinkY + 16 - 6));
        start(), add_enemy(x * 0.5, z * 0.5);
        const uint32_t ahead = kActorAt + 0x800;
        wr(0x02320004, 0x02320108, 4), wr(0x02320104, ahead, 4);
        for (uint32_t i = 0; i < 0x400; i += 4) wr(ahead + i, rd(kActorAt + i, 4), 4);
        place(ahead, 0, 1);
        CHECK(lands(press(), kLinkX, kLinkY + 16 - 8));
    }

    // A rock in reach but off the touch screen: in front of him instead.
    start(), add_object(), place(kObjectAt, 0, 1);
    link_y = 188;
    t = press();
    CHECK(t.down && t.y == 188 + 30);
    link_y = kLinkY;

    if (failures) std::fprintf(stderr, "test_pad_tap: %d failures\n", failures);
    else std::printf("test_pad_tap: all passed\n");
    return failures ? 1 : 0;
}
