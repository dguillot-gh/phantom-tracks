// Phantom Hourglass's faster sailing, hurt rumble (frontend/src/ph_assist.hpp), on a made-up memory, and the map
// opened in a conversation (MapInTalk), on made-up frames.
#include <cstdio>
#include <map>

#include "ph_assist.hpp"
#include "ph_hero_mode.hpp"
#include "ph_hooks.hpp"
#include "ph_chu_map.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

using namespace ph::assist;

struct Mem {
    std::map<uint32_t, uint32_t> w;
    Peek peek() {
        return [this](uint32_t a) { auto it = w.find(a & ~3u); return it == w.end() ? 0u : it->second; };
    }
    Poke poke() {
        return [this](uint32_t a, uint32_t v) { w[a & ~3u] = v; return true; };
    }
};

static void test_sail() {
    Mem m;
    SailBoost b;
    m.w[kPlayerPos] = 1000, m.w[kPlayerPos + 8] = uint32_t(-2000);
    b.step(true, 200, m.peek(), m.poke());  // (the first frame: nothing to compare with)
    CHECK(m.w[kPlayerPos] == 1000);
    m.w[kPlayerPos] = 1100, m.w[kPlayerPos + 8] = uint32_t(-2050);  // (the game's step: +100, -50)
    b.step(true, 200, m.peek(), m.poke());
    CHECK(m.w[kPlayerPos] == 1200 && int32_t(m.w[kPlayerPos + 8]) == -2100);  // (2x: the step again)
    m.w[kPlayerPos] = 1300;  // (+100 from the boosted place)
    b.step(true, 150, m.peek(), m.poke());
    CHECK(m.w[kPlayerPos] == 1350);
    m.w[kPlayerPos] = 90000;  // (a warp: left alone)
    b.step(true, 200, m.peek(), m.poke());
    CHECK(m.w[kPlayerPos] == 90000);
    m.w[kPlayerPos] = 90100;  // (not sailing: left alone, and the next sailing frame starts afresh)
    b.step(false, 200, m.peek(), m.poke());
    CHECK(m.w[kPlayerPos] == 90100);
    m.w[kPlayerPos] = 90200;
    b.step(true, 200, m.peek(), m.poke());
    CHECK(m.w[kPlayerPos] == 90200);
    m.w[kPlayerPos] = 90300;  // (Normal: never)
    b.step(true, sail_percent(0), m.peek(), m.poke());
    CHECK(m.w[kPlayerPos] == 90300);
    CHECK(sail_percent(1) == 150 && sail_percent(2) == 200);
}

static void test_hurt() {
    Mem m;
    HurtRumble r;
    const uint32_t hearts = 0x02100000;
    m.w[kHearts] = hearts, m.w[kGameMode] = 2;
    m.w[hearts] = 12 | 12u << 16;  // (3 hearts of 3)
    CHECK(r.step(m.peek()).ms == 0);
    m.w[hearts] = 12 | 10u << 16;  // (half a heart lost)
    Pulse p = r.step(m.peek());
    CHECK(p.ms == 160 + 60 && p.lo == 0x6000 && p.hi == 0x3000);
    m.w[hearts] = 12 | 4u << 16;  // (a heart and a half)
    p = r.step(m.peek());
    CHECK(p.ms == 160 + 180 && p.lo == 0x9000);
    m.w[hearts] = 12 | 0u << 16;  // (fallen)
    p = r.step(m.peek());
    CHECK(p.ms == 600);
    m.w[hearts] = 12 | 12u << 16;  // (healed: nothing)
    CHECK(r.step(m.peek()).ms == 0);
    m.w[kGameMode] = 1;  // (the title: nothing, and the hearts are read afresh after)
    CHECK(r.step(m.peek()).ms == 0);
    m.w[kGameMode] = 2, m.w[hearts] = 12 | 8u << 16;
    CHECK(r.step(m.peek()).ms == 0);
    m.w[kHearts] = 0;  // (no hearts yet)
    CHECK(r.step(m.peek()).ms == 0);
    CHECK(kCannonPulse.ms == 120 && kCannonPulse.lo > 0x7000 && kCannonPulse.lo < 0x7400);
}

