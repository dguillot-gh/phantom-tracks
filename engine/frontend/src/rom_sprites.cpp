// The game's sprites and fonts out of a whole .nds image (rom_sprites.hpp): NitroFS lookup, LZ77, NARC, the
// NCLR/NCGR/NCER sprite formats, 4x4-compressed textures and NFTR fonts, each read with bounds checks (a bad or foreign
// ROM gives empty results, never a crash). Standard library only. Colours are 0xAABBGGRR throughout.
#include "rom_sprites.hpp"

#include <algorithm>
#include <cstring>
#include <map>

namespace ntr {
namespace {

// Little-endian reads.
uint16_t u16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }
uint32_t u32(const uint8_t* p) { return uint32_t(p[0] | (p[1] << 8) | (p[2] << 16) | (uint32_t(p[3]) << 24)); }

// A view of bytes (not owned); ok(): [off, off + len) is inside it.
struct Bytes {
    const uint8_t* p = nullptr;
    size_t n = 0;
    bool ok(size_t off, size_t len) const { return p && off <= n && len <= n - off; }
};

// ---- NitroFS: the ROM's file tree (FNT names, FAT offsets) ----
// The file at path `want` ("/dir/name", case as stored): true, and `out` its bytes inside `rom`.
bool find_file(const std::vector<uint8_t>& rom, const std::string& want, Bytes& out) {
    if (rom.size() < 0x200) return false;
    const uint8_t* r = rom.data();
    const uint32_t fnt = u32(r + 0x40), fat = u32(r + 0x48), fat_size = u32(r + 0x4C);
    if (fnt >= rom.size() || fat >= rom.size()) return false;
    struct Walk {
        const std::vector<uint8_t>& rom;
        uint32_t fnt, fat, fat_size;
        const std::string& want;
        Bytes& out;
        int depth = 0;
        bool dir(uint16_t id, const std::string& path) {
            if (++depth > 32) return false;
            const size_t e = fnt + size_t(id & 0xFFF) * 8;
            if (e + 8 > rom.size()) return false;
            size_t p = fnt + u32(&rom[e]);
            uint16_t fid = u16(&rom[e + 4]);
            while (p < rom.size()) {
                const uint8_t t = rom[p++];
                if (t == 0) break;
                const size_t len = t & 0x7F;
                if (p + len > rom.size()) return false;
                const std::string name(reinterpret_cast<const char*>(&rom[p]), len);
                p += len;
                if (t & 0x80) {
                    if (p + 2 > rom.size()) return false;
                    const uint16_t sub = u16(&rom[p]);
                    p += 2;
                    const std::string sub_path = path + name + "/";
                    if (want.compare(0, sub_path.size(), sub_path) == 0 && dir(sub, sub_path)) return true;
                } else {
                    if (path + name == want) {
                        const size_t fe = fat + size_t(fid) * 8;
                        if (size_t(fid) * 8 + 8 > fat_size || fe + 8 > rom.size()) return false;
                        const uint32_t s = u32(&rom[fe]), en = u32(&rom[fe + 4]);
                        if (s > en || en > rom.size()) return false;
                        out = {rom.data() + s, size_t(en - s)};
                        return true;
                    }
                    fid++;
                }
            }
            return false;
        }
    } w{rom, fnt, fat, fat_size, want, out};
    return w.dir(0xF000, "/");
}

// ---- LZ77 (type 0x10) ----
// Decompressed; data that is not LZ77 is returned as it is, and a broken stream as far as it went.
std::vector<uint8_t> lz10(const Bytes& in) {
    if (in.n < 4 || in.p[0] != 0x10) return std::vector<uint8_t>(in.p, in.p + in.n);
    const size_t size = in.p[1] | (in.p[2] << 8) | (in.p[3] << 16);
    std::vector<uint8_t> out;
    out.reserve(size);
    size_t p = 4;
    while (out.size() < size && p < in.n) {
        const uint8_t flags = in.p[p++];
        for (int bit = 0; bit < 8 && out.size() < size; bit++) {
            if (flags & (0x80 >> bit)) {
                if (p + 2 > in.n) return out;
                const int len = (in.p[p] >> 4) + 3, disp = ((in.p[p] & 0xF) << 8 | in.p[p + 1]) + 1;
                p += 2;
                if (size_t(disp) > out.size()) return out;
                for (int i = 0; i < len; i++) out.push_back(out[out.size() - size_t(disp)]);
            } else {
                if (p >= in.n) return out;
                out.push_back(in.p[p++]);
            }
        }
    }
    return out;
}

// ---- NARC: its files ----
// Views into `d` of each file (BTAF entries, GMIF data), in order; empty if `d` is not a NARC.
std::vector<Bytes> narc(const std::vector<uint8_t>& d) {
    std::vector<Bytes> files;
    if (d.size() < 0x10 || std::memcmp(d.data(), "NARC", 4) != 0) return files;
    size_t p = u16(&d[0xC]);
    if (p + 12 > d.size() || std::memcmp(&d[p], "BTAF", 4) != 0) return files;
    const uint32_t btaf = u32(&d[p + 4]);
    const uint16_t count = u16(&d[p + 8]);
    const size_t entries = p + 12;
    p += btaf;
    if (p + 8 > d.size() || std::memcmp(&d[p], "BTNF", 4) != 0) return files;
    p += u32(&d[p + 4]);
    if (p + 8 > d.size() || std::memcmp(&d[p], "GMIF", 4) != 0) return files;
    const size_t base = p + 8;
    for (uint16_t i = 0; i < count; i++) {
        if (entries + i * 8 + 8 > d.size()) break;
        const uint32_t s = u32(&d[entries + i * 8]), e = u32(&d[entries + i * 8 + 4]);
        if (s > e || base + e > d.size()) continue;
        files.push_back({d.data() + base + s, size_t(e - s)});
    }
    return files;
}

// Where the 4-byte section tag first is in `b` (SIZE_MAX: nowhere).
size_t find_tag(const Bytes& b, const char* tag) {
    for (size_t i = 0; i + 4 <= b.n; i++)
        if (std::memcmp(b.p + i, tag, 4) == 0) return i;
    return SIZE_MAX;
}

struct Palette {
    std::vector<uint32_t> colors;  // 0xAABBGGRR, opaque
};
// NCLR (its TTLP section): the BGR555 colours, widened to 8 bits a channel.
bool nclr(const Bytes& b, Palette& out) {
    const size_t t = find_tag(b, "TTLP");
    if (t == SIZE_MAX || !b.ok(t, 24)) return false;
    const uint32_t size = u32(b.p + t + 16), off = u32(b.p + t + 20);
    if (!b.ok(t + 8 + off, size)) return false;
    for (uint32_t i = 0; i + 1 < size; i += 2) {
        const uint16_t c = u16(b.p + t + 8 + off + i);
        const uint32_t r = (c & 31) * 255 / 31, g = ((c >> 5) & 31) * 255 / 31, bl = ((c >> 10) & 31) * 255 / 31;
        out.colors.push_back(0xFF000000u | (bl << 16) | (g << 8) | r);
    }
    return true;
}

struct Tiles {
    int bpp = 4;
    std::vector<uint8_t> px;  // 64 indices per tile
};
// NCGR (its RAHC section): the 8x8 tiles' palette indices, 4 bpp unpacked to a byte each, or 8 bpp.
bool ncgr(const Bytes& b, Tiles& out) {
    const size_t t = find_tag(b, "RAHC");
    if (t == SIZE_MAX || !b.ok(t, 32)) return false;
    out.bpp = u32(b.p + t + 12) == 3 ? 4 : 8;
    const uint32_t size = u32(b.p + t + 24), off = u32(b.p + t + 28);
    if (!b.ok(t + 8 + off, size)) return false;
    const uint8_t* raw = b.p + t + 8 + off;
    if (out.bpp == 4) {
        out.px.resize(size_t(size) * 2);
        for (uint32_t i = 0; i < size; i++) out.px[i * 2] = raw[i] & 15, out.px[i * 2 + 1] = raw[i] >> 4;
    } else {
        out.px.assign(raw, raw + size);
    }
    return true;
}

// One OBJ of a cell: the DS's three OAM attributes (place, shape and size, flips, tile, palette).
struct Oam {
    uint16_t a0, a1, a2;
};
// NCER (its KBEC section): cell `cell`'s OAM entries appended to `out`, and the tile mapping (its boundary shift).
bool ncer(const Bytes& b, int cell, std::vector<Oam>& out, int& mapping) {
    const size_t t = find_tag(b, "KBEC");
    if (t == SIZE_MAX || !b.ok(t, 20)) return false;
    const uint16_t count = u16(b.p + t + 8), ext = u16(b.p + t + 10);
    const uint32_t cells_off = u32(b.p + t + 12);
    mapping = int(u32(b.p + t + 16));
    if (cell < 0 || cell >= count) return false;
    const size_t base = t + 8 + cells_off, stride = ext == 1 ? 16 : 8;
    if (!b.ok(base + size_t(cell) * stride, 8)) return false;
    const uint16_t n = u16(b.p + base + size_t(cell) * stride);
    const uint32_t oam_off = u32(b.p + base + size_t(cell) * stride + 4);
    const size_t oams = base + size_t(count) * stride + oam_off;
    for (uint16_t i = 0; i < n; i++) {
        if (!b.ok(oams + i * 6, 6)) return false;
        out.push_back({u16(b.p + oams + i * 6), u16(b.p + oams + i * 6 + 2), u16(b.p + oams + i * 6 + 4)});
    }
    return true;
}

// One cell put together as the DS would (1D tile mapping; the first OAM entry on top).
struct Image {
    int w = 0, h = 0;
    std::vector<uint32_t> px;
};
Image render_cell(const std::vector<Oam>& oams, const Tiles& tiles, const Palette& pal, int mapping) {
    static const int kSize[3][4][2] = {{{8, 8}, {16, 16}, {32, 32}, {64, 64}},
                                       {{16, 8}, {32, 8}, {32, 16}, {64, 32}},
                                       {{8, 16}, {8, 32}, {16, 32}, {32, 64}}};
    struct Part { int x, y, w, h; Oam o; };
    std::vector<Part> parts;
    for (const Oam& o : oams) {
        const int shape = (o.a0 >> 14) & 3;
        if (shape == 3) continue;
        int y = o.a0 & 0xFF, x = o.a1 & 0x1FF;
        if (y >= 128) y -= 256;
        if (x >= 256) x -= 512;
        parts.push_back({x, y, kSize[shape][(o.a1 >> 14) & 3][0], kSize[shape][(o.a1 >> 14) & 3][1], o});
    }
    Image img;
    if (parts.empty()) return img;
    int x0 = 1 << 20, y0 = 1 << 20, x1 = -(1 << 20), y1 = -(1 << 20);
    for (const Part& p : parts) x0 = std::min(x0, p.x), y0 = std::min(y0, p.y), x1 = std::max(x1, p.x + p.w), y1 = std::max(y1, p.y + p.h);
    img.w = x1 - x0, img.h = y1 - y0;
    if (img.w <= 0 || img.h <= 0 || img.w > 512 || img.h > 512) return Image{};
    img.px.assign(size_t(img.w) * size_t(img.h), 0);
    const size_t tile_px = 64, ntiles = tiles.px.size() / tile_px;
    for (auto it = parts.rbegin(); it != parts.rend(); ++it) {
        const Part& p = *it;
        int tile = (p.o.a2 & 0x3FF) << std::clamp(mapping, 0, 3);
        if (tiles.bpp == 8) tile /= 2;
        const int palno = (p.o.a2 >> 12) & 15;
        const bool affine = (p.o.a0 & 0x100) != 0;
        const bool hflip = !affine && ((p.o.a1 >> 12) & 1), vflip = !affine && ((p.o.a1 >> 13) & 1);
        const int tw = p.w / 8;
        for (int ty = 0; ty < p.h / 8; ty++)
            for (int tx = 0; tx < tw; tx++) {
                const size_t ti = size_t(tile + ty * tw + tx);
                if (ti >= ntiles) continue;
                for (int yy = 0; yy < 8; yy++)
                    for (int xx = 0; xx < 8; xx++) {
                        const uint8_t c = tiles.px[ti * tile_px + size_t(yy * 8 + xx)];
                        if (c == 0) continue;
                        const size_t idx = size_t(c) + (tiles.bpp == 4 ? size_t(palno) * 16 : 0);
                        if (idx >= pal.colors.size()) continue;
                        int dx = tx * 8 + xx, dy = ty * 8 + yy;
                        if (hflip) dx = p.w - 1 - dx;
                        if (vflip) dy = p.h - 1 - dy;
                        img.px[size_t(p.y - y0 + dy) * size_t(img.w) + size_t(p.x - x0 + dx)] = pal.colors[idx];
                    }
            }
    }
    return img;
}

// A 4x4-compressed texture (index, palette, texels), 0xAABBGGRR; empty if they do not agree.
Image decode_4x4(const Bytes& index, const Bytes& pal, const Bytes& tex, int width) {
    Image img;
    if (width < 4 || width % 4 || index.n < 2 || index.n > 0x4000) return img;
    const int blocks = int(index.n / 2), across = width / 4;
    if (blocks % across || tex.n < size_t(blocks) * 4) return img;
    img.w = width, img.h = blocks / across * 4;
    img.px.assign(size_t(img.w) * size_t(img.h), 0);
    const auto color = [&](size_t i) -> std::array<int, 3> {
        if (i * 2 + 2 > pal.n) return {0, 0, 0};
        const uint16_t c = u16(pal.p + i * 2);
        return {(c & 31) * 255 / 31, (c >> 5 & 31) * 255 / 31, (c >> 10 & 31) * 255 / 31};
    };
    for (int y = 0; y < img.h; y++)
        for (int x = 0; x < img.w; x++) {
            const size_t block = size_t(y / 4 * across + x / 4);
            const int v = tex.p[block * 4 + size_t(y % 4)] >> (x % 4 * 2) & 3;
            const uint16_t info = u16(index.p + block * 2);
            const size_t base = size_t(info & 0x3FFF) * 2;
            const int mode = info >> 14;
            if (v == 3 && mode < 2) continue;  // (clear)
            std::array<int, 3> c = color(base + size_t(v));
            if (v >= 2 && (mode == 1 || mode == 3)) {  // (between the two)
                const std::array<int, 3> a = color(base), b = color(base + 1);
                const int part = mode == 1 ? 4 : v == 2 ? 5 : 3;
                for (size_t k = 0; k < 3; k++) c[k] = (a[k] * part + b[k] * (8 - part)) / 8;
            }
            img.px[size_t(y) * size_t(img.w) + size_t(x)] = 0xFF000000u | uint32_t(c[2]) << 16 | uint32_t(c[1]) << 8 | uint32_t(c[0]);
        }
    return img;
}

// Half its size, without its empty edges: each pixel from four; its own black outline left out, and one drawn round it again.
Image halved(const Image& from) {
    int x0 = from.w, y0 = from.h, x1 = 0, y1 = 0;
    const auto inside = [&](int x, int y) {  // (not clear, not the outline)
        const uint32_t p = from.px[size_t(y) * size_t(from.w) + size_t(x)];
        return (p >> 24) != 0 && int(p & 0xFF) + int(p >> 8 & 0xFF) + int(p >> 16 & 0xFF) > 60;
    };
    for (int y = 0; y < from.h; y++)
        for (int x = 0; x < from.w; x++)
            if (inside(x, y)) x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x + 1), y1 = std::max(y1, y + 1);
    Image out;
    if (x1 <= x0 || y1 <= y0) return out;
    const int w = (x1 - x0 + 1) / 2, h = (y1 - y0 + 1) / 2;
    out.w = w + 2, out.h = h + 2;
    out.px.assign(size_t(out.w) * size_t(out.h), 0);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int n = 0, sum[3] = {};
            for (int k = 0; k < 4; k++) {
                const int fx = x0 + x * 2 + (k & 1), fy = y0 + y * 2 + (k >> 1);
                if (fx >= from.w || fy >= from.h || !inside(fx, fy)) continue;
                const uint32_t p = from.px[size_t(fy) * size_t(from.w) + size_t(fx)];
                for (int i = 0; i < 3; i++) sum[i] += int(p >> (8 * i) & 0xFF);
                n++;
            }
            if (n < 2) continue;
            out.px[size_t(y + 1) * size_t(out.w) + size_t(x + 1)] =
                0xFF000000u | uint32_t(sum[2] / n) << 16 | uint32_t(sum[1] / n) << 8 | uint32_t(sum[0] / n);
        }
    const std::vector<uint32_t> inner = out.px;
    const auto full = [&](int x, int y) { return x >= 0 && y >= 0 && x < out.w && y < out.h && inner[size_t(y) * size_t(out.w) + size_t(x)] != 0; };
    for (int y = 0; y < out.h; y++)
        for (int x = 0; x < out.w; x++)
            if (!full(x, y) && (full(x - 1, y) || full(x + 1, y) || full(x, y - 1) || full(x, y + 1)))
                out.px[size_t(y) * size_t(out.w) + size_t(x)] = 0xFF000000u;
    return out;
}

}  // namespace

