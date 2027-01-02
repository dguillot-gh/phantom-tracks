// Spirit Tracks's menu bars (frontend/src/st_menus.hpp): the bar read from the game's own list of buttons, against the
// lists the running game had (USA; land and train, right- and left-handed), memory that is no bar taken for none, and
// every button reached with the D-pad. The Adventure menu's presses on the bar and the clicks on it and on the Menu
// button, for either hand. And the selector's wiring as the main loop has it (menu_select.hpp,
// shop_select.hpp).
#include <cstdint>
#include <cstdio>
#include <map>
#include <set>
#include <vector>

#include "menu_select.hpp"
#include "shop_select.hpp"
#include "st_hooks.hpp"
#include "st_menus.hpp"
#include "touch_seq.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

using ntr::MenuMatch;
using ntr::MenuPanel;
using ntr::MenuSelect;
using ntr::MenuYield;
using ntr::ObjRect;
using ntr::ShopSelect;
using ntr::ShopWare;

namespace {

ObjRect obj(float x, float y, float w, float h, int pal) {
    ObjRect o;
    o.x0 = x, o.y0 = y, o.x1 = x + w, o.y1 = y + h, o.palette = pal;
    return o;
}

struct Btn {
    int id, x, y, w, h;
    bool enabled = true, visible = true;
};
using namespace st::menus;

// The lists as the game had them, a save with every item (the Map: greyed there, in the Tower of Spirits).
const std::vector<Btn> kLandRight = {
    {kPotion1, 9, 134, 18, 23},   {kPotion2, 30, 134, 19, 24},  {kWhirlwind, 53, 134, 25, 24}, {kBoomerang, 80, 134, 25, 24},
    {kWhip, 108, 134, 25, 24},    {kBow, 136, 134, 26, 24},     {kBombs, 165, 134, 25, 24},    {kSandRod, 193, 134, 25, 24},
    {kFlute, 221, 134, 25, 24},   {kSave, 9, 162, 40, 25},      {kCollection, 69, 161, 36, 29}, {kMap, 122, 163, 36, 29},
    {kRailMap, 172, 162, 37, 29}, {kCloseBottom, 224, 164, 30, 27}, {kCloseTop, 199, 103, 56, 26}};
const std::vector<Btn> kLandLeft = {
    {kWhirlwind, 12, 134, 25, 24}, {kBoomerang, 38, 134, 25, 24}, {kWhip, 67, 134, 25, 24},  {kBow, 95, 134, 26, 24},
    {kBombs, 123, 134, 25, 24},    {kSandRod, 151, 134, 25, 24},  {kFlute, 179, 134, 25, 24}, {kPotion1, 208, 134, 20, 23},
    {kCollection, 42, 161, 36, 29}, {kMap, 95, 163, 36, 29},      {kRailMap, 146, 162, 37, 29}, {kSave, 206, 163, 40, 25},
    {kCloseBottom, 4, 163, 28, 25}, {kCloseTop, -1, 103, 56, 26}};
const std::vector<Btn> kTrainRight = {{kSave, 7, 163, 40, 25},     {kCollection, 64, 163, 36, 29}, {kMap, 116, 163, 36, 29},
                                      {kRailMap, 165, 163, 37, 29}, {kCloseBottom, 220, 163, 30, 27},
                                      {kCloseTop, 199, 131, 56, 26}};
const std::vector<Btn> kTrainLeft = {{kCollection, 48, 163, 36, 29}, {kMap, 100, 163, 36, 29}, {kRailMap, 149, 163, 37, 29},
                                     {kSave, 209, 164, 40, 25},      {kCloseBottom, 7, 166, 31, 22},
                                     {kCloseTop, 0, 131, 56, 26}};

// The game's memory with one bar in it.
struct Ram {
    std::map<uint32_t, uint32_t> m;
    uint32_t operator()(uint32_t a) const {
        const auto i = m.find(a);
        return i == m.end() ? 0u : i->second;
    }
};
constexpr uint32_t kButtons = 0x022C3000;
Ram ram(bool land, const std::vector<Btn>& v) {
    Ram r;
    const Bars b;
    const uint32_t bar = land ? b.land : b.train, end = bar + 0x10;
    r.m[bar] = land ? b.land_vtable : b.train_vtable;
    uint32_t at = end;
    for (size_t i = 0; i < v.size(); i++) {
        const uint32_t p = kButtons + uint32_t(i) * 0x40;
        r.m[at] = p + 4, at = p + 4;
        r.m[p + 0x10] = uint32_t(v[i].id);
        r.m[p + 0x18] = uint32_t(uint16_t(v[i].x)) | uint32_t(uint16_t(v[i].y)) << 16;
        r.m[p + 0x1C] = uint32_t(uint16_t(v[i].w)) | uint32_t(uint16_t(v[i].h)) << 16;
        r.m[p + 0x28] = (v[i].enabled ? 1u << 16 : 0u) | (v[i].visible ? 1u << 24 : 0u);
    }
    r.m[at] = end;
    return r;
}
const ntr::MenuTarget* target(const MenuMatch& m, int id) {
    for (const ntr::MenuTarget& t : m.targets)
        if (t.id == id) return &t;
    return nullptr;
}

void bars_read() {
    const struct {
        const std::vector<Btn>& v;
        bool land;
    } cases[] = {{kLandRight, true}, {kLandLeft, true}, {kTrainRight, false}, {kTrainLeft, false}};
    for (const auto& c : cases) {
        MenuMatch m;
        CHECK(read_bar(ram(c.land, c.v), 6, -1, m));
        CHECK(m.panel == (c.land ? &land_panel() : &train_panel()));
        CHECK(m.targets.size() == c.v.size() - 1 && !target(m, kCloseTop));  // (all but the Menu button)
        for (const Btn& b : c.v) {
            const ntr::MenuTarget* t = target(m, b.id);
            if (b.id == kCloseTop) continue;
            CHECK(t && t->box.x0 == float(b.x) && t->box.y0 == float(b.y) && t->box.w() == float(b.w) &&
                  t->box.h() == float(b.h));
        }
        CHECK(m.back >= 0 && m.targets[size_t(m.back)].id == kCloseBottom);
        CHECK(m.targets[size_t(m.initial)].id == kSave);  // (nothing in hand)

        // Every button is reached with the D-pad from the one the highlight starts on.
        std::set<int> seen = {m.initial};
        std::vector<int> todo = {m.initial};
        while (!todo.empty()) {
            const int at = todo.back();
            todo.pop_back();
            for (const auto& d : {std::pair{-1, 0}, {1, 0}, {0, -1}, {0, 1}})
                if (const int n = ntr::menu_neighbour(m.targets, at, d.first, d.second); n >= 0 && seen.insert(n).second)
                    todo.push_back(n);
        }
        CHECK(seen.size() == m.targets.size());
    }
    // The item in hand is where the highlight starts, on land; the train has none.
    MenuMatch m;
    CHECK(read_bar(ram(true, kLandRight), 6, 3, m) && m.targets[size_t(m.initial)].id == kBow);
    CHECK(read_bar(ram(true, kLandLeft), 6, 5, m) && m.targets[size_t(m.initial)].id == kSandRod);
    CHECK(read_bar(ram(true, kLandRight), 6, 99, m) && m.targets[size_t(m.initial)].id == kSave);
    CHECK(read_bar(ram(false, kTrainRight), 6, 3, m) && m.targets[size_t(m.initial)].id == kSave);
    // The Map greyed: Right from the Collection is the Rail Map, not an item of the row above; and back.
    for (const auto* list : {&kLandRight, &kLandLeft}) {
        std::vector<Btn> g = *list;
        for (Btn& b : g) b.enabled = b.id != kMap;
        CHECK(read_bar(ram(true, g), 6, -1, m) && !target(m, kMap));
        const auto at = [&](int id) { return int(target(m, id) - m.targets.data()); };
        CHECK(ntr::menu_neighbour(m.targets, at(kCollection), 1, 0) == at(kRailMap));
        CHECK(ntr::menu_neighbour(m.targets, at(kRailMap), -1, 0) == at(kCollection));
    }
    // Items not found yet, and a greyed Map, are no buttons; nor is one of only the two flags.
    std::vector<Btn> v = kLandRight;
    for (Btn& b : v) {
        if (b.id <= kPotion2 && b.id >= kWhirlwind) b.enabled = b.visible = false;
        if (b.id == kMap) b.enabled = false;
        if (b.id == kFlute) b.visible = false;
    }
    CHECK(read_bar(ram(true, v), 6, 3, m) && m.targets.size() == 4);
    CHECK(!target(m, kBow) && !target(m, kMap) && !target(m, kFlute) && m.targets[size_t(m.initial)].id == kSave);
}

void no_bar() {
    MenuMatch m;
    const Bars b;
    const auto none = [&](const Ram& r, int ui = 6) {
        m.panel = &land_panel(), m.targets = {{1, {}}};  // (what was in it does not stay)
        return !read_bar(r, ui, 3, m) && !m.panel && m.targets.empty();
    };
    // Another screen, or the bar sliding in or out, with the bar's memory still there.
    for (int ui : {-2, -1, 0, 1, 2, 9, 16}) CHECK(none(ram(true, kLandRight), ui));
    CHECK(none({}));
    // What a closed bar's place held, and both bars at once.
    Ram r = ram(true, kLandRight);
    r.m[b.land] = 0x02620000;
    CHECK(none(r));
    r = ram(true, kLandRight);
    r.m[b.train] = b.train_vtable;
    CHECK(none(r));
    // A list that is none: nowhere, not aligned, out of memory, going round without its end, empty.
    for (uint32_t bad : {0u, 0x02000001u, 0x04000000u, 0xFFFFFFFFu}) {
        r = ram(true, kLandRight);
        r.m[b.land + 0x10] = bad;
        CHECK(none(r));
        r = ram(true, kLandRight);
        r.m[kButtons + 4] = bad;
        CHECK(none(r));
    }
    r = ram(true, kLandRight);
    r.m[kButtons + 0x40 + 4] = kButtons + 4;
    CHECK(none(r));
    CHECK(none(ram(true, {})));
    // A button with no size, or off the screen: not the list this knows.
    std::vector<Btn> v = kLandRight;
    v[4].w = 0;
    CHECK(none(ram(true, v)));
    v = kLandRight, v[4].y = 192;
    CHECK(none(ram(true, v)));
    // Sliding in: no UI yet, and the next one the bar; not sliding away, nor at rest.
    const uint32_t state = 0x0204A068, ui = 0x02050000;
    const auto going = [&](int now, uint32_t from, uint32_t to) {
        Ram u;
        u.m[state] = ui, u.m[ui] = uint32_t(now), u.m[ui + 4] = from, u.m[ui + 8] = to;
        return opening(u, state, now);
    };
    CHECK(going(-1, 1, 6) && !going(-1, 6, 1) && !going(6, ~0u, ~0u) && !going(1, ~0u, ~0u) && !going(-2, 0, 6));
    // Only the USA release's addresses are known.
    CHECK(usable("BKIE", 0) && !usable("BKIP", 0) && !usable("BKIP", 1) && !usable("BKIJ", 0) && !usable("", 0));
}

// The Adventure menu's Save, Map, Rail Map and songs (BarPress): the Menu button on the hand's side unless the bar is up,
// then the button where that hand's bar has it, the sequence busy until the tap is over.
void bar_pressed() {
    using Did = BarPress::Did;
    struct Tap {
        int x, y;
    };
    // Plays the press as the main loop does (the sequence first, then the bar read): the taps the game saw.
    const auto play = [](bool land, const std::vector<Btn>& list, int id, bool up, bool left, int slides, Did& did) {
        ntr::TouchSeq seq;
        BarPress press;
        press.ask(seq, id, up, left);
        CHECK(press.pending());
        std::vector<Tap> taps;
        bool was = false;
        int opens = up ? 0 : -1;  // (the frame the bar is at rest from; -1: nobody has asked for it)
        did = Did::Nothing;
        for (int f = 0; f < 400; f++) {
            const ntr::TouchPoint t = seq.resolve({});
            if (t.on && !was) taps.push_back({t.x, t.y});
            was = t.on;
            if (t.on && opens < 0 && slides >= 0) opens = f + slides;
            MenuMatch bar;
            read_bar(ram(land, list), opens >= 0 && f >= opens ? 6 : -1, -1, bar);
            if (press.pending()) CHECK(seq.busy() || f > BarPress::kPatience);
            const Did now = press.step(seq, bar);
            CHECK(press.active() == seq.busy());  // (its own to the end: the train cancels only driving gestures)
            if (now == Did::Nothing) continue;
            CHECK(did == Did::Nothing);  // (once)
            did = now;
        }
        CHECK(!press.pending() && !seq.busy() && !was);
        return taps;
    };
    const struct {
        bool land, left;
        const std::vector<Btn>& list;
    } bars[] = {{true, false, kLandRight}, {true, true, kLandLeft}, {false, false, kTrainRight}, {false, true, kTrainLeft}};
    for (const auto& [land, left, list] : bars) {
        for (const int id : {int(kSave), int(kCollection), int(kMap), int(kRailMap), int(kFlute)}) {
            if (id == kFlute && !land) continue;  // (the train's bar has none)
            const Btn* b = nullptr;
            for (const Btn& i : list)
                if (i.id == id) b = &i;
            const auto inside = [&](const Tap& t) { return t.x >= b->x && t.x < b->x + b->w && t.y >= b->y && t.y < b->y + b->h; };
            Did did;
            for (const int slides : {10, 40, 100}) {  // (however long it takes to come in)
                const std::vector<Tap> t = play(land, list, id, false, left, slides, did);
                CHECK(did == Did::Tapped && t.size() == 2 && on_menu_button(t[0].x, t[0].y, left) && inside(t[1]));
            }
            const std::vector<Tap> t = play(land, list, id, true, left, 0, did);  // (opened from the bar)
            CHECK(did == Did::Tapped && t.size() == 1 && inside(t[0]));
        }
        Did did;
        CHECK(play(land, list, kSave, false, left, -1, did).size() == 1 && did == Did::NoBar);
        std::vector<Btn> g = list;
        for (Btn& b : g) b.enabled = b.id != kMap;
        CHECK(play(land, g, kMap, false, left, 20, did).size() == 1 && did == Did::NoButton);
    }
    // The sequence cancelled (a state loaded): the press goes with it, though a bar is open.
    ntr::TouchSeq seq;
    BarPress press;
    MenuMatch bar;
    read_bar(ram(true, kLandLeft), 6, -1, bar);
    press.ask(seq, kSave, true, true);
    seq.cancel();
    CHECK(press.step(seq, bar) == Did::NoBar && !press.pending() && !press.active() && !seq.busy());
    CHECK(press.step(seq, bar) == Did::Nothing);
    // After the tap the stylus stays up a while, whatever the player still holds: the game sees a tap, not a long touch.
    press.ask(seq, kSave, true, true);
    while (press.pending()) seq.resolve({}), press.step(seq, bar);
    int down = 0, up = 0;
    while (seq.busy()) (seq.resolve({true, 28, 181}).on ? down : up)++;
    CHECK(down == 3 && up >= BarPress::kLift);
}

// Clicks: the open land bar's Collection, and the Menu button, on the hand's side only.
void bar_clicked() {
    for (const auto* list : {&kLandRight, &kLandLeft}) {
        MenuMatch bar;
        CHECK(read_bar(ram(true, *list), 6, -1, bar));
        for (const Btn& b : *list)
            CHECK(on_collection(bar, b.x + b.w / 2, b.y + b.h / 2) == (b.id == kCollection));
    }
    MenuMatch bar;
    CHECK(!on_collection(bar, 87, 176));
    CHECK(read_bar(ram(false, kTrainRight), 6, -1, bar) && !on_collection(bar, 82, 177));  // (the train's stays the game's)
    for (const bool left : {false, true}) {
        const ntr::TouchPoint m = menu_button(left);
        CHECK(m.on && on_menu_button(m.x, m.y, left) && !on_menu_button(m.x, m.y, !left) && !on_menu_button(m.x, 160, left));
        // Its picture: wood, with the oval's green in it; bare wood (an open bar's edge), or the other hand's, is not.
        const auto drawn = [](uint32_t oval, bool at_left) {
            return [=](int x, int y) -> uint32_t {
                if (at_left) return x > 54 ? 0x404040u : y >= 176 && ((x >= 7 && x <= 11) || (x >= 20 && x <= 22) || x == 45) ? oval : 0x713018u;
                return x < 201 ? 0x404040u : (x == 208 && y == 181) || x == 216 || x == 220 ? oval : 0x713018u;
            };
        };
        CHECK(menu_button_shown(drawn(0x92E300, left), left));
        CHECK(!menu_button_shown(drawn(0x713018, left), left));
        CHECK(!menu_button_shown(drawn(0x92E300, !left), left));
    }
}

// The bar with the selector, a frame at a time as the main loop has it (the frame is the snapshot).
void bar_played() {
    MenuSelect sel;
    const Ram r = ram(true, kLandRight);
    uint32_t f = 100;
    int ui = 6;
    const auto step = [&](uint32_t pressed) {
        MenuMatch m;
        read_bar(r, ui, 3, m);
        MenuSelect::In in;
        in.wanted = m.panel != nullptr, in.match = m.panel ? &m : nullptr, in.seq = ++f;
        in.pressed = in.held = pressed;
        return sel.step(in);
    };
    step(0), step(0);
    CHECK(sel.active() && sel.focus() == kBow);
    for (int i = 0; i < MenuSelect::kArmFrames; i++) step(0);
    step(ntr::KeyDown);
    CHECK(sel.focus() == kMap);
    step(0), step(ntr::KeyLeft);
    CHECK(sel.focus() == kCollection);
    MenuSelect::Out o = step(ntr::KeyA);
    CHECK(o.touch && o.x == 87 && o.y == 176);
    for (int i = 0; i < 6; i++) o = step(0);
    CHECK(!o.touch);
    o = step(ntr::KeyB);
    CHECK(o.touch && o.x == 239 && o.y == 178);  // (the close arrow)
    // It slides away: gone at once, the stylus up, and the B still down is not the game's.
    ui = -1;
    o = step(ntr::KeyB);
    CHECK(!o.active && !o.touch && !sel.active() && (o.keys & ntr::KeyB));
    CHECK(!(step(0).keys & ntr::KeyB));
}

void selector_gating_and_wiring() {
    // Synthetic panel verifying the MenuSelect + MenuYield + stick-button separation contract used by main.cpp.
    MenuPanel p;
    p.name = "Synthetic";
    const auto button = [](int pal, float x, float y, float w, float h, bool back = false) {
        const ntr::ObjAnchor a{pal, x, y, w, h};
        return ntr::MenuButton{a, a.box(), true, back};
    };
    p.buttons = {button(3, 4, 166, 16, 24, true), button(2, 28, 165, 40, 24), button(6, 100, 162, 40, 32)};
    const std::vector<MenuPanel> panels = {p};
    const std::vector<ObjRect> bar_objs = {
        obj(4, 166, 16, 24, 3),
        obj(28, 165, 40, 24, 2),
        obj(100, 162, 40, 32, 6),
    };

    MenuMatch match;
    CHECK(ntr::find_panel(bar_objs, panels, match));

    MenuSelect sel;
    MenuYield yield;
    uint32_t seq = 1;

    // 1. Negative gating: cutscenes, dialogue, item-ready, train, flute, empty/title frames keep `wanted = false`.
    for (int i = 0; i < 2; i++) {
        MenuSelect::In mi;
        mi.wanted = false;
        mi.match = &match;
        mi.seq = seq++;
        auto out = sel.step(mi);
        CHECK(!out.active && !sel.active());
    }

    // 2. Settle across two snapshots when wanted = true.
    MenuSelect::In mi;
    mi.wanted = true;
    mi.match = &match;
    mi.seq = seq++;
    auto out = sel.step(mi);
    CHECK(!out.active);  // first snapshot only
    mi.seq = seq++;
    out = sel.step(mi);
    CHECK(out.active && sel.focus() == 1);  // initial skips close arrow (id 0)

    // 3. Stick-derived D-pad in `held` (not in `held_buttons`) does not move focus, while stick_keys swallows it.
    mi.seq = seq++;
    mi.held = ntr::KeyRight;
    mi.pressed = ntr::KeyRight;
    const uint32_t buttons_only = MenuSelect::buttons_held(mi.held, 0u);  // stick only, no physical D-pad
    mi.held = buttons_only;
    mi.pressed = 0;  // physical button not pressed
    out = sel.step(mi);
    CHECK(sel.focus() == 1);
    CHECK((MenuSelect::stick_keys(out.active, false) & ntr::KeyRight) != 0);
    CHECK(MenuSelect::stick_keys(out.active, true) == 0);  // Select + D-pad stays the game's

    // 4. Physical D-pad Right moves focus to button 2, then B taps close arrow after kArmFrames.
    mi.seq = seq++;
    mi.held = ntr::KeyRight;
    mi.pressed = ntr::KeyRight;
    out = sel.step(mi);
    CHECK(sel.focus() == 2);
    for (int f = 0; f < MenuSelect::kArmFrames; f++) {
        mi.seq = seq++;
        mi.held = 0;
        mi.pressed = 0;
        sel.step(mi);
    }
    mi.seq = seq++;
    mi.pressed = ntr::KeyB;
    mi.held = ntr::KeyB;
    out = sel.step(mi);
    CHECK(out.touch && out.x == 12 && out.y == 178);

    // 5. Cutscene/dialogue/flute transition (`wanted = false`) drops selector and cancels touch immediately.
    mi.seq = seq++;
    mi.wanted = false;
    mi.held = 0;
    mi.pressed = 0;
    out = sel.step(mi);
    CHECK(!out.active && !out.touch && !sel.active());

    // 6. MenuYield: right stick summons pointer and yields bar, D-pad press takes it back (`put_away`).
    MenuYield::In yi;
    yi.right_x = 0.8f;
    yi.pointer_up = false;
    yi.looking = true;
    yi.bar = true;
    auto yo = yield.step(yi);
    CHECK(yo.yield && !yo.put_away);
    yi.right_x = 0.0f;
    yi.pointer_up = true;
    yi.pressed = ntr::KeyRight;
    yi.held = ntr::KeyRight;
    yo = yield.step(yi);
    CHECK(!yo.yield && yo.put_away && !yo.opened);
}

void shop_selector_wiring() {
    ShopSelect shop;
    // Empty wares (dormant ST shop_wares): inactive, no touch, no swallowed keys.
    auto o = shop.step({}, ntr::KeyA, ntr::KeyA, 0.0f, 0.0f);
    CHECK(!o.active && !o.touch && o.keys == 0);

    // Synthetic wares: leftmost selected, Right moves to next, A taps after kArmFrames.
    std::vector<ShopWare> wares = {
        {{20, 80, 60, 120}, 40, 100, 1001, false},
        {{100, 80, 140, 120}, 120, 100, 1002, false},
        {{180, 150, 240, 180}, 210, 165, 1003, true},
    };
    o = shop.step(wares, 0, 0, 0, 0);
    CHECK(o.active && shop.highlighted_id() == 1001 && !shop.highlighted_flat());
    o = shop.step(wares, ntr::KeyRight, ntr::KeyRight, 0, 0);
    CHECK(shop.highlighted_id() == 1002);
    o = shop.step(wares, ntr::KeyDown | ntr::KeyRight, ntr::KeyDown, 0, 0);
    CHECK(shop.highlighted_id() == 1003 && shop.highlighted_flat());
    for (int f = 0; f < ShopSelect::kArmFrames; f++) shop.step(wares, 0, 0, 0, 0);
    o = shop.step(wares, ntr::KeyA, ntr::KeyA, 0, 0);
    CHECK(o.touch && o.x == 210 && o.y == 165);
}

}  // namespace

