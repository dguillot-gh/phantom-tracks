// Fast travel by the Cyclone Slate (frontend/src/ph_fast_travel.hpp): which frogs can be chosen, when, the strokes, and
// the warp step by step against a made-up Slate.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>

#include "ph_adventure.hpp"
#include "ph_fast_travel.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

using namespace ph::travel;
namespace adv = ph::adventure;

namespace {
constexpr uint32_t kIm = 0x02100000, kPm = 0x02110000, kAf = 0x02120000, kSlate = 0x02200000;

struct Game {
    std::map<uint32_t, uint32_t> m;
    FrogTravel t{[this](uint32_t a) { return m.count(a) ? m[a] : 0u; }};
    Game() {
        m[adv::kGameModeId] = 2;
        m[adv::kItemManagerPtr] = kIm, m[adv::kPlayerManagerPtr] = kPm, m[adv::kAdventureFlagsPtr] = kAf;
        m[kPm] = 12u << 16 | 12u;
        item(adv::kCycloneSlate), item(adv::kChartSW), item(adv::kChartNW);
        frog(0), frog(2), frog(3);  // (Dee Ess's too, whose chart is not found)
        t.set_now({true, true, false});
    }
    void item(int i) { m[kIm + adv::kImFlags + uint32_t(i >> 5) * 4] |= 1u << (i & 31); }
    void frog(int f) { m[kAf + uint32_t((adv::kFrogFlag0 + f) >> 5) * 4] |= 1u << ((adv::kFrogFlag0 + f) & 31); }
    void slate(int state) { m[kSlate + 0x0C] = uint32_t(state); }
    void frame() { slate_updated(kSlate), t.TickFrame(); }
};

void test_places() {
    Game g;
    int open = 0;
    const auto all = g.t.GetDestinations();
    CHECK(all.size() == 6);
    for (const auto& d : all) {
        open += d.unlocked;
        CHECK(d.unlocked == (d.id == 0 || d.id == 2));
    }
    CHECK(open == 2);
    CHECK(!g.t.StartWarp(1) && !g.t.StartWarp(3) && !g.t.StartWarp(6) && !g.t.StartWarp(-1) && !g.t.IsWarpInProgress());
}

void test_when() {
    Game g;
    CHECK(g.t.CanFastTravelNow());
    g.t.set_now({false, true, false});  // on land
    CHECK(!g.t.CanFastTravelNow() && !g.t.StartWarp(0));
    CHECK(std::string(g.t.WhyNot()) == "From your ship, out at sea.");
    g.t.set_now({false, true, false, true});  // the ship's fight with Bellum's Ghost Ship
    CHECK(!g.t.CanFastTravelNow() && !g.t.StartWarp(0));
    CHECK(std::string(g.t.WhyNot()) == "Not available during this battle.");
    g.t.set_now({true, false, false});  // a scene, a message
    CHECK(!g.t.CanFastTravelNow() && !g.t.StartWarp(0));
    g.t.set_now({true, true, false});
    g.m[kIm + adv::kImFlags + 4] &= ~(1u << (adv::kCycloneSlate & 31));
    CHECK(!g.t.CanFastTravelNow() && !g.t.StartWarp(0) && !g.t.GetDestinations()[2].unlocked);
}

void test_strokes() {
    for (int f = 0; f < adv::kFrogs; f++) {
        const auto p = stroke(f);
        CHECK(p.size() > 30 && p.size() < 120);
        for (size_t i = 0; i < p.size(); i++) {
            CHECK(p[i].on && p[i].x > 32 && p[i].x < 224 && p[i].y > 48 && p[i].y < 160);
            if (i) CHECK(std::abs(p[i].x - p[i - 1].x) <= 6 && std::abs(p[i].y - p[i - 1].y) <= 6);
        }
        // Every corner of the symbol is one of its points.
        const Symbol& s = symbol(f);
        for (int c = 0; c < s.count; c++)
            CHECK(std::any_of(p.begin(), p.end(), [&](const ntr::TouchPoint& q) {
                return std::abs(q.x - (128 + (s.at[c].x - 30) * 80 / 60)) <= 1 && std::abs(q.y - (104 + (s.at[c].y - 30) * 80 / 60)) <= 1;
            }));
    }
    CHECK(stroke(-1).empty() && stroke(6).empty());
}

void test_warp() {
    Game g;
    g.slate(kSlateClosed);
    g.frame();
    CHECK(chosen_frog() == -1);
    CHECK(g.t.StartWarp(2) && g.t.IsWarpInProgress() && chosen_frog() == 2 && !g.t.CanFastTravelNow());
    CHECK(!g.t.StartWarp(0));  // (one at a time)
    int touched = 0;
    for (int i = 0; i < 50; i++) g.frame(), touched += g.t.touch().on;
    CHECK(touched == 5);  // (the Menu button, the Slate; then it waits for it)
    g.slate(kSlateReady);
    g.t.set_now({true, false, false});
    std::vector<ntr::TouchPoint> drawn;
    for (int i = 0; i < 200 && (drawn.empty() || g.t.touch().on); i++) {
        g.frame();
        if (g.t.touch().on) drawn.push_back(g.t.touch());
    }
    CHECK(drawn == stroke(2) && !g.t.touch().on && g.t.IsWarpInProgress());
    g.slate(kSlateTaken);
    for (int i = 0; i < 100; i++) g.frame();
    CHECK(g.t.IsWarpInProgress());
    g.slate(kSlateClosed);
    g.frame();
    CHECK(g.t.IsWarpInProgress());  // (not before the ship is the player's)
    g.t.set_now({true, true, false});
    g.frame();
    CHECK(!g.t.IsWarpInProgress() && chosen_frog() == -1 && g.t.CanFastTravelNow());
}

void test_gives_up() {
    // The Slate never opens; never takes the symbol; and the sea never comes back: the controls go back each time.
    Game a;
    a.slate(kSlateClosed);
    CHECK(a.t.StartWarp(0));
    for (int i = 0; i < 500; i++) a.frame();
    CHECK(!a.t.IsWarpInProgress() && chosen_frog() == -1);
    Game b;
    b.slate(kSlateReady);
    CHECK(b.t.StartWarp(0));
    for (int i = 0; i < 900; i++) b.frame();
    CHECK(!b.t.IsWarpInProgress());
    Game c;
    c.slate(kSlateReady);
    CHECK(c.t.StartWarp(0));
    for (int i = 0; i < 150; i++) c.frame();
    c.slate(kSlateTaken), c.t.set_now({false, false, false});
    for (int i = 0; i < 1400; i++) c.frame();
    CHECK(!c.t.IsWarpInProgress());
}

void test_menu() {
    // The adventure menu's tab: only a found frog is chosen, by A or a second tap.
    Game g;
    const adv::Inventory inv = adv::read([&](uint32_t a) { return g.m.count(a) ? g.m[a] : 0u; });
    adv::Menu menu;
    menu.set_travel(ntr::travel::view(g.t));
    menu.open(adv::Tab::Travel);
    adv::Menu::In a;
    a.pressed = 1;  // A
    adv::Menu::Out o = menu.step(a, inv, true);
    CHECK(o.action == adv::Action::Travel && o.destination == 2);  // (Bannan: the first found)
    menu.set_cursor(1);
    CHECK(menu.step(a, inv, true).action == adv::Action::None);
    const ntr::travel::Box b = ntr::travel::row_box(menu.travel(), 2);
    adv::Menu::In tap;
    tap.tap = true, tap.tap_x = b.x + 5, tap.tap_y = b.y + 5;
    CHECK(menu.step(tap, inv, true).action == adv::Action::None && menu.cursor() == 2);
    o = menu.step(tap, inv, true);
    CHECK(o.action == adv::Action::Travel && o.destination == 0);
    g.t.set_now({false, true, false});
    menu.set_travel(ntr::travel::view(g.t));
    CHECK(menu.step(a, inv, false).action == adv::Action::None);
}
}  // namespace

int main() {
    test_places();
    test_when();
    test_strokes();
    test_warp();
    test_gives_up();
    test_menu();
    if (failures) return std::fprintf(stderr, "%d failure(s)\n", failures), 1;
    std::puts("fast travel by the Cyclone Slate: ok");
}
