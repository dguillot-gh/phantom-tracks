// The menu's pictures from the player's ROM (rom_art.hpp).
#include "rom_art.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <mutex>

namespace ntr {
namespace rom_art {
namespace {

uint16_t u16(std::span<const uint8_t> d, size_t o) { return o + 2 <= d.size() ? uint16_t(d[o] | d[o + 1] << 8) : 0; }
uint32_t u32(std::span<const uint8_t> d, size_t o) {
    return o + 4 <= d.size() ? uint32_t(d[o] | d[o + 1] << 8 | d[o + 2] << 16 | uint32_t(d[o + 3]) << 24) : 0;
}
std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(uint8_t(c)));
    return s;
}

// The file system's names (FNT): a directory's entries, walked to `path`.
bool find(std::span<const uint8_t> rom, uint32_t fnt, uint32_t dir, const std::string& path, uint16_t& file_id, int depth) {
    if (depth > 16) return false;
    const size_t e = fnt + size_t(dir & 0xFFF) * 8;
    size_t p = fnt + u32(rom, e);
    uint16_t id = u16(rom, e + 4);
    const size_t slash = path.find('/');
    const std::string head = path.substr(0, slash);
    while (p < rom.size()) {
        const uint8_t t = rom[p++];
        if (t == 0) break;
        const size_t n = t & 0x7F;
        if (p + n > rom.size()) return false;
        const std::string name(reinterpret_cast<const char*>(rom.data() + p), n);
        p += n;
        if (t & 0x80) {
            const uint16_t sub = u16(rom, p);
            p += 2;
            if (slash != std::string::npos && name == head) return find(rom, fnt, sub, path.substr(slash + 1), file_id, depth + 1);
        } else {
            if (slash == std::string::npos && name == head) {
                file_id = id;
                return true;
            }
            id++;
        }
    }
    return false;
}

uint32_t bgr555(uint16_t c) {
    const uint32_t r = (c & 31) * 255 / 31, g = (c >> 5 & 31) * 255 / 31, b = (c >> 10 & 31) * 255 / 31;
    return 0xFF000000u | r << 16 | g << 8 | b;
}

// A section of a Nitro file ("TTLP", "RAHC", "KBEC"): its offset, or 0.
size_t section(std::span<const uint8_t> d, const char magic[4]) {
    size_t p = u16(d, 12);
    while (p + 8 <= d.size()) {
        if (std::equal(magic, magic + 4, d.begin() + std::ptrdiff_t(p))) return p;
        const uint32_t size = u32(d, p + 4);
        if (size == 0) break;
        p += size;
    }
    return 0;
}

const NarcFile* by_name(const std::vector<NarcFile>& files, const std::string& name) {
    for (const NarcFile& f : files)
        if (f.name == name) return &f;
    return nullptr;
}

}  // namespace

std::pair<uint32_t, uint32_t> nds_range(std::span<const uint8_t> rom, const std::string& path) {
    if (rom.size() < 0x200) return {0, 0};
    const uint32_t fnt = u32(rom, 0x40), fat = u32(rom, 0x48), fat_size = u32(rom, 0x4C);
    if (fnt >= rom.size() || fat >= rom.size()) return {0, 0};
    uint16_t id = 0;
    if (!find(rom, fnt, 0xF000, path, id, 0) || size_t(id) * 8 + 8 > fat_size) return {0, 0};
    const uint32_t start = u32(rom, fat + size_t(id) * 8), end = u32(rom, fat + size_t(id) * 8 + 4);
    return end < start ? std::pair{0u, 0u} : std::pair{start, end};
}

std::span<const uint8_t> nds_file(std::span<const uint8_t> rom, const std::string& path) {
    const auto [start, end] = nds_range(rom, path);
    return end > rom.size() ? std::span<const uint8_t>{} : rom.subspan(start, end - start);
}