static void test_map_in_talk() {
    using M = MapInTalk;
    const uint32_t A = M::kKeyA, B = M::kKeyB;
    auto frame = [](M& m, bool talking, bool top, bool key, uint32_t held = 0, uint32_t pressed = 0, bool busy = false) {
        M::In in;
        in.talking = talking, in.engine_a_top = top, in.map_key = key, in.busy = busy, in.held = held, in.pressed = pressed;
        return m.step(in);
    };
    {  // the player's map in a conversation: B taps the back arrow for kTapFrames, and is taken until let go
        M m;
        frame(m, true, false, true);
        for (int i = 0; i < 20; i++) frame(m, true, false, false);  // (the map coming down)
        M::Out o = frame(m, true, true, false);
        CHECK(m.opened() && !o.touch && o.keys == 0);
        o = frame(m, true, true, false, B, B);
        CHECK(o.touch && o.keys == B && m.opened());  // (still closable until it has gone)
        int taps = 1;
        for (int i = 0; i < 10; i++) {
            o = frame(m, true, i < 2, false, B, 0);
            taps += o.touch;
            CHECK(o.keys == B);  // (held: still taken)
        }
        CHECK(taps == M::kTapFrames);
        o = frame(m, true, false, false);
        CHECK(o.keys == 0 && !o.touch);  // (let go)
    }
    {  // A too
        M m;
        frame(m, true, false, true);
        frame(m, true, true, false);
        M::Out o = frame(m, true, true, false, A, A);
        CHECK(o.touch && o.keys == A);
    }
    {  // not the player's: the 3D went up with no map key (a scene), or too long after it
        M m;
        frame(m, true, true, false);
        CHECK(!m.opened() && !frame(m, true, true, false, A, A).touch);
        M n;
        frame(n, true, false, true);
        for (int i = 0; i < M::kAskFrames + 1; i++) frame(n, true, false, false);
        frame(n, true, true, false);
        CHECK(!n.opened());
    }
    {  // the 3D already on top at the key (no change of screens to the map): left alone
        M m;
        frame(m, true, true, true);
        frame(m, true, true, false);
        CHECK(!m.opened());
    }
    {  // no conversation: left alone; the conversation ending forgets the map
        M m;
        frame(m, false, false, true);
        frame(m, false, true, false);
        CHECK(!m.opened() && frame(m, false, true, false, B, B).keys == 0);
        M n;
        frame(n, true, false, true);
        frame(n, true, true, false);
        CHECK(n.opened());
        frame(n, false, true, false);
        CHECK(!n.opened() && !frame(n, true, true, false, B, B).touch);
    }
    {  // answers up, a shop or a finger (busy): B and A stay theirs
        M m;
        frame(m, true, false, true);
        frame(m, true, true, false);
        M::Out o = frame(m, true, true, false, B, B, true);
        CHECK(!o.touch && o.keys == 0 && m.opened());
        o = frame(m, true, true, false, 0, 0, false);
        o = frame(m, true, true, false, B, B, false);
        CHECK(o.touch);
    }
    auto step = [](M& m, bool top, bool ready, uint32_t held = 0, uint32_t pressed = 0, bool busy = false,
                   bool talking = true) {
        M::In in;
        in.talking = talking, in.engine_a_top = top, in.map_ready = ready, in.busy = busy, in.held = held,
        in.pressed = pressed;
        return m.step(in);
    };
    {  // a press while the map still slides in (touch-screen mode 2, 3): kept, and the tap made once it is open (4)
        M m;
        frame(m, true, false, true);
        step(m, true, false);
        M::Out o = step(m, true, false, B, B);
        CHECK(!o.touch && o.keys == B && m.pending());
        for (int i = 0; i < 10; i++) {
            o = step(m, true, false, i < 3 ? B : 0, 0);
            CHECK(!o.touch);
        }
        o = step(m, true, true);
        CHECK(o.touch && !m.pending());
    }
    {  // a tap the game didn't take (the map still there): a press again taps again
        M m;
        frame(m, true, false, true);
        step(m, true, true);
        CHECK(step(m, true, true, A, A).touch);
        for (int i = 0; i < M::kTapFrames + 2; i++) step(m, true, true);
        CHECK(m.opened());
        CHECK(step(m, true, true, A, A).touch);
    }
    {  // pending: the talk ending or the map going forgets it
        M m;
        frame(m, true, false, true);
        step(m, true, false, B, B);
        CHECK(m.pending());
        step(m, false, false);
        CHECK(!m.pending() && !m.opened());
        CHECK(!step(m, true, true).touch);
        M n;
        frame(n, true, false, true);
        step(n, true, false, B, B);
        step(n, true, false, 0, 0, false, false);
        CHECK(!n.pending());
    }
    {  // pending, then busy (answers come up): held back until it clears
        M m;
        frame(m, true, false, true);
        step(m, true, false, B, B);
        CHECK(!step(m, true, true, 0, 0, true).touch && m.pending());
        CHECK(step(m, true, true).touch);
    }
}

