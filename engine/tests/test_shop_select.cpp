// The shop's selector (frontend/src/shop_select.hpp): the highlight moved between the wares, A's tap where the game
// wants it, the keys kept from the game, and the shop's buttons after a pick.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <utility>
#include <vector>

#include "shop_select.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

using ntr::ChoiceBox;
using ntr::ShopSelect;
using ntr::ShopWare;

namespace {
ShopWare ware(uint32_t id, float x, float y) {
    ShopWare w;
    w.box = {x - 10, y - 10, x + 10, y + 10};
    w.tap_x = int(x), w.tap_y = int(y), w.id = id;
    return w;
}

// Phantom Hourglass's counter: five wares in a zigzag, back, front, back, front, back (left to right), drawn in any
// order.
std::vector<ShopWare> counter() {
    return {ware(0x30, 140, 80), ware(0x10, 60, 80), ware(0x20, 100, 110), ware(0x40, 180, 110), ware(0x50, 220, 80)};
}

uint32_t highlighted(const ShopSelect& s) { return s.highlighted_id(); }

void arm(ShopSelect& s, const std::vector<ShopWare>& w) {
    for (int i = 0; i < ShopSelect::kArmFrames + 1; i++) s.step(w, 0, 0);
}

void move() {
    const std::vector<ShopWare> w = counter();
    ShopSelect s;
    ShopSelect::Out o = s.step(w, 0, 0);
    CHECK(o.active && !o.touch);
    CHECK(highlighted(s) == 0x10);  // (the leftmost first)
    // Right: the next one across, front or back.
    s.step(w, ntr::KeyRight, ntr::KeyRight);
    CHECK(highlighted(s) == 0x20);
    s.step(w, 0, 0);
    s.step(w, ntr::KeyRight, ntr::KeyRight);
    CHECK(highlighted(s) == 0x30);
    s.step(w, ntr::KeyRight, 0);  // (held: one step a press)
    CHECK(highlighted(s) == 0x30);
    // Down: the nearest below (the front one to the right is as near as the one to the left: either).
    s.step(w, ntr::KeyDown, ntr::KeyDown);
    CHECK(highlighted(s) == 0x20 || highlighted(s) == 0x40);
    // Up from the front: back up.
    s.step(w, ntr::KeyUp, ntr::KeyUp);
    CHECK(highlighted(s) != 0x20 && highlighted(s) != 0x40);
    // The far right, then no further.
    for (int i = 0; i < 6; i++) s.step(w, 0, 0), s.step(w, ntr::KeyRight, ntr::KeyRight);
    CHECK(highlighted(s) == 0x50);
    // Nothing above the back row: it stays.
    s.step(w, ntr::KeyUp, ntr::KeyUp);
    CHECK(highlighted(s) == 0x50);
    // The stick: once per push, back to the middle before the next.
    s.step(w, 0, 0, -0.9f, 0.1f);
    CHECK(highlighted(s) == 0x40);
    s.step(w, 0, 0, -0.9f, 0.1f);
    CHECK(highlighted(s) == 0x40);
    s.step(w, 0, 0, 0, 0);
    s.step(w, 0, 0, -0.9f, 0.0f);
    CHECK(highlighted(s) == 0x30);
    // The move keys and A are the selector's: neither the pointer nor the game sees them.
    o = s.step(w, ntr::KeyLeft | ntr::KeyB, ntr::KeyLeft | ntr::KeyB);
    CHECK((o.keys & ntr::KeyLeft) && !(o.keys & ntr::KeyB));
}

void tap() {
    const std::vector<ShopWare> w = counter();
    ShopSelect s;
    // A mashed through the shopkeeper's words does not pick anything up at once.
    ShopSelect::Out o = s.step(w, ntr::KeyA, ntr::KeyA);
    CHECK(!o.touch && (o.keys & ntr::KeyA));
    o = s.step(w, 0, 0);
    o = s.step(w, ntr::KeyA, ntr::KeyA);
    CHECK(!o.touch);
    arm(s, w);
    s.step(w, ntr::KeyRight, ntr::KeyRight);
    s.step(w, 0, 0);
    o = s.step(w, ntr::KeyA, ntr::KeyA);
    CHECK(o.touch && o.x == 100 && o.y == 110);  // (where the game wants it)
    int down = 1;
    for (int i = 0; i < 10; i++) {
        o = s.step({}, ntr::KeyA, 0);  // (the wares gone as the thing is picked up: the tap still ends)
        down += o.touch ? 1 : 0;
        CHECK(o.keys & ntr::KeyA);  // (A held from the tap stays away from the game)
    }
    CHECK(down == ShopSelect::kTapFrames);
    s.step({}, 0, 0);
    for (int i = 0; i < ShopSelect::kLostFrames + 1; i++) o = s.step({}, 0, 0);
    CHECK(!o.active && !s.active());
    // A key held when the wares came is not a press.
    ShopSelect t;
    arm(t, {});
    o = t.step(w, ntr::KeyRight, 0);
    CHECK(o.keys & ntr::KeyRight);
}

void follow() {
    // The camera moves: the highlight stays on the same thing.
    std::vector<ShopWare> w = counter();
    ShopSelect s;
    s.step(w, 0, 0);
    s.step(w, ntr::KeyRight, ntr::KeyRight);
    CHECK(highlighted(s) == 0x20);
    for (ShopWare& x : w) x.box.x0 += 30, x.box.x1 += 30;
    s.step(w, 0, 0);
    CHECK(highlighted(s) == 0x20);
    // It goes (sold, picked up): the nearest one to where it was.
    std::vector<ShopWare> less;
    for (const ShopWare& x : w)
        if (x.id != 0x20) less.push_back(x);
    s.step(less, 0, 0);
    CHECK(highlighted(s) == 0x10 || highlighted(s) == 0x30);
    ChoiceBox b;
    CHECK(s.highlighted(b));
    // Gone a frame or two is not the end.
    s.step({}, 0, 0);
    CHECK(s.active());
}

void buttons() {
    // A ware picked up: the wares go, the Buy and Quit buttons come - a new set: the leftmost, A not at once.
    ShopSelect s;
    arm(s, counter());
    ShopWare buy = ware(0x90, 100, 180), quit = ware(0x91, 160, 180);
    buy.flat = quit.flat = true;
    const std::vector<ShopWare> b{quit, buy};
    ShopSelect::Out o = s.step(b, ntr::KeyA, ntr::KeyA);
    CHECK(highlighted(s) == 0x90 && s.highlighted_flat() && !o.touch);
    for (int i = 0; i < 120; i++) CHECK(!s.step(b, i % 8 ? 0u : ntr::KeyA, i % 8 ? 0u : ntr::KeyA).touch);  // (mashed: never Buy)
    arm(s, b);
    s.step(b, ntr::KeyRight, ntr::KeyRight);
    CHECK(highlighted(s) == 0x91);
    o = s.step(b, ntr::KeyA, ntr::KeyA);
    CHECK(o.touch && o.x == 160 && o.y == 180);
    // B: the button furthest right (Quit), wherever the highlight is; with no button up it is not the selector's.
    ShopSelect q;
    arm(q, b);
    o = q.step(b, ntr::KeyB, ntr::KeyB);
    CHECK(o.touch && o.x == 160 && o.y == 180 && (o.keys & ntr::KeyB));
    ShopSelect n;
    arm(n, counter());
    o = n.step(counter(), ntr::KeyB, ntr::KeyB);
    CHECK(!o.touch && !(o.keys & ntr::KeyB));
    // The wares' Quit with them, below: Down from a ware reaches it.
    std::vector<ShopWare> w = counter();
    w.push_back(quit);
    ShopSelect t;
    t.step(w, 0, 0);
    t.step(w, ntr::KeyDown, ntr::KeyDown);
    t.step(w, 0, 0);
    t.step(w, ntr::KeyDown, ntr::KeyDown);
    CHECK(highlighted(t) == 0x91);
}

// The Single layout's shop page: the wares in a list, the buttons only named below it.
void list() {
    ShopWare buy = ware(0x90, 100, 180), quit = ware(0x91, 160, 180);
    buy.flat = quit.flat = true;
    std::vector<ShopWare> w = counter();
    w.push_back(quit);
    ShopSelect s;
    const auto press = [&](const std::vector<ShopWare>& now, uint32_t key) {
        const ShopSelect::Out o = s.step(now, key, key, 0, 0, true);
        for (int i = 0; i < ShopSelect::kTapFrames; i++) s.step(now, 0, 0, 0, 0, true);
        return o;
    };
    arm(s, w);
    // Down: every ware in its turn, then no further (not the Quit button).
    for (const uint32_t id : {0x20u, 0x30u, 0x40u, 0x50u, 0x50u}) {
        press(w, ntr::KeyDown);
        CHECK(highlighted(s) == id);
    }
    for (const uint32_t id : {0x40u, 0x30u, 0x20u, 0x10u, 0x10u}) {
        press(w, ntr::KeyUp);
        CHECK(highlighted(s) == id);
    }
    press(w, ntr::KeyDown);
    ShopSelect::Out o = press(w, ntr::KeyA);
    CHECK(o.touch && o.x == 100 && o.y == 110);
    o = press(w, ntr::KeyB);
    CHECK(o.touch && o.x == 160 && o.y == 180);
    // One held up: A is Buy whatever was pressed before, B puts it back.
    const std::vector<ShopWare> b{quit, buy};
    for (int i = 0; i < ShopSelect::kArmFrames + 1; i++) s.step(b, 0, 0, 0, 0, true);
    press(b, ntr::KeyRight);
    press(b, ntr::KeyDown);
    o = press(b, ntr::KeyA);
    CHECK(o.touch && o.x == 100 && o.y == 180);
    o = press(b, ntr::KeyB);
    CHECK(o.touch && o.x == 160 && o.y == 180);
}

// A Quit button the game marks (Spirit Tracks: Quit left of Buy): B taps it, not the button furthest right.
void marked_quit() {
    ShopWare quit = ware(0x91, 100, 180), buy = ware(0x90, 160, 180);
    quit.flat = buy.flat = quit.quit = true;
    std::vector<ShopWare> w = counter();
    w.push_back(quit);
    ShopSelect s;
    arm(s, w);
    ShopSelect::Out o = s.step(w, ntr::KeyB, ntr::KeyB);
    CHECK(o.touch && o.x == 100 && o.y == 180);
    // One picked up: the buttons alone, a new set (a Quit of its own). The highlight starts on Buy, not the marked
    // Quit left of it: A buys, B still quits.
    for (int i = 0; i < ShopSelect::kTapFrames; i++) s.step(w, 0, 0);
    ShopWare quit2 = quit;
    quit2.id = 0x92;
    const std::vector<ShopWare> b{quit2, buy};
    for (int i = 0; i < ShopSelect::kArmFrames + 1; i++) s.step(b, 0, 0);
    CHECK(highlighted(s) == 0x90);
    o = s.step(b, ntr::KeyA, ntr::KeyA);
    CHECK(o.touch && o.x == 160 && o.y == 180);
    for (int i = 0; i < ShopSelect::kTapFrames; i++) s.step(b, 0, 0);
    o = s.step(b, ntr::KeyB, ntr::KeyB);
    CHECK(o.touch && o.x == 100 && o.y == 180);
}

// The wares' pictures: kept once the counter is at rest, not while one is held up; one sold: kept again.
void pictures() {
    using ntr::ShopPictures;
    std::vector<ShopPictures::Ware> w{{1, 2, {60, 80, 80, 110}}, {2, 5, {90, 80, 110, 110}}, {3, 9, {200, 80, 220, 110}}};
    ShopPictures p;
    const auto settle = [&](bool have) {
        int kept = 0;
        for (int i = 0; i < ShopPictures::kSettle + 1; i++) kept += p.frame(true, w, have || kept > 0);
        return kept;
    };
    for (int i = 0; i < 40; i++) CHECK(!p.frame(false, w, false));  // (the camera moves in)
    CHECK(!p.find(1, 2));
    for (int i = 0; i < ShopPictures::kSettle - 1; i++) CHECK(!p.frame(true, w, false));
    CHECK(p.frame(true, w, false) && p.find(1, 2) && p.find(2, 5));
    int again = 0;  // (the same counter: again now and then, the shop may have been fading in)
    for (int i = 0; i < ShopPictures::kAgain * 3; i++) again += p.frame(true, w, true);
    CHECK(again == 3);
    for (int i = 0; i < 40; i++) CHECK(!p.frame(false, w, true));  // (one held up: the picture stays)
    CHECK(p.find(1, 2));
    // Wider than the touch box, to halfway to the next ware (15 each side), or to the tile's shape.
    const ChoiceBox a = *p.find(1, 2), c = *p.find(3, 9);
    const auto near = [](float x, float y) { return std::fabs(x - y) < 0.01f; };
    CHECK(near(a.x0, 55) && near(a.x1, 85) && near(a.y0, 74) && near(a.y1, 116));
    CHECK(near(c.x0, 210 - 26.25f) && near(c.x1, 210 + 26.25f));
    // Widescreen or not, a picture is cut round the touch box itself (Mercay's bombs and purple potion as measured, the
    // same at 4:3, 16:9 and 21:9).
    {
        std::vector<ShopPictures::Ware> m{{1, 2, {44, 34, 92, 82}}, {2, 5, {104, 34, 153, 82}}, {3, 9, {165, 34, 213, 82}}};
        ShopPictures q;
        for (int i = 0; i < ShopPictures::kSettle; i++) q.frame(true, m, false);
        for (const auto& ware : m) {
            const ChoiceBox* c = q.find(ware.id, ware.item);
            CHECK(c && near(c->cx(), ware.box.cx()) && c->x0 <= ware.box.x0 && c->x1 >= ware.box.x1);
        }
    }
    w[1].item = 1;  // (sold: no picture of what was there, then one of the counter as it is)
    for (int i = 0; i < 3; i++) p.frame(false, w, true);
    CHECK(!p.find(2, 1) && settle(true) == 1 && p.find(2, 1) && !p.find(2, 5));
    for (int i = 0; i < 3; i++) p.frame(false, w, true);
    CHECK(settle(false) == 1);  // (the picture lost, as with Android's GL context: again)
    p.reset();
    CHECK(!p.find(1, 2));
}

// Every ware and button is reached from every other with the four directions, whichever of the wares are sold. The
// counters as measured at rest (DS pixels), each with its Quit below: three wares at the back, two in front between them.
void reach() {
    struct Counter {
        const char* where;
        std::vector<ChoiceBox> wares;
        ChoiceBox quit;
    };
    const auto st = [](float x, float y) { return ChoiceBox{x - 20, y - 20, x + 20, y + 20}; };
    const std::vector<Counter> counters{
        {"ST: Castle Town, Whittleton, Papuchia, the Goron Village, Beedle",
         {st(67, 59), st(128, 59), st(188, 59), st(95, 119), st(160, 119)}, {86, 160, 170, 184}},
        {"PH: Mercay, Molida, Goron Island",
         {{44, 34, 92, 82}, {104, 34, 153, 82}, {165, 34, 213, 82}, {70, 92, 122, 144}, {135, 92, 187, 144}},
         {88, 162, 169, 192}},
        {"PH: Beedle, Masked Beedle",
         {{48, 34, 97, 82}, {109, 34, 158, 82}, {170, 34, 218, 82}, {75, 92, 127, 144}, {140, 92, 192, 144}},
         {88, 162, 169, 192}},
    };
    const std::pair<int, int> ways[] = {{-1, 0}, {1, 0}, {0, -1}, {0, 1}};
    for (const Counter& c : counters) {
        for (unsigned there = 0; there < 1u << c.wares.size(); there++) {
            std::vector<ShopWare> w;
            const auto add = [&](const ChoiceBox& b, bool button) {
                ShopWare s;
                s.box = b, s.id = uint32_t(w.size() + 1), s.flat = s.quit = button;
                w.push_back(s);
            };
            for (size_t i = 0; i < c.wares.size(); i++)
                if (there >> i & 1) add(c.wares[i], false);
            add(c.quit, true);
            for (int from = 0; from < int(w.size()); from++) {
                std::vector<int> seen{from};
                for (size_t i = 0; i < seen.size(); i++)
                    for (const auto& d : ways) {
                        const int to = ShopSelect::next(w, seen[i], d.first, d.second);
                        if (std::find(seen.begin(), seen.end(), to) == seen.end()) seen.push_back(to);
                    }
                if (seen.size() != w.size())
                    std::fprintf(stderr, "%s: wares %x: %d of %d from %d\n", c.where, there, int(seen.size()),
                                 int(w.size()), from);
                CHECK(seen.size() == w.size());
            }
            // Right goes through all the wares, and not to Quit.
            if (there + 1 == 1u << c.wares.size()) {
                int i = 0;
                for (const int id : {4, 2, 5, 3, 3}) {
                    i = ShopSelect::next(w, i, 1, 0);
                    CHECK(int(w[size_t(i)].id) == id);
                }
            }
        }
    }
    // One picked up: Quit and Buy side by side, either way round.
    ShopWare buy = ware(0x90, 70, 177), quit = ware(0x91, 186, 177);
    buy.flat = quit.flat = quit.quit = true;
    const std::vector<ShopWare> b{buy, quit};
    CHECK(ShopSelect::next(b, 0, 1, 0) == 1 && ShopSelect::next(b, 1, -1, 0) == 0);
}
}  // namespace