std::vector<uint8_t> unpack(std::span<const uint8_t> d) {
    if (d.size() < 4 || (d[0] != 0x10 && d[0] != 0x11)) return {d.begin(), d.end()};
    const uint8_t type = d[0];
    const size_t n = size_t(d[1] | d[2] << 8 | d[3] << 16);
    if (n > (64u << 20)) return {d.begin(), d.end()};
    std::vector<uint8_t> out;
    out.reserve(n);
    size_t p = 4;
    auto byte = [&]() -> int { return p < d.size() ? d[p++] : -1; };
    while (out.size() < n) {
        const int flags = byte();
        if (flags < 0) return {d.begin(), d.end()};  // (not LZ after all: as it is)
        for (int i = 0; i < 8 && out.size() < n; i++) {
            if (!(flags & (0x80 >> i))) {
                const int b = byte();
                if (b < 0) return {d.begin(), d.end()};
                out.push_back(uint8_t(b));
                continue;
            }
            size_t count = 0, disp = 0;
            const int a = byte();
            if (a < 0) return {d.begin(), d.end()};
            if (type == 0x10) {
                const int b = byte();
                if (b < 0) return {d.begin(), d.end()};
                count = size_t(a >> 4) + 3, disp = size_t((a & 15) << 8 | b) + 1;
            } else {
                const int ind = a >> 4;
                if (ind == 0) {
                    const int b = byte(), c = byte();
                    if (c < 0) return {d.begin(), d.end()};
                    count = size_t((a & 15) << 4 | b >> 4) + 0x11, disp = size_t((b & 15) << 8 | c) + 1;
                } else if (ind == 1) {
                    const int b = byte(), c = byte(), e = byte();
                    if (e < 0) return {d.begin(), d.end()};
                    count = size_t((a & 15) << 12 | b << 4 | c >> 4) + 0x111, disp = size_t((c & 15) << 8 | e) + 1;
                } else {
                    const int b = byte();
                    if (b < 0) return {d.begin(), d.end()};
                    count = size_t(ind) + 1, disp = size_t((a & 15) << 8 | b) + 1;
                }
            }
            if (disp > out.size()) return {d.begin(), d.end()};
            for (size_t k = 0; k < count && out.size() < n; k++) out.push_back(out[out.size() - disp]);
        }
    }
    return out;
}

std::vector<NarcFile> narc(std::span<const uint8_t> raw) {
    const std::vector<uint8_t> buf = unpack(raw);
    const std::span<const uint8_t> d(buf);
    std::vector<NarcFile> out;
    if (d.size() < 16 || !std::equal(d.begin(), d.begin() + 4, "NARC")) return out;
    const size_t p = u16(d, 12);
    if (p + 12 > d.size() || !std::equal(d.begin() + std::ptrdiff_t(p), d.begin() + std::ptrdiff_t(p) + 4, "BTAF")) return out;
    const uint32_t fat_size = u32(d, p + 4);
    const uint16_t n = u16(d, p + 8);
    const size_t q = p + fat_size;
    if (q + 8 > d.size() || !std::equal(d.begin() + std::ptrdiff_t(q), d.begin() + std::ptrdiff_t(q) + 4, "BTNF")) return out;
    const uint32_t names_size = u32(d, q + 4);
    std::vector<std::string> names;
    {
        const size_t base = q + 8;
        size_t pp = base + u32(d, base);
        while (names.size() < n && pp < q + names_size && pp < d.size()) {
            const uint8_t t = d[pp++];
            if (t == 0) break;
            const size_t len = t & 0x7F;
            if (pp + len > d.size()) break;
            std::string nm(reinterpret_cast<const char*>(d.data() + pp), len);
            pp += len;
            if (t & 0x80) {
                pp += 2;
                continue;
            }
            names.push_back(lower(nm));
        }
    }
    while (names.size() < n) names.push_back("f" + std::to_string(names.size()));
    const size_t g = q + names_size;
    if (g + 8 > d.size() || !std::equal(d.begin() + std::ptrdiff_t(g), d.begin() + std::ptrdiff_t(g) + 4, "GMIF")) return out;
    const size_t data = g + 8;
    for (size_t i = 0; i < n; i++) {
        const uint32_t s = u32(d, p + 12 + i * 8), e = u32(d, p + 16 + i * 8);
        if (e < s || data + e > d.size()) continue;
        out.push_back({names[i], std::vector<uint8_t>(d.begin() + std::ptrdiff_t(data + s), d.begin() + std::ptrdiff_t(data + e))});
    }
    return out;
}