// A picture on a wall up close (WallPicture). The sprites are the smith's Triforce's, as the game drew them.
static void test_back_arrow() {
    for (const uint32_t mode : {4u, 17u, 19u, 20u, 21u, 31u, 44u}) CHECK(back_arrow(mode));
    for (const uint32_t mode : {0u, 1u, 2u, 6u, 18u, 25u, 34u, 40u, 54u, 55u, 59u}) CHECK(!back_arrow(mode));
    for (const uint32_t mode : {19u, 20u, 21u, 31u}) CHECK(collection_screen(mode));
    for (const uint32_t mode : {0u, 1u, 4u, 17u, 18u, 22u, 44u}) CHECK(!collection_screen(mode));
}

// The shipyard's and the Treasure Teller's pages, and B's way out of them. The sprites are the game's, as it drew them (USA).
static void test_talk_page() {
    const auto sprite = [](float x, float y, float w, float h, int palette) {
        ntr::ObjRect o;
        o.x0 = x, o.y0 = y, o.x1 = x + w, o.y1 = y + h, o.palette = palette;
        return o;
    };
    const std::vector<ntr::ObjRect> none;
    const std::vector<ntr::ObjRect> yard = {sprite(-1, 159, 32, 32, 8), sprite(63, 124, 64, 32, 6), sprite(127, 124, 64, 32, 6)};
    const std::vector<ntr::ObjRect> teller = {sprite(88, 160, 64, 32, 2), sprite(152, 160, 16, 32, 2)};
    // Beedle's shop with a ware held up (Buy, Quit), the same touch screen, 26.
    const std::vector<ntr::ObjRect> shop = {sprite(208, 129, 32, 64, 15), sprite(144, 129, 64, 64, 15), sprite(16, 129, 64, 64, 15),
                                            sprite(16, 160, 64, 32, 14), sprite(176, 160, 64, 32, 14), sprite(74, 160, 64, 32, 14),
                                            sprite(118, 160, 64, 32, 14), sprite(118, 130, 64, 32, 14)};
    for (const uint32_t mode : {19u, 20u, 21u, 31u}) CHECK(TalkPage().step(true, mode, none, false));
    for (const uint32_t mode : {0u, 1u, 4u, 24u, 25u, 27u, 28u, 29u, 33u, 55u}) CHECK(!TalkPage().step(true, mode, yard, false));
    CHECK(TalkPage().step(true, 26, yard, false) && TalkPage().step(true, 26, teller, false));
    // (the Teller's two tabs, up before his Quit: an answer's frame was on one for a second)
    CHECK(TalkPage().step(true, 26, {sprite(-2, 3, 64, 32, 2), sprite(62, 3, 64, 32, 2), sprite(128, 3, 64, 32, 3)}, false));
    // The shop's is no page, by its sprites and by its wares (a player was stuck there: neither A nor B did a thing).
    CHECK(!TalkPage().step(true, 26, shop, true) && !TalkPage().step(true, 26, shop, false));
    CHECK(!TalkPage().step(true, 26, teller, true) && !TalkPage().step(true, 26, none, false) && !TalkPage().step(false, 26, yard, false));
    {  // Known, it stays while its sprites slide; a part's page and back; then the talk goes on, and the next shop is none.
        TalkPage p;
        CHECK(!p.step(true, 26, none, false) && p.step(true, 26, yard, false) && p.step(true, 26, none, false));
        CHECK(p.step(true, 21, none, false) && p.step(true, 26, none, false));
        CHECK(p.step(true, 27, none, false) && p.step(true, 28, none, false) && !p.step(true, 1, none, false) && !p.step(true, 26, shop, false));  // (fading out, still the page)
        CHECK(p.step(true, 26, yard, false) && !p.step(true, 26, shop, true) && !p.step(true, 26, shop, false));
    }
    int x = 16, y = 180;
    // The shipyard's first page and the parts: the red arrow, where B taps anyway.
    CHECK(!page_exit(26, {sprite(-1, 159, 32, 32, 8), sprite(63, 124, 64, 32, 6), sprite(127, 124, 64, 32, 6)}, x, y));
    CHECK(!page_exit(21, {sprite(-2, 160, 32, 32, 2)}, x, y));
    CHECK(x == 16 && y == 180);
    // One kind of part: the blue arrow, not Attach or Explanation.
    CHECK(page_exit(21, {sprite(139, 160, 64, 32, 2), sprite(37, 160, 64, 32, 2), sprite(1, 135, 32, 32, 12), sprite(216, 140, 32, 16, 12)}, x, y));
    CHECK(x == 17 && y == 151);
    // The Teller: Quit, and beside Sell the one on the right.
    CHECK(page_exit(26, {sprite(88, 160, 64, 32, 2), sprite(152, 160, 16, 32, 2)}, x, y) && x == 120 && y == 176);
    CHECK(page_exit(26, {sprite(146, 160, 64, 32, 2), sprite(210, 160, 16, 32, 2), sprite(30, 160, 64, 32, 2)}, x, y) && x == 178 && y == 176);
}

