// Fast travel by the Warp Gates (frontend/src/st_fast_travel.hpp): which gates can be chosen, when, what the train is
// asked, and the end of the warp.
#include <cstdio>
#include <string_view>
#include <map>
#include <set>
#include <string>
#include <utility>

#include "st_fast_travel.hpp"
#include "st_showcase.hpp"
#include "st_tower.hpp"
#include "st_warp.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

// (the game's own change of scene: only asked for here)
static int gone_to = 0;
void st::warp::go(int scene, int room, int spawn) { gone_to = scene * 10000 + room * 100 + spawn; }

using namespace st::travel;
namespace sc = st::showcase;

namespace {
constexpr uint32_t kPs = 0x02100000, kIm = 0x02101000, kAdv = 0x02103000, kTrain = 0x02105000;
constexpr int kForest = 4, kSnow = 5;  // (st_scenes.cpp: t_area0, t_area1)

struct Game {
    std::map<uint32_t, uint32_t> m;
    GateTravel t{[this](uint32_t a) { return m.count(a) ? m[a] : 0u; }};
    Game() {
        m[sc::kPlayerStatePtr] = kPs, m[sc::kAdventurePtr] = kAdv;
        m[kPs] = 20 | 28 << 8, m[kPs + sc::kPsItemManager] = kIm, m[kPs + sc::kPsTrain] = kTrain;
        m[kTrain + kTrainNow] = kTrainDriving;
        t.set_now({true, true, kForest});
    }
    void open(int flag) { m[kAdv + 0x14 + uint32_t(flag >> 5) * 4] |= 1u << (flag & 31); }
};
int id_of(const std::string& name) {
    for (int i = 0; i < kGates; i++)
        if (name == gate(i).name) return i;
    return -1;
}

void test_table() {
    // Two gates a flag, in the eight flags; each realm's spawns and WARP entries once each.
    std::map<int, int> flags;
    std::set<std::pair<int, int>> spawns, warps;
    std::set<std::string> names;
    for (int i = 0; i < kGates; i++) {
        const Gate& g = gate(i);
        flags[g.flag]++, spawns.insert({g.realm, g.spawn}), warps.insert({g.realm, g.warp}), names.insert(g.name);
        CHECK(g.flag >= kGateFlag0 && g.flag < kGateFlag0 + kGatePairs);
    }
    CHECK(flags.size() == size_t(kGatePairs) && spawns.size() == size_t(kGates) && warps.size() == size_t(kGates) &&
          names.size() == size_t(kGates));
    for (const auto& [f, n] : flags) CHECK(n == 2);
    Game g;
    const ntr::travel::View v = ntr::travel::view(g.t);
    for (int i = 0; i < kGates; i++) CHECK(ntr::travel::row_box(v, i).w > 0);  // (every one has its row)
}

void test_when() {
    Game g;
    CHECK(!g.t.CanFastTravelNow());  // (no gate open yet)
    for (const auto& d : g.t.GetDestinations()) CHECK(!d.unlocked);
    g.open(0x183);
    CHECK(g.t.CanFastTravelNow());
    int open = 0;
    for (const auto& d : g.t.GetDestinations()) {
        open += d.unlocked;
        CHECK(d.unlocked == (gate(d.id).flag == 0x183));
    }
    CHECK(open == 2);
    CHECK(!g.t.StartWarp(id_of("Trading Post")) && !g.t.StartWarp(-1) && !g.t.StartWarp(kGates));
    const int to = id_of("Anouki Village");
    g.t.set_now({false, true, kForest});  // on foot
    CHECK(!g.t.StartWarp(to));
    g.t.set_now({true, false, kForest});  // a scene
    CHECK(!g.t.StartWarp(to));
    g.t.set_now({true, true, 8});  // (not one of the four realms)
    CHECK(!g.t.StartWarp(to) && !g.t.IsWarpInProgress());
    g.t.set_now({true, true, kForest});
    g.m[kTrain + kTrainNow] = 0x02138E34;  // (coming out of a gate, or any state but driving)
    CHECK(!g.t.StartWarp(to));
    g.m[kTrain + kTrainNow] = kTrainDriving, g.m[kTrain + kTrainNext] = 0x02138ED4;  // (going into one)
    CHECK(!g.t.StartWarp(to));
    g.m[kTrain + kTrainNext] = 0;
    CHECK(g.t.CanFastTravelNow());
    // On a realm map of 4 by 3 squares, the train on the square (2, 1).
    constexpr uint32_t kRealm = 0x02106000, kMap = 0x02107000, kColumn = 0x02108000;
    g.m[kRealmMapPtr] = kRealm, g.m[kRealm + kRealmMap] = kMap;
    g.m[kMap + 4] = 3u << 16 | 4u, g.m[kMap + 8] = 0x6000, g.m[kMap + 0x0C] = 0xC000, g.m[kMap + 0x10] = 0x9000;
    g.m[kMap + 0x14 + 2 * 4] = kColumn;
    g.m[kTrain + kTrainX] = 0x1000, g.m[kTrain + kTrainZ] = uint32_t(-0x2000);
    g.m[kColumn + 20] = 0x01010101;
    CHECK(g.t.CanFastTravelNow());
    g.m[kColumn + 20] = 0x01010106;  // (a tunnel)
    CHECK(!g.t.StartWarp(to) && std::string_view(g.t.WhyNot()).find("tunnel") != std::string_view::npos);
    g.m[kTrain + kTrainX] = uint32_t(-0x20000);  // (off the map: not known to be one)
    CHECK(g.t.CanFastTravelNow());
}

void fade(Game& g) {
    for (int i = 0; i < 14; i++) g.t.TickFrame();
}

void test_warp() {
    Game g;
    g.open(0x183);
    const int to = id_of("Anouki Village");
    CHECK(g.t.StartWarp(to) && g.t.IsWarpInProgress() && !g.t.StartWarp(to));
    Request r;
    CHECK(!take(r) && g.t.white() == 0);
    fade(g);
    CHECK(g.t.white() == 1);  // (all white before the train is given the gate)
    CHECK(take(r) && !take(r));
    CHECK(r.scene == kSnow && r.spawn == 10);
    bool forest = false;
    for (int i = 0; i < kGates; i++) forest |= gate(i).realm == 0 && gate(i).warp == r.warp;
    CHECK(forest);  // (into a gate of the realm it is in)
    answer(Answer::Taken);
    for (int i = 0; i < 10; i++) g.t.TickFrame();
    CHECK(g.t.IsWarpInProgress());  // (still going in)
    CHECK(g.t.white() == 1);
    g.t.set_now({false, false, kForest, true});  // (the game's own white takes over)
    g.t.TickFrame();
    CHECK(g.t.white() == 0);
    for (int i = 0; i < 100; i++) g.t.TickFrame();
    g.t.set_now({true, false, kSnow});
    g.t.TickFrame();
    CHECK(g.t.IsWarpInProgress());
    g.t.set_now({true, true, kSnow});
    g.t.TickFrame();
    CHECK(!g.t.IsWarpInProgress() && g.t.CanFastTravelNow());
}

// Out of the gate the game opens the route's map by itself: the player's at once, not only when it is closed again.
void test_route_map_on_arrival() {
    for (const int from : {kForest, kSnow}) {  // (from another realm, and within one)
        Game g;
        g.t.set_now({true, true, from});
        g.open(0x183);
        CHECK(g.t.StartWarp(id_of("Anouki Village")));
        fade(g);
        Request r;
        CHECK(take(r));
        answer(Answer::Taken);
        g.t.TickFrame();
        g.t.set_now({true, false, from, false, false, true});  // (a map where it left from: not there yet)
        g.t.TickFrame();
        if (from != kSnow) CHECK(g.t.IsWarpInProgress());
        g.t.set_now({true, false, kSnow, false, false, false});  // (the shot of the train coming out)
        for (int i = 0; i < 100 && from != kSnow; i++) g.t.TickFrame();
        if (from != kSnow) CHECK(g.t.IsWarpInProgress());
        g.t.set_now({true, false, kSnow, false, false, true});
        g.t.TickFrame();
        CHECK(!g.t.IsWarpInProgress() && g.t.white() == 0);
    }
}

void test_gives_up() {
    Game g;
    g.open(0x183);
    Request r;
    CHECK(g.t.StartWarp(0) == false);
    CHECK(g.t.StartWarp(id_of("Anouki Village")) && !take(r));
    fade(g);
    CHECK(take(r));
    answer(Answer::Refused);
    g.t.TickFrame();
    CHECK(!g.t.IsWarpInProgress() && g.t.white() > 0);  // (the picture fades back)
    fade(g);
    CHECK(g.t.white() == 0);
    CHECK(g.t.StartWarp(id_of("Anouki Village")));
    g.m[kTrain + kTrainNow] = 0x02138E34;  // (something else began under the fade)
    fade(g);
    CHECK(!g.t.IsWarpInProgress() && !take(r));
    g.m[kTrain + kTrainNow] = kTrainDriving;
    CHECK(g.t.StartWarp(id_of("Anouki Village")));  // (and the hook never runs)
    for (int i = 0; i < 60; i++) g.t.TickFrame();
    CHECK(!g.t.IsWarpInProgress() && !take(r));  // (the request goes with it: no warp later on)
    CHECK(g.t.StartWarp(id_of("Anouki Village")));
    fade(g);
    CHECK(take(r));
    answer(Answer::Taken);
    for (int i = 0; i < 300; i++) g.t.TickFrame();
    CHECK(g.t.IsWarpInProgress() && g.t.white() == 0);  // (never white for long, whatever the game does)
    for (int i = 0; i < 1100; i++) g.t.TickFrame();
    CHECK(!g.t.IsWarpInProgress());
}

// The train's Menu bar, up as the trip starts or coming in under the fade: closed first, and never a trip under it.
void test_bar() {
    Game g;
    g.open(0x183);
    Request r;
    const int to = id_of("Anouki Village");
    g.t.set_now({true, true, kForest, false, true});
    CHECK(g.t.StartWarp(to));
    int taps = 0;
    for (int i = 0; i < 60; i++) g.t.TickFrame(), taps += g.t.wants_bar_closed();
    CHECK(taps == 2 && g.t.white() == 0 && !take(r));  // (tapped again when it stays, and nothing asked under it)
    g.t.set_now({true, true, kForest});
    g.t.TickFrame();
    fade(g);
    CHECK(!g.t.wants_bar_closed() && take(r));
    g.t.cancel();
    CHECK(g.t.StartWarp(to));
    for (int i = 0; i < 5; i++) g.t.TickFrame();
    g.t.set_now({true, true, kForest, false, true});
    for (int i = 0; i < 20; i++) g.t.TickFrame();
    CHECK(!take(r) && g.t.white() == 0 && g.t.IsWarpInProgress());
    for (int i = 0; i < 200; i++) g.t.TickFrame();
    CHECK(!g.t.IsWarpInProgress());  // (it will not close: given up)
}

void test_menu() {
    Game g;
    g.open(0x18A);
    const sc::Inventory inv = sc::read([&](uint32_t a) { return g.m.count(a) ? g.m[a] : 0u; });
    sc::Menu menu;
    menu.set_travel(ntr::travel::view(g.t));
    menu.open(sc::Tab::Travel);
    sc::Menu::In a;
    a.pressed = 1;  // A
    const sc::Menu::Out o = menu.step(a, inv);
    CHECK(o.action == sc::Action::Travel && gate(o.destination).flag == 0x18A);
    menu.set_cursor(id_of("Trading Post"));
    CHECK(menu.step(a, inv).action == sc::Action::None);
    // A tap chooses a gate, a second one goes; a gate not open yet never does.
    const auto tap = [&](int id) {
        const auto b = ntr::travel::row_box(ntr::travel::view(g.t), id);
        sc::Menu::In in;
        in.tap = true, in.tap_x = b.x + 5, in.tap_y = b.y + 5;
        return menu.step(in, inv);
    };
    const int open = id_of("South of Whittleton"), closed = id_of("Trading Post");
    CHECK(tap(open).action == sc::Action::None && menu.cursor() == open);
    const sc::Menu::Out go = tap(open);
    CHECK(go.action == sc::Action::Travel && go.destination == open);
    CHECK(tap(closed).action == sc::Action::None && tap(closed).action == sc::Action::None);
}
}  // namespace

