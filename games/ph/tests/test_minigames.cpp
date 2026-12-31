// Fishing with a stick or the keys (frontend/src/ph_minigames.hpp): the strokes the game takes by stylus.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <iterator>

#include "ph_minigames.hpp"
#include "ph_temple.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

namespace {
using ph::minigames::Fishing;
using ph::minigames::at_wheel;
using ph::minigames::FishingIn;
using ph::minigames::Wheel;
using ph::minigames::WheelIn;

FishingIn on() {
    FishingIn in;
    in.active = true;
    return in;
}

void test_idle() {
    Fishing f;
    FishingIn in;
    in.y = 1.0f, in.reel = true;
    CHECK(!f.step(in).on);  // not fishing: nothing
    CHECK(!f.step(on()).on);
    in = on(), in.y = 0.3f;  // a stick barely pushed is no stroke
    CHECK(!f.step(in).on);
}

// Down: the pen lands above the centre and is drawn below it, then stays there while held.
void test_pull() {
    Fishing f;
    FishingIn in = on();
    in.y = 1.0f;
    ntr::TouchPoint t = f.step(in);
    CHECK(t.on && t.x == 128 && t.y == 60);
    int last = t.y;
    for (int i = 0; i < 20; i++) {
        t = f.step(in);
        CHECK(t.on && t.x == 128 && t.y >= last && t.y - last <= 12);
        last = t.y;
    }
    CHECK(t.y == 170 && f.pulling());
    CHECK(!f.step(on()).on);  // "LET GO!"
}

void test_reel() {
    Fishing f;
    FishingIn in = on();
    in.reel = true;
    int lo_x = 255, hi_x = 0, lo_y = 191, hi_y = 0;
    for (int i = 0; i < 60; i++) {
        const ntr::TouchPoint t = f.step(in);
        CHECK(t.on);
        lo_x = std::min(lo_x, t.x), hi_x = std::max(hi_x, t.x), lo_y = std::min(lo_y, t.y), hi_y = std::max(hi_y, t.y);
    }
    CHECK(lo_x < 92 && hi_x > 164 && lo_y < 79 && hi_y > 151);
    ntr::TouchPoint t;
    for (int i = 0; i < 3; i++) t = f.step(on());
    CHECK(!t.on);  // (the pen rests two frames before it lifts)
}

// "PULL!" while reeling: the stroke still has its whole length, and the reeling goes on after it.
void test_pull_while_reeling() {
    Fishing f;
    FishingIn in = on();
    in.reel = true;
    for (int i = 0; i < 33; i++) f.step(in);
    in.y = 1.0f;
    int top = 191, bottom = 0;
    for (int i = 0; i < 30; i++) {
        const ntr::TouchPoint t = f.step(in);
        CHECK(t.on);
        top = std::min(top, t.y);
        if (top <= 60) bottom = std::max(bottom, t.y);
    }
    CHECK(top == 60 && bottom == 170 && !f.reeling());
    in.y = 0.0f;
    CHECK(f.step(in).on && f.reeling());
}

void test_leave() {
    Fishing f;
    FishingIn in = on();
    in.leave_pressed = true;
    int taps = 0;
    for (int i = 0; i < 12; i++) {
        const ntr::TouchPoint t = f.step(in);
        in.leave_pressed = false;
        CHECK(!t.on || (t.x == Fishing::kBackX && t.y == Fishing::kBackY));
        taps += t.on;
    }
    CHECK(taps > 0 && taps < 12);
}

ntr::ObjRect sprite(int x, int y, int tile, int palette) {
    ntr::ObjRect o;
    CHECK(ntr::obj_rect(uint16_t(y), uint16_t(x | 0x4000), uint16_t(tile | palette << 12), o));
    return o;
}

void test_hud() {
    using ph::minigames::read_fishing;
    CHECK(!read_fishing({}).gauge);
    CHECK(!read_fishing({sprite(7, 80, 0x020, 7), sprite(40, 80, 0x020, 10)}).gauge);
    auto h = read_fishing({sprite(7, 86, 0x020, 10), sprite(121, 31, 0x050, 7)});
    CHECK(h.gauge && h.marker == 86 && h.distance);
    h = read_fishing({sprite(7, 149, 0x020, 11)});
    CHECK(h.gauge && h.marker == 149 && !h.distance);
    h = read_fishing({sprite(233, 143, 0x020, 11), sprite(129, 31, 0x050, 7)});  // (a left-handed save)
    CHECK(h.gauge && h.marker == 143 && h.distance);
    CHECK(!read_fishing({sprite(120, 86, 0x020, 10)}).gauge);
}

// A held with the assist on: what it does for each thing the game shows.
void test_assist() {
    Fishing f;
    FishingIn in = on();
    in.reel = in.assist = true;
    const auto show = [&](int marker, bool distance, int frames) {
        ntr::TouchPoint t;
        for (int i = 0; i < frames; i++) {
            in.hud = {i % 2 == 0, marker, distance};  // (every other frame)
            t = f.step(in);
        }
        return t;
    };
    show(60, true, 20);
    CHECK(f.reeling());
    CHECK(!show(60, false, 6).on);  // "LET GO!"
    show(60, true, 10);
    CHECK(f.reeling());
    show(90, true, 30);
    CHECK(f.pulling());
    show(70, true, 6);
    CHECK(f.pulling());  // (until it is safe again)
    show(45, true, 6);
    CHECK(f.reeling());
    CHECK(show(140, false, 30).on && f.pulling());  // "PULL!", in the red
    // Off, or A let go: the player's own.
    in.assist = false;
    show(60, false, 10);
    CHECK(f.reeling());
    in.assist = true, in.reel = false;
    CHECK(!show(90, true, 10).on);
    // The stick has the last word, and with no gauge (no fish yet) A only reels.
    in.y = 1.0f;
    CHECK(show(60, false, 10).on && f.pulling());
    in.y = 0.0f, in.reel = true, in.hud = {};
    for (int i = 0; i < 20; i++) f.step(in);
    CHECK(f.reeling());
}

ntr::ObjRect button(float x, float y, uint16_t tile) {
    ntr::ObjRect o;
    o.x0 = x, o.y0 = y, o.x1 = x + 16.0f, o.y1 = y + 8.0f, o.palette = 7, o.a2 = tile;
    return o;
}

// The wheel's place: its camera, and no Jump button. The lever and Menu are there as in ordinary sailing.
void test_at_wheel() {
    const std::vector<ntr::ObjRect> fog = {button(0, 168, 0x013), button(222, 87, 0x106)};
    std::vector<ntr::ObjRect> sailing = fog;
    sailing.push_back(button(127, 168, 0x16F));
    CHECK(at_wheel(7, fog));
    CHECK(!at_wheel(8, fog));
    CHECK(!at_wheel(7, sailing));
    CHECK(!at_wheel(8, sailing));
}

void test_wheel() {
    WheelIn in;
    in.x = 1.0f, in.mouse = true;
    CHECK(!Wheel::step(in).on);  // (elsewhere: nothing)
    in.active = true, in.mouse = false;
    CHECK(Wheel::step(in).on && Wheel::step(in).x == 210 && Wheel::step(in).y == Wheel::kY);
    in.x = -1.0f;
    CHECK(Wheel::step(in).x == 46);
    in.x = -2.0f;  // (the stick and a key)
    CHECK(Wheel::step(in).x == 46);
    in.x = 0.15f;
    CHECK(!Wheel::step(in).on);
    in.x = 0.0f;  // let go: lifted, and the wheel straightens itself
    CHECK(!Wheel::step(in).on);
    int last = 128;  // pushed farther, turned harder
    for (float x = 0.3f; x <= 1.0f; x += 0.1f) {
        in.x = x;
        const ntr::TouchPoint t = Wheel::step(in);
        CHECK(t.on && t.x > last && t.x < 216);
        last = t.x;
    }
    in.x = 0.0f, in.mouse = true;
    in.mouse_x = 90.0f;
    CHECK(Wheel::step(in).on && Wheel::step(in).x == 90);
    in.mouse_x = -80.0f;  // (widescreen's margins)
    CHECK(Wheel::step(in).x == 46);
    in.mouse_x = 330.0f;
    CHECK(Wheel::step(in).x == 210);
}
// The temple hall's floor picker (ph_temple.hpp): L goes on, R goes back, both round at the ends.
void test_floors() {
    const std::vector<int> floors{-1, 2, 3, 5};
    CHECK(ph::temple::next_floor(floors, -1, 1) == 2);
    CHECK(ph::temple::next_floor(floors, 5, 1) == -1);
    CHECK(ph::temple::next_floor(floors, 3, -1) == 2);
    CHECK(ph::temple::next_floor(floors, -1, -1) == 5);
    CHECK(ph::temple::next_floor(floors, 9, 1) == 2);  // (a floor no longer there: from B1)
    CHECK(ph::temple::next_floor({}, 3, 1) == 3);
    // The names are the game's own map's (its corner), not the map numbers.
    const char* const names[] = {"1F", "B1", "B2", "B3", nullptr, "B4", "B5", "B6", nullptr, nullptr,
                                 "B7", "B8", "B9", nullptr, "B10", "B11", "B12", "B13", nullptr};
    for (int m = 0; m <= ph::temple::kLastMap; m++) {
        const std::string name = ph::temple::floor_name(m);
        if (names[m]) CHECK(name == names[m]);
        else CHECK(name.size() > 3 && name != "?");  // (the rooms without one there)
    }
    CHECK(std::string(ph::temple::floor_name(-1)) == "?" && std::string(ph::temple::floor_name(19)) == "?");
    // A player's temple_floors.txt: B1 first; the crest room only until the halfway room is known.
    CHECK((ph::temple::picker_choices({{0, 0}, {1, 0}, {3, 0}, {8, 0}}) == std::vector<int>{-1, 3, 8}));
    CHECK((ph::temple::picker_choices({{1, 0}, {8, 0}, {9, 0}, {13, 0}, {200, 0}}) == std::vector<int>{-1, 9, 13}));
    // The Fast Travel tab in the hall: the floors reached, each with a row of its own, the one chosen marked.
    std::map<int, int> all;
    for (int m = 0; m <= ph::temple::kLastMap; m++) all[m] = 0;
    const std::vector<int> every = ph::temple::picker_choices(all);
    const ntr::travel::View v = ph::temple::floor_view(every, 10);
    CHECK(v.can && v.places.size() == every.size() && v.places[0].id == 1 && std::string(v.places[0].name) == "B1");
    for (int i = 0; i < int(v.places.size()); i++) CHECK(ntr::travel::row_box(v, i).w > 0 && ntr::travel::usable(v, i));
    CHECK(v.places[size_t(ntr::travel::first_row(v))].id == 10);
    CHECK(ntr::travel::line(v, 0) == "1F stairs lead to B1" && std::string(v.verb) == "Choose");
    // The sea charts' names only once Link has them.
    const auto labels = [&](uint32_t items) {
        std::string s;
        for (const auto& p : ph::temple::floor_view(every, 10, items).places)
            if (p.label) s += std::to_string(p.id) + " ";
        return s;
    };
    CHECK(labels(0) == "" && labels(1u << 2) == "4 " && labels(1u << 3) == "13 " && labels(0x1E) == "4 13 17 ");
    // The time each starts with, beside it and on the line.
    const ntr::travel::View timed = ph::temple::floor_view(every, 10, 0, {{2, 1500}, {10, 580}});
    CHECK(timed.places[0].note.empty() && timed.places[1].note == "25:00" && v.places[1].note.empty());
    CHECK(ntr::travel::line(timed, ntr::travel::first_row(timed)) == "1F stairs lead to B7, 9:40");
    CHECK(ntr::travel::line(ph::temple::floor_view(every, 4, 0x1E), 3) == "1F stairs lead to the room below B3");
    const ntr::travel::View few = ph::temple::floor_view({-1, 2}, -1);
    CHECK(few.marked == 1 && few.places.size() == 2 && ntr::travel::first_row(few) == 0);
}
// Where the quick wheel and the Adventure menu stay closed.
void test_menus_closed() {
    using ph::minigames::menus_closed;
    for (int course : {1, 2, 3}) CHECK(menus_closed(course, 0, false));  // (the Cannon Game, fishing, salvage)
    CHECK(menus_closed(12, 11, true));    // the Shooting Range, its bow lent
    CHECK(!menus_closed(12, 11, false));  // ...the hut before and after
    CHECK(!menus_closed(12, 0, true));    // the bow out elsewhere on the island
    CHECK(!menus_closed(0, 0, false) && !menus_closed(11, 0, true) && !menus_closed(-1, 0, false));  // (at sea, the wheel too)
}
}  // namespace