// The postman's slip, found in the game's memory (as it was on Zauz's Island, USA).
static void test_letter_slip() {
    constexpr uint32_t kKeeper = 0x021BA6A0, kMap = 0x021CC97C, kSlip = 0x02295274, kBox = 0x0220C968;
    std::map<uint32_t, uint32_t> ram = {{0x027E103C, kKeeper}, {kKeeper, kMap}, {kMap + 0x48, kSlip}, {0x027E0C90, kBox}};
    const auto slip = [&] { return letter_slip([&](uint32_t a) { return ram.count(a) ? ram[a] : 0u; }); };
    ram[kSlip + 0x588] = 0x5600003C;
    CHECK(!slip());  // (there, but not up: the postman still talks)
    ram[kSlip + 0x554] = kBox, ram[kSlip + 0x588] = 0x5601003C;
    CHECK(slip());
    ram[0x027E0C90] = kBox + 4;  // another message box
    CHECK(!slip());
    ram[0x027E0C90] = kBox, ram[kMap + 0x48] = 0x12345678;  // another map's object, with something else there
    CHECK(!slip());
    ram.clear();
    CHECK(!slip());
    CHECK(draw_page(59));
    for (const uint32_t mode : {0u, 1u, 4u, 17u, 54u, 55u, 58u, 60u}) CHECK(!draw_page(mode));
}

static void test_phantom_sphere() {
    constexpr uint32_t kItems = 0x021B0000;
    std::map<uint32_t, uint32_t> ram;
    const auto at = [&] { return phantom_sphere([&](uint32_t a) { return ram.count(a) ? ram[a] : 0u; }); };
    ram[0x027E0FB4] = kItems, ram[kItems + 0xB8] = 0x10000;
    ram[0x0217A460] = 0x100;
    CHECK(at() == Sphere::None);  // (other code there: not in the battle)
    ram[0x0217A40C] = 0x021797C8;
    CHECK(at() == Sphere::Ready);
    ram[kItems + 0xB8] = 0xFFFF;  // (none charged)
    CHECK(at() == Sphere::None);
    ram[kItems + 0xB8] = 0x10000, ram[0x0217A460] = 0;  // (not given yet)
    CHECK(at() == Sphere::None);
    ram[0x0217A460] = 0x101;
    CHECK(at() == Sphere::Open);
    ram[0x0217A460] = 0x10101;  // (kept shut)
    CHECK(at() == Sphere::None);
    ram[0x0217A460] = 0x101, ram[0x0217A44C] = 171;  // (time stands still)
    CHECK(at() == Sphere::None);
    ram[0x0217A44C] = 0, ram[0x0217A444] = 1;  // (the drawing just taken)
    CHECK(at() == Sphere::None);
}