RomPicture cell(const std::vector<NarcFile>& files, const std::string& stem, int cell_index, uint32_t pieces) {
    RomPicture pic;
    const NarcFile* cer = by_name(files, stem + ".ncer");
    const NarcFile* cgr = by_name(files, stem + ".ncgr");
    const NarcFile* clr = by_name(files, stem + ".nclr");
    if (!clr)
        for (const NarcFile& f : files)
            if (f.name.size() > 5 && f.name.substr(f.name.size() - 5) == ".nclr") {
                clr = &f;
                break;
            }
    if (!cer || !cgr || !clr) return pic;
    // Colours.
    std::vector<uint32_t> pal;
    std::vector<uint16_t> raw;  // (as the DS has them)
    {
        const std::span<const uint8_t> d(clr->data);
        const size_t p = section(d, "TTLP");
        if (!p) return pic;
        uint32_t size = u32(d, p + 16);
        const uint32_t off = u32(d, p + 20);
        const size_t start = p + 8 + off;
        if (start > d.size()) return pic;
        if (size == 0 || start + size > d.size()) size = uint32_t(d.size() - start);
        for (size_t i = 0; i + 1 < size; i += 2) raw.push_back(u16(d, start + i)), pal.push_back(bgr555(raw.back()));
    }
    // Tiles.
    const std::span<const uint8_t> gd(cgr->data);
    const size_t gp = section(gd, "RAHC");
    if (!gp) return pic;
    const uint32_t bpp = u32(gd, gp + 12), mapping = u32(gd, gp + 16), tsize = u32(gd, gp + 24), toff = u32(gd, gp + 28);
    const size_t tstart = gp + 8 + toff;
    if (tstart + tsize > gd.size()) return pic;
    const std::span<const uint8_t> tiles = gd.subspan(tstart, tsize);
    const bool four = bpp == 3;
    const size_t tile_bytes = four ? 32 : 64;
    const int shift = (mapping & 0x10) ? int(mapping >> 20 & 7) : 0;
    // The cell's pieces.
    const std::span<const uint8_t> cd(cer->data);
    const size_t cp = section(cd, "KBEC");
    if (!cp) return pic;
    const uint16_t cells = u16(cd, cp + 8), attr = u16(cd, cp + 10);
    const uint32_t coff = u32(cd, cp + 12);
    const size_t base = cp + 8 + coff, esz = (attr & 1) ? 16 : 8, oam_base = base + size_t(cells) * esz;
    if (cell_index < 0 || cell_index >= cells) return pic;
    const uint16_t count = u16(cd, base + size_t(cell_index) * esz);
    const uint32_t oam_off = u32(cd, base + size_t(cell_index) * esz + 4);
    static const int kSizes[3][4][2] = {{{8, 8}, {16, 16}, {32, 32}, {64, 64}},
                                        {{16, 8}, {32, 8}, {32, 16}, {64, 32}},
                                        {{8, 16}, {8, 32}, {16, 32}, {32, 64}}};
    struct Piece {
        int x, y, w, h, tile, pal;
        bool hf, vf;
    };
    std::vector<Piece> list;
    for (int k = 0; k < count && k < 128; k++) {
        if (pieces && !(pieces & (1u << k))) continue;
        const size_t o = oam_base + oam_off + size_t(k) * 6;
        if (o + 6 > cd.size()) break;
        const uint16_t a0 = u16(cd, o), a1 = u16(cd, o + 2), a2 = u16(cd, o + 4);
        const int shape = a0 >> 14, size = a1 >> 14;
        if (shape > 2) continue;
        const bool affine = (a0 & 0x100) != 0;
        int x = a1 & 0x1FF;
        if (x > 255) x -= 512;
        const int y = int(int8_t(a0 & 0xFF));
        list.push_back({x, y, kSizes[shape][size][0], kSizes[shape][size][1], a2 & 0x3FF, a2 >> 12,
                        !affine && (a1 & 0x1000), !affine && (a1 & 0x2000)});
    }
    if (list.empty()) return pic;
    int x0 = 1 << 20, y0 = 1 << 20, x1 = -(1 << 20), y1 = -(1 << 20);
    for (const Piece& q : list) x0 = std::min(x0, q.x), y0 = std::min(y0, q.y), x1 = std::max(x1, q.x + q.w), y1 = std::max(y1, q.y + q.h);
    const int W = x1 - x0, H = y1 - y0;
    if (W <= 0 || H <= 0 || W > 512 || H > 512) return pic;
    std::vector<uint32_t> px(size_t(W) * size_t(H), 0);
    for (auto it = list.rbegin(); it != list.rend(); ++it) {  // (the first piece is in front)
        const Piece& q = *it;
        std::vector<uint8_t> numbers(size_t(q.w) * size_t(q.h), 0);
        const size_t t0 = (size_t(q.tile) << shift) * 32 / tile_bytes;
        for (int ty = 0; ty < q.h / 8; ty++)
            for (int tx = 0; tx < q.w / 8; tx++) {
                const size_t ti = t0 + size_t(ty * (q.w / 8) + tx);
                if ((ti + 1) * tile_bytes > tiles.size()) continue;
                for (int i = 0; i < 64; i++) {
                    const int v = four ? (tiles[ti * 32 + size_t(i >> 1)] >> ((i & 1) * 4)) & 15 : tiles[ti * 64 + size_t(i)];
                    if (v == 0) continue;
                    const size_t ci = size_t(four ? q.pal * 16 + v : v);
                    const uint32_t c = ci < pal.size() ? pal[ci] : 0xFFFF00FFu;
                    int sx = tx * 8 + (i & 7), sy = ty * 8 + (i >> 3);
                    numbers[size_t(sy) * size_t(q.w) + size_t(sx)] = uint8_t(v);
                    if (q.hf) sx = q.w - 1 - sx;
                    if (q.vf) sy = q.h - 1 - sy;
                    const int X = q.x - x0 + sx, Y = q.y - y0 + sy;
                    if (X >= 0 && X < W && Y >= 0 && Y < H) px[size_t(Y) * size_t(W) + size_t(X)] = c;
                }
            }
        // (its name, as the renderer makes it: ffcc_hd_sprites.inc)
        RomPart part{q.x - x0, q.y - y0, q.w, q.h, 2166136261u, {}, q.hf, q.vf};
        uint32_t n = 0, sum[3] = {};
        for (const uint8_t v : numbers) {
            part.id = (part.id ^ v) * 16777619u;
            if (!v) continue;
            n++;
            const size_t ci = size_t(four ? q.pal * 16 + v : v);
            for (int k = 0; k < 3 && ci < raw.size(); k++) sum[k] += uint32_t(raw[ci] >> (5 * k) & 31) * 8;
        }
        part.id = ((part.id ^ uint32_t(q.w)) * 16777619u ^ uint32_t(q.h)) * 16777619u;
        for (int k = 0; k < 3 && n; k++) part.mean[size_t(k)] = uint8_t(sum[k] / n);
        if (n) pic.parts.insert(pic.parts.begin(), part);
    }
    // Cropped to what is drawn.
    int cx0 = W, cy0 = H, cx1 = -1, cy1 = -1;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            if (px[size_t(y) * size_t(W) + size_t(x)] >> 24)
                cx0 = std::min(cx0, x), cy0 = std::min(cy0, y), cx1 = std::max(cx1, x), cy1 = std::max(cy1, y);
    if (cx1 < 0) return pic;
    pic.w = cx1 - cx0 + 1, pic.h = cy1 - cy0 + 1;
    for (RomPart& q : pic.parts) q.x -= cx0, q.y -= cy0;
    pic.argb.resize(size_t(pic.w) * size_t(pic.h));
    for (int y = 0; y < pic.h; y++)
        for (int x = 0; x < pic.w; x++) pic.argb[size_t(y) * size_t(pic.w) + size_t(x)] = px[size_t(y + cy0) * size_t(W) + size_t(x + cx0)];
    return pic;
}