static void back_arrow_screens() {
    for (const int ui : {2, 5, 12, 13, 14, 19, 20}) CHECK(ui_back_arrow(ui));
    for (const int ui : {-2, -1, 0, 1, 3, kUiGameOver, kUiMenuBar, kUiRabbit}) CHECK(!ui_back_arrow(ui));
    for (const int ui : {5, 12, 13, 14, 19, 20}) CHECK(ui_collection(ui));  // (the letters, the stamp book, the train's parts, the shops')
    for (const int ui : {14, 19, 20}) CHECK(ui_shop_page(ui));  // (Alfonzo's cars, Linebeck's, the treasure he buys)
    for (const int ui : {-1, 1, 2, 5, 12, 13, kUiMenuBar, kUiRabbit}) CHECK(!ui_shop_page(ui));
    for (const int ui : {-1, 0, 1, 2, kUiGameOver, kUiMenuBar, kUiRabbit}) CHECK(!ui_collection(ui));
    CHECK(words_up(false, kUiGameOver) && words_up(true, 1));  // (Game Over holds the Adventure menu off as a talk does)
    for (const int ui : {-1, 0, 1, 2, 5, kUiMenuBar, kUiRabbit}) CHECK(!words_up(false, ui));
    // (the train's hearts: the last one, none while it burns, and data that is not there yet)
    CHECK(!train_destroyed(1, 8) && train_destroyed(0, 8) && train_destroyed(0, 4) && !train_destroyed(0, 0) && !train_destroyed(0, 0xE2FFFFFF));
    // The title: the logo is due at steps 1395, 3193 and 4991 (measured); none outside the title (-1) nor in the scenes between.
    for (const int logo : {1395, 3193, 4991}) CHECK(st::title_logo_soon(logo - 6) && st::title_logo_soon(logo + 15) && !st::title_logo_soon(logo - 7));
    for (const int step : {-1, 0, 1388, 1430, 1835, 2105, 3105, 3280}) CHECK(!st::title_logo_soon(step));
    // The shops' questions, as the game drew them: Quit and Buy, then how many to sell. B is the purple button's.
    const auto sprite = [](float px, float py, int palette, int tile) {
        ntr::ObjRect o;
        o.x0 = px, o.y0 = py, o.x1 = px + 64, o.y1 = py + 32, o.palette = palette, o.a2 = uint16_t(tile);
        return o;
    };
    int x = 16, y = 180;
    const std::vector<ntr::ObjRect> list = {sprite(65, 157, 13, 0), sprite(129, 157, 13, 8)}, how_many = {sprite(131, 122, 5, 0x56), sprite(28, 122, 6, 0x56)};
    CHECK(!shop_page_exit(19, list, x, y) && x == 16 && y == 180);  // (OK alone: the arrow)
    CHECK(shop_page_exit(19, {sprite(130, 156, 13, 0), sprite(65, 156, 14, 8), sprite(1, 156, 14, 0)}, x, y) && x == 45 && y == 172);
    CHECK(shop_page_exit(20, how_many, x, y) && x == 72 && y == 138);
    CHECK(!shop_page_exit(19, how_many, x, y));
}

