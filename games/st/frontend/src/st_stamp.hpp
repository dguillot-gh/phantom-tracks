// The stamp book at a stamp station: a tap on the page being stamped puts the stamp there, once. The pointer starts in the
// middle of that page, so that A stamps it; the stick may move it first. An empty page
// looked at in the Collection reads the same: the pointer starts there too, and the game stamps nothing.
#pragma once

#include <cstdint>

namespace st::stamp {

constexpr int kUiBook = 12;  // the touch-screen UI (st::ui_mode) while the book is open
// Overlay 14 (USA): the book's left and right page, each a thing that may be touched. Its class; + 0x18 the corner it takes a
// touch from and + 0x1C the size of that box (x, y: a u16 each); + 0x2A not 0 for a page in use,
// + 0x2B not 0 once it has its stamp (it takes no other).
constexpr uint32_t kPages[2] = {0x020B8D34u, 0x020B8DF0u}, kPageClass = 0x020B86ECu;

struct Page {
    bool open = false;  // a page waits for its stamp
    int x = 0, y = 0;   // its middle (DS pixels)
};

template <typename Peek32>
Page page(const Peek32& peek, int ui) {
    if (ui != kUiBook) return {};
    for (const uint32_t at : kPages) {
        if (peek(at) != kPageClass || (peek(at + 0x28) >> 16 & 0xFF) == 0 || peek(at + 0x28) >> 24) continue;
        const uint32_t from = peek(at + 0x18), size = peek(at + 0x1C);
        const int x = int((from & 0xFFFF) + (size & 0xFFFF) / 2), y = int((from >> 16) + (size >> 16) / 2);
        if (x < 256 && y < 192) return {true, x, y};
    }
    return {};
}

}  // namespace st::stamp
