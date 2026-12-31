// Free sailing (ph_sailing.hpp) and the sea chart's autopilot (ph_sea_chart.hpp): the game's route object, the helm,
// setting off, the harbours and the way round land.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

#include "ph_fog.hpp"
#include "ph_sailing.hpp"
#include "ph_sea_calls.hpp"
#include "ph_sea_chart.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

using namespace ph::sailing;
namespace sc = ph::seachart;
constexpr float kDeg = kPi / 180;
static bool near(float a, float b, float e = 0.02f) { return std::fabs(a - b) <= e; }
static bool same_way(float a, float b, float e = 0.02f) { return std::fabs(wrap_angle(a - b)) <= e; }

struct Memory {
    std::map<uint32_t, uint32_t> m;
    Peek peek = [this](uint32_t a) { return m.count(a) ? m[a] : 0u; };
    Poke poke = [this](uint32_t a, uint32_t v) { return m[a] = v, true; };
};

static void test_route() {
    const Addresses usa = addresses_for(ph::Release::Usa);
    const Addresses kr = addresses_for(ph::Release::Korea);
    CHECK(kr.known() && kr.route == 0x02190390u && kr.player_pos == usa.player_pos && kr.player_angle == usa.player_angle);
    const Addresses eu = addresses_for(ph::Release::Europe);
    CHECK(usa.known() && eu.known() && eu.route == usa.route + 0x80 && !addresses_for(ph::Release::Unknown).known());
    // As the game has it (a save at sea: 15 points, on the way to the second).
    Memory mem;
    CHECK(!read_route(usa, mem.peek).ok);
    mem.m = {{0x0218EE9C, 0x021F8F74}, {0x021F8F78, 0x021F8FCC}, {0x021F8F7C, 0x021F9BDC}, {0x021F8F80, 0x0001000E}};
    const Route r = read_route(usa, mem.peek);
    CHECK(r.ok && r.last == 14 && r.next == 1 && r.points == 0x021F8FCC);
    mem.m[0x021F8F80] = 0xFFFF0000;
    CHECK(read_route(usa, mem.peek).next == -1);
    // The lever's sprite a cyclone left behind, with no route: no lever. Sailing, or no route known: as read.
    const ph::boat::Readback on{true, true, true};
    const auto after = ph::sailing::lever_with_route(on, read_route(usa, mem.peek));
    CHECK(after.valid && !after.lever && !after.going);
    CHECK(ph::sailing::lever_with_route(on, r).lever && ph::sailing::lever_with_route(on, r).going);
    CHECK(ph::sailing::lever_with_route(on, Route{}).lever);
    const Point p[3] = {{128.7f, 96.5f}, {129.7f, 96.5f}, {129.7f, 94.5f}};
    CHECK(write_route(r, p, 3, mem.poke));
    CHECK(mem.m[0x021F8F80] == 0x00010002);
    CHECK(int32_t(mem.m[0x021F8FCC + 12]) == 4096 && int32_t(mem.m[0x021F8FCC + 24 + 8]) == -8192);
    CHECK(!write_route(r, p, 1, mem.poke) && !write_route(Route{}, p, 3, mem.poke));
    // Something else there: nothing is written.
    mem.m[0x021F8F7C] = 0x021F9000;
    CHECK(!read_route(usa, mem.peek).ok);
    // The chart and the sea: lines drawn at x 160 and y 60 were kept at these places.
    CHECK(near(to_chart(128256, 0).x, 160, 0.5f) && near(to_chart(0, -148992).y, 60, 0.5f));
    CHECK(near(to_chart(world_x(37), world_z(91)).x, 37) && near(to_chart(world_x(37), world_z(91)).y, 91));
}

static void test_camera() {
    Memory mem;
    const uint32_t cam = 0x021B6CBC;
    CHECK(same_way(camera_heading(cam, mem.peek), kPi));  // (0: north)
    mem.m[cam + 0x224] = 0x47A01234;  // (measured: the view along -79.3 degrees)
    CHECK(same_way(camera_heading(cam, mem.peek), -79.3f * kDeg));
    for (const float h : {0.0f, 90.0f, 179.0f, -120.0f}) {
        turn_camera(cam, h * kDeg, mem.peek, mem.poke);
        CHECK(same_way(camera_heading(cam, mem.peek), h * kDeg));
        CHECK((mem.m[cam + 0x224] & 0xFFFF) == 0x1234 && mem.m[cam + 0x228] >> 16 == mem.m[cam + 0x224] >> 16);
    }
}