// The Tower of Spirits: the landings the game's own lifts are at, from the stairs or the entrance only.
static void test_tower() {
    namespace tw = st::tower;
    const ntr::travel::View none = tw::travel_view(0, tw::kStairwell), some = tw::travel_view(0x06, tw::kEntrance);
    CHECK(none.places.size() == 5 && !none.can && !none.why.empty());
    CHECK(some.can && ntr::travel::usable(some, 0) && ntr::travel::usable(some, 2) && !ntr::travel::usable(some, 3));
    CHECK(ntr::travel::line(some, 1) == "To the door of Floor 4" && ntr::travel::panel_box(some, 1).w == 0);
    const ntr::travel::View maps = tw::travel_view(0x06, tw::kEntrance, 0x0E);  // (the story's order: a map, then its lift)
    CHECK(std::string(maps.places[1].row()) == "Floors 4 to 7: Snow rail map" && std::string(some.places[1].row()) == "Floor 4");
    CHECK(std::string(maps.places[3].row()) == "???" && !maps.places[4].label && ntr::travel::line(maps, 1) == "To the door of Floor 4");
    CHECK(!tw::travel_view(0x1E, tw::kFloors).can && tw::travel_view(0x1E, tw::kStairwell).can);
    CHECK(tw::inside(19) && tw::inside(22) && !tw::inside(4) && !tw::inside(-1));
    CHECK(!tw::go(0x06, tw::kStairwell, 4) && !tw::go(0x06, tw::kFloors, 2) && !tw::go(0, tw::kStairwell, 1) && !tw::go(0x1E, tw::kStairwell, 6) && !gone_to);
    CHECK(tw::go(0x06, tw::kStairwell, 3) && gone_to == 230003);
    for (int i = 0; i < tw::kLandings; i++) CHECK(!std::string(some.places[size_t(i)].name).empty());
}

int main() {
    test_tower();
    test_table();
    test_when();
    test_warp();
    test_route_map_on_arrival();
    test_gives_up();
    test_bar();
    test_menu();
    if (failures) return std::fprintf(stderr, "%d failure(s)\n", failures), 1;
    std::puts("fast travel by the Warp Gates: ok");
}
