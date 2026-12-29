// Symbols drawn for the player (frontend/src/symbol_draw.hpp): the line, who may have it, and what stops it.
#include <cstdio>
#include <cstdlib>

#include "symbol_draw.hpp"
#include "symbol_guide.hpp"

static int fails = 0;
#define CHECK(x) do { if (!(x)) std::printf("FAIL line %d: %s\n", __LINE__, #x), fails++; } while (0)

using namespace ntr;

static constexpr SymbolPoint kZAt[] = {{0, 0}, {63, 0}, {0, 63}, {63, 63}};
static constexpr SymbolPoint kTwoAt[] = {{0, 0}, {63, 0}, kPenUp, {30, 0}, {30, 63}};
static constexpr Symbol kZ{"Z", kZAt, 4}, kTwo{"two", kTwoAt, 5};

static SymbolPage door(const Symbol* s) {
    SymbolPage p;
    p.open = true, p.id = 0x021C0100;
    if (s) p.options[p.count++] = s;
    return p;
}
static int lines(const std::vector<TouchPoint>& path) {
    int n = 0;
    bool was = false;
    for (const TouchPoint& t : path) n += t.on && !was, was = t.on;
    return n;
}

int main() {
    {  // The line: one touch, no jump, from corner to corner, each corner there for two of the game's looks.
        const std::vector<TouchPoint> z = symbol_path(kZ, {});
        CHECK(lines(z) == 1 && z.front() == (TouchPoint{true, 88, 56}) && z.back() == (TouchPoint{true, 168, 136}));
        for (size_t i = 1; i < z.size(); i++)
            CHECK(std::abs(z[i].x - z[i - 1].x) <= 5 && std::abs(z[i].y - z[i - 1].y) <= 5);
        int corner = 0;
        for (const TouchPoint& t : z) corner += t == (TouchPoint{true, 168, 56});
        CHECK(corner >= 3);
        CHECK(lines(symbol_path(kTwo, {})) == 2);
        CHECK(symbol_path(Symbol{}, {}).empty());
    }
    {  // Offered, and drawn on A: not by itself, and not by the A that closed the text before the page.
        SymbolDrawer d;
        const SymbolPage p = door(&kZ);
        CHECK(!d.step(p, true, true, 0).drawing);
        for (int i = 0; i < 100; i++) {
            const auto o = d.step(p, true, false, 0);
            CHECK(!o.drawing && !o.touch.on && o.offered == &kZ && !o.more);
        }
        CHECK(d.step(p, true, true, 0).drawing);
        int touched = 0;
        while (true) {
            const auto o = d.step(p, true, false, 0);
            if (!o.drawing) break;
            touched += o.touch.on;
        }
        CHECK(touched == int(symbol_path(kZ, p.place).size()));
    }
    {  // Not taken, and the page still up: offered again at once, no frame without either (the pointer would come up).
        SymbolDrawer d;
        const SymbolPage p = door(&kZ);
        for (int i = 0; i < 10; i++) d.step(p, true, false, 0);
        CHECK(d.step(p, true, true, 0).drawing);
        for (int i = 0; i < 300; i++) {
            const auto o = d.step(p, true, false, 0);
            CHECK(o.drawing || o.offered == &kZ);
        }
        CHECK(!d.busy());
    }
    {  // Nothing they have not been shown, nothing with the setting off: the page is theirs.
        SymbolDrawer d;
        for (int i = 0; i < 20; i++) CHECK(!d.step(door(nullptr), true, true, 0).offered && !d.busy());
        for (int i = 0; i < 20; i++) CHECK(!d.step(door(&kZ), false, true, 0).offered && !d.busy());
        SymbolPage shut = door(&kZ);
        shut.open = false;
        for (int i = 0; i < 20; i++) CHECK(!d.step(shut, true, true, 0).offered && !d.busy());
    }
    {  // A finger on it, or the page gone: the pen is up at once.
        for (const bool gone : {false, true}) {
            SymbolDrawer d;
            SymbolPage p = door(&kZ);
            for (int i = 0; i < 10; i++) d.step(p, true, false, 0);
            d.step(p, true, true, 0);
            for (int i = 0; i < 10; i++) CHECK(d.step(p, true, false, 0).touch.on);
            if (gone) p.open = false;
            CHECK(!d.step(p, gone, false, 0).touch.on && !d.busy());
        }
    }
    {  // Not taken twice: the third time it is the player's. Another page starts afresh.
        SymbolDrawer d;
        SymbolPage p = door(&kZ), shut;
        const auto draw = [&] {
            for (int i = 0; i < 10; i++) d.step(p, true, false, 0);
            const bool on = d.step(p, true, true, 0).drawing;
            while (d.busy()) d.step(p, true, false, 0);
            for (int i = 0; i < 30; i++) d.step(shut, true, false, 0);
            return on;
        };
        CHECK(draw() && draw() && !draw() && d.given_up());
        p.id++;
        CHECK(draw());
        d.reset();
        CHECK(draw() && draw() && !draw());
    }
    {  // A number: picked with the D-pad, round at the ends, repeating when held; wiped first; as often as they like.
        SymbolDrawer d;
        SymbolPage p = door(nullptr);
        Symbol ten[10];
        for (int i = 0; i < 10; i++) ten[i] = kZ, p.options[p.count++] = &ten[i];
        p.judged_once = false, p.clear = {true, 233, 175};
        CHECK(d.step(p, true, false, 0).offered == &ten[0]);
        CHECK(d.step(p, true, false, -1).offered == &ten[9] && d.step(p, true, false, -1).offered == &ten[9]);
        d.step(p, true, false, 0);
        CHECK(d.step(p, true, false, 1).offered == &ten[0]);
        for (int i = 0; i < 40; i++) d.step(p, true, false, 1);
        const auto held = d.step(p, true, false, 0);
        CHECK(held.offered == &ten[3] && held.more);
        for (int t = 0; t < 5; t++) {
            for (int i = 0; i < 10; i++) d.step(p, true, false, 0);
            CHECK(d.step(p, true, true, 0).drawing);
            CHECK(d.step(p, true, false, 0).touch == p.clear);
            while (d.busy()) d.step(p, true, false, 0);
            CHECK(d.step(p, true, false, 0).offered == &ten[3]);  // (the same one again)
        }
    }
    {  // Multi-stroke digit interrupted mid-stroke (e.g. B on Oshus's sign or touch): pen lifts immediately.
        SymbolDrawer d;
        SymbolPage p = door(&kTwo);
        p.clear = {true, 233, 175};
        for (int i = 0; i < 10; i++) d.step(p, true, false, 0);
        CHECK(d.step(p, true, true, 0).drawing);
        CHECK(d.step(p, true, false, 0).touch == p.clear);
        const auto cut = d.step(p, false, false, 0);
        CHECK(!cut.drawing && !cut.touch.on && !d.busy());
    }
    {  // Player-facing guide and clue note localise to Spanish.
        SymbolDrawer::Out o;
        static constexpr Symbol kTri{"Triforce", kZAt, 4};
        o.offered = &kTri, o.more = false;
        set_ui_spanish(false);
        CHECK(symbol_guide(o, "A", "B") == "A: draw the Triforce   B: back");
        CHECK(clue_note(2, 5) == "2 of 5 clues found");
        set_ui_spanish(true);
        CHECK(symbol_guide(o, "A", "B") == "A: dibujar la Trifuerza   B: volver");
        CHECK(clue_note(2, 5) == "2 de 5 pistas encontradas");
        set_ui_spanish(false);
    }
    if (!fails) std::puts("symbol draw: all checks passed");
    return fails != 0;
}
