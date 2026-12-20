// The menu's text measures (ui_text.hpp).
#include "ui_text.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>

#include "button_icons.hpp"
#include "hd_text.hpp"
#include "stb_truetype.h"

namespace ntr {

std::vector<uint32_t> utf8_codepoints(const std::string& s) {
    std::vector<uint32_t> out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size();) {
        const uint8_t c = uint8_t(s[i]);
        int extra = c < 0x80 ? 0 : (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
        if (extra < 0 || i + size_t(extra) >= s.size() + (extra ? 0 : 1)) {
            out.push_back(0xFFFD);
            i++;
            continue;
        }
        uint32_t cp = extra == 0 ? c : extra == 1 ? c & 0x1F : extra == 2 ? c & 0x0F : c & 0x07;
        bool ok = true;
        for (int k = 1; k <= extra; k++) {
            const uint8_t n = uint8_t(s[i + size_t(k)]);
            if ((n & 0xC0) != 0x80) ok = false;
            cp = cp << 6 | (n & 0x3F);
        }
        out.push_back(ok ? cp : 0xFFFD);
        i += ok ? size_t(extra) + 1 : 1;
    }
    return out;
}

int ui_font_px(float px) { return std::clamp(int(std::lround(px)), 4, 240); }

float ui_font_scale(const stbtt_fontinfo* font, float px) { return stbtt_ScaleForPixelHeight(font, px); }

float ui_cap_height(const stbtt_fontinfo* font, float px) {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    stbtt_GetCodepointBox(font, 'H', &x0, &y0, &x1, &y1);
    const float cap = float(y1 - y0) * ui_font_scale(font, px);
    return cap > 1.0f ? cap : px * 0.7f;
}

float ui_advance(const stbtt_fontinfo* font, float px, uint32_t codepoint) {
    if (icons::is_icon(codepoint)) return icons::advance(codepoint, ui_cap_height(font, px));
    int advance = 0, bearing = 0;
    stbtt_GetCodepointHMetrics(font, int(codepoint), &advance, &bearing);
    return float(advance) * ui_font_scale(font, px);
}

namespace {

// The font's measures for the crisp letters, font units: a capital's and a small letter's height, a stem's width.
struct CrispFit {
    float capital = 1, small = 1, stem = 1;
    explicit CrispFit(const stbtt_fontinfo* font) {
        int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        if (stbtt_GetCodepointBox(font, 'H', &x0, &y0, &x1, &y1) && y1 > 0) capital = float(y1);
        small = capital * 0.75f, stem = capital * 0.2f;
        if (stbtt_GetCodepointBox(font, 'x', &x0, &y0, &x1, &y1) && y1 > 0) small = float(y1);
        if (stbtt_GetCodepointBox(font, 'l', &x0, &y0, &x1, &y1) && x1 > x0) stem = float(x1 - x0);
    }
    // Font units to pixels across: so that a stem is whole pixels, if that makes the letters at most a sixth wider or
    // narrower.
    float across(int cap) const {
        const float scale = float(cap) / capital, px = stem * scale;
        return scale * std::clamp(std::max(1.0f, std::round(px)) / px, 0.84f, 1.16f);
    }
};

}  // namespace

int crisp_cap(const stbtt_fontinfo* font, float cap) {
    const CrispFit fit(font);
    const int first = std::max(6, int(std::lround(cap))), last = std::max(first, int(cap * 7.0f / 6.0f));
    int best = first;
    float least = 1e9f;
    for (int c = first; c <= last; c++) {
        const float px = fit.stem * float(c) / fit.capital, off = std::fabs(std::max(1.0f, std::round(px)) / px - 1.0f);
        if (off < least - 0.01f) least = off, best = c;
    }
    return best;
}

float crisp_advance(const stbtt_fontinfo* font, int cap, uint32_t codepoint, uint32_t next) {
    if (icons::is_icon(codepoint)) return icons::advance(codepoint, float(cap));
    int advance = 0, bearing = 0;
    stbtt_GetCodepointHMetrics(font, int(codepoint), &advance, &bearing);
    if (next) advance += stbtt_GetCodepointKernAdvance(font, int(codepoint), int(next));
    return float(advance) * CrispFit(font).across(cap);
}

unsigned char* crisp_bitmap(const stbtt_fontinfo* font, int cap, uint32_t codepoint, int* w, int* h, int* xoff, int* yoff) {
    *w = *h = *xoff = *yoff = 0;
    if (icons::is_icon(codepoint)) return icons::bitmap(codepoint, float(cap), w, h, xoff, yoff);
    stbtt_vertex* v = nullptr;
    const int n = stbtt_GetCodepointShape(font, int(codepoint), &v);
    if (n <= 0 || !v) return nullptr;
    const CrispFit fit(font);
    const float sx = fit.across(cap), sy = float(cap) / fit.capital;
    const float small_px = std::round(fit.small * sy), round_over = fit.capital * 0.03f;
    // (heights: the baseline, the small letters' and the capitals' tops on whole pixels, a round letter's overshoot
    // gone, the rest between them)
    const auto high = [&](float y) {
        if (std::fabs(y) <= round_over) y = 0;
        else if (std::fabs(y - fit.small) <= round_over) y = fit.small;
        else if (std::fabs(y - fit.capital) <= round_over) y = fit.capital;
        const float px = y <= 0             ? y * sy
                         : y <= fit.small   ? y * small_px / fit.small
                         : y <= fit.capital ? small_px + (y - fit.small) * (float(cap) - small_px) / (fit.capital - fit.small)
                                            : y * sy;
        return stbtt_vertex_type(std::lround(px / sy));
    };
    int x0 = 32767, x1 = -32768, y0 = 32767, y1 = -32768;
    for (int i = 0; i < n; i++) {
        v[i].y = high(v[i].y), v[i].cy = high(v[i].cy), v[i].cy1 = high(v[i].cy1);
        x0 = std::min(x0, int(v[i].x)), x1 = std::max(x1, int(v[i].x));
        y0 = std::min(y0, int(v[i].y)), y1 = std::max(y1, int(v[i].y));
    }
    const float left = float(x0) * sx, shift = std::round(left) - left;  // (the letter's left edge on a pixel)
    *xoff = int(std::round(left));
    *yoff = -int(std::ceil(float(y1) * sy - 0.01f));
    *w = int(std::ceil(float(x1) * sx + shift - 0.01f)) - *xoff;
    *h = -int(std::floor(float(y0) * sy + 0.01f)) - *yoff;
    unsigned char* out = nullptr;
    if (*w > 0 && *h > 0 && (out = static_cast<unsigned char*>(std::calloc(size_t(*w) * size_t(*h), 1)))) {
        stbtt__bitmap bmp{};
        bmp.w = *w, bmp.h = *h, bmp.stride = *w, bmp.pixels = out;
        stbtt_Rasterize(&bmp, 0.2f, v, n, sx, sy, shift, 0, *xoff, *yoff, 1, nullptr);
        // (the curves' half-covered pixels nearer to on or off: an edge one pixel wide, not two)
        for (int i = 0; i < *w * *h; i++) out[i] = uint8_t(std::clamp((int(out[i]) - 128) * 2 + 128, 0, 255));
    }
    stbtt_FreeShape(font, v);
    return out;
}

float ui_icon_px(float height) {
    const stbtt_fontinfo* font = game::ui_font_info();
    const float cap = font ? ui_cap_height(font, 100.0f) / 100.0f : 0.7f;
    return height / (icons::kTimesCapital * cap);
}

float ui_text_width(float px, const std::string& s) {
    const std::vector<uint32_t> cps = utf8_codepoints(s);
    const stbtt_fontinfo* font = game::ui_font_info();
    if (!font) return icons::cells(s) * px * kUiFallbackScale;
    const float scale = ui_font_scale(font, float(ui_font_px(px)));
    float w = 0;
    uint32_t prev = 0;
    for (uint32_t c : cps) {
        if (prev) w += float(stbtt_GetCodepointKernAdvance(font, int(prev), int(c))) * scale;
        w += ui_advance(font, float(ui_font_px(px)), c);
        prev = c;
    }
    return w;
}

std::vector<std::string> ui_wrap(float px, float width, const std::string& s) {
    std::vector<std::string> lines;
    size_t start = 0;
    while (start <= s.size()) {
        const size_t nl = s.find('\n', start);
        const std::string para = s.substr(start, nl == std::string::npos ? std::string::npos : nl - start);
        std::string line;
        size_t i = 0;
        while (i < para.size()) {
            size_t j = para.find(' ', i);
            if (j == std::string::npos) j = para.size();
            std::string word = para.substr(i, j - i);
            const std::string tried = line.empty() ? word : line + " " + word;
            if (ui_text_width(px, tried) <= width || line.empty()) {
                if (line.empty() && ui_text_width(px, word) > width) word = ui_fit(px, width, word);
                line = line.empty() ? word : line + " " + word;
            } else {
                lines.push_back(line);
                line = ui_text_width(px, word) > width ? ui_fit(px, width, word) : word;
            }
            i = j + 1;
        }
        lines.push_back(line);
        if (nl == std::string::npos) break;
        start = nl + 1;
    }
    return lines;
}

std::string ui_fit(float px, float width, const std::string& s) {
    if (ui_text_width(px, s) <= width) return s;
    const std::vector<uint32_t> cps = utf8_codepoints(s);
    std::string out;
    for (size_t n = cps.size(); n > 0; n--) {
        out.clear();
        for (size_t i = 0; i < n - 1; i++) {
            const uint32_t c = cps[i];
            if (c < 0x80) out += char(c);
            else if (c < 0x800) out += char(0xC0 | c >> 6), out += char(0x80 | (c & 0x3F));
            else if (c < 0x10000)
                out += char(0xE0 | c >> 12), out += char(0x80 | (c >> 6 & 0x3F)), out += char(0x80 | (c & 0x3F));
            else
                out += char(0xF0 | c >> 18), out += char(0x80 | (c >> 12 & 0x3F)), out += char(0x80 | (c >> 6 & 0x3F)),
                    out += char(0x80 | (c & 0x3F));
        }
        out += "...";
        if (ui_text_width(px, out) <= width) return out;
    }
    return "...";
}

}  // namespace ntr