// A ship as the game's: turns at most 0.75 degrees a frame toward the route, stands still while it is far off its bow.
struct Ship {
    Point at{120, 125};
    float bow = kPi;
    void follow(const Point& to) {
        const float off = wrap_angle(std::atan2(to.x - at.x, to.y - at.y) - bow);
        bow = wrap_angle(bow + std::clamp(off, -0.75f * kDeg, 0.75f * kDeg));
        if (std::fabs(off) < 80 * kDeg) at.x += std::sin(bow) * 0.0325f, at.y += std::cos(bow) * 0.0325f;
    }
};

static void test_helm() {
    Helm h;
    Ship ship;
    float view = kPi;
    const auto run = [&](float sx, float sy, int frames, bool looking = false) {
        Helm::Out o;
        for (int i = 0; i < frames; i++) {
            o = h.step({true, sx, sy, ship.at, view, looking});
            if (o.steer) ship.follow(o.route[1]);
            else ship.follow({ship.at.x, ship.at.y - 2});
            if (o.turn_view) view = o.view;
        }
        return o;
    };
    // The player's own route is left alone until the stick is pushed.
    CHECK(!run(0, 0, 30).steer && !run(0.1f, 0, 5).steer && !h.engaged());
    // Up: away from the view. Then a quarter turn right (east, the view looking north) with the view held still.
    CHECK(run(0, -1, 60, true).steer && same_way(ship.bow, kPi));
    run(1, 0, 240, true);
    CHECK(same_way(ship.bow, 90 * kDeg, 0.03f) && same_way(view, kPi));
    // Let go: straight on, and the view comes round behind.
    run(0, 0, 400);
    CHECK(same_way(ship.bow, 90 * kDeg, 0.06f) && same_way(view, 90 * kDeg, 0.1f));
    // The ship never has to stop, however far it is to turn.
    Point was = ship.at;
    for (int i = 0; i < 400; i++) {
        run(0, 1, 1);
        CHECK(std::hypot(ship.at.x - was.x, ship.at.y - was.y) > 0.03f);
        was = ship.at;
    }
    CHECK(same_way(ship.bow, -90 * kDeg, 0.15f));  // (round, and not on and on)
    // The route never runs out: always ahead.
    const Helm::Out o = run(0, 0, 1);
    CHECK(std::hypot(o.route[3].x - ship.at.x, o.route[3].y - ship.at.y) > 5);
    // Off the lever (the chart, a scene) nothing is written, and it steers on after.
    CHECK(!h.step({false, 1, 0, ship.at, view, false}).steer && h.engaged());
    h.release();
    CHECK(!run(0, 0, 1).steer);
    // The autopilot's route is not touched, but the view follows the ship.
    const Helm::Out a = h.step({true, 0, 0, ship.at, h.course() + 1, false, true});
    CHECK(!a.steer && a.turn_view && !h.engaged());
}

