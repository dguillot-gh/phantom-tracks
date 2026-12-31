// Our own drawings of the game's pictures (ntr/hd_art.hpp) for the adventure menus: with "HD text and menus" on, a picture
// is made of the same drawings that the game's own menus show, one without a drawing keeps the game's pixels, sharp, and
// nothing is smoothed. Plain work, no OpenGL.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <vector>

#include "hd_art.hpp"
#include "ntr/hd_art.hpp"
#include "rom_art.hpp"

namespace ntr {

// The drawing for a cell's sprite, or nullptr (the renderer's own rule: ffcc_hd_sprites.inc).
inline const HdArtPiece* hd_piece(const HdArtSheet& sheet, const RomPart& q) {
    const HdArtPiece* best = nullptr;
    int off = 40;
    for (int k = 0; k < sheet.count; k++) {
        const HdArtPiece& a = sheet.pieces[k];
        if (a.id != q.id || a.w != q.w || a.h != q.h) continue;
        int d = 0;
        for (size_t c = 0; c < 3; c++) d += std::abs(int(q.mean[c]) - int(a.mean[c]));
        if (d < off) off = d, best = &a;
    }
    return best;
}

// A cell's picture made of our drawings, `sheet.up` texels to a DS pixel, with `margin` DS pixels round it (they are a
// little larger than the game's); a sprite without a drawing keeps the DS's pixels. Empty when none has one.
inline std::vector<uint32_t> drawn_picture(const RomPicture& p, const HdArtSheet& sheet, int margin) {
    const int up = sheet.up, W = (p.w + 2 * margin) * up, H = (p.h + 2 * margin) * up;
    std::vector<uint32_t> out;
    std::vector<const HdArtPiece*> of;
    bool any = false;
    for (const RomPart& q : p.parts) of.push_back(hd_piece(sheet, q)), any |= of.back() != nullptr;
    if (!any || p.empty()) return out;
    out.assign(size_t(W) * size_t(H), 0);
    // Front to back, each texel premultiplied under what is already there.
    for (size_t i = 0; i < p.parts.size(); i++) {
        const RomPart& q = p.parts[i];
        for (int y = 0; y < q.h * up; y++)
            for (int x = 0; x < q.w * up; x++) {
                const int X = (q.x + margin) * up + x, Y = (q.y + margin) * up + y;
                if (X < 0 || Y < 0 || X >= W || Y >= H) continue;
                uint32_t v;  // (as the sheet: red in the low byte)
                if (of[i]) {
                    const int sx = q.hf ? q.w * up - 1 - x : x, sy = q.vf ? q.h * up - 1 - y : y;
                    v = sheet.rgba[size_t(of[i]->y + sy) * size_t(sheet.width) + size_t(of[i]->x + sx)];
                } else {
                    const int px = q.x + x / up, py = q.y + y / up;
                    if (px < 0 || py < 0 || px >= p.w || py >= p.h) continue;
                    bool other = false;  // (the picture has the front sprite's pixels: a drawn one shows itself)
                    for (size_t j = 0; j < p.parts.size() && !other; j++) {
                        const RomPart& o = p.parts[j];
                        other = of[j] && px >= o.x && py >= o.y && px < o.x + o.w && py < o.y + o.h;
                    }
                    if (other) continue;
                    const uint32_t c = p.argb[size_t(py) * size_t(p.w) + size_t(px)];
                    v = c >> 24 ? 0xFF000000u | (c & 0xFF00u) | (c >> 16 & 0xFFu) | (c & 0xFFu) << 16 : 0;
                }
                uint32_t& to = out[size_t(Y) * size_t(W) + size_t(X)];
                const uint32_t left = 255 - (to >> 24);
                if (!left || !(v >> 24)) continue;
                uint32_t sum = 0;
                for (int s = 0; s < 32; s += 8) sum |= std::min(255u, (to >> s & 255) + ((v >> s & 255) * left + 127) / 255) << s;
                to = sum;
            }
    }
    for (uint32_t& v : out) {  // (0xAARRGGBB, not premultiplied, as every RomPicture)
        const uint32_t a = v >> 24;
        const auto c = [&](int s) { return a ? std::min(255u, ((v >> s & 255) * 255 + a / 2) / a) : 0u; };
        v = a << 24 | c(0) << 16 | c(8) << 8 | c(16);
    }
    return out;
}

// The pictures that have drawings, packed into one image for the presenter.
struct DrawnAtlas {
    static constexpr int kMargin = 2, kWidth = 2048;  // (DS pixels round each picture; texels)
    struct Place {
        int x = 0, y = 0;
        float up = 1;  // texels to a DS pixel
    };
    int h = 0;
    std::vector<uint32_t> argb;
    std::map<int, Place> places;
    const Place* find(int id) const {
        const auto it = places.find(id);
        return it == places.end() ? nullptr : &it->second;
    }

