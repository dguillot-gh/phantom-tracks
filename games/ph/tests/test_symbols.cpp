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
    const auto see = [&](DrawSpot s, bool hourglass, bool ruins) {
        ram[0x0225744C + 0x20] = hourglass ? 0x00017800 : 0x00017000;  // (three of the four tablets, and one more flag)
        return symbols::page(s, kDoor, [&](uint32_t a) { return ram.count(a) ? ram[a] : 0u; }, [&](int f) { return f == set || (ruins && f == symbols::kRuinsStory); });
    };
    CHECK(!see(DrawSpot::None, true, true).open);
    // The temple: nothing shown, the hourglass, the Triforce by the game's own flag, both (the Triforce first).
    CHECK(see(DrawSpot::Door, false, false).open && see(DrawSpot::Door, false, false).count == 0);
    CHECK(see(DrawSpot::Door, false, true).count == 0);
    CHECK(see(DrawSpot::Door, true, false).count == 1 && see(DrawSpot::Door, true, false).options[0] == &symbols::kHourglass);
    set = 0x21;
    CHECK(see(DrawSpot::Door, false, false).count == 1 && see(DrawSpot::Door, false, false).options[0] == &symbols::kTriforce);
    const ntr::SymbolPage both = see(DrawSpot::Door, true, false);
    CHECK(both.count == 2 && both.options[both.first] == &symbols::kTriforce && both.judged_once && !both.clear.on);
    ram[kDoor + 0x124] = 1;  // (a door no map has: by hand)
    CHECK(see(DrawSpot::Door, true, true).count == 0);
    // The ruins.
    ram[kDoor] = symbols::kRuinsDoor, ram[kDoor + 0xB0] = 1;
    CHECK(see(DrawSpot::Door, true, false).count == 0);
    CHECK(see(DrawSpot::Door, false, true).count == 1 && see(DrawSpot::Door, false, true).options[0] == &symbols::kRuins);
    ram[kDoor + 0xB0] = 0;
    CHECK(see(DrawSpot::Door, true, true).count == 0);
    ram[kDoor] = 0x02156B28;  // (some other class)
    CHECK(see(DrawSpot::Door, true, true).count == 0);
    // The sign: all ten, from 0, whatever the answer is.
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