std::vector<NarcFile> by_kind(const std::vector<NarcFile>& files) {
    std::vector<NarcFile> out;
    static const char* const kMagic[4] = {"RLCN", "RGCN", "RECN", "RCSN"};
    static const char* const kName[4] = {"a.nclr", "a.ncgr", "a.ncer", "a.nscr"};
    for (int k = 0; k < 4; k++)
        for (const NarcFile& f : files) {
            const std::vector<uint8_t> d = unpack(f.data);
            if (d.size() >= 4 && std::equal(d.begin(), d.begin() + 4, kMagic[k])) {
                out.push_back({kName[k], d});
                break;
            }
        }
    return out;
}

RomPicture screen(const std::vector<NarcFile>& files) {
    RomPicture pic;
    const std::vector<NarcFile> f = by_kind(files);
    const NarcFile* clr = by_name(f, "a.nclr");
    const NarcFile* cgr = by_name(f, "a.ncgr");
    const NarcFile* scr = by_name(f, "a.nscr");
    if (!clr || !cgr || !scr) return pic;
    std::vector<uint32_t> pal;
    {
        const std::span<const uint8_t> d(clr->data);
        const size_t p = section(d, "TTLP");
        if (!p) return pic;
        uint32_t size = u32(d, p + 16);
        const size_t start = p + 8 + u32(d, p + 20);
        if (start > d.size()) return pic;
        if (size == 0 || start + size > d.size()) size = uint32_t(d.size() - start);
        for (size_t i = 0; i + 1 < size; i += 2) pal.push_back(bgr555(u16(d, start + i)));
    }
    const std::span<const uint8_t> gd(cgr->data);
    const size_t gp = section(gd, "RAHC");
    if (!gp) return pic;
    const bool four = u32(gd, gp + 12) == 3;
    const uint32_t tsize = u32(gd, gp + 24);
    const size_t tstart = gp + 8 + u32(gd, gp + 28);
    if (tstart + tsize > gd.size()) return pic;
    const std::span<const uint8_t> tiles = gd.subspan(tstart, tsize);
    const size_t tile_bytes = four ? 32 : 64;
    const std::span<const uint8_t> sd(scr->data);
    const size_t sp = section(sd, "NRCS");
    if (!sp) return pic;
    const int W = u16(sd, sp + 8), H = u16(sd, sp + 10);
    const uint32_t ssize = u32(sd, sp + 16);
    if (W <= 0 || H <= 0 || W > 1024 || H > 1024 || sp + 20 + ssize > sd.size()) return pic;
    pic.w = W, pic.h = H;
    pic.argb.assign(size_t(W) * size_t(H), 0);
    const int bw = std::max(1, W / 256);  // (blocks across)
    const size_t entries = ssize / 2;
    for (size_t e = 0; e < entries; e++) {
        const uint16_t v = u16(sd, sp + 20 + e * 2);
        const size_t blk = e / 1024, in = e % 1024;
        const int tx = (int(blk) % bw) * 32 + int(in % 32), ty = (int(blk) / bw) * 32 + int(in / 32);
        if (tx * 8 >= W || ty * 8 >= H) continue;
        const size_t t = v & 0x3FF;
        const bool hf = v & 0x400, vf = v & 0x800;
        const int pb = v >> 12;
        if ((t + 1) * tile_bytes > tiles.size()) continue;
        for (int i = 0; i < 64; i++) {
            const int c = four ? (tiles[t * 32 + size_t(i >> 1)] >> ((i & 1) * 4)) & 15 : tiles[t * 64 + size_t(i)];
            if (c == 0) continue;
            const size_t ci = size_t(four ? pb * 16 + c : c);
            int x = i & 7, y = i >> 3;
            if (hf) x = 7 - x;
            if (vf) y = 7 - y;
            pic.argb[size_t(ty * 8 + y) * size_t(W) + size_t(tx * 8 + x)] = ci < pal.size() ? pal[ci] : 0xFFFF00FFu;
        }
    }
    return pic;
}