    // `pics`: by id. `shadow(id)`: the id its silhouette has, or -1; the silhouettes in the one colour `dark`.
    template <class Shadow>
    void build(const std::vector<RomPicture>& pics, const HdArtSheet& sheet, Shadow&& shadow, uint32_t dark) {
        argb.clear(), places.clear(), h = 0;
        int x = 0, y = 0, shelf = 0;
        const auto add = [&](int id, const std::vector<uint32_t>& px, int w, int ph, float up) {
            constexpr int kGap = 8;  // (the smaller copies keep neighbours apart)
            if (w > kWidth) return;
            if (x + w > kWidth) x = 0, y += shelf, shelf = 0;
            if (y + ph + kGap > h) h = y + ph + kGap, argb.resize(size_t(kWidth) * size_t(h), 0);
            for (int r = 0; r < ph; r++) std::copy_n(&px[size_t(r) * size_t(w)], size_t(w), &argb[size_t(y + r) * size_t(kWidth) + size_t(x)]);
            places[id] = {x, y, up};
            x += w + kGap, shelf = std::max(shelf, ph + kGap);
        };
        for (int i = 0; i < int(pics.size()); i++) {
            const RomPicture& p = pics[size_t(i)];
            const std::vector<uint32_t> px = drawn_picture(p, sheet, kMargin);
            if (px.empty()) continue;
            const int w = (p.w + 2 * kMargin) * sheet.up, ph = (p.h + 2 * kMargin) * sheet.up;
            add(i, px, w, ph, float(sheet.up));
            if (shadow(i) < 0) continue;
            // (one colour: half the size is enough)
            std::vector<uint32_t> half(size_t(w / 2) * size_t(ph / 2));
            for (int r = 0; r < ph / 2; r++)
                for (int c = 0; c < w / 2; c++) {
                    uint32_t a = 0;
                    for (int k = 0; k < 4; k++) a += px[size_t(r * 2 + k / 2) * size_t(w) + size_t(c * 2 + k % 2)] >> 24;
                    half[size_t(r) * size_t(w / 2) + size_t(c)] = (a * (dark >> 24) / (4 * 255)) << 24 | (dark & 0xFFFFFFu);
                }
            add(shadow(i), half, w / 2, ph / 2, float(sheet.up) / 2);
        }
    }
};

// A picture `k` times larger with its pixels as they are.
inline std::vector<uint32_t> sharp_picture(const std::vector<uint32_t>& px, int w, int h, int k) {
    std::vector<uint32_t> out(size_t(w * k) * size_t(h * k));
    for (int y = 0; y < h * k; y++)
        for (int x = 0; x < w * k; x++) out[size_t(y) * size_t(w * k) + size_t(x)] = px[size_t(y / k) * size_t(w) + size_t(x / k)];
    return out;
}

// The adventure menus' pictures in the presenter: `slot` holds the game's (smoothed as ever, or its sharp pixels when `hd`
// is on), `drawn_slot` our drawings. Given again when the switch changes and after the context went. True: drawings show.
template <class Presenter, class Art>
bool upload_menu_art(Presenter& gl, const Art& art, int slot, int drawn_slot, bool hd, bool& uploaded) {
    static int shown = -1;
    if (!uploaded || shown != int(hd) || !gl.has_ui_image(slot)) {
        const int k = art.hd_scale(), mt = gl.max_texture();
        if (k > 1 && !art.hd_pixels().empty() && mt >= art.width() * k && mt >= art.height() * k)
            gl.set_ui_image(slot, art.width() * k, art.height() * k, (hd ? sharp_picture(art.pixels(), art.width(), art.height(), k) : art.hd_pixels()).data(), true);
        else
            gl.set_ui_image(slot, art.width(), art.height(), art.pixels().data());
        uploaded = true, shown = int(hd);
    }
    const HdArtSheet* sheet = hd ? hd_art() : nullptr;
    if (!sheet) return false;
    const DrawnAtlas& d = art.drawn(*sheet);
    if (d.places.empty() || gl.max_texture() < std::max(DrawnAtlas::kWidth, d.h)) return false;
    if (!gl.has_ui_image(drawn_slot)) gl.set_ui_image(drawn_slot, DrawnAtlas::kWidth, d.h, d.argb.data(), true);
    return true;
}

// Our drawing `id` in place of the part (sx, sy, sw, sh) of a picture of w x h, where that part would be: a whole one with
// the margin it has round it. False: there is none.
template <class Presenter, class Rect>
bool put_drawn(Presenter& gl, const DrawnAtlas& d, int slot, int id, float w, float h, float sx, float sy, float sw, float sh, Rect to, float alpha = 1.0f) {
    const DrawnAtlas::Place* at = d.find(id);
    if (!at) return false;
    constexpr float m = DrawnAtlas::kMargin;
    float x0 = sx + m, y0 = sy + m, x1 = sx + sw + m, y1 = sy + sh + m;
    if (sx <= 0 && sy <= 0 && sw >= w && sh >= h) {
        const float kx = to.w / sw, ky = to.h / sh;
        to.x -= m * kx, to.y -= m * ky, to.w += 2 * m * kx, to.h += 2 * m * ky;
        x0 = y0 = 0, x1 = w + 2 * m, y1 = h + 2 * m;
    }
    const auto u = [&](float x) { return (float(at->x) + x * at->up) / float(DrawnAtlas::kWidth); };
    const auto v = [&](float y) { return (float(at->y) + y * at->up) / float(d.h); };
    gl.ui_image_part(slot, to, u(x0), v(y0), u(x1), v(y1), alpha);
    return true;
}

}  // namespace ntr