static void test_draw_spot() {
    constexpr uint32_t kManager = 0x021B0000, kList = 0x021B1000, kPot = 0x021C0000, kDoor = 0x021C0100, kSign = 0x021C0200;
    std::map<uint32_t, uint32_t> ram = {
        {0x027E0F68, kManager}, {kManager + 0xC, kList}, {kManager + 0x10, 4},
        {kList, kPot}, {kList + 4, 0}, {kList + 8, kDoor}, {kList + 12, kSign},
        {kPot, 0x02156B28}, {kPot + 8, 11},  // (another kind of object, in a state of the same number)
        {kDoor, 0x0217AA5C}, {0x0217AA5C + 0x30, 0x02128D20}, {kDoor + 8, 2},
        {kSign, 0x0217ABB0}, {0x0217ABB0 + 0x80, 0x02174C0C}, {kSign + 8, 0}};
    const auto spot = [&] { return draw_spot([&](uint32_t a) { return ram.count(a) ? ram[a] : 0u; }); };
    CHECK(spot() == DrawSpot::None);
    ram[kDoor + 8] = 10;  // (its "draw the symbol" still being said)
    CHECK(spot() == DrawSpot::None);
    ram[kDoor + 8] = 11;
    CHECK(spot() == DrawSpot::Door);
    ram[kDoor + 8] = 5, ram[kSign + 8] = 5;
    CHECK(spot() == DrawSpot::Sign);
    ram[kManager + 0x10] = 3;  // (the sign is not among the objects any more)
    CHECK(spot() == DrawSpot::None);
    ram.clear();
    CHECK(spot() == DrawSpot::None);
}

