// The buttons and keys as icons (frontend/src/button_icons.hpp): which icon each control has, the controls without one
// (named in words instead), and the icon font: a picture for every code, drawn at the text's height.
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>

#include "button_icons.hpp"
#include "button_map.hpp"

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

using namespace ntr;
using namespace ntr::icons;

// The character a one-icon string holds (0: not one icon).
static uint32_t code(const std::string& s) {
    if (s.size() != 3 || !starts_with_icon(s)) return 0;
    return (uint32_t(uint8_t(s[0])) & 15) << 12 | (uint32_t(uint8_t(s[1])) & 63) << 6 | (uint32_t(uint8_t(s[2])) & 63);
}

static void pads() {
    const auto is = [](const std::string& s, Family f, PadIcon i) { return code(s) == code(pad_icon(f, i)) && code(s); };
    // A face button has the letter or shape printed on it, whoever made the pad: the same place on an Xbox pad is A and
    // on a Nintendo one B.
    CHECK(is(button_icon(Family::Xbox, kPadSouth, 1), Family::Xbox, kFaceA));
    CHECK(is(button_icon(Family::Nintendo, kPadSouth, 2), Family::Nintendo, kFaceB));
    CHECK(is(button_icon(Family::PlayStation, kPadSouth, 5), Family::PlayStation, kFaceA));
    CHECK(is(button_icon(Family::PlayStation, kPadNorth, 8), Family::PlayStation, kFaceY));
    CHECK(is(button_icon(Family::PlayStation, kPadSouth, 1), Family::Xbox, kFaceA));
    CHECK(button_icon(Family::Xbox, kPadSouth, 0).empty());
    CHECK(is(button_icon(Family::Nintendo, kPadRightShoulder, 0), Family::Nintendo, kShoulderR));
    CHECK(is(button_icon(Family::Xbox, kPadLeft, 0), Family::Xbox, kDpadLeft));
    CHECK(!button_icon(Family::Xbox, kPadStart, 0).empty() && button_icon(Family::PlayStation, kPadStart, 0).empty());
    CHECK(button_icon(Family::Xbox, -1, 1).empty());
    // The phone's own buttons.
    CHECK(is(ds_button_icon(kDsA), Family::Nintendo, kFaceA) && is(ds_button_icon(kDsL), Family::Nintendo, kShoulderL));
    CHECK(ds_button_icon(kDsStart).empty() && ds_button_icon(-1).empty());
}

static void keys() {
    std::set<uint32_t> seen;
    int count = 0;
    for (int k = 0; k < 512; k++) {
        const std::string s = key_icon(k);
        if (s.empty()) continue;
        CHECK(code(s) >= kKeys && code(s) <= kLast);
        seen.insert(code(s));
        count++;
    }
    CHECK(count == int(kLetters + kDigits + kFunctionKeys + kOtherKeyCount) && int(seen.size()) == count);
    CHECK(code(key_icon(4)) == kKeys && code(key_icon(29)) == kKeys + 25);  // (A, Z)
    for (int k : {-1, 0, 75, 78, 74, 88, 225, 229}) CHECK(key_icon(k).empty());  // (Page Up, the numpad, Shift...)
}

static void lines() {
    CHECK(place_hint(true, false) == "Stick: move  L/R: size  A: done  B: cancel  Y: reset");
    CHECK(place_hint(true, false, {"", "LB", "RB", "B", "A", "X"}) == "Stick: move  LB/RB: size  B: done  A: cancel  X: reset");
    CHECK(shoulder_name(Family::Xbox, kPadLeftTrigger) == "LT" && shoulder_name(Family::PlayStation, kPadRightShoulder) == "R1" &&
          shoulder_name(Family::Nintendo, kPadRightTrigger) == "ZR" && shoulder_name(Family::Xbox, kPadStart) == "Start");
    CHECK(place_hint(true, true) == place_hint(true, false));  // (no icon known: the names)
    CHECK(place_hint(true, true, {"s", "l", "r", "a", "b", "y"}) == "s: move  l/r: size  a: done  b: cancel  y: reset");
    CHECK(place_hint(false, false) == "Arrows: move  -/=: size  Enter: done  Esc: cancel  R: reset");
    const std::string keys = place_hint(false, true);
    CHECK(starts_with_icon(keys) && keys.find("Arrows") == std::string::npos);
    CHECK(cells(keys) == 9 * kCells + float(std::string(": move  : size  : done  : cancel  : reset").size()));
    CHECK(key_note(63, "F6", false) == "(F6)" && key_note(63, "F6", true) == key_icon(63));
    CHECK(key_note(75, "Page Up", true) == "(Page Up)");
}

static void text() {
    CHECK(!starts_with_icon("") && !starts_with_icon("A") && !starts_with_icon("\xE2\x80\xA6"));
    CHECK(starts_with_icon(key_icon(4) + " Speak"));
    CHECK(cells("Read") == 4.0f && cells(key_icon(4) + " Read") == kCells + 5.0f);
    CHECK(spaced("the D-pad") == "the D-pad" && spaced(key_icon(4) + key_icon(5)) == key_icon(4) + " " + key_icon(5) + " ");
    // In a rewritten message an icon is one character.
    CHECK(!is_icon('A') && is_icon(kFirst) && is_icon(kLast) && !is_icon(kLast + 1) && !is_icon(kFirst - 1));
    CHECK(kLast < 0xF900);  // (inside the private use area: no letter of any language)
}

static void font_pictures() {
    CHECK(font() != nullptr);
    for (uint32_t c = kFirst; c <= kLast; c++) {
        // (a PlayStation pad's Start and Select are named: their places in the font are empty)
        if (c == kFirst + kPadIcons + kStart || c == kFirst + kPadIcons + kSelect) continue;
        int w = 0, h = 0, x = 0, y = 0;
        unsigned char* p = bitmap(c, 20.0f, &w, &h, &x, &y);
        CHECK(p != nullptr && w > 0 && h > 0);
        long ink = 0;
        for (int i = 0; p && i < w * h; i++) ink += p[i];
        CHECK(ink > 255 * 40);
        // The middle of a button on the middle of the capitals beside it (10 up from the baseline), and no taller than
        // a line of text.
        CHECK(h <= 34 && std::abs(y + h / 2.0f + 10.0f) <= 5.0f);
        CHECK(advance(c, 20.0f) >= float(w) && advance(c, 20.0f) < 50.0f);
        std::free(p);
    }
    int w = 0, h = 0, x = 0, y = 0;
    CHECK(bitmap('A', 20.0f, &w, &h, &x, &y) == nullptr);
}

int main() {
    pads();
    keys();
    lines();
    text();
    font_pictures();
    if (!failures) std::puts("button icons: all checks passed");
    return failures ? 1 : 0;
}