static void test_reverse() {
    const Addresses usa = addresses_for(ph::Release::Usa);
    Memory mem;
    mem.m[0x027E0FAC] = 0x12344000;
    CHECK(same_way(ship_heading(usa, mem.peek), 90 * kDeg));
    turn_ship(usa, -90 * kDeg, mem.peek, mem.poke);
    CHECK(mem.m[0x027E0FAC] == 0x1234C000 && same_way(ship_heading(usa, mem.peek), -90 * kDeg));

    Reverse r;
    Reverse::In in;
    in.ready = true, in.ship = {100, 100}, in.heading = kPi;  // (looking north)
    const auto run = [&](bool hold, float x, int frames) {
        bool moved = false;
        for (int i = 0; i < frames; i++) {
            in.hold = hold, in.steer_x = x;
            const Reverse::Out o = r.step(in);
            if (o.move) in.ship = o.ship, in.heading = o.heading, moved = true;
        }
        return moved;
    };
    // A tap of Stop only stops. Nor does it back up while the ship still glides.
    CHECK(!run(true, 0, 10) && !run(false, 0, 30));
    for (int i = 0; i < 60; i++) {
        in.hold = true, in.ship.y -= 0.01f;
        CHECK(!r.step(in).move);
    }
    // Held: straight back, and it stops soon after.
    const Point from = in.ship;
    CHECK(run(true, 0, 200) && near(in.ship.x, from.x) && in.ship.y > from.y + 3 && same_way(in.heading, kPi));
    const float y = in.ship.y;
    run(false, 0, 60);
    CHECK(!r.on() && in.ship.y - y < 0.5f && !run(false, 0, 30));
    // The stern goes to the stick's side.
    const Point was = in.ship;
    run(true, 1, 200);
    CHECK(in.ship.x > was.x + 1 && std::sin(in.heading) < -0.5f);
    // Not under way, with the chart up, or where it may not go; and on again once it may.
    in.ready = false;
    CHECK(!run(true, 0, 60) && !r.on());
    in.ready = true, in.clear = [](Point, Point) { return false; };
    CHECK(!run(true, 0, 60));
    in.clear = {};
    CHECK(run(true, 0, 2));

    // Land behind, the sea's edge, and a harbour (the Isle of Gust, 137,133): only away from them.
    std::vector<uint32_t> px(256 * 192, 0xFF6AA0B8);
    for (int py = 60; py < 80; py++)
        for (int x = 60; x < 80; x++) px[size_t(py * 256 + x)] = 0xFF507830;
    sc::Water w;
    CHECK(!w.land(70, 70) && sc::may_back_up(1, w, {70, 85}, {70, 84.9f}));  // (no chart: not known)
    w.build(px.data(), 256);
    CHECK(w.land(70, 70) && !w.land(90, 70) && !w.land(-1, 70) && !w.land(300, 70));
    CHECK(!sc::may_back_up(1, w, {70, 83}, {70, 82.9f}) && sc::may_back_up(1, w, {70, 83}, {70, 83.1f}));
    CHECK(sc::may_back_up(1, w, {70, 90}, {70, 89.9f}));
    CHECK(!sc::may_back_up(1, w, {200, 171}, {200, 171.1f}) && sc::may_back_up(1, w, {200, 171}, {200, 170.9f}));
    CHECK(!sc::may_back_up(1, w, {21, 120}, {20.9f, 120}) && !sc::may_back_up(1, w, {236, 120}, {236.1f, 120}));
    CHECK(!sc::may_back_up(1, w, {130, 133}, {130.1f, 133}) && sc::may_back_up(1, w, {130, 133}, {129.9f, 133}));
    CHECK(sc::may_back_up(0, w, {130, 133}, {130.1f, 133}));  // (another sea's)
}

static void test_launch() {
    Launch l;
    Launch::In in;
    CHECK(!l.step(in).on && !l.busy());
    in.deck = true, in.ship = {114, 111}, in.heading = kPi;
    l.ask();
    ntr::TouchPoint t = l.step(in);
    CHECK(t.on && t.x == 240 && t.y == 183);  // Route
    for (int i = 0; i < 20; i++) t = l.step(in);
    CHECK(!t.on);
    in.deck = false, in.chart = true;
    int down = 0, first_y = 0, last_y = 0;
    bool go = false;
    for (int i = 0; i < 120 && !go; i++) {
        t = l.step(in);
        if (!t.on) continue;
        if (t.x == Launch::kGoX && t.y == Launch::kGoY) go = true;
        else down++, last_y = t.y, first_y = first_y ? first_y : t.y;
    }
    CHECK(go && down >= 8 && first_y >= 108 && last_y == 97);  // (a line north from the ship)
    in.chart = false, in.deck = in.lever = true;
    l.step(in);
    CHECK(!l.busy() && l.started() && !l.started());
    // The player's own touch, or nothing coming of it, ends it.
    l.ask(), in.lever = false, in.player = true;
    CHECK(!l.step(in).on && !l.busy() && !l.started());
    l.ask(), in.player = false;
    for (int i = 0; i < Launch::kGiveUp + 5; i++) l.step(in);
    CHECK(!l.busy() && !l.started());
    // A touch once GO! is pressed does not take the ship from the helm: it has set off. With the chart still up long
    // after, GO! was missed: the player draws.
    const auto to_go = [&] {
        in = {}, in.deck = true, in.ship = {114, 111}, in.heading = kPi;
        l.ask(), l.step(in);
        in.deck = false, in.chart = true;
        int taps = 0;
        for (int i = 0; i < 150 && taps < Launch::kTap; i++) {
            const ntr::TouchPoint p = l.step(in);
            taps += p.on && p.x == Launch::kGoX && p.y == Launch::kGoY;
        }
        l.step(in);
        return taps == Launch::kTap && l.busy();
    };
    CHECK(to_go());
    in.player = true;
    for (int i = 0; i < 40; i++) l.step(in);
    in.chart = false, in.deck = true, l.step(in);
    CHECK(l.busy());
    in.lever = true, l.step(in);
    CHECK(!l.busy() && l.started());
    CHECK(to_go());
    in.player = true;
    for (int i = 0; i < Launch::kLeave + 2; i++) l.step(in);
    CHECK(!l.busy() && !l.started());
    // At the sea's edge, or by land, the line goes where there is water.
    CHECK(clear_way({114, 176}, 0, 14, {}).y < 0.1f);
    CHECK(clear_way({100, 100}, kPi, 14, [](int, int y) { return y > 98; }).y > -0.2f);
}