static void test_wall_picture() {
    using W = WallPicture;
    constexpr uint32_t B = W::kKeyB, Select = W::kKeySelect, Down = W::kKeyDown;
    const auto sprite = [](float x, float y, float w, float h, int palette) {
        ntr::ObjRect o;
        o.x0 = x, o.y0 = y, o.x1 = x + w, o.y1 = y + h, o.palette = palette;
        return o;
    };
    const std::vector<ntr::ObjRect> shown = {sprite(245, 175, 8, 16, 9), sprite(213, 159, 32, 32, 9), sprite(213, 158, 32, 32, 10),
                                             sprite(245, 158, 8, 32, 10), sprite(-1, 159, 32, 32, 7)};
    // The number sign: Rewrite across from the arrow, in the arrow's palette. B is the arrow's, the map key nobody's.
    for (const bool mirrored : {false, true}) {
        const std::vector<ntr::ObjRect> sign =
            mirrored ? std::vector<ntr::ObjRect>{sprite(3, 158, 32, 32, 7), sprite(35, 158, 8, 32, 7), sprite(225, 159, 32, 32, 7)}
                     : std::vector<ntr::ObjRect>{sprite(-1, 159, 32, 32, 7), sprite(213, 158, 32, 32, 7), sprite(245, 158, 8, 32, 7)};
        W w;
        W::In in;
        in.mode = W::kUp, in.objs = &sign, in.no_map = true, in.map_key = true;
        CHECK(!w.step(in).touch);
        in.map_key = false, in.held = in.pressed = B;
        const W::Out o = w.step(in);
        CHECK(o.touch && (mirrored ? o.x > 224 : o.x < 32) && o.y > 158 && o.keys == B);
    }
    const auto step = [&](W& w, uint32_t mode, uint32_t held = 0, uint32_t pressed = 0, bool map = false, bool busy = false,
                          const std::vector<ntr::ObjRect>* objs = nullptr) {
        W::In in;
        in.mode = mode, in.held = held, in.pressed = pressed, in.map_key = map, in.busy = busy, in.objs = objs ? objs : &shown;
        return w.step(in);
    };
    {  // the buttons where they are drawn; none in play
        int x = 0, y = 0;
        CHECK(W::find(shown, true, x, y) && x == 15 && y == 175);
        CHECK(W::find(shown, false, x, y) && x == 233 && y == 174);
        CHECK(!W::find({}, true, x, y));
    }
    {  // B: the arrow for a few frames, and nothing else sees that B, even held past the picture
        W w;
        CHECK(!step(w, 1).touch && !w.active());
        CHECK(!step(w, W::kUp).touch && w.active());
        W::Out o = step(w, W::kUp, B, B);
        CHECK(o.touch && o.x == 15 && o.y == 175 && o.keys == B);
        int taps = 1;
        for (int i = 0; i < 20; i++) {
            o = step(w, i < 10 ? W::kUp : 1u, B);
            taps += o.touch;
            CHECK(o.keys == B);
        }
        CHECK(taps == W::kTapFrames);
        CHECK(step(w, 1).keys == 0 && !w.active());
        CHECK(step(w, 1, B, B).keys == 0);  // (in play B is the sword's)
    }
    {  // the map key: the Map button; again, once the map is open: its arrow, back to the picture
        W w;
        step(w, W::kUp);
        W::Out o = step(w, W::kUp, Select | Down, Down, true);
        CHECK(o.touch && o.x == 233 && o.y == 174 && o.keys == Down);
        for (int i = 0; i < 6; i++) step(w, W::kUp);
        CHECK(!step(w, 2, 0, 0, true).touch && w.active());  // (still sliding in: kept for later)
        CHECK(!step(w, 3).touch);
        o = step(w, 4);
        CHECK(o.touch && o.x == W::kBackX && o.y == W::kBackY);
        for (int i = 0; i < 6; i++) step(w, 4);
        CHECK(step(w, 4, B, B).keys == 0);  // (the map's B is the pointer's)
    }
    {  // a map opened in play is left alone, and so is everything while a finger or a message is there
        W w;
        CHECK(!step(w, 4, 0, 0, true).touch && !w.active());
        step(w, W::kUp);
        const W::Out o = step(w, W::kUp, B, B, false, true);
        CHECK(!o.touch && o.keys == 0);
    }
    {  // the Cyclone Slate: the same, and its Sea Chart button; the chart slides in through modes of its own
        W w;
        W::Out o = step(w, W::kSlate, B, B);
        CHECK(o.touch && o.x == W::kBackX && o.y == W::kBackY && o.keys == B);
        for (int i = 0; i < 6; i++) step(w, W::kSlate);
        o = step(w, W::kSlate, 0, 0, true);
        CHECK(o.touch && o.x == W::kMapX && o.y == W::kMapY);
        for (const uint32_t mode : {59u, 59u, 59u, 59u, 40u, 2u}) CHECK(step(w, mode).keys == 0 && w.active());
        o = step(w, W::kChartOpen, 0, 0, true);
        CHECK(o.touch && o.x == W::kBackX && o.y == W::kBackY);
        step(w, 1);
        CHECK(!step(w, W::kChartOpen, 0, 0, true).touch && !w.active());  // (the chart opened in play)
    }
    {  // the sprites not known: where the game has the buttons
        W w;
        const std::vector<ntr::ObjRect> none;
        const W::Out o = step(w, W::kUp, B, B, false, false, &none);
        CHECK(o.touch && o.x == W::kBackX && o.y == W::kBackY);
    }
}

static void test_main_menu() {
    CHECK(main_menu(1, false) && main_menu(2, true) && main_menu(3, false));  // start-up, the title, the file select
    CHECK(main_menu(3, true));                                                // (the course of the title just left)
    CHECK(!main_menu(0, false) && !main_menu(2, false) && !main_menu(6, false));  // loading, in the game, a battle
}

