// Astrid's torch map (ph_torch_map.hpp) and the taps made for the player (map_tap_runner.hpp), against a small copy of what
// the game does with them.
#include <cstdio>
#include <cstdlib>
#include <map>

#include "ph_torch_map.hpp"
#include "setting_defaults.hpp"

static int fails = 0;
#define CHECK(x) do { if (!(x)) std::printf("FAIL line %d: %s\n", __LINE__, #x), fails++; } while (0)

using ph::torch_map::read;

struct Game {
    std::map<uint32_t, uint32_t> ram;
    static constexpr uint32_t kObj = 0x0225D970;
    uint32_t cls;
    int since = 0;
    bool was = false;
    ph::Release release;
    explicit Game(uint32_t shift = 0, ph::Release r = ph::Release::Usa) : cls(0x02178884u + shift), release(r) {
        ram[0x027E0F68] = 0x021B84FC, ram[0x021B84FC + 0xC] = 0x021B8928, ram[0x021B84FC + 0x10] = 0x00200002;
        ram[0x021B8928] = 0x0225D8F0, ram[0x021B892C] = kObj;
        ram[0x0225D8F0] = 0x020E2CE4, ram[0x0225D8F0 + 8] = 4;  // (another object, in a state of that number)
        ram[kObj] = cls, ram[kObj + 8] = 4, ram[kObj + 0x68] = 1;
        for (int i = 0; i < 3; i++) ram[kObj + 0x88 + 4 * i] = 0xFFFFFFFF;
        ram[cls + 0x80] = r == ph::Release::Korea ? 0x02174640u : 0x021731C0u + shift;
        const uint32_t row = cls - 0x48 + 32;
        const int t[7] = {3, 103, 48, 80, 132, 240, 95};
        for (int i = 0; i < 7; i++) ram[row + 4 * i] = uint32_t(t[i]);
    }
    uint32_t& state() { return ram[kObj + 8]; }
    uint32_t& taken() { return ram[kObj + 0x64]; }
    ntr::MapTapPuzzle see(int course = 13, int map = 20) {
        return read(course, map, [this](uint32_t a) { const auto i = ram.find(a); return i == ram.end() ? 0u : i->second; }, release);
    }
    // One of the game's frames (30 a second): the stylus going down is a tap, half a second after the third it judges.
    void logic(const ntr::TouchPoint& t) {
        if (state() != 4) return;
        if (t.on && !was && taken() < 3) {
            uint32_t hit = 0xFFFFFFFF;
            const uint32_t row = cls - 0x48 + 32;
            for (uint32_t i = 0; i < 3; i++)
                if (std::abs(int(ram[row + 4 + 8 * i]) - t.x) <= 14 && std::abs(int(ram[row + 8 + 8 * i]) - t.y) <= 14) {
                    bool had = false;
                    for (uint32_t k = 0; k < taken(); k++) had |= ram[kObj + 0x88 + 4 * k] == i;
                    if (!had) hit = i;
                    break;
                }
            ram[kObj + 0x88 + 4 * taken()] = hit, taken()++, since = 0;
        }
        was = t.on;
        if (++since >= 30 && taken() >= 3) state() = 5;
    }
    bool right() { return ram[kObj + 0x88] != ~0u && ram[kObj + 0x8C] != ~0u && ram[kObj + 0x90] != ~0u; }
};

