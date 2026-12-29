// The puzzles' clues seen (clue_memory.hpp): kept with the save slot they belong to and with save states, and with nothing else.
#include <cstdio>
#include <map>

#include "clue_memory.hpp"
#include "setting_defaults.hpp"

static int fails = 0;
#define CHECK(x) do { if (!(x)) std::printf("FAIL line %d: %s\n", __LINE__, #x), fails++; } while (0)

using namespace ntr;

// A console as the keeper sees it: two save slots on the card, and the memory a save state keeps.
struct Console {
    std::map<uint32_t, uint32_t> ram;
    std::vector<uint8_t> slots[2] = {std::vector<uint8_t>(64, 0xFF), std::vector<uint8_t>(64, 0xFF)};
    int slot = 0;
    ClueKeeper keeper;
    std::string file;  // the clue file as last written

    uint32_t seen() { return ClueMemory::get([&](uint32_t a) { return ram.count(a) ? ram[a] : 0u; }); }
    void see(uint32_t bits) { ClueMemory::set([&](uint32_t a, uint32_t v) { ram[a] = v; }, seen() | bits); }
    void frame(bool title, bool playing, bool saved = false) {
        const ClueKeeper::In in{title, playing, saved, slots[slot].data(), slots[slot].size()};
        if (keeper.step(in, [&](uint32_t a) { return ram.count(a) ? ram[a] : 0u; }, [&](uint32_t a, uint32_t v) { ram[a] = v; }))
            file = keeper.book.text();
    }
    void play(int frames = 3) { while (frames-- > 0) frame(false, true); }
    void title() { for (int i = 0; i < 3; i++) frame(true, false); }
    void load(int which) { title(), slot = which, frame(false, false), play(); }
    // The game writes its save in parts, over a few frames.
    void save(uint8_t mark) {
        for (int part = 0; part < 4; part++) {
            for (int i = 0; i < 16; i++) slots[slot][size_t(part * 16 + i)] = uint8_t(mark + i);
            frame(false, true, true), play(5);
        }
        play(ClueKeeper::kSettle + 5);
    }
    // The program closed and started again: only the card and the file are left.
    void restart() {
        const std::string kept = file;
        ram.clear(), keeper = {}, keeper.book.read(kept);
    }
};

