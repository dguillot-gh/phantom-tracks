// The symbol doors and the number sign (ph_symbols.hpp): which symbol belongs where, and only once it was shown.
#include <cstdio>
#include <map>

#include "ph_symbols.hpp"

static int fails = 0;
#define CHECK(x) do { if (!(x)) std::printf("FAIL line %d: %s\n", __LINE__, #x), fails++; } while (0)

using namespace ph;
using assist::DrawSpot;

int main() {
    constexpr uint32_t kDoor = 0x021C0100;
    std::map<uint32_t, uint32_t> ram = {{kDoor, symbols::kTempleDoor}, {kDoor + 0x28, 0x00000021}, {symbols::kTempleCounts, 2},
                                        {symbols::kTempleKinds, 3}, {symbols::kTempleKinds + 4, 2}};
    int set = -1;
    ram[0x027E0E60] = 0x0220C34C, ram[0x0220C34C] = 0x0220C36C, ram[0x0220C36C] = 37, ram[0x0220C36C + 0xB0] = 2;
    ram[0x0220C36C + 0xCC] = 0x022573E4, ram[0x022573E4] = 0x009B0601, ram[0x022573E4 + 0x20] = 0x7800;  // (another floor's)
    ram[0x0220C36C + 0xD0] = 0x0225744C, ram[0x0225744C] = 0x009C0701;
    ntr::PuzzleSolve mode = ntr::PuzzleSolve::Now;
    uint32_t clues = 0;
    const auto see = [&](DrawSpot s, bool hourglass, bool ruins) {
        ram[0x0225744C + 0x20] = hourglass ? 0x00017800 : 0x00017000;  // (three of the four tablets, and one more flag)
        return symbols::page(s, kDoor, [&](uint32_t a) { return ram.count(a) ? ram[a] : 0u; }, [&](int f) { return f == set || (ruins && f == symbols::kRuinsStory); }, mode, clues);
    };
    CHECK(!see(DrawSpot::None, true, true).open);
    // The temple: nothing shown, the hourglass, the Triforce by the game's own flag, both (the Triforce first).
    // (Right away does not wait for the tablets.)
    CHECK(see(DrawSpot::Door, false, false).open && see(DrawSpot::Door, false, false).count == 1);
    for (const ntr::PuzzleSolve m : {ntr::PuzzleSolve::Off, ntr::PuzzleSolve::Clues}) {
        mode = m;
        const bool told = m == ntr::PuzzleSolve::Clues;
        CHECK(see(DrawSpot::Door, false, false).count == 0 && see(DrawSpot::Door, false, false).total == (told ? 4 : 0));
        CHECK(see(DrawSpot::Door, false, false).found == (told ? 3 : 0) && see(DrawSpot::Door, true, false).total == 0);
    }
    CHECK(see(DrawSpot::Door, true, false).count == 1 && see(DrawSpot::Door, true, false).options[0] == &symbols::kHourglass);
    // (After a save and a load the game has forgotten its tablets: the port's own count, with those read since.)
    mode = ntr::PuzzleSolve::Clues, clues = 0x100;
    CHECK(see(DrawSpot::Door, false, false).count == 1);
    clues = 0x800;
    CHECK(see(DrawSpot::Door, false, false).count == 0 && see(DrawSpot::Door, false, false).found == 3);
    clues = 0;
    set = 0x21;
    CHECK(see(DrawSpot::Door, false, false).count == 1 && see(DrawSpot::Door, false, false).options[0] == &symbols::kTriforce);
    CHECK(see(DrawSpot::Door, false, false).total == 0);  // (one to draw: no count)
    const ntr::SymbolPage both = see(DrawSpot::Door, true, false);
    CHECK(both.count == 2 && both.options[both.first] == &symbols::kTriforce && both.judged_once && !both.clear.on);
    ram[kDoor + 0x124] = 1;  // (a door no map has: by hand)
    CHECK(see(DrawSpot::Door, true, true).count == 0);
    // The ruins.
    ram[kDoor] = symbols::kRuinsDoor, ram[kDoor + 0xB0] = 1;
    CHECK(see(DrawSpot::Door, true, false).count == 0);
    CHECK(see(DrawSpot::Door, true, false).total == 0);  // (not before the story is there)
    for (int n = 0; n <= 5; n++) {
        clues = (1u << n) - 1;
        const ntr::SymbolPage p = see(DrawSpot::Door, false, true);
        CHECK(n < 5 ? p.count == 0 && p.found == n && p.total == 5 : p.count == 1 && p.total == 0);
    }
    clues = 0x20; CHECK(see(DrawSpot::Door, false, true).found == 0);  // (another puzzle's)
    mode = ntr::PuzzleSolve::Now, clues = 0;
    CHECK(see(DrawSpot::Door, false, true).count == 1 && see(DrawSpot::Door, false, true).options[0] == &symbols::kRuins);
    ram[kDoor + 0xB0] = 0;
    CHECK(see(DrawSpot::Door, true, true).count == 0);
    ram[kDoor] = 0x02156B28;  // (some other class)
    CHECK(see(DrawSpot::Door, true, true).count == 0);
    // The sign: Right away the number its door wants, else all ten, from 0.
    for (uint32_t n = 0; n < 10; n++) {
        ram[kDoor + 0x64] = n;
        const ntr::SymbolPage right = see(DrawSpot::Sign, false, false);
        CHECK(right.count == 1 && right.options[0] == &symbols::kDigits[n] && right.clear.on);
    }
    ram[kDoor + 0x64] = 10; CHECK(see(DrawSpot::Sign, false, false).count == 10);  // (no such number: the player picks)
    ram[kDoor + 0x64] = 7, mode = ntr::PuzzleSolve::Clues;
    const ntr::SymbolPage sign = see(DrawSpot::Sign, false, false);
    CHECK(sign.count == 10 && sign.first == 0 && !sign.judged_once && sign.clear.on);
    // Every line stays where the game takes the pen.
    const auto inside = [](const ntr::Symbol& s, const ntr::SymbolPlace& p, int x0, int x1, int y0, int y1) {
        for (const ntr::TouchPoint& t : ntr::symbol_path(s, p))
            if (t.on && (t.x < x0 || t.x > x1 || t.y < y0 || t.y > y1)) return false;
        return true;
    };
    for (const ntr::Symbol* s : {&symbols::kHourglass, &symbols::kTriforce, &symbols::kRuins})
        CHECK(inside(*s, symbols::kDoorPlace, 62, 194, 34, 174));
    for (const ntr::Symbol& d : symbols::kDigits) CHECK(inside(d, symbols::kSignPlace, 18, 238, 26, 168));
    if (!fails) std::puts("symbols: all checks passed");
    return fails != 0;
}