RomPicture crop(const RomPicture& p, int x, int y, int w, int h) {
    RomPicture out;
    x = std::clamp(x, 0, p.w), y = std::clamp(y, 0, p.h);
    w = std::clamp(w, 0, p.w - x), h = std::clamp(h, 0, p.h - y);
    if (w <= 0 || h <= 0) return out;
    out.w = w, out.h = h;
    out.argb.resize(size_t(w) * size_t(h));
    for (int r = 0; r < h; r++)
        std::copy_n(p.argb.begin() + std::ptrdiff_t(size_t(y + r) * size_t(p.w) + size_t(x)), w,
                    out.argb.begin() + std::ptrdiff_t(size_t(r) * size_t(w)));
    return out;
}

const RomFont::Glyph* RomFont::find(uint16_t ch) const {
    const auto it = std::lower_bound(map.begin(), map.end(), std::pair<uint16_t, int>(ch, -1));
    if (it == map.end() || it->first != ch || it->second < 0 || it->second >= int(glyphs.size())) return nullptr;
    return &glyphs[size_t(it->second)];
}

int RomFont::width(const std::string& latin1, int spacing) const {
    int w = 0, n = 0;
    for (const char c : latin1) {
        const Glyph* g = find(uint8_t(c));
        if (!g) g = find('?');
        if (g) w += g->advance + spacing, n++;
    }
    return n ? w - spacing : 0;
}

