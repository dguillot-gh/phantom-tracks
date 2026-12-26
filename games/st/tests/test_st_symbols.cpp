// The doors opened by a symbol (st_symbols.hpp): which one takes the pen, and its symbol only once the story is there.
#include <cstdio>
#include <map>

#include "st_stamp.hpp"
#include "st_symbols.hpp"

static int fails = 0;
#define CHECK(x) do { if (!(x)) std::printf("FAIL line %d: %s\n", __LINE__, #x), fails++; } while (0)

using namespace st;

int main() {
    constexpr uint32_t kOm = 0x0236A000, kList = 0x0236A100, kPot = 0x0233DE00, kDoor = 0x0233EBDC, kStory = 0x02264CE0;
    std::map<uint32_t, uint32_t> ram = {{symbols::kMapObjects, kOm}, {kOm, kList}, {kOm + 4, kList + 12}, {kList, kPot},
                                        {kList + 8, kDoor}, {kPot, 0x02115C7C}, {kPot + 0x50, 3}, {kDoor, symbols::kDoorClass},
                                        {kDoor + 0x4C, 6}, {kDoor + 0x50, 0}, {symbols::kStoryFlags, kStory}};
    ntr::PuzzleSolve mode = ntr::PuzzleSolve::Now;
    uint32_t clues = 0;
    const auto see = [&](bool tower, bool ocean) {  // (tower: a flag of its floor, which must not matter)
        ram[kStory + 0x14 + 4 * (0x14B >> 5)] = tower ? 1u << (0x14B & 31) : ~(1u << (0x14B & 31));
        ram[kStory + 0x14 + 4 * (0x4D >> 5)] = ocean ? 1u << (0x4D & 31) : ~(1u << (0x4D & 31));
        return symbols::page([&](uint32_t a) { return ram.count(a) ? ram[a] : 0u; }, mode, clues);
    };
    for (const uint32_t state : {0u, 1u, 2u, 4u, 5u, 6u, 7u}) {
        ram[kDoor + 0x50] = state;
        CHECK(!see(true, true).open);
    }
    ram[kDoor + 0x50] = 3;
    CHECK(see(false, true).open && see(false, true).count == 1 && see(false, true).id == kDoor);
    CHECK(see(true, false).count == 1 && see(true, false).options[0] == &symbols::kZ);
    ram[kDoor + 0x4C] = 5;
    CHECK(see(true, false).count == 0);
    CHECK(see(false, true).count == 1 && see(false, true).options[0] == &symbols::kEight);
    // After the clues: the six statues for the eight, in any order; the tablet for the Tower's. Off: no count.
    mode = ntr::PuzzleSolve::Clues;
    for (const uint32_t c : {0u, 1u, 0x30u, 0x3Eu, 0x7Eu}) {
        clues = c;
        CHECK(see(false, true).count == 0 && see(false, true).found == std::popcount(c & 0x3F) && see(false, true).total == 6);
    }
    CHECK(see(false, false).total == 0);
    clues = 0x3F; CHECK(see(false, true).count == 1 && see(false, true).total == 0);
    ram[kDoor + 0x4C] = 6;
    CHECK(see(true, false).count == 0 && see(true, false).found == 0 && see(true, false).total == 1);
    clues = 0x40; CHECK(see(true, false).count == 1 && see(true, false).total == 0);
    mode = ntr::PuzzleSolve::Off, clues = 0; CHECK(see(true, false).open && see(true, false).count == 0 && see(true, false).total == 0);
    mode = ntr::PuzzleSolve::Now;
    // The statues: seen from beside them, in their own room only.
    {
        std::map<uint32_t, uint32_t> m = {{0x027E0CE0, 0x02300000}, {0x02300040, 0x027E0100}, {0x027E042C, 0x027E0800}};
        const auto near = [&](float x, float z, int scene = symbols::kOceanScene, int room = symbols::kOceanRoom) {
            m[0x027E0800] = uint32_t(int32_t(x * 4096)), m[0x027E0808] = uint32_t(int32_t(z * 4096));
            return symbols::statues_near([&](uint32_t a) { return m.count(a) ? m[a] : 0u; }, scene, room);
        };
        for (int i = 0; i < 6; i++) CHECK(near(symbols::kStatues[i].x + 2, symbols::kStatues[i].z - 2) == 1u << i);
        CHECK(near(0, 4.5f) == 0 && near(-24.5f, 5) == 0 && near(-24.5f, -1.5f, 19) == 0 && near(-24.5f, -1.5f, 50, 1) == 0);
        m[0x02300040] = 0; CHECK(near(-24.5f, -1.5f) == 0);
    }
    ram[kDoor + 0x4C] = 2;  // (a symbol on no door of the game)
    CHECK(see(true, true).open && see(true, true).count == 0);
    ram[kOm + 4] = kList + 8;  // (the door is not in the room any more)
    CHECK(!see(true, true).open);
    ram[symbols::kMapObjects] = 0;
    CHECK(!see(true, true).open);
    // The stamp book: the page that takes a touch, and only while the book is what the touch screen shows.
    ram = {{stamp::kPages[0], stamp::kPageClass}, {stamp::kPages[1], stamp::kPageClass}, {stamp::kPages[1] + 0x18, 0x00180092},
           {stamp::kPages[1] + 0x1C, 0x006C004F}, {stamp::kPages[1] + 0x28, 0x00010000}};
    const auto book = [&](int ui) { return stamp::page([&](uint32_t a) { return ram.count(a) ? ram[a] : 0u; }, ui); };
    CHECK(book(12).open && book(12).x == 185 && book(12).y == 78);
    CHECK(!book(5).open);
    ram[stamp::kPages[0] + 0x28] = 0x01010000;  // (an older stamp on the left page: still the right one)
    CHECK(book(12).open && book(12).x == 185);
    ram[stamp::kPages[1] + 0x28] = 0x01010000;  // (stamped)
    CHECK(!book(12).open);
    ram[stamp::kPages[1] + 0x28] = 0;  // (no page there)
    CHECK(!book(12).open);
    if (!fails) std::puts("symbols: all checks passed");
    return fails != 0;
}