// Which mini-games fill the window, and how: joined, or the touch screen's view alone.
static void test_wide_view() {
    using ph::minigames::WideView;
    CHECK(ph::minigames::wide_view(ph::minigames::kCourseFishing, 0) == WideView::Joined);
    CHECK(ph::minigames::wide_view(ph::minigames::kCourseMolida, ph::minigames::kMapRange) == WideView::Joined);
    CHECK(ph::minigames::wide_view(ph::minigames::kCourseMolida, 0) == WideView::None);  // (the island itself)
    CHECK(ph::minigames::wide_view(ph::minigames::kCourseSalvage, 0) == WideView::Touch);
    CHECK(ph::minigames::wide_view(0, 0) == WideView::None && ph::minigames::wide_view(-1, 0) == WideView::None);
}

static void test_range() {
    using namespace ph::minigames;
    // (the hut's outlines go down the whole picture, each on its own side)
    const auto down = [](const auto& o, float side) {
        bool ok = o[0].y == 0 && std::end(o)[-1].y == 192;
        for (size_t i = 0; i < std::size(o); i++) ok = ok && o[i].x * side > 0 && (i == 0 || o[i].y >= o[i - 1].y);
        return ok;
    };
    CHECK(down(kHutLeft, -1) && down(kHutRight, 1));
    float x = 60, y = 100;  // (on the touch screen, near Link: as it is)
    range_touch(x, y);
    CHECK(x == 60 && y == 100);
    x = 203, y = -56;  // (a target up in the hut: half as far across, at half the height)
    range_touch(x, y);
    CHECK(x > 164 && x < 167 && y == kRangeTouchTop);
}

int main() {
    test_range();
    test_wide_view();
    test_menus_closed();
    test_floors();
    test_at_wheel();
    test_wheel();
    test_idle();
    test_pull();
    test_reel();
    test_pull_while_reeling();
    test_leave();
    test_hud();
    test_assist();
    if (failures) return std::fprintf(stderr, "test_minigames: %d check(s) failed\n", failures), 1;
    std::puts("test_minigames: all passed");
    return 0;
}
