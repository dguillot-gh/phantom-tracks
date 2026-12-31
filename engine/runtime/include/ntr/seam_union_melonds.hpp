// The union for melonDS (ntr/seam_union.h): included by melonDS's patched GPU.cpp only (engine/third_party/
// CMakeLists.txt), inside namespace melonDS, where GPU3D, Polygon and Vertex are known.
//
// Before each 3D render while the union is on: the top screen's list is kept (copied: its polygon RAM is filled again
// two lists later), and the touch screen's list gets the top list's polygons it lacks, mapped into its view
// (ffcc_union_merge), for this render only: the render list is put back after it, so savestates and the next frame see
// melonDS's own.
#pragma once

#include <algorithm>
#include <array>
#include <cstdlib>
#include <memory>

#include "ntr/seam_union.h"

extern "C" {
extern uint64_t ffcc_poly_key[4096];          // each polygon RAM entry's key (GPU3D.cpp, SubmitPolygon)
extern unsigned char ffcc_poly_clipped[4096];  // and whether the view cut it
}
extern int FfccWideExtra;  // (GPU3D.cpp: widescreen, the wider screen positions)

struct FfccUnionList {
    Polygon poly[2048];
    Vertex vert[2048 * 10];
    uint64_t key[2048];
    unsigned char clipped[2048];
    int n = 0;
    uint64_t frame = 0;
};