// Each archive is read once (its NCLR, NCGR and NCER, whichever order the NARC has them); then the images are packed.
SpriteAtlas build_sprite_atlas(const std::vector<uint8_t>& rom, const std::vector<SpriteRef>& refs) {
    struct Archive {
        bool ok = false;
        std::vector<uint8_t> data;
        Palette pal;
        Tiles tiles;
        Bytes cer;
    };
    std::map<std::string, Archive> archives;
    std::vector<Image> images;
    for (const SpriteRef& r : refs) {
        if (r.texture_width > 0) {
            Bytes f;
            Image image;
            if (find_file(rom, r.file, f)) {
                const std::vector<uint8_t> data = lz10(f);
                const std::vector<Bytes> parts = narc(data);
                if (const size_t at = size_t(r.cell) * 3; at + 3 <= parts.size())
                    image = halved(decode_4x4(parts[at], parts[at + 1], parts[at + 2], r.texture_width));
            }
            images.push_back(image);
            continue;
        }
        Archive& a = archives[r.file];
        if (a.data.empty() && !a.ok) {
            Bytes f;
            if (find_file(rom, r.file, f)) {
                a.data = lz10(f);
                for (const Bytes& sub : narc(a.data)) {
                    if (sub.n < 4) continue;
                    if (!std::memcmp(sub.p, "RLCN", 4) && a.pal.colors.empty()) nclr(sub, a.pal);
                    else if (!std::memcmp(sub.p, "RGCN", 4) && a.tiles.px.empty()) ncgr(sub, a.tiles);
                    else if (!std::memcmp(sub.p, "RECN", 4) && !a.cer.p) a.cer = sub;
                }
                a.ok = !a.pal.colors.empty() && !a.tiles.px.empty() && a.cer.p;
            }
            if (a.data.empty()) a.data.push_back(0);  // (looked for)
        }
        std::vector<Oam> oams;
        int mapping = 0;
        images.push_back(a.ok && ncer(a.cer, r.cell, oams, mapping) ? render_cell(oams, a.tiles, a.pal, mapping) : Image{});
    }
    // Shelf packing into a 512-wide atlas, a pixel of space round each (no bleeding with linear scaling).
    SpriteAtlas atlas;
    atlas.width = 512;
    int x = 1, y = 1, row = 0;
    for (const Image& im : images) {
        SpriteRect rc;
        if (im.w > 0) {
            if (x + im.w + 1 > atlas.width) x = 1, y += row + 2, row = 0;
            rc = {x, y, im.w, im.h};
            x += im.w + 2;
            row = std::max(row, im.h);
        }
        atlas.rects.push_back(rc);
    }
    atlas.height = 1;
    while (atlas.height < y + row + 2) atlas.height *= 2;
    atlas.rgba.assign(size_t(atlas.width) * size_t(atlas.height), 0);
    for (size_t i = 0; i < images.size(); i++) {
        const Image& im = images[i];
        const SpriteRect& rc = atlas.rects[i];
        for (int yy = 0; yy < im.h; yy++)
            std::memcpy(&atlas.rgba[size_t(rc.y + yy) * size_t(atlas.width) + size_t(rc.x)], &im.px[size_t(yy) * size_t(im.w)],
                        size_t(im.w) * 4);
    }
    return atlas;
}