RomFont font(std::span<const uint8_t> raw) {
    RomFont out;
    const std::vector<uint8_t> buf = unpack(raw);
    const std::span<const uint8_t> d(buf);
    const size_t fi = section(d, "FNIF");
    if (d.size() < 16 || !fi) return out;
    out.line = d.size() > fi + 9 ? d[fi + 9] : 0;
    const uint32_t pcglp = u32(d, fi + 0x10), pcwdh = u32(d, fi + 0x14), pcmap = u32(d, fi + 0x18);
    // Letters (CGLP).
    if (pcglp < 8 || pcglp + 8 > d.size()) return out;
    const size_t g = pcglp - 8;
    const uint32_t gsize = u32(d, g + 4);
    const int cw = d[g + 8], ch = d[g + 9], csize = u16(d, g + 10), bpp = d[g + 14];
    if (cw <= 0 || ch <= 0 || csize <= 0 || bpp <= 0 || bpp > 8 || g + gsize > d.size()) return out;
    const int top = (1 << bpp) - 1;
    for (size_t o = g + 16; o + size_t(csize) <= g + gsize; o += size_t(csize)) {
        RomFont::Glyph gl;
        gl.px.assign(size_t(cw) * size_t(ch), 0);
        for (int i = 0; i < cw * ch; i++) {
            const int bit = i * bpp;
            int v = 0;
            for (int b = 0; b < bpp; b++) {
                const int at = bit + b;
                v = v << 1 | ((d[o + size_t(at >> 3)] >> (7 - (at & 7))) & 1);
            }
            gl.px[size_t(i)] = uint8_t(top == 3 ? v : (v * 3 + top / 2) / std::max(1, top));
        }
        out.glyphs.push_back(std::move(gl));
    }
    // Widths (CWDH), a chain.
    for (size_t c = pcwdh >= 8 ? pcwdh - 8 : 0, guard = 0; c && c + 16 <= d.size() && guard < 64; guard++) {
        const int first = u16(d, c + 8), last = u16(d, c + 10);
        for (int i = first; i <= last; i++) {
            const size_t o = c + 16 + size_t(i - first) * 3;
            if (o + 3 > d.size() || i < 0 || i >= int(out.glyphs.size())) continue;
            RomFont::Glyph& gl = out.glyphs[size_t(i)];
            gl.left = int(int8_t(d[o])), gl.width = d[o + 1], gl.advance = d[o + 2];
        }
        const uint32_t nxt = u32(d, c + 12);
        c = nxt >= 8 ? nxt - 8 : 0;
    }
    // Characters (CMAP), a chain.
    for (size_t m = pcmap >= 8 ? pcmap - 8 : 0, guard = 0; m && m + 20 <= d.size() && guard < 256; guard++) {
        const int first = u16(d, m + 8), last = u16(d, m + 10);
        const uint32_t kind = u32(d, m + 12), nxt = u32(d, m + 16);
        const size_t at = m + 20;
        if (kind == 0) {
            const int base = u16(d, at);
            for (int c = first; c <= last; c++) out.map.push_back({uint16_t(c), base + c - first});
        } else if (kind == 1) {
            for (int c = first; c <= last; c++) {
                const int idx = u16(d, at + size_t(c - first) * 2);
                if (idx != 0xFFFF) out.map.push_back({uint16_t(c), idx});
            }
        } else {
            const int n = u16(d, at);
            for (int i = 0; i < n; i++) out.map.push_back({u16(d, at + 2 + size_t(i) * 4), int(u16(d, at + 4 + size_t(i) * 4))});
        }
        m = nxt >= 8 ? nxt - 8 : 0;
    }
    std::sort(out.map.begin(), out.map.end());
    out.cell_w = cw, out.cell_h = ch;
    return out;
}

