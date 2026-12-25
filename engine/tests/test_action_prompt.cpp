// The action prompt's label (action_prompt.hpp): what is in front of the verb, and the game's speech bubble made to the
// label's size. The bubble here is drawn for the test in the same shape (the games' own is in the player's ROM).
#include <cstdio>

#include "action_prompt.hpp"
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

static int failures = 0;
#define CHECK(x) \
    do { \
        if (!(x)) std::printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #x), failures++; \
    } while (0)

using namespace ntr;

constexpr uint32_t kIn = 0xFFFFFFFFu, kLine = 0xFFB0B0B0u, kPoint = 0xFF00FF00u;

// 32 wide, `body` rows and the pointer's: a line one pixel in, clear corners, the pointer in its own colour.
static RomPicture art(int body) {
    RomPicture p;
    p.w = 32, p.h = body + prompt::kTip;
    p.argb.assign(size_t(p.w) * size_t(p.h), 0);
    for (int y = 0; y < p.h; y++)
        for (int x = 0; x < p.w; x++) {
            uint32_t c = 0;
            if (y < body) {
                const bool corner = (x < 2 || x > 29) && (y < 2 || y >= body - 2);
                c = corner ? 0 : x == 1 || x == 30 || y == 1 || y == body - 2 ? kLine : kIn;
            }
            if (y >= body - 2 && std::abs(x - prompt::kArtTip) <= 3 - (y - body) / 2) c = kPoint;
            p.argb[size_t(y) * 32 + size_t(x)] = c;
        }
    return p;
}

static void bubbles(int body) {
    const RomPicture a = art(body);
    for (const int w : {20, 33, 80})
        for (const int tip : {-50, w / 2, 500}) {
            const int h = 14;
            const RomPicture p = prompt::bubble(a, w, h, tip);
            CHECK(p.w == w && p.h == h + prompt::kTip && p.argb.size() == size_t(p.w) * size_t(p.h));
            if (p.empty()) return;
            const auto at = [&](int x, int y) { return p.argb[size_t(y) * size_t(w) + size_t(x)]; };
            CHECK(at(0, 0) == 0 && at(w - 1, 0) == 0 && at(0, h - 1) == 0 && at(w - 1, h - 1) == 0);
            CHECK(at(w / 2, 1) == kLine && at(1, h / 2) == kLine && at(w - 2, h / 2) == kLine && at(w / 2, h / 2) == kIn);
            int first = w, last = -1;  // (the pointer: whole, between the corners)
            for (int x = 0; x < w; x++)
                if (at(x, h) == kPoint) first = std::min(first, x), last = std::max(last, x);
            CHECK(last - first == 6 && first >= prompt::kCorner && last < w - prompt::kCorner);
            CHECK(at((first + last) / 2, h + prompt::kTip - 1) == kPoint && at((first + last) / 2, h - 2) == kPoint);
            if (tip == w / 2) CHECK((first + last) / 2 == std::clamp(tip, 9, w - 10));
        }
}

int main() {
    bubbles(26);  // Phantom Hourglass's
    bubbles(24);  // Spirit Tracks'
    CHECK(prompt::bubble(RomPicture{}, 40, 14, 20).empty());
    CHECK(prompt::bubble(art(26), 8, 14, 4).empty());
    const std::string icon = icons::key_icon(44), name = "Space";
    CHECK(prompt::label_key(false, icon).empty() && prompt::label_key(false, name, true).empty());
    CHECK(prompt::label_key(true, icon) == icon && prompt::label_key(true, name) == "A" && prompt::label_key(true, "") == "A");
    CHECK(prompt::label_key(true, name, true) == name && prompt::label_key(true, "", true) == "A");
    if (!failures) std::puts("action prompt: all checks passed");
    return failures ? 1 : 0;
}
