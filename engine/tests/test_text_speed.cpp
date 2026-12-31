// Faster text (engine/frontend/src/text_speed.hpp) against a made-up typing step: every letter lands on its own page.
#include <cstdio>
#include <string>
#include <vector>

#include "text_speed.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

using namespace ntr::text_speed;

namespace {
constexpr uint32_t kBase = 0x02100000;

// A window that types two letters a call, goes on over a line break by itself, and stops at a page's end (two lines)
// until it is turned. As in the game, a call made then would type the next page's letters onto the full page.
struct Window {
    std::u16string text;
    size_t at = 0;
    int breaks = 0;
    std::vector<std::u16string> pages{u""};
    bool full = false;
    bool typing() const { return at < text.size(); }
    uint32_t peek(uint32_t a) const { const size_t i = (a - kBase) / 2; return i < text.size() ? text[i] : 0; }
    void call(bool fill = false) {
        for (int n = 0; typing() && (fill || n < 2); n++) {
            const char16_t ch = text[at++];
            if (ch == 0x0A && ++breaks % 2 == 0) { full = true; return; }
            pages.back() += ch;
        }
    }
    void turn() { full = false, pages.push_back(u""); }
};

int frames_for(const std::u16string& text, int setting, bool skip, std::vector<std::u16string>* pages) {
    Window w;
    w.text = text;
    PageGuard g;
    const auto peek = [&](uint32_t a) { return w.peek(a); };
    int f = 0;
    for (; w.typing() && f < 1000; f++) {
        if (w.full) w.turn();
        w.call(skip && f % 9 == 4);
        bool again = g.own_call(kBase + 2 * uint32_t(w.at), peek);
        for (int k = 0; k < setting && again; k++) {
            CHECK(!w.full);  // (never onto a full page)
            w.call();
            again = g.early_call(kBase + 2 * uint32_t(w.at), peek);
        }
    }
    *pages = w.pages;
    return f;
}
}  // namespace

int main() {
    const std::u16string text = u"There's no such thing as\na Ghost Ship! I'll tell\nThe number of the crew is\nknown to nobody at all.\nI'll be off, then.";
    std::vector<std::u16string> slow, fast, faster, skipped;
    const int a = frames_for(text, 0, false, &slow), b = frames_for(text, 1, false, &fast), c = frames_for(text, 2, false, &faster);
    frames_for(text, 2, true, &skipped);
    CHECK(slow.size() == 3 && slow == fast && slow == faster && slow == skipped);
    CHECK(b < a * 3 / 4 && c < b);
    {  // AZEK: Hangul, a colour code and a page turn.
        const std::u16string kr = u"어서 와!\n여기는 배 부품 공장\x1A에드 스승님의 가게란다\n내 이름은 푸조\n에드 스승님의 제자지";
        const int normal = frames_for(kr, 0, false, &slow);
        const int quick = frames_for(kr, 1, false, &fast);
        const int quickest = frames_for(kr, 2, false, &faster);
        frames_for(kr, 2, true, &skipped);
        CHECK(slow.size() == 2 && slow == fast && slow == faster && slow == skipped);
        CHECK(quickest < quick && quick < normal);
        const auto hangul = [](uint32_t) { return u'가'; };
        PageGuard guard;
        CHECK(!guard.own_call(kBase, hangul));
        CHECK(guard.own_call(kBase + 12, hangul));   // six letters
        CHECK(!guard.own_call(kBase + 26, hangul));  // seven: possible skip
    }
    const auto one = [](uint32_t a) -> uint32_t { return a == kBase + 4 ? 0x1Au : 'x'; };
    CHECK(plain_ahead(kBase, 2, one) && !plain_ahead(kBase, 3, one) && !plain_ahead(0, 1, one));  // (a code)
    {  // Spirit Tracks: the extra calls after each letter, for two messages one after the other in memory
        const std::u16string two = u"Come see\nme again\x1Aon a day\uFFFFDon't bother";
        const auto peek = [&](uint32_t a) -> uint32_t { const size_t i = (a - kBase) / 2; return i < two.size() ? two[i] : 0; };
        for (int setting = 1; setting <= 2; setting++) {
            FirstLetterGuard g;
            uint32_t p = kBase;
            const auto frame = [&] {
                int extra = 0;
                p += 2;
                for (bool go = g.own_call(p, peek); extra < setting && go; extra++) p += 2, go = g.early_call(p, peek);
                return extra;
            };
            CHECK(frame() == 0 && frame() == setting);  // (a message's first letter alone, then the setting's)
            for (const char16_t* start : {u"me again", u"on a day"}) {
                p = kBase + 2 * uint32_t(two.find(start)) - 2;
                CHECK(frame() == 0 && frame() == 0 && frame() == setting);  // (the break or code, the first letter)
            }
            p = kBase + 2 * uint32_t(two.find(u"Don't"));
            CHECK(frame() == 0 && frame() == setting);  // (another message)
            p = kBase;
            CHECK(frame() == 0 && frame() == setting);  // (the same one again)
            while (p < kBase + 2 * 7) frame();
            CHECK(p == kBase + 2 * 7);  // (the line's last letter is the game's own)
        }
    }
    if (failures) return 1;
    std::puts("text_speed: all checks passed");
    return 0;
}