static void test_no_dizziness() {
    std::map<uint32_t, uint32_t> m{{kGameMode, 2}, {kLinkStates, 0x02100000}, {0x02100004, 0x02200000}, {0x02100010, 0x02300000},
                                   {0x02200020, 0x000F1234}, {0x02300010, 0x00065678}};
    const auto peek = [&](uint32_t a) { return m.count(a) ? m[a] : 0u; };
    const auto poke = [&](uint32_t a, uint32_t v) { m[a] = v; return true; };
    no_dizziness(peek, poke);
    CHECK(m[0x02200020] == 0x000F1234 && m[0x02300010] == 0x00005678);  // (the great spin's turns are its own)
    // The Swordsman's Scroll, as the game counts: two spins make 4, the third (3 or more) is the great spin, which
    // turns 15 times and adds 5; never dizzy (7), however many follow.
    const auto meter = [&] { return int(m[0x02300010] >> 16); };
    const auto add = [&](uint32_t n) { m[0x02300010] += n << 16; };
    m[0x02300014] = 0x0001000F;  // (filled by spins)
    for (int round = 0; round < 3; ++round) {
        m[0x02300010] = 0x00005678;
        for (int spin = 0; spin < 2; ++spin) {
            m[0x0220001C] = 5, add(2);
            no_dizziness(peek, poke);
        }
        CHECK(meter() == 4);
        m[0x0220001C] = round == 1 ? 8 : 7;
        for (uint32_t turn = 1; turn <= 15; ++turn) {
            m[0x02200020] = turn << 16;
            no_dizziness(peek, poke);
            CHECK(m[0x02200020] == turn << 16 && meter() == 0);
        }
        add(5);
        CHECK(meter() < 7);
        no_dizziness(peek, poke);
    }
    m[0x0220001C] = 6;  // (without the scroll: spin after spin)
    for (int spin = 0; spin < 10; ++spin) {
        add(2);
        CHECK(meter() < 7);
        no_dizziness(peek, poke);
    }
    m[0x02300014] = 0x0002000F, m[0x02300010] = 0x00025678;  // (rolls)
    no_dizziness(peek, poke);
    CHECK(m[0x02300010] == 0x00005678);
    m[0x02300010] = 0xFFFF5678;  // (-1: left alone)
    no_dizziness(peek, poke);
    CHECK(m[0x02300010] == 0xFFFF5678);
    m[kGameMode] = 3, m[0x02300010] = 0x00065678;  // (the file select)
    no_dizziness(peek, poke);
    CHECK(m[0x02300010] == 0x00065678);
    m[kGameMode] = 2, m[kLinkStates] = 0;
    no_dizziness(peek, poke);
    CHECK(m[0x02300010] == 0x00065678);
}

static void test_shout_cry() {
    ph::ShoutCry s;
    CHECK(!s.take());
    s.step(true);
    CHECK(s.take() && !s.take());  // (once)
    for (int i = 0; i < 10; i++) s.step(true);
    CHECK(!s.take());  // (held: not again)
    s.step(false), s.step(true);
    CHECK(!s.take());  // (too soon after the first)
    for (int i = 0; i < ph::ShoutCry::kApart; i++) s.step(false);
    s.step(true);
    for (int i = 0; i < ph::ShoutCry::kWait; i++) s.step(true);
    CHECK(!s.take());  // (the game was not running: dropped)
}