RomPicture half_size(const RomPicture& p) {
    RomPicture out;
    if (p.empty()) return out;
    out.w = (p.w + 1) / 2, out.h = (p.h + 1) / 2;
    out.argb.assign(size_t(out.w) * size_t(out.h), 0);
    for (int y = 0; y < out.h; y++)
        for (int x = 0; x < out.w; x++) {
            uint32_t r = 0, g = 0, b = 0, n = 0;
            for (int k = 0; k < 4; k++) {
                const int sx = std::min(2 * x + (k & 1), p.w - 1), sy = std::min(2 * y + (k >> 1), p.h - 1);
                const uint32_t c = p.argb[size_t(sy) * size_t(p.w) + size_t(sx)];
                if (!(c >> 24)) continue;
                r += c >> 16 & 0xFF, g += c >> 8 & 0xFF, b += c & 0xFF, n++;
            }
            if (n >= 2) out.argb[size_t(y) * size_t(out.w) + size_t(x)] = 0xFF000000u | (r / n) << 16 | (g / n) << 8 | (b / n);
        }
    return out;
}

RomPicture outlined(const RomPicture& p, uint32_t argb) {
    RomPicture out;
    if (p.empty()) return out;
    out.w = p.w + 2, out.h = p.h + 2;
    out.argb.assign(size_t(out.w) * size_t(out.h), 0);
    auto at = [&](int x, int y) { return x >= 0 && y >= 0 && x < p.w && y < p.h && (p.argb[size_t(y) * size_t(p.w) + size_t(x)] >> 24); };
    for (int y = 0; y < out.h; y++)
        for (int x = 0; x < out.w; x++) {
            uint32_t& o = out.argb[size_t(y) * size_t(out.w) + size_t(x)];
            if (at(x - 1, y - 1)) o = p.argb[size_t(y - 1) * size_t(p.w) + size_t(x - 1)];
            else if (at(x, y - 1) || at(x - 2, y - 1) || at(x - 1, y) || at(x - 1, y - 2)) o = argb;
        }
    return out;
}

}  // namespace rom_art