// The list's order: the counter's at rest, kept while a ware is held up; by place for a ware not seen at rest.
void order() {
    using Rows = std::vector<ShopWare>;
    const auto row = [](uint32_t id, float x) {
        ShopWare w;
        w.id = id, w.box = {x, 40, x + 40, 80};
        return w;
    };
    const auto is = [](const Rows& r, std::vector<uint32_t> ids) {
        if (r.size() != ids.size()) return false;
        for (size_t i = 0; i < ids.size(); i++)
            if (r[i].id != ids[i]) return false;
        return true;
    };
    ntr::WareOrder o;
    Rows r{row(3, 110), row(1, 40), row(2, 70)};
    o.sort(r, false);
    CHECK(is(r, {1, 2, 3}));  // (nothing known yet: by place)
    o.sort(r, true);
    CHECK(is(r, {1, 2, 3}));
    r = {row(1, 40), row(2, 150), row(3, 110)};  // (2 held up, right of 3)
    o.sort(r, false);
    CHECK(is(r, {1, 2, 3}));
    r = {row(1, 40), row(9, 70), row(3, 110)};  // (2 sold, its sign in its place)
    o.sort(r, false);
    CHECK(is(r, {1, 9, 3}));
    o.sort(r, true);
    r = {row(1, 150), row(9, 70), row(3, 110)};
    o.sort(r, false);
    CHECK(is(r, {1, 9, 3}));
    o.reset();
    o.sort(r, false);
    CHECK(is(r, {9, 3, 1}));
}

// A direction held as the shop closes (its Quit tapped) walks Link again at once; the A still held is not his.
void held_through_closing() {
    const std::vector<ShopWare> w = counter();
    ShopSelect s;
    arm(s, w);
    const uint32_t both = ntr::KeyDown | ntr::KeyA;
    CHECK(s.step(w, both, both).keys == both);
    ShopSelect::Out o;
    for (int i = 0; i < ShopSelect::kTapFrames + ShopSelect::kLostFrames + 2; i++) o = s.step({}, both, 0);
    CHECK(!o.active && o.keys == ntr::KeyA);
    CHECK(s.step({}, ntr::KeyDown, 0).keys == 0);
}

int main() {
    held_through_closing();
    move();
    reach();
    tap();
    follow();
    buttons();
    list();
    marked_quit();
    pictures();
    order();
    if (failures == 0) std::printf("test_shop_select: all passed\n");
    return failures == 0 ? 0 : 1;
}