// The Bombchu's map by controller: the pointer on Link until it is moved, RT the pen as A, the D-pad to GO!.
static void test_chu_map() {
    using namespace ph::chumap;
    CHECK(!up(4) && up(11) && up(13) && !up(14));
    std::vector<ntr::ObjRect> objs(1);  // (sprites as logged: Link's picture, the boat's, then the two plates)
    CHECK(ntr::obj_rect(0x0059, 0x4078, 0x4404, objs[0]));
    Seen s = look(objs);
    CHECK(s.link && s.link_x == 128 && s.link_y == 97 && !s.asks);
    CHECK(ntr::obj_rect(0x00a5, 0x405f, 0xbcb0, objs[0]) && !look(objs).link);
    objs.resize(2);
    CHECK(ntr::obj_rect(0x408c, 0xc03b, 0x00b2, objs[0]) && ntr::obj_rect(0x408c, 0xc083, 0x10c1, objs[1]) && look(objs).asks);
    objs.pop_back();
    CHECK(!look(objs).asks);
    ChuMap m;
    ChuMap::In in;
    in.on = true, in.seen.link = true, in.seen.link_x = 100, in.seen.link_y = 80;
    in.rt = 1.0f;  // (held as the map comes up: no line yet, and the pointer still goes to Link)
    ChuMap::Out o = m.step(in);
    CHECK(o.move && o.x == 100 && o.y == 80 && !o.a);
    in.seen.link_y = 90;  // (the map still scrolls: with it)
    CHECK(m.step(in).y == 90 && !m.step(in).a);
    in.rt = 0;
    CHECK(m.step(in).move);
    in.rt = 1.0f;  // pulled again: the pen, and the pointer is the player's from here
    o = m.step(in);
    CHECK(o.a && o.a_pressed && !o.move);
    o = m.step(in);
    CHECK(o.a && !o.a_pressed && !o.move);
    in.rt = 0;
    o = m.step(in);
    CHECK(!o.a && !o.move && !o.keys);
    in.seen.asks = true;  // GO! or CANCEL: on GO! at once, the D-pad goes between them
    o = m.step(in);
    CHECK(o.move && o.x == kGoX && o.y == kGoY && o.keys == kDpad);
    CHECK(!m.step(in).move);
    in.held = in.pressed = kKeyRight;
    o = m.step(in);
    CHECK(o.move && o.x == kCancelX);
    in.pressed = 0;
    CHECK(!m.step(in).move);
    in.held = in.pressed = kKeyLeft;
    CHECK(m.step(in).x == kGoX);
    in.held = in.pressed = 0, in.rt = 1.0f;  // RT taps it
    o = m.step(in);
    CHECK(o.a && o.a_pressed && !o.move);
    in.seen.asks = false;  // CANCEL: back on Link, though RT is still down
    m.step(in);
    o = m.step(in);
    CHECK(o.move && o.x == 100);
    in.rt = 0, in.stick = 0.5f;  // the stick moves it: it stays the player's
    CHECK(!m.step(in).move);
    in.stick = 0;
    CHECK(!m.step(in).move);
    in.on = false;
    CHECK(!m.step(in).move);
    in.on = true;  // the map again: on Link again
    CHECK(m.step(in).move);
}

static void test_hero_mode() {
    using ph::hero::kHeartActorId;
    using ph::hero::scale_delta;
    using ph::hero::suppress_spawn;
    // Off: damage and healing untouched, heart spawns untouched.
    CHECK(scale_delta(-2, false) == -2);
    CHECK(scale_delta(-4, false) == -4);
    CHECK(scale_delta(4, false) == 4);
    CHECK(!suppress_spawn(kHeartActorId, false));
    // On: negative deltas doubled, zero/positive untouched, int16_t min clamped.
    CHECK(scale_delta(-1, true) == -2);
    CHECK(scale_delta(-2, true) == -4);
    CHECK(scale_delta(-6, true) == -12);
    CHECK(scale_delta(-20000, true) == -32768);
    CHECK(scale_delta(0, true) == 0);
    CHECK(scale_delta(4, true) == 4);
    CHECK(scale_delta(12, true) == 12);
    // Only recovery-heart ('HART') spawns are suppressed.
    CHECK(suppress_spawn(kHeartActorId, true));
    CHECK(kHeartActorId == 0x48415254u);
    CHECK(!suppress_spawn(0x464C414Cu, true));  // 'FLAL' arrows
    CHECK(!suppress_spawn(0x464C424Du, true));  // 'FLBM' bombs
    CHECK(!suppress_spawn(0u, true));
}

int main() {
    test_no_dizziness();
    test_hero_mode();
    test_shout_cry();
    test_main_menu();
    test_chu_map();
    test_sail();
    test_hurt();
    test_map_in_talk();
    test_back_arrow();
    test_talk_page();
    test_letter_slip();
    test_draw_spot();
    test_phantom_sphere();
    test_wall_picture();
    if (failures) {
        std::fprintf(stderr, "%d check(s) failed\n", failures);
        return 1;
    }
    std::puts("assist: all checks passed");
    return 0;
}