struct FfccUnion {
    FfccUnionList top;                  // the top screen's last list
    Polygon mapped[2048];               // its polygons the touch screen's list lacks, in that list's view
    Vertex mapped_vert[2048 * 10];
    FfccUPoly b[2048], t[2048];
    uint64_t kb[2048], kt[2048];        // (their keys without the polygon ID, ffcc_union_doubles)
    unsigned char top_only[2048];
    std::array<Polygon*, 2048> list{};  // the render list with them
    std::array<Polygon*, 2048> saved{};
    u32 saved_n = 0;
    bool swapped = false;
    bool last_probe = false;
    uint64_t frame = 0;
    double m[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    double good_m[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};  // the last good fit's
};

// A mapped polygon made ready for the renderers as GPU3D::SubmitPolygon makes one (screen positions, bounds, sort key,
// depth): false to leave it out (behind the camera, or well outside the view: not clipped again here).
inline bool ffcc_union_finish(const GPU3D& g, Polygon& p) {
    for (u32 i = 0; i < p.NumVertices; i++) {
        Vertex* v = p.Vertices[i];
        const s32 w = v->Position[3];
        if (w <= 0 || w > 0xFFFFFF) return false;
        const s32 lim = w + w / 16;  // (a sliver past the edge is pulled onto it)
        for (int c = 0; c < 2; c++) {
            if (v->Position[c] > lim || v->Position[c] < -lim) return false;
            v->Position[c] = std::clamp(v->Position[c], -w, w);
        }
        u32 posX = v->Position[0] + w, posY = -v->Position[1] + w, den = w;
        if (w > 0xFFFF) posX >>= 1, posY >>= 1, den >>= 1;
        den <<= 1;
        posX = ((posX * g.Viewport[4]) / den) + g.Viewport[0];
        posY = ((posY * g.Viewport[5]) / den) + g.Viewport[3];
        v->FinalPosition[0] = posX & (FfccWideExtra ? 0x7FF : 0x1FF);
        v->FinalPosition[1] = posY & 0xFF;
        posX = ((((s64)(v->Position[0] + w) * g.Viewport[4]) << 4) / (((s64)w) << 1)) + (g.Viewport[0] << 4);
        posY = ((((s64)(-v->Position[1] + w) * g.Viewport[5]) << 4) / (((s64)w) << 1)) + (g.Viewport[3] << 4);
        v->HiresPosition[0] = posX & (FfccWideExtra ? 0x7FFF : 0x1FFF);
        v->HiresPosition[1] = posY & 0xFFF;
    }
    u32 vtop = 0, vbot = 0, wsize = 0;
    s32 ytop = 192, ybot = 0, xtop = 256, xbot = 0;
    p.Degenerate = false;
    for (u32 i = 0; i < p.NumVertices; i++) {
        const Vertex* v = p.Vertices[i];
        if (v->FinalPosition[1] < ytop) xtop = v->FinalPosition[0], ytop = v->FinalPosition[1], vtop = i;
        if (v->FinalPosition[1] > ybot || (v->FinalPosition[1] == ybot && v->FinalPosition[0] > xbot))
            xbot = v->FinalPosition[0], ybot = v->FinalPosition[1], vbot = i;
        const u32 w = (u32)v->Position[3];
        while ((w >> wsize) && wsize < 32) wsize += 4;
    }
    p.VTop = vtop, p.VBottom = vbot, p.YTop = ytop, p.YBottom = ybot, p.XTop = xtop, p.XBottom = xbot;
    if (ybot > 192) p.Degenerate = true;
    p.SortKey = (ybot << 8) | ytop;
    if (p.Translucent) p.SortKey |= 0x10000;
    for (u32 i = 0; i < p.NumVertices; i++) {
        const Vertex* v = p.Vertices[i];
        s32 w, wshifted;
        if (wsize < 16) w = v->Position[3] << (16 - wsize), wshifted = w >> (16 - wsize);
        else w = v->Position[3] >> (wsize - 16), wshifted = w << (wsize - 16);
        s32 z;
        if (p.WBuffer) z = wshifted;
        else z = ((((s64)v->Position[2] * 0x4000) / v->Position[3]) + 0x3FFF) * 0x200;
        p.FinalZ[i] = std::clamp(z, 0, 0xFFFFFF);
        p.FinalW[i] = w;
    }
    return true;
}

// A picture on the screen rather than in the scene: one distance for all its corners, at the very front (z 0).
inline bool ffcc_union_flat(const Polygon& p) {
    for (u32 k = 0; k < p.NumVertices; k++)
        if (p.Vertices[k]->Position[2] != 0 || p.Vertices[k]->Position[3] != p.Vertices[0]->Position[3]) return false;
    return p.NumVertices >= 3;
}

inline FfccUPoly ffcc_union_poly(const Polygon& p, uint64_t key, unsigned char clipped) {
    FfccUPoly u{};
    u.key = key, u.clipped = clipped, u.nv = (int)std::min<u32>(p.NumVertices, 10);
    for (int k = 0; k < u.nv; k++) u.pos[k] = p.Vertices[k]->Position;
    return u;
}

// A polygon's key without its polygon ID (attribute bits 24 to 29); 0 when the view cut it.
inline uint64_t ffcc_union_key_no_id(const Polygon& p, unsigned char clipped) {
    if (clipped) return 0;
    uint64_t h = ffcc_union_key_begin(p.Attr & ~0x3F000000u, p.TexParam, p.TexPalette, (int)p.NumVertices);
    for (u32 k = 0; k < p.NumVertices; k++)
        h = ffcc_union_key_mix(h, (u32)(u16)p.Vertices[k]->TexCoords[0] | ((u32)(u16)p.Vertices[k]->TexCoords[1] << 16));
    return ffcc_union_key_end(h);
}

// Before the render starting now, for screen `screen` (0 top, 1 touch; -1: the union is off). When `probe_only` is
// non-zero, only the fit metrics (ffcc_union_good, etc.) are updated so UnionLatch can re-arm without altering the
// render list.
inline void ffcc_union_before(GPU3D& g, FfccUnion*& u, int screen, int probe_only = 0) {
    if (screen < 0) {
        if (u) u->top.n = 0;
        return;
    }
    if (!u) u = new FfccUnion();
    if (u->last_probe != (probe_only != 0)) {
        u->last_probe = (probe_only != 0);
        u->top.n = 0;
    }
    u->frame++;
    const int n = (int)std::min<u32>(g.RenderNumPolygons, 2048);
    const auto key_of = [&](const Polygon* p, uint64_t& key, unsigned char& clipped) {
        const ptrdiff_t at = p - &g.PolygonRAM[0];
        const bool known = at >= 0 && at < 4096;
        key = known ? ffcc_poly_key[at] : 0, clipped = known ? ffcc_poly_clipped[at] : 1;
    };
    if (screen == 0) {  // (kept; this render is skipped)
        FfccUnionList& t = u->top;
        for (int i = 0; i < n; i++) {
            const Polygon* p = g.RenderPolygonRAM[i];
            t.poly[i] = *p;
            for (u32 k = 0; k < p->NumVertices && k < 10; k++) {
                t.vert[i * 10 + k] = *p->Vertices[k];
                t.poly[i].Vertices[k] = &t.vert[i * 10 + k];
            }
            key_of(p, t.key[i], t.clipped[i]);
        }
        t.n = n, t.frame = u->frame;
        return;
    }
    if (u->top.n == 0 || u->frame - u->top.frame > 3 || n == 0) return;
    static const double same[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    const double(*use)[4] = same;
    const bool flat_only = ffcc_seam_union == 2 && !probe_only;
    if (flat_only) {  // (the title's logo alone: no fit, its place is on the screen, not in the scene)
        for (int i = 0; i < u->top.n; i++) u->top_only[i] = ffcc_union_flat(u->top.poly[i]) ? 1 : 0;
    } else {
    for (int i = 0; i < n; i++) {
        uint64_t key;
        unsigned char clipped;
        key_of(g.RenderPolygonRAM[i], key, clipped);
        u->b[i] = ffcc_union_poly(*g.RenderPolygonRAM[i], key, clipped);
    }
    for (int i = 0; i < u->top.n; i++) u->t[i] = ffcc_union_poly(u->top.poly[i], u->top.key[i], u->top.clipped[i]);
    ffcc_union_good = ffcc_union_merge_counted(u->b, n, u->t, u->top.n, u->m, u->top_only, &ffcc_union_matched,
                                               &ffcc_union_inliers);
    ffcc_union_model = ffcc_union_good ? 1 : 0;
    {  // (the seam's shift first: it holds off the plane a room's polygons may all lie in, ffcc_union_shift_fit; the
       // 4x4 when it does not fit, a camera the shift cannot say)
        int sm = 0, si = 0;
        double shift[4][4];
        if (ffcc_union_shift_fit(u->b, n, u->t, u->top.n, shift, &sm, &si)) {
            memcpy(u->m, shift, sizeof shift);
            ffcc_union_good = 1, ffcc_union_model = 2, ffcc_union_matched = sm, ffcc_union_inliers = si;
        }
    }
    if (ffcc_union_good)
        ffcc_union_reach(u->t, u->top.n, u->m, ffcc_seam_s / 4096.0, ffcc_seam_cy / 4096.0, &ffcc_union_ytop);
    if (probe_only) return;
    ffcc_union_added = 0;
    use = ffcc_union_pick(ffcc_union_good, ffcc_union_keep, ffcc_union_matched, ffcc_union_inliers,
                                            &ffcc_union_have_good, u->m, u->good_m);
    ffcc_union_bad = use ? 0 : ffcc_union_bad + 1;
    if (!use) return;
    if (ffcc_seam_union == 3) ffcc_union_copies(u->b, n, u->t, u->top.n, use, u->top_only);
    if (ffcc_seam_union == 4) {
        for (int i = 0; i < n; i++) u->kb[i] = ffcc_union_key_no_id(*g.RenderPolygonRAM[i], u->b[i].clipped);
        for (int i = 0; i < u->top.n; i++) u->kt[i] = ffcc_union_key_no_id(u->top.poly[i], u->t[i].clipped);
        ffcc_union_doubles(u->b, n, u->kb, u->t, u->top.n, u->kt, use, u->top_only);
    }
    }
    int nm = 0;
    for (int i = 0; i < u->top.n && n + nm < 2048; i++) {
        if (!u->top_only[i]) continue;
        Polygon& q = u->mapped[nm];
        q = u->top.poly[i];
        for (u32 k = 0; k < q.NumVertices && k < 10; k++) {
            Vertex& v = u->mapped_vert[nm * 10 + k];
            v = *u->top.poly[i].Vertices[k];
            ffcc_union_map(use, u->top.poly[i].Vertices[k]->Position, v.Position);
            q.Vertices[k] = &v;
        }
        if (ffcc_union_finish(g, q)) nm++;
    }
    ffcc_union_added = nm;
    if (nm == 0) return;
    for (int i = 0; i < n; i++) u->list[i] = g.RenderPolygonRAM[i];
    for (int i = 0; i < nm; i++) u->list[n + i] = &u->mapped[i];
    // (melonDS's order: opaque first, by their bounds; the translucent after, by their bounds too unless the game
    // sorts them itself, SwapBuffers bit 0: then in the order drawn)
    const bool manual = g.FlushAttributes & 0x1;
    std::stable_sort(u->list.begin(), u->list.begin() + n + nm, [manual](const Polygon* a, const Polygon* b) {
        const u32 ka = a->Translucent && manual ? 0x10000u : a->SortKey;
        const u32 kb = b->Translucent && manual ? 0x10000u : b->SortKey;
        return ka < kb;
    });
    u->saved = g.RenderPolygonRAM, u->saved_n = g.RenderNumPolygons;
    g.RenderPolygonRAM = u->list, g.RenderNumPolygons = (u32)(n + nm);
    u->swapped = true;
}

// After the render: melonDS's own render list back.
inline void ffcc_union_after(GPU3D& g, FfccUnion* u) {
    if (!u || !u->swapped) return;
    g.RenderPolygonRAM = u->saved, g.RenderNumPolygons = u->saved_n;
    u->swapped = false;
}
