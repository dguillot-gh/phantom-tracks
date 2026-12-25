// The buttons and keys as icons (button_icons.hpp).
#include "button_icons.hpp"

#include <cmath>
#include <cstddef>
#include <iterator>

#include "button_map.hpp"
#include "stb_truetype.h"

// The icon font's data (cmake/ButtonIcons.cmake, EmbedFont.cmake).
namespace ntr_icons {
extern const unsigned char kHdFontData[];
extern const size_t kHdFontSize;
}  // namespace ntr_icons

namespace ntr::icons {
namespace {

// The keys after the letters, digits and F1-F12, by SDL scancode, in the font's order: Return, Escape, Backspace, Tab,
// Space, - = [ ] \ ; ' , . /, Insert, Delete, End, Right, Left, Down, Up. (Not here, so named: a pair's left and right
// keys, the numpad, and keys whose words are too small to read in an icon.)
constexpr int kOtherKeys[] = {40, 41, 42, 43, 44, 45, 46, 47, 48, 49, 51, 52, 54, 55, 56, 73, 76, 77, 79, 80, 81, 82};
static_assert(std::size(kOtherKeys) == kOtherKeyCount);

std::string utf8(uint32_t c) {  // (all of them in 0x800-0xFFFF)
    return {char(0xE0 | c >> 12), char(0x80 | (c >> 6 & 0x3F)), char(0x80 | (c & 0x3F))};
}

// The icons' own height in the font (a round button's), and their left margin, in font units.
constexpr float kHeight = 983.0f, kMargin = 20.0f;

float scale_for(float cap) { return cap * kTimesCapital / kHeight; }

}  // namespace

bool starts_with_icon(const std::string& s) {
    if (s.size() < 3 || (uint8_t(s[0]) & 0xF0) != 0xE0) return false;
    return is_icon((uint32_t(uint8_t(s[0])) & 15) << 12 | (uint32_t(uint8_t(s[1])) & 63) << 6 | (uint32_t(uint8_t(s[2])) & 63));
}

std::string pad_icon(Family family, PadIcon icon) {
    if (icon < 0 || icon >= kPadIcons) return "";
    // (a PlayStation pad's Options and Create / Share: no icon, their names change from pad to pad)
    if (family == Family::PlayStation && (icon == kStart || icon == kSelect)) return "";
    return utf8(kFirst + uint32_t(family) * kPadIcons + uint32_t(icon));
}

std::string button_icon(Family family, int pad_button, int face) {
    switch (pad_button) {
        case kPadSouth:
        case kPadEast:
        case kPadWest:
        case kPadNorth:
            if (face >= 1 && face <= 4) return pad_icon(family == Family::PlayStation ? Family::Xbox : family, PadIcon(kFaceA + face - 1));
            if (face >= 5 && face <= 8) return pad_icon(Family::PlayStation, PadIcon(kFaceA + face - 5));
            return "";
        case kPadLeftShoulder: return pad_icon(family, kShoulderL);
        case kPadRightShoulder: return pad_icon(family, kShoulderR);
        case kPadStart: return pad_icon(family, kStart);
        case kPadBack: return pad_icon(family, kSelect);
        case kPadLeftStick: return pad_icon(family, kStickClick);
        case kPadUp: return pad_icon(family, kDpadUp);
        case kPadDown: return pad_icon(family, kDpadDown);
        case kPadLeft: return pad_icon(family, kDpadLeft);
        case kPadRight: return pad_icon(family, kDpadRight);
        default: return "";
    }
}

std::string ds_button_icon(int ds) {
    switch (ds) {  // (the DS's letters are where the Switch's are; its Start and Select are words)
        case kDsA: return pad_icon(Family::Nintendo, kFaceA);
        case kDsB: return pad_icon(Family::Nintendo, kFaceB);
        case kDsX: return pad_icon(Family::Nintendo, kFaceX);
        case kDsY: return pad_icon(Family::Nintendo, kFaceY);
        case kDsL: return pad_icon(Family::Nintendo, kShoulderL);
        case kDsR: return pad_icon(Family::Nintendo, kShoulderR);
        default: return "";
    }
}

std::string shoulder_name(Family family, int pad_button) {
    static const char* const kNames[3][4] = {{"LB", "RB", "LT", "RT"}, {"L1", "R1", "L2", "R2"}, {"L", "R", "ZL", "ZR"}};
    const int i = pad_button == kPadLeftShoulder ? 0 : pad_button == kPadRightShoulder ? 1
                : pad_button == kPadLeftTrigger ? 2 : pad_button == kPadRightTrigger ? 3 : -1;
    return i < 0 ? pad_short(pad_button) : kNames[int(family)][i];
}

std::string key_icon(int scancode) {
    if (scancode >= 4 && scancode < 4 + int(kLetters)) return utf8(kKeys + uint32_t(scancode - 4));
    if (scancode >= 30 && scancode < 30 + int(kDigits)) return utf8(kKeys + kLetters + uint32_t(scancode - 30));
    if (scancode >= 58 && scancode < 58 + int(kFunctionKeys)) return utf8(kKeys + kLetters + kDigits + uint32_t(scancode - 58));
    for (size_t i = 0; i < std::size(kOtherKeys); i++)
        if (kOtherKeys[i] == scancode) return utf8(kKeys + kLetters + kDigits + kFunctionKeys + uint32_t(i));
    return "";
}

std::string place_hint(bool pad, bool use_icons, const PlaceIcons& i) {
    const auto line = [](const std::string& move, const std::string& size, const std::string& done,
                         const std::string& cancel, const std::string& reset) {
        return move + ": move  " + size + ": size  " + done + ": done  " + cancel + ": cancel  " + reset + ": reset";
    };
    const auto or_name = [](const std::string& icon, const char* name) { return icon.empty() ? std::string(name) : icon; };
    if (pad) {
        // (two icons side by side need nothing between them; a name does)
        const bool both = use_icons && starts_with_icon(i.l) && starts_with_icon(i.r);
        return line(or_name(i.move, "Stick"), or_name(i.l, "L") + (both ? "" : "/") + or_name(i.r, "R"), or_name(i.a, "A"),
                    or_name(i.b, "B"), or_name(i.y, "Y"));
    }
    if (!use_icons) return line("Arrows", "-/=", "Enter", "Esc", "R");
    return line(key_icon(82) + key_icon(80) + key_icon(81) + key_icon(79), key_icon(45) + key_icon(46), key_icon(40),
                key_icon(41), key_icon(21));  // (SDL's scancodes: up, left, down, right; - and =; Enter; Esc; R)
}

std::string key_note(int scancode, const char* name, bool use_icons) {
    const std::string icon = use_icons ? key_icon(scancode) : "";
    return icon.empty() ? "(" + std::string(name) + ")" : icon;
}

std::string spaced(const std::string& name) {
    std::string out;
    for (size_t i = 0; i < name.size();) {
        const bool icon = starts_with_icon(name.substr(i, 3));
        out += name.substr(i, icon ? 3 : 1);
        if (icon) out += ' ';
        i += icon ? 3 : 1;
    }
    return out;
}

const stbtt_fontinfo* font() {
    static stbtt_fontinfo info;
    static const bool ok = [] {
        const int at = stbtt_GetFontOffsetForIndex(ntr_icons::kHdFontData, 0);
        return at >= 0 && stbtt_InitFont(&info, ntr_icons::kHdFontData, at) != 0;
    }();
    return ok ? &info : nullptr;
}

float advance(uint32_t codepoint, float cap) {
    if (!font()) return 0;
    int adv = 0, bearing = 0;
    stbtt_GetCodepointHMetrics(font(), int(codepoint), &adv, &bearing);
    return (float(adv) + kMargin) * scale_for(cap);
}

unsigned char* bitmap(uint32_t codepoint, float cap, int* w, int* h, int* xoff, int* yoff) {
    *w = *h = *xoff = *yoff = 0;
    if (!font()) return nullptr;
    const float scale = scale_for(cap);
    unsigned char* b = stbtt_GetCodepointBitmap(font(), scale, scale, int(codepoint), w, h, xoff, yoff);
    *yoff = -int(std::lround((float(*h) + cap) / 2));
    return b;
}

float cells(const std::string& s) {
    float n = 0;
    for (size_t i = 0; i < s.size();) {
        if (starts_with_icon(s.substr(i, 3))) n += kCells, i += 3;
        else {
            n += 1, i++;
            while (i < s.size() && (static_cast<unsigned char>(s[i]) & 0xC0) == 0x80) i++;
        }
    }
    return n;
}

}  // namespace ntr::icons