// The realm's name is no conversation (the train's keys were dead for the 3 seconds it shows); a message's box is.
void place_banner_box() {
    CHECK(place_banner(16, 26, 240, 50));
    CHECK(!place_banner(16, 26, 240, 66));    // two lines
    CHECK(!place_banner(16, 136, 240, 176));  // a message below
    CHECK(!place_banner(16, 136, 240, 160));  // one line, but not up there
    CHECK(!place_banner(48, 26, 208, 50));    // a narrower plate
    CHECK(!place_banner(0, 0, 0, 0));
    CHECK(name_plate(16, 26, 240, 50));     // a place's or a boss's name: one line across the top
    CHECK(name_plate(16, 32, 240, 56));
    CHECK(!name_plate(16, 26, 240, 66));    // a message, two lines
    CHECK(!name_plate(16, 136, 240, 160));  // one line, but below
    CHECK(!name_plate(48, 26, 176, 50));    // a short label
    CHECK(!name_plate(0, 0, 0, 0));
}

int main() {
    place_banner_box();
    back_arrow_screens();
    bars_read();
    no_bar();
    bar_pressed();
    bar_clicked();
    bar_played();
    selector_gating_and_wiring();
    shop_selector_wiring();
    if (failures) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::printf("st menus: ok\n");
    return 0;
}
