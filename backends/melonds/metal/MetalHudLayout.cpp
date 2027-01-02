#include "MetalHudLayout.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "ntr/wide_bar.hpp"

namespace melonDS::mtl_hud {
namespace {

int ffcc_column(const LayoutParams& p, int x0, int x1) {
    return p.hudEdgeMid >= 2 && x1 <= 48 ? 1 : (p.hudEdgeMid == 3 && x0 >= 208 ? 2 : 0);
}

int ffcc_column_in(const LayoutParams& p, int y0, int x1) {
    return (p.hudEdgeMid == 0 || (p.hudEdgeMid == 2 && x1 <= 48 && y0 < 150)) ? p.hudColumnIn : 0;
}

int find_art_piece(const ntr::HdArtSheet& sheet, const u32* pixels, int w, int h) {
    u32 hash = 2166136261u;
    u32 solid = 0;
    s32 mean[3] = {};
    for (int i = 0; i < w * h; i++) {
        hash = (hash ^ (pixels[i] >> 17)) * 16777619u;
        if (!(pixels[i] >> 16)) continue;
        solid++;
        for (int k = 0; k < 3; k++) mean[k] += s32((pixels[i] >> (5 * k)) & 31) * 8;
    }
    hash = ((hash ^ u32(w)) * 16777619u ^ u32(h)) * 16777619u;
    if (!solid) return -1;

    int best = -1;
    int bestDiff = 40;
    for (int i = 0; i < sheet.count; i++) {
        const ntr::HdArtPiece& a = sheet.pieces[i];
        if (a.id != hash || a.w != w || a.h != h) continue;
        int d = 0;
        for (int k = 0; k < 3; k++) d += std::abs(mean[k] / s32(solid) - a.mean[k]);
        if (d < bestDiff) {
            bestDiff = d;
            best = i;
        }
    }
    return best;
}

}  // namespace

void compute_hud_layout(const MetalRenderer2D::sSpriteConfig::sOAM oam[128], int numSprites, bool window,
                        const LayoutParams& params, LayoutOutput& out) {
    for (int i = 0; i < 128; i++) {
        out.hud[i][0] = out.hud[i][1] = out.hud[i][2] = 0.0f;
        out.hud[i][3] = 1.0f;
    }
    out.copyCount = 0;
    out.movedCount = 0;
    out.veil = false;
    out.textRect[0] = out.textRect[2] = 0.0f;
    out.hudSeen = params.prevHudSeen;

    if (window) return;

    unsigned cells = 0;
    int tile = -1;
    for (int i = 0; i < numSprites; i++) {
        const auto& sp = oam[i];
        const int sx = sp.Position[0];
        const int sy = sp.Position[1] & 0xFF;
        if (sp.OBJMode == 2 || sp.BoundSize[0] != 64 || sp.BoundSize[1] != 64 ||
            sx < 0 || sx > 192 || sy > 128 || (sx & 63) || (sy & 63)) continue;
        if (tile >= 0 && tile != int(sp.TileOffset)) {
            cells = 0;
            break;
        }
        tile = int(sp.TileOffset);
        cells |= 1u << ((sy / 64) * 4 + (sx / 64));
    }
    out.veil = (cells == 0xFFF);

    bool seen = false;
    for (int i = 0; i < numSprites && !seen; i++) {
        const auto& sp = oam[i];
        const int sx0 = sp.Position[0];
        int sy0 = sp.Position[1] & 0xFF;
        if (sy0 >= 224) sy0 -= 256;
        const int sx1 = sx0 + sp.BoundSize[0];
        const int sy1 = sy0 + sp.BoundSize[1];
        if (sp.OBJMode == 2 || sx1 <= 0 || sx0 >= 256 || sy1 <= 0 || sy0 >= 192) continue;
        if (sp.BoundSize[0] >= 32 && (sx0 <= 4 || sx1 >= 252) && (sy1 <= 56 || sy0 >= 150)) seen = true;
        if ((params.hudProfile & 4) && sx0 <= 16 && sy0 >= -4 && sy0 <= 10 && sy1 <= 28) seen = true;
    }
    out.hudSeen = seen ? 0 : std::min(params.prevHudSeen + 1, 1000);

    if (!params.hudEdges && params.hudScale == 100) return;

    const int n = numSprites;
    int x0[128], y0[128], x1[128], y1[128], par[128];
    bool ok[128] = {}, bar[128] = {}, recorded[128] = {};
    for (int i = 0; i < n; i++) {
        const auto& sp = oam[i];
        par[i] = i;
        x0[i] = sp.Position[0];
        y0[i] = sp.Position[1] & 0xFF;
        if (y0[i] >= 224) y0[i] -= 256;
        x1[i] = x0[i] + sp.BoundSize[0];
        y1[i] = y0[i] + sp.BoundSize[1];
        ok[i] = (sp.OBJMode != 2 && x1[i] > 0 && x0[i] < 256 && y1[i] > 0 && y0[i] < 192);
    }
    auto find = [&](int a) {
        while (par[a] != a) a = par[a] = par[par[a]];
        return a;
    };
    for (int i = 0; i < n; i++) {
        for (int j = i + 1; j < n; j++) {
            if (ok[i] && ok[j] && ffcc_column(params, x0[i], x1[i]) == ffcc_column(params, x0[j], x1[j]) &&
                x0[i] <= x1[j] + 1 && x0[j] <= x1[i] + 1 && y0[i] <= y1[j] + 1 && y0[j] <= y1[i] + 1) {
                par[find(j)] = find(i);
            }
        }
    }

    if (params.hudSides && params.hudEdges && (params.hudProfile & 1)) {
        auto small = [&](int i) { return ok[i] && x1[i] - x0[i] == 8 && y1[i] - y0[i] == 8; };
        for (int i = 0; i < n; i++)
            for (int j = 0; j < n && small(i) && x0[i] <= 4; j++)
                if (small(j) && x0[j] == x0[i] + 8 && y0[j] == y0[i] && oam[j].TileOffset == oam[i].TileOffset)
                    for (int k = 0; k < n; k++)
                        if (small(k) && x0[k] > x0[j] + 8 && x0[k] <= x0[j] + 24 && y0[k] < y0[i] && y0[k] >= y0[i] - 4)
                            par[find(k)] = find(i);
    }

    int cx0[128], cy0[128], cx1[128], cy1[128];
    for (int i = 0; i < n; i++) {
        cx0[i] = cy0[i] = 1 << 20;
        cx1[i] = cy1[i] = -(1 << 20);
    }
    for (int i = 0; i < n; i++) {
        if (!ok[i]) continue;
        const int r = find(i);
        cx0[r] = std::min(cx0[r], x0[i]);
        cy0[r] = std::min(cy0[r], y0[i]);
        cx1[r] = std::max(cx1[r], x1[i]);
        cy1[r] = std::max(cy1[r], y1[i]);
    }

    const float scale = params.hudScale / 100.0f;
    bool botLeft = false, botRight = false;
    for (int r = 0; r < n; r++) {
        if (!ok[r] || par[r] != r) continue;
        const int cw = cx1[r] - cx0[r];
        const int ch = cy1[r] - cy0[r];
        if (cw >= 32 && cw <= 150 && (cx0[r] <= 4 || cx1[r] >= 252) && (cy1[r] <= 56 || cy0[r] >= 150)) {
            seen = true;
            out.hudSeen = 0;
        }
        const bool mbar = params.hudSides && cy0[r] >= 150 && ch <= 48;
        if ((cw <= 150 || mbar) && ch <= 110 && cy0[r] >= 150) {
            bool bl = cx0[r] <= 4;
            bool br = cx1[r] >= 252;
            if (mbar && bl && br) {
                if (params.hudProfile & 1) bl = false;
                else br = false;
            }
            if (bl) botLeft = true;
            if (br) botRight = true;
        }
    }
    for (int i = 0; i < n; i++) {
        if (ok[i] && x1[i] - x0[i] == 64 && y1[i] - y0[i] == 64 &&
            (x0[i] == -2 || x1[i] == 258) && (y0[i] == -2 || y1[i] == 194)) {
            seen = true;
            out.hudSeen = 0;
        }
    }

    const bool hudActive = !params.hudSides || seen;
    static ntr::BarTab barTab[2];

    for (int i = 0; i < n; i++) {
        if (!ok[i] || bar[i]) continue;
        const int r = find(i);
        const int column = ffcc_column(params, cx0[r], cx1[r]);
        if (!hudActive && !column) continue;

        if (params.fullBars && params.hudEdges && (params.hudProfile & 1) && scale == 1.0f &&
            params.wideExtra > 0 && cx0[r] <= 0 && cx1[r] >= 256 && cy0[r] >= 80 && cy1[r] >= 191) {
            ntr::BarPiece piece[128], tab;
            int at[128], np = 0;
            for (int j = 0; j < n; j++) {
                if (ok[j] && find(j) == r) {
                    at[np] = j;
                    piece[np++] = {x0[j], y0[j], x1[j], y1[j], 0, int(oam[j].TileOffset)};
                }
            }
            ntr::BarCopy copy[64];
            const int nc = ntr::widen_dock(piece, np, params.wideExtra, copy, 64 - out.copyCount, &tab);
            for (int k = 0; k < np; k++) {
                float* q = out.hud[at[k]];
                q[0] = q[1] = 0.0f;
                q[2] = float(piece[k].dx);
                q[3] = 1.0f;
                bar[at[k]] = true;
            }
            for (int k = 0; k < nc; k++) {
                const auto& q = piece[copy[k].piece];
                const int x = copy[k].x - q.dx;
                out.copies[out.copyCount++] = {at[copy[k].piece], x, q.y0, x + q.x1 - q.x0, q.y1};
            }
            if (tab.x0 < tab.x1 && out.movedCount < 32) {
                int* m = out.moved[out.movedCount++];
                m[0] = tab.x0;
                m[1] = tab.y0;
                m[2] = tab.x1;
                m[3] = tab.y1;
                m[4] = params.wideExtra;
            }
            continue;
        }

        const bool menuBar = params.hudSides && cy0[r] >= 150 && cy1[r] - cy0[r] <= 48;
        const bool hanging = params.hudSides && (params.hudProfile & 2) && cy0[r] <= 2;
        if ((cx1[r] - cx0[r] > 150 && !menuBar) ||
            (cy1[r] - cy0[r] > 110 && !column && !(hanging && cx1[r] - cx0[r] <= 64))) continue;
        const bool edgeMid = params.hudEdgeMid && (cx0[r] <= 4 || cx1[r] >= 252) && cx1[r] - cx0[r] <= 64;
        if (params.hudSides && cy0[r] > 56 && cy1[r] < 150 && !hanging && !edgeMid && !column) continue;
        bool left = cx0[r] <= 4 || column == 1;
        bool right = cx1[r] >= 252 || column == 2;
        if (params.hudSides && !left && !right) {
            if (cy1[r] <= 56 || hanging) {
                left = cx1[r] <= 128;
                right = cx0[r] >= 128;
            } else if (cy0[r] >= 150) {
                left = botLeft && cx1[r] <= 128;
                right = botRight && cx0[r] >= 128;
            }
        }
        if (params.fullBars && params.hudEdges && menuBar && left && right && scale == 1.0f && params.wideExtra > 0) {
            ntr::BarPiece piece[128];
            int at[128], np = 0, cut = 128;
            for (int j = 0; j < n; j++) {
                if (ok[j] && find(j) == r) {
                    const auto& sp = oam[j];
                    at[np] = j;
                    piece[np++] = {x0[j], y0[j], x1[j], y1[j],
                                   int(sp.PalOffset > 16 ? sp.PalOffset >> 4 : sp.PalOffset),
                                   int(sp.TileOffset)};
                }
            }
            const int slide = ntr::bar_sliding(piece, np, barTab[1]) ? 1
                            : (ntr::bar_sliding(piece, np, barTab[0]) ? -1 : 0);
            if (slide) {
                for (int k = 0; k < np; k++) {
                    out.hud[at[k]][0] = out.hud[at[k]][1] = 0.0f;
                    out.hud[at[k]][2] = float(slide * params.wideExtra);
                    out.hud[at[k]][3] = 1.0f;
                    bar[at[k]] = true;
                }
                if (out.movedCount < 32) {
                    int* m = out.moved[out.movedCount++];
                    m[0] = cx0[r];
                    m[1] = cy0[r];
                    m[2] = cx1[r];
                    m[3] = cy1[r];
                    m[4] = slide * params.wideExtra;
                }
                continue;
            }
            ntr::BarCopy copy[64];
            const int nc = ntr::widen_bar(piece, np, params.wideExtra, copy, 64 - out.copyCount, &cut);
            for (int k = 0; k < np; k++) {
                out.hud[at[k]][0] = out.hud[at[k]][1] = 0.0f;
                out.hud[at[k]][2] = float(piece[k].dx);
                out.hud[at[k]][3] = 1.0f;
                bar[at[k]] = true;
            }
            for (int k = 0; k < nc; k++) {
                const auto& q = piece[copy[k].piece];
                const int x = copy[k].x - q.dx;
                out.copies[out.copyCount++] = {at[copy[k].piece], x, q.y0, x + q.x1 - q.x0, q.y1};
            }
            for (int side = 0; side < 2 && out.movedCount < 32; side++) {
                int* m = out.moved[out.movedCount++];
                m[0] = side ? cut : cx0[r];
                m[1] = cy0[r];
                m[2] = side ? cx1[r] : cut;
                m[3] = cy1[r];
                m[4] = side ? params.wideExtra : -params.wideExtra;
            }
            continue;
        }
        if (menuBar && left && right) {
            if (params.hudProfile & 1) left = false;
            else right = false;
        }
        if (left == right) continue;
        const bool top = cy0[r] <= 24;
        const bool bottom = !top && cy1[r] >= 168;
        out.hud[i][0] = left ? 0.0f : 256.0f;
        out.hud[i][1] = top ? 0.0f : (bottom ? 192.0f : (cy0[r] + cy1[r]) * 0.5f);
        out.hud[i][2] = params.hudEdges
            ? (left ? float(ffcc_column_in(params, cy0[r], cx1[r]) - params.wideExtra) : float(params.wideExtra))
            : 0.0f;
        out.hud[i][3] = scale;
        if (params.hudEdges && !recorded[r] && out.movedCount < 32) {
            recorded[r] = true;
            int* m = out.moved[out.movedCount++];
            m[0] = cx0[r];
            m[1] = cy0[r];
            m[2] = cx1[r];
            m[3] = cy1[r];
            m[4] = int(out.hud[i][2]);
        }
        if (!params.hudSides && left && bottom && cy0[r] < 152 && cx1[r] - cx0[r] >= 100) {
            out.textHud[0] = 0.0f;
            out.textHud[1] = 192.0f;
            out.textHud[2] = out.hud[i][2];
            out.textHud[3] = scale;
            out.textRect[0] = 0.0f;
            out.textRect[1] = float(cy0[r]);
            out.textRect[2] = 200.0f;
            out.textRect[3] = 162.0f;
        }
    }

    if (params.hudSides) {
        static int prevN = 0;
        static int prev[128][5];
        if (!hudActive) {
            prevN = 0;
        } else {
            for (int i = 0; i < n; i++) {
                if (!ok[i] || out.hud[i][2] != 0.0f) continue;
                const auto& sp = oam[i];
                for (int k = 0; k < prevN; k++) {
                    if (prev[k][0] != int(sp.TileOffset) || prev[k][1] != int(sp.PalOffset) ||
                        prev[k][2] != x0[i] || prev[k][3] != y0[i]) continue;
                    out.hud[i][0] = 0.0f;
                    out.hud[i][1] = 0.0f;
                    out.hud[i][2] = float(prev[k][4]);
                    out.hud[i][3] = scale;
                    if (out.movedCount < 32) {
                        int* m = out.moved[out.movedCount++];
                        m[0] = x0[i];
                        m[1] = y0[i];
                        m[2] = x1[i];
                        m[3] = y1[i];
                        m[4] = prev[k][4];
                    }
                    break;
                }
            }
            prevN = 0;
            for (int i = 0; i < n; i++) {
                if (!ok[i] || out.hud[i][2] == 0.0f) continue;
                const auto& sp = oam[i];
                int* q = prev[prevN++];
                q[0] = int(sp.TileOffset);
                q[1] = int(sp.PalOffset);
                q[2] = x0[i];
                q[3] = y0[i];
                q[4] = int(out.hud[i][2]);
            }
        }
    }
}

void match_hd_art(const MetalRenderer2D::sSpriteConfig::sOAM oam[128], int numSprites,
                  const u8* vram, u32 vramMask, const u16* pal, bool mosaic,
                  const ntr::HdArtSheet& sheet, int hdAt[128]) {
    std::memset(hdAt, 0, sizeof(int) * 128);
    if (!vram || !pal || !sheet.pieces || sheet.count <= 0) return;

    u32 pixels[64 * 64];
    for (int i = 0; i < numSprites; i++) {
        const auto& o = oam[i];
        const int w = int(o.Size[0]);
        const int h = int(o.Size[1]);
        if (w <= 0 || h <= 0 || w > 64 || h > 64) continue;
        if (o.Type > 2 || o.OBJMode == 2 || (o.Mosaic && mosaic)) continue;

        u32 any = 0;
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                u32 c = 0;
                if (o.Type == 0) {
                    const u32 b = vram[(o.TileOffset + (x >> 3) * 32 + (y >> 3) * o.TileStride +
                                        ((x & 7) >> 1) + ((y & 7) << 2)) & vramMask];
                    const u32 id = (x & 1) ? (b >> 4) : (b & 15);
                    c = id ? (pal[(o.PalOffset + id) & 255] | 0x10000u | (id << 17)) : 0;
                } else if (o.Type == 1) {
                    const u32 id = vram[(o.TileOffset + (x >> 3) * 64 + (y >> 3) * o.TileStride +
                                         (x & 7) + ((y & 7) << 3)) & vramMask];
                    c = id ? (pal[o.PalOffset * 256 + id] | 0x10000u | (id << 17)) : 0;
                } else {
                    const u32 at = o.TileOffset + u32(x) * 2 + u32(y) * o.TileStride;
                    c = vram[at & vramMask] | (u32(vram[(at + 1) & vramMask]) << 8);
                    c = (c & 0x8000u) ? ((c & 0x7FFFu) | 0x10000u) : 0;
                }
                pixels[y * w + x] = c;
                any |= c;
            }
        }
        if (!any) continue;

        const int pieceIdx = find_art_piece(sheet, pixels, w, h);
        if (pieceIdx >= 0) {
            const ntr::HdArtPiece& p = sheet.pieces[pieceIdx];
            hdAt[i] = -(p.x | (p.y << 16)) - 1;
        }
    }
}

}  // namespace melonDS::mtl_hud