namespace {

// Where each picture is (a release's English folder: the menu is the same in every language).
struct Recipe {
    MenuArtSlot slot;
    const char* file;
    const char* stem;
    int cell;
    uint32_t pieces;  // (0: all)
    bool half, outline;
};

constexpr uint32_t kInk = 0xFF161106;

// Phantom Hourglass: the Phantom Hourglass in its three sand states (the item screen; at half size, to fit the
// header), and a fairy (the pointer).
constexpr Recipe kPhRecipes[] = {
    {kArtEmblem0, "English/Menu/UI_main/cltItemU.bin", "cltitemu", 18, 0, true, false},
    {kArtEmblem1, "English/Menu/UI_main/cltItemU.bin", "cltitemu", 19, 0, true, false},
    {kArtEmblem2, "English/Menu/UI_main/cltItemU.bin", "cltitemu", 20, 0, true, false},
    {kArtCursor, "English/Menu/UI_sub/cltItemD.bin", "cltitemd", 0, 0, false, false},
};
// Spirit Tracks: the train (the depot's, without its name plate: pieces 0-3), and the Spirit Flute (the collection
// screen's, at half size: the pointer).
constexpr Recipe kStRecipes[] = {
    {kArtEmblem0, "Screen/Layout/FactoryS.bin", "factorys", 0, 0xF, false, true},
    {kArtCursor, "English/Screen/Layout/CollectM.bin", "collectm", 17, 0, true, true},
};

// A green rupee and not something else: taller than it is wide, a price's size, and a good part of it green. A release
// whose cell is another picture gives none, and the shop draws its own green mark instead.
bool green_rupee(const RomPicture& p) {
    if (p.w < 6 || p.w > 20 || p.h < 10 || p.h > 28 || p.h <= p.w) return false;
    int shown = 0, green = 0;
    for (const uint32_t v : p.argb) {
        if (!(v >> 24)) continue;
        shown++;
        const int r = int(v >> 16 & 0xFF), g = int(v >> 8 & 0xFF), b = int(v & 0xFF);
        if (g > r + 25 && g > b + 10) green++;
    }
    return shown > 0 && green * 4 >= shown;
}

}  // namespace

MenuPictures menu_pictures(std::span<const uint8_t> rom, MenuGame game) {
    MenuPictures out;
    const std::span<const Recipe> recipes = game == MenuGame::SpiritTracks ? std::span<const Recipe>(kStRecipes)
                                                                           : std::span<const Recipe>(kPhRecipes);
    std::string open_file;
    std::vector<rom_art::NarcFile> files;
    int found = 0;
    for (const Recipe& r : recipes) {
        if (open_file != r.file) {
            open_file = r.file;
            files = rom_art::narc(rom_art::nds_file(rom, r.file));
        }
        RomPicture p = rom_art::cell(files, r.stem, r.cell, r.pieces);
        if (p.empty()) continue;
        if (r.half) p = rom_art::half_size(p);
        if (r.outline) p = rom_art::outlined(p, kInk);
        out.slot[size_t(r.slot)] = std::move(p);
        found++;
    }
    const bool st = game == MenuGame::SpiritTracks;
    const std::vector<rom_art::NarcFile> ui =
        rom_art::narc(rom_art::nds_file(rom, st ? "English/Screen/Layout/CmnM.bin" : "English/Menu/UI_main/UIM.bin"));
    out.bubble = rom_art::cell(ui, st ? "cmnm" : "uim", st ? 39 : 31);
    // Phantom Hourglass's green rupee, from the same pictures as its bubble: the one the game puts beside its money.
    if (!st) {
        RomPicture p = rom_art::cell(ui, "uim", 0);
        if (green_rupee(p)) out.rupee = std::move(p);
    }
    std::fprintf(stderr, "menu: %d of %d pictures from the ROM\n", found, int(recipes.size()));
    return out;
}

namespace {
std::mutex g_published_mutex;
MenuPictures g_published;
}  // namespace

void publish_menu_pictures(const MenuPictures& pictures) {
    std::lock_guard<std::mutex> lock(g_published_mutex);
    g_published = pictures;
}

RomPicture published_menu_picture(int slot) {
    std::lock_guard<std::mutex> lock(g_published_mutex);
    if (slot < 0 || slot >= int(g_published.slot.size())) return {};
    return g_published.slot[size_t(slot)];
}

}  // namespace ntr