static void test_chart() {
    CHECK(sc::harbours().size() == 16);
    for (int sea = 0; sea < 4; sea++) {
        // Every harbour of the sea in turn, and round.
        const int first = sc::next_harbour(sea, 0, 96, 1);
        int at = first, n = 0;
        do {
            const sc::Harbour& h = sc::harbours()[size_t(at)];
            CHECK(h.sea == sea && sc::harbour_at(sea, float(h.x), float(h.y)) == at);
            CHECK(sc::next_harbour(sea, float(h.x), float(h.y), -1) != at);
            at = sc::next_harbour(sea, float(h.x), float(h.y), 1), n++;
        } while (at != first && n < 20);
        CHECK(n == (sea == 0 ? 5 : sea == 3 ? 3 : 4));
    }
    CHECK(sc::harbour_at(1, 137 + 5, 133 - 5) == sc::harbour_at(1, 137, 133) && sc::harbour_at(1, 100, 100) == -1);
    CHECK(sc::harbour_at(0, 137, 133) == -1);  // (another sea's)

    sc::Click c;
    CHECK(c.step(1, true, 138, 132) == -1 && c.step(1, true, 139, 132) == -1);
    CHECK(sc::harbours()[size_t(c.step(1, false, 0, 0))].x == 137);
    c.step(1, true, 137, 133), c.step(1, true, 150, 133);  // a line drawn
    CHECK(c.step(1, false, 150, 133) == -1);
}

static void test_way() {
    // A sea with a wall down the middle, open only at the bottom.
    std::vector<uint32_t> px(256 * 192, 0xFF6AA0B8);
    for (int y = 0; y < 150; y++)
        for (int x = 124; x < 130; x++) px[size_t(y * 256 + x)] = 0xFF507830;
    sc::Water w;
    CHECK(!w.known() && w.way({50, 50}, {200, 50}).empty());
    w.build(px.data(), 256);
    CHECK(w.known() && w.open(50, 50) && !w.open(126, 60) && !w.open(2, 2));
    const auto way = w.way({50, 50}, {200, 50});
    CHECK(way.size() > 10 && int(way.size()) <= kRoutePoints);
    if (way.size() < 2) return;
    const Point end = way[way.size() - 2];  // (then one past it, the same way on)
    CHECK(near(way.front().x, 50) && near(end.x, 200) && near(end.y, 50));
    CHECK(near(std::hypot(way.back().x - end.x, way.back().y - end.y), sc::Water::kPast));
    float low = 0;
    for (size_t i = 1; i + 1 < way.size(); i++) {
        CHECK(std::hypot(way[i].x - way[i - 1].x, way[i].y - way[i - 1].y) < 8);
        CHECK(w.open(int(way[i].x), int(way[i].y)));
        low = std::max(low, way[i].y);
    }
    CHECK(low > 150 && low < 170);
    // Open water: straight there.
    const auto direct = w.way({40, 40}, {40, 120});
    for (const Point& p : direct) CHECK(near(p.x, 40, 1.5f));
    // Shut in: none.
    for (int y = 150; y < 192; y++)
        for (int x = 124; x < 130; x++) px[size_t(y * 256 + x)] = 0xFF507830;
    w.build(px.data(), 256);
    CHECK(w.way({50, 50}, {200, 50}).empty());
}

