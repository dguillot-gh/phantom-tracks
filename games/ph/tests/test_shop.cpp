// A purchase the shopkeeper turned down (frontend/src/ph_shop.hpp): the manager's state 2 is the page, and the button
// offered to A is the one at the bottom middle.
#include <cstdint>
#include <cstdio>
#include <map>
#include <vector>

#include "ph_shop.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

namespace {

using ph::shop::Button;

void test_addresses() {
    // (zeldaret/ph data_ov031_02183e80: its name is Europe's address, USA's is 0xA0 lower)
    CHECK(ph::shop::manager_address(ph::Release::Usa) == 0x02183DE0u);
    CHECK(ph::shop::manager_address(ph::Release::Europe) == 0x02183E80u);
    CHECK(ph::shop::manager_address(ph::Release::Korea) == 0x021853E0u);
    CHECK(ph::shop::manager_address(ph::Release::Unknown) == 0);
}

void test_refused_only_in_state_2() {
    std::map<uint32_t, uint32_t> ram;
    const auto peek = [&](uint32_t a) { return ram.count(a) ? ram[a] : 0u; };
    const uint32_t m = 0x0219A000u;
    for (uint32_t s : {0u, 1u, 3u, 4u, 5u}) {
        ram[m] = s;
        CHECK(!ph::shop::refused(m, peek));
    }
    ram[m] = 2;
    CHECK(ph::shop::refused(m, peek));
    // (no manager, or not a pointer into main RAM: another overlay's bytes there)
    ram[0] = 2, ram[0x02400000u] = 2, ram[0x027E0000u] = 2;
    CHECK(!ph::shop::refused(0, peek));
    CHECK(!ph::shop::refused(0x02400000u, peek));
    CHECK(!ph::shop::refused(0x027E0000u, peek));
}

void test_the_button_at_the_bottom_middle() {
    // Quit alone, in the middle along the bottom
    CHECK(ph::shop::continue_button({{104, 170, 152, 190}}) == 0);
    // with others about: one higher up, one at the bottom left and one at the bottom right
    CHECK(ph::shop::continue_button({{104, 20, 152, 40}, {8, 170, 72, 190}, {184, 170, 248, 190}, {100, 172, 156, 191}}) ==
          3);
    // Buy (left) and Quit (right) only: none is in the middle - nothing offered
    CHECK(ph::shop::continue_button({{8, 170, 72, 190}, {184, 170, 248, 190}}) == -1);
    // too thin, not down at the bottom, not yet found (an empty box)
    CHECK(ph::shop::continue_button({{104, 185, 152, 190}}) == -1);
    CHECK(ph::shop::continue_button({{104, 120, 152, 160}}) == -1);
    CHECK(ph::shop::continue_button({{0, 0, 0, 0}}) == -1);
    CHECK(ph::shop::continue_button({}) == -1);
}

}  // namespace

int main() {
    test_addresses();
    test_refused_only_in_state_2();
    test_the_button_at_the_bottom_middle();
    if (failures) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::printf("shop: all passed\n");
    return 0;
}