int main() {
    int reads = 0;
    const auto off = ph::torch_map::read(13, 20, [&](uint32_t) { ++reads; return 0u; }, ph::Release::Unknown);
    CHECK(!off.open && reads == 0);
    {  // What is read: the game's own places; nowhere else, in no other state, for no other class.
        Game g;
        const ntr::MapTapPuzzle p = g.see();
        CHECK(p.open && p.count == 3 && p.taken == 0);
        CHECK(p.targets[0].x == 103 && p.targets[0].y == 48 && p.targets[1].x == 80 && p.targets[1].y == 132 && p.targets[2].x == 240 && p.targets[2].y == 95);
        CHECK(!g.see(13, 0).open && !g.see(11, 20).open && !g.see(-1, -1).open);
        for (uint32_t s : {0u, 1u, 2u, 3u, 5u, 6u, 7u, 8u, 9u, 10u}) {
            g.state() = s;
            CHECK(!g.see().open);
        }
        g.state() = 4, g.ram[g.cls + 0x80] = 0x02170000;
        CHECK(!g.see().open);
        Game e(0xA0);  // Europe
        CHECK(e.see().open && e.see().targets[2].x == 240);
        // Korea: its own class, and neither release takes the other's.
        constexpr uint32_t kKorea = 0x02179DA4u - 0x02178884u;
        Game k(kKorea, ph::Release::Korea);
        CHECK(k.see().open && k.see().count == 3 && k.see().targets[0].x == 103 && k.see().targets[2].y == 95);
        CHECK(!k.see(13, 0).open && !k.see(11, 20).open);
        k.release = ph::Release::Usa;
        CHECK(!k.see().open);
        Game w(0, ph::Release::Korea);
        w.ram[w.cls + 0x80] = 0x021731C0u;
        CHECK(!w.see().open);
        Game b;
        b.ram[0x027E0F68] = 0;
        CHECK(!b.see().open);
    }
    for (int every : {1, 2, 3}) {  // The whole of it, the game looking every frame or every second or third.
        Game g;
        ntr::MapTapRunner run;
        int f = 0, first = 0, taps = 0;
        bool was = false;
        for (; f < 600 && g.state() == 4; f++) {
            const ntr::TouchPoint t = run.step(g.see(), true);
            if (t.on && !was) taps++, first = first ? first : f;
            was = t.on;
            if (f % every == 0) g.logic(t);
        }
        CHECK(g.state() == 5 && g.right() && taps == 3 && first >= 30 && f < 240);
        for (int i = 0; i < 200; i++) CHECK(!run.step(g.see(), true).on);  // (over: the stylus stays up)
    }
    {  // Korea, with one place already marked: the other two are, and it is right.
        Game g(0x02179DA4u - 0x02178884u, ph::Release::Korea);
        g.logic({true, 83, 130}), g.logic({});
        ntr::MapTapRunner run;
        for (int f = 0; f < 600 && g.state() == 4; f++) g.logic(run.step(g.see(), true));
        CHECK(g.state() == 5 && g.right() && g.taken() == 3);
    }
    {  // Its words, before the marks and after them: left up to be read, then one tap turns the page; not by hand, nor
       // while the game judges.
        for (const uint32_t s : {3u, 6u}) {
            Game g;
            g.state() = s;
            CHECK(g.see().text && !g.see().open);
            ntr::MapTapRunner run;
            int first = -1, taps = 0;
            bool was = false;
            for (int f = 0; f < 200; f++) {
                const auto t = run.step(g.see(), true);
                if (t.on && !was) taps++, first = first < 0 ? f : first;
                was = t.on;
            }
            CHECK(taps == 1 && first >= 120 && first <= 180);
            for (int f = 0; f < 400; f++) CHECK(!run.step(g.see(), false).on);
        }
        Game g;
        g.state() = 5;
        CHECK(!g.see().text && !g.see().open);
    }
    {  // Interrupted after the first tap (a state loaded, the scene gone): the stylus up at once, then again from the start.
        Game g;
        ntr::MapTapRunner run;
        int f = 0;
        for (; g.taken() == 0 && f < 200; f++) g.logic(run.step(g.see(), true));
        CHECK(g.taken() == 1);
        CHECK(!run.step(ntr::MapTapPuzzle{}, true).on);
        Game n;
        for (int i = 0; i < 30; i++) CHECK(!run.step(n.see(), true).on);
        for (f = 0; f < 600 && n.state() == 4; f++) n.logic(run.step(n.see(), true));
        CHECK(n.state() == 5 && n.right());
    }
    {  // A finger takes over in the middle of a tap; what it marked is not marked again.
        Game g;
        ntr::MapTapRunner run;
        int f = 0;
        ntr::TouchPoint t;
        while (!(t = run.step(g.see(), true)).on && f++ < 200) {}
        CHECK(t.on && !run.step(g.see(), false).on);
        g.logic({}), g.logic({true, 83, 130}), g.logic({});
        CHECK(g.taken() == 1);
        for (f = 0; f < 600 && g.state() == 4; f++) g.logic(run.step(g.see(), true));
        CHECK(g.state() == 5 && g.right());
    }
    {  // A wrong mark made by hand: the rest are made, and the game says no (the map can be tried again).
        Game g;
        ntr::MapTapRunner run;
        g.logic({true, 10, 10}), g.logic({});
        for (int f = 0; f < 600 && g.state() == 4; f++) g.logic(run.step(g.see(), true));
        CHECK(g.state() == 5 && !g.right() && g.taken() == 3);
    }
    {  // Never with the setting off.
        Game g;
        ntr::MapTapRunner run;
        for (int f = 0; f < 600; f++) CHECK(!run.step(g.see(), ntr::puzzles_automatic(false, false)).on);
    }
    std::printf(fails ? "torch map: %d failures\n" : "torch map: ok\n", fails);
    return fails != 0;
}