// NFTR: FINF (where the rest is), CGLP (the letters, packed bits row by row), CWDH (each one's widths), CMAP (which
// letter each character is).
RomFont load_rom_font(const std::vector<uint8_t>& rom, const std::string& file) {
    RomFont font;
    Bytes f;
    if (!find_file(rom, file, f)) return font;
    const std::vector<uint8_t> data = lz10(f);
    const Bytes b{data.data(), data.size()};
    if (!b.ok(0, 16) || std::memcmp(b.p, "RTFN", 4) != 0) return font;
    const size_t finf = u16(b.p + 12);
    if (!b.ok(finf, 28) || std::memcmp(b.p + finf, "FNIF", 4) != 0) return font;
    if (b.p[finf + 15] != 1) return font;  // (its characters are UTF-16: Latin-1 is its first 256)
    const size_t cglp = u32(b.p + finf + 16);  // (each points past its section's tag and size)
    if (cglp < 8 || !b.ok(cglp, 8)) return font;
    const int cw = b.p[cglp], ch = b.p[cglp + 1], bpp = b.p[cglp + 6];
    const size_t cell = u16(b.p + cglp + 2);
    if (cw < 1 || ch < 1 || cw > 64 || ch > 64 || bpp < 1 || bpp > 8 || cell * 8 < size_t(cw * ch * bpp)) return font;
    const size_t section = u32(b.p + cglp - 4), pictures = cglp + 8;
    if (section < 16 || !b.ok(cglp - 8, section)) return font;
    const size_t count = (section - 16) / cell;

    std::array<int, 256> index;
    index.fill(-1);
    // (where a character goes: Latin-1's own; the DS's buttons, 0xE000-0xE006, at 0x90-0x96; else -1)
    const auto slot = [](int c) { return c < 256 ? c : c >= 0xE000 && c <= 0xE006 ? 0x90 + (c - 0xE000) : -1; };
    size_t at = u32(b.p + finf + 24);
    for (int guard = 0; at >= 8 && guard < 64 && b.ok(at, 12); guard++) {
        const int first = u16(b.p + at), last = u16(b.p + at + 2), type = u16(b.p + at + 4);
        const size_t map = at + 12;
        if (type == 0 && b.ok(map, 2)) {
            for (int c = first; c <= last; c++)
                if (const int s = slot(c); s >= 0) index[size_t(s)] = u16(b.p + map) + (c - first);
        } else if (type == 1) {
            for (int c = first; c <= last; c++) {
                if (!b.ok(map + size_t(c - first) * 2, 2)) break;
                const int g = u16(b.p + map + size_t(c - first) * 2), s = slot(c);
                if (g != 0xFFFF && s >= 0) index[size_t(s)] = g;
            }
        } else if (type == 2 && b.ok(map, 2)) {
            const size_t n = u16(b.p + map);
            for (size_t i = 0; i < n && b.ok(map + 2 + i * 4, 4); i++)
                if (const int s = slot(u16(b.p + map + 2 + i * 4)); s >= 0) index[size_t(s)] = u16(b.p + map + 4 + i * 4);
        }
        at = u32(b.p + at + 8);
    }

    RomFont out;
    out.cell_w = cw, out.cell_h = ch;
    out.atlas_w = 16 * (cw + 2), out.atlas_h = 16 * (ch + 2);
    out.coverage.assign(size_t(out.atlas_w) * size_t(out.atlas_h), 0);
    const int top = (1 << bpp) - 1;
    for (int c = 0; c < 256; c++) {
        const int g = index[size_t(c)];
        if (g < 0 || size_t(g) >= count) continue;
        RomFont::Glyph& out_g = out.glyph[size_t(c)];
        out_g.ok = true, out_g.width = cw, out_g.advance = cw;
        size_t w = u32(b.p + finf + 20);
        for (int guard = 0; w >= 8 && guard < 64 && b.ok(w, 8); guard++) {
            const int first = u16(b.p + w), last = u16(b.p + w + 2);
            if (g >= first && g <= last) {
                if (const size_t e = w + 8 + size_t(g - first) * 3; b.ok(e, 3))
                    out_g.left = int8_t(b.p[e]), out_g.width = std::min<int>(b.p[e + 1], cw), out_g.advance = int8_t(b.p[e + 2]);
                break;
            }
            w = u32(b.p + w + 4);
        }
        const uint8_t* bits = b.p + pictures + size_t(g) * cell;
        for (int y = 0; y < ch; y++)
            for (int x = 0; x < cw; x++) {
                int v = 0;
                for (int k = 0; k < bpp; k++) {
                    const int bit = (y * cw + x) * bpp + k;
                    v = v << 1 | ((bits[bit / 8] >> (7 - bit % 8)) & 1);
                }
                out.coverage[size_t(out.cell_y(c) + y) * size_t(out.atlas_w) + size_t(out.cell_x(c) + x)] = uint8_t(v * 255 / top);
            }
    }
    return out.glyph['A'].ok && out.glyph['a'].ok ? out : font;
}

}  // namespace ntr