int main() {
    // The setting.
    CHECK(puzzle_solve(kPuzzleSolveDefault) == PuzzleSolve::Off && puzzle_solve(9) == PuzzleSolve::Now && puzzle_solve(-1) == PuzzleSolve::Off);
    CHECK(!puzzles_automatic(PuzzleSolve::Off, false) && puzzles_automatic(PuzzleSolve::Clues, false) && puzzles_automatic(PuzzleSolve::Now, false));
    CHECK(!puzzles_automatic(PuzzleSolve::Clues, true) && !puzzles_automatic(PuzzleSolve::Now, true));

    {  // Saved, closed and loaded; not saved: forgotten, as the game forgets it.
        Console c;
        c.load(0); CHECK(c.seen() == 0);
        c.see(1), c.see(1), c.see(4); CHECK(c.seen() == 5);
        c.save(10); CHECK(c.seen() == 5 && c.keeper.book.size() == 1);  // (no line left of a save half written)
        c.see(2); CHECK(c.seen() == 7);
        c.restart(), c.load(0); CHECK(c.seen() == 5);
        c.see(2), c.save(20), c.restart(), c.load(0); CHECK(c.seen() == 7);
        c.save(30), c.restart(), c.load(0); CHECK(c.seen() == 7);  // (saved again with nothing new)
        // Back to the title and in again, without a restart.
        c.see(8), c.title(); CHECK(c.seen() == 0);
        c.load(0); CHECK(c.seen() == 7);
    }
    {  // The other slot, a new game in this one, a copy, and a save from elsewhere.
        Console c;
        c.load(0), c.see(3), c.save(10);
        c.load(1); CHECK(c.seen() == 0);
        c.see(4), c.save(50), c.load(0); CHECK(c.seen() == 3);
        c.load(1); CHECK(c.seen() == 4);
        c.title(), c.slots[1] = c.slots[0], c.load(1); CHECK(c.seen() == 3);
        c.title(), c.slots[0].assign(64, 0xFF), c.load(0); CHECK(c.seen() == 0);  // (erased: a new game)
        c.save(90), c.restart(), c.load(0); CHECK(c.seen() == 0);
        c.title(), c.slots[0].assign(64, 0x33), c.load(0); CHECK(c.seen() == 0);  // (a console's)
    }
    {  // Save states: the clues go back and forth with them, and the next save has what the state had.
        Console c;
        c.load(0), c.see(1);
        const auto state = c.ram;
        c.see(6); CHECK(c.seen() == 7);
        c.ram = state, c.keeper.on_state_loaded(), c.play(); CHECK(c.seen() == 1);
        c.save(10), c.restart(), c.load(0); CHECK(c.seen() == 1);
        // From before there was such a memory; and one loaded right at the start, before any title.
        c.ram.clear(), c.keeper.on_state_loaded(), c.play(); CHECK(c.seen() == 0);
        c.restart(), c.ram = state, c.keeper.on_state_loaded(), c.play(); CHECK(c.seen() == 1);
        c.ram[ClueMemory::kAt + 4] = 0xFFFF; CHECK(c.seen() == 0);  // (not ours: nothing seen)
    }
    {  // The file: read as written, CRLF accepted, junk left out, LRU touch, and never longer than kMost.
        ClueBook b;
        CHECK(!b.put(1, 0) && b.put(1, 3) && !b.put(1, 3) && b.put(1, 7) && b.size() == 1);
        for (uint64_t i = 2; i < ClueBook::kMost + 100; i++) b.put(i, 1);
        CHECK(b.size() == ClueBook::kMost && b.find(1) == 0 && b.find(ClueBook::kMost + 99) == 1);
        ClueBook r;
        r.read(b.text()); CHECK(r.text() == b.text());
        r.read("clues 1\r\n00000000000000ff 00000005\r\n"); CHECK(r.size() == 1 && r.find(0xFF) == 5);
        r.read("clues 1\nnonsense\n00000000000000ff 00000005"); CHECK(r.size() == 1 && r.find(0xFF) == 5);
        r.read("something else\n00000000000000ff 00000005\n"); CHECK(r.size() == 0);
        r.read(""); CHECK(r.size() == 0);
    }
    {  // Two slots: saving 100 times on slot 1 does not evict slot 0.
        Console c;
        c.load(0), c.see(0x15), c.save(1);
        c.load(1), c.see(0x02);
        for (int s = 2; s <= 102; s++) c.save(uint8_t(s));
        c.restart(), c.load(0);
        CHECK(c.seen() == 0x15);
    }
    {  // The texts: in any order, one twice, others beside them.
        static constexpr ClueText::Line kLines[] = {{21, 16, 20, 0}, {13, 43, 43, 6}};
        ClueText::shown(21, 16); CHECK(ClueText::take() == 0);  // (nobody watches yet)
        ClueText::watch(kLines, 2);
        ClueText::shown(21, 20), ClueText::shown(21, 16), ClueText::shown(21, 16), ClueText::shown(21, 15);
        ClueText::shown(21, 21), ClueText::shown(20, 17); CHECK(ClueText::take() == 0x11 && ClueText::take() == 0);
        ClueText::shown(13, 43); CHECK(ClueText::take() == 0x40);
    }
    {  // The note: once for a page, not over and over; again with another clue, another puzzle, or after a while away.
        ClueNote n;
        const auto count = [&](int frames, bool open, uint32_t id, int found, int total) {
            int up = 0;
            while (frames-- > 0) up += n.step(open, id, found, total);
            return up;
        };
        CHECK(count(1000, true, 1, 2, 5) == ClueNote::kShown);
        count(30, false, 0, 0, 0); CHECK(count(1000, true, 1, 2, 5) == 0);  // (a drawing not taken: the page comes back)
        CHECK(count(1000, true, 1, 3, 5) == ClueNote::kShown && count(1000, true, 2, 3, 5) == ClueNote::kShown);
        count(ClueNote::kAway, false, 0, 0, 0); CHECK(count(1000, true, 2, 3, 5) == ClueNote::kShown);
        CHECK(count(100, true, 2, 0, 0) == 0);
        n.reset(); CHECK(count(1000, true, 2, 3, 5) == ClueNote::kShown);
    }
    if (!fails) std::puts("clue memory: all checks passed");
    return fails != 0;
}