// The fog's gates (ph_fog.hpp), with the game's count played by hand: gate i is the line x = 1000 * (i + 1).
static void test_fog() {
    constexpr uint32_t kObj = 0x02200000, kShipAt = 0x02201000, kX = ph::fog::kShipPos;
    Memory mem;
    ph::fog::Gates g;
    const auto count = [&] { return int(mem.m[kObj + ph::fog::kGates] >> 8 & 0xFF); };
    const auto place = [&](int32_t x) { mem.m[kX] = uint32_t(x); };
    const auto reset = [&](int32_t x) {
        mem.m.clear(), g = {};
        mem.m[ph::fog::kShip] = kShipAt, mem.m[kObj + ph::fog::kGates] = 7, place(x);
    };
    // A frame of the game: the ship sails `dx`, and the count as the game does it (0x0214F954).
    const auto frame = [&](int32_t dx) {
        const int32_t from = int32_t(mem.m[kX]);
        mem.m[kShipAt + 0x14] = uint32_t(from), place(from + dx);
        g.before(kObj, mem.peek, mem.poke);
        const int32_t a = int32_t(mem.m[kShipAt + 0x14]), b = int32_t(mem.m[kX]);
        int n = count();
        for (int i = 0; i < 7 && n != 7; i++) {
            const int32_t at = 1000 * (i + 1);
            if ((a < at) == (b < at)) continue;
            if (n == i) n++;
            else if (!(n == 1 && i == 0)) n = 0;
        }
        mem.poke(kObj + ph::fog::kGates, 7u | uint32_t(n) << 8);
        const int said = g.after(kObj, mem.peek, mem.poke);
        CHECK(int32_t(mem.m[kShipAt + 0x14]) == from);  // (the game's word is as it was)
        return said;
    };
    const auto astern = [&](int32_t dx, int frames) {
        for (int i = 0; i < frames; i++) place(int32_t(mem.m[kX]) - dx), g.backed(), frame(0);
    };
    // As the game sails it: each gate once, and said once.
    reset(0);
    int said = 0;
    for (int i = 0; i < 80; i++) said += frame(100) >= 0;
    CHECK(count() == 7 && said == 7);
    // Moved on between the frames, as fast again (2x) and half as fast (1.5x), from many starting points.
    for (const int32_t more : {100, 50})
        for (int32_t from = 0; from < 200; from += 7) {
            reset(from);
            for (int i = 0; i < 80; i++) frame(100), place(int32_t(mem.m[kX]) + more);
            CHECK(count() == 7);
        }
    // Astern over the last two gates and on again; astern over none; out over the first one.
    reset(50);
    for (int i = 0; i < 35; i++) frame(100);
    CHECK(count() == 3);
    astern(90, 5);
    CHECK(count() == 3);
    astern(90, 13);
    CHECK(count() == 1);
    for (int i = 0; i < 60; i++) frame(100);
    CHECK(count() == 7);
    reset(50);
    for (int i = 0; i < 12; i++) frame(100);
    astern(90, 8);
    CHECK(count() == 0);
    // The game's own rule stands: a gate sailed over again starts the count anew.
    reset(50);
    for (int i = 0; i < 22; i++) frame(100);
    CHECK(count() == 2);
    for (int i = 0; i < 4; i++) frame(-100);
    CHECK(count() == 0);
    // A jump (sent back, a warp, a state loaded) is no way sailed: the gates between do not count.
    reset(50);
    frame(100), place(2500), frame(100);
    CHECK(count() == 0);
}

// Linebeck's calls (ph_sea_calls.hpp): only the five about sailing are left out, and only with Free sailing.
static void test_calls() {
    using namespace ph::seacalls;
    int n = 0;
    for (uint32_t call = 0; call < 40; call++) n += routine(call);
    CHECK(n == 5 && routine(24) && routine(28) && routine(29) && routine(30) && routine(31));
    CHECK(!routine(25) && !routine(26) && !routine(23) && !routine(0));  // (a hazard, an enemy, a hit)
    CHECK(left_out(true, ph::Release::Usa, false));
    CHECK(left_out(true, ph::Release::Europe, false));
    CHECK(!left_out(false, ph::Release::Usa, false) && !left_out(true, ph::Release::Usa, true));
    CHECK(left_out(true, ph::Release::Korea, false) && !left_out(true, ph::Release::Korea, true));
    CHECK(!left_out(true, ph::Release::Unknown, false));
}

int main() {
    test_calls();
    test_route();
    test_camera();
    test_helm();
    test_reverse();
    test_fog();
    test_launch();
    test_chart();
    test_way();
    if (failures) return std::fprintf(stderr, "%d failure(s)\n", failures), 1;
    std::puts("free sailing: ok");
}
