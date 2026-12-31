// The union: the seam camera's picture of a two-screen scene (ntr/seam_camera.h) with what only the
// top screen's list has added, so that a boss the game draws on the top screen only is in the one picture.
//
// The game leaves out of each screen's 3D list what that screen does not show. The seam camera draws the touch screen's
// list (Link and the floor), its view widened over both screens; the top screen's list is built with its own view moved
// the other way (down), so both lists are the same camera in principle. The top screen's polygons then map into the
// touch screen's view by one linear map of clip space (4x4, homogeneous), fitted each time on the polygons both lists
// have (the same polygon by its attributes, texture and texture coordinates, not where the view puts it); the
// polygons only the top list has are mapped and added. When most shared polygons do not land where the touch screen's
// list has them, the two halves are two different shots, not one camera: nothing is added, and the frontend goes back
// to the two halves (ffcc_union_bad).
//
// Spirit Tracks gives its models other polygon IDs on each screen, so a plain merge shows what moves twice (LinkFarore's
// notes: separate copies of a model per screen); there ffcc_union_doubles takes those out (ffcc_seam_union 4).
//
// The design is LinkFarore's (PH-PC-Recomp runtime/src/gpu3d.c: `union_add_top`, `map_vtx`, `solve4`, `g_union_good`;
// single.c's fallback; GPL-2.0-or-later); this is a re-implementation for melonDS (engine/third_party/CMakeLists.txt:
// GPU3D.cpp keeps each polygon's key, GPU.cpp merges before the render).
//
// Plain C (melonDS's patched sources include it; so does tests/test_seam_camera.cpp).
#pragma once

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

// 1 while the frontend asks for the union (with the seam camera on: ffcc_seam_k 1). melonDS keeps it (GPU3D.cpp).
// (2: of the top screen's list only what is flat on the screen, Phantom Hourglass's title logo; its halves are one camera
// at two tilts, which no map joins.)
// (3: copies of one model told apart by where they are, ffcc_union_copies: Phantom Hourglass's Shooting Range, whose
// targets all look the same.)
// (4: what both lists have under another polygon ID is not added again, ffcc_union_doubles: Spirit Tracks, which numbers
// its models anew for each screen.)
extern int ffcc_seam_union;
// The last fit: -1 none yet, 1 the halves are one camera, 0 they are not. ffcc_union_bad: fits in a row that were not
// (the frontend leaves the one camera after a few; it sets it back to 0).
extern int ffcc_union_good, ffcc_union_bad;
// The last fit's polygons both lists had, and of them those where the fit put them; which map it found (1 the 4x4, 2 the
// seam's shift, 0 none); the polygons added (the frontend's log).
extern int ffcc_union_matched, ffcc_union_inliers, ffcc_union_model, ffcc_union_added;
// ffcc_union_keep (the frontend: a boss fight in play, where both lists are one camera): a fit that is not good (too few
// polygons both lists have, the boss moving) keeps the last good one's map, which stays the same while the camera moves
// (both lists are the one camera's, each moved by a fixed amount), and does not count as bad — unless plenty of shared
// polygons actively contradict one camera (ffcc_union_contradicts). ffcc_union_have_good: a good fit was made (the
// frontend sets it back to 0 when the course changes or the latch falls back). ffcc_union_probe: 1 while the latch fell
// back to the halves and probes whether the halves are one camera again (GPU.cpp runs the fit without merging).
extern int ffcc_union_keep, ffcc_union_have_good, ffcc_union_probe;

// How high the top screen's picture reaches in the touch screen's own view after the last good fit (1 the touch screen's
// top edge, 3 one whole screen more), a few stray far vertices aside: the frontend fits the view to it (SeamFit).
extern float ffcc_union_ytop;

// A polygon's key: the polygon itself (attributes, texture, palette, vertex count, each vertex's texture coordinates),
// the same in both screens' lists, whatever view each was drawn with.
static inline uint64_t ffcc_union_key_mix(uint64_t h, uint32_t v) {
    return (h ^ (uint64_t)v) * 1099511628211ull;
}
static inline uint64_t ffcc_union_key_begin(uint32_t attr, uint32_t tex, uint32_t pltt, int n) {
    uint64_t h = 1469598103934665603ull;
    h = ffcc_union_key_mix(h, attr);
    h = ffcc_union_key_mix(h, tex);
    h = ffcc_union_key_mix(h, pltt);
    return ffcc_union_key_mix(h, (uint32_t)n);
}
// (the finished key is never 0: 0 is an empty slot below)
static inline uint64_t ffcc_union_key_end(uint64_t h) { return h | 1; }

// A polygon as the union sees it.
typedef struct {
    uint64_t key;
    int clipped;              // cut by the view (its vertices are not the polygon's own): not for fitting
    int nv;                   // 3..10
    const int32_t* pos[10];   // each vertex's clip position: x, y, z, w (20.12)
} FfccUPoly;

// A clip position mapped by `m` (row vector times m). w kept positive.
static inline void ffcc_union_map(const double m[4][4], const int32_t in[4], int32_t out[4]) {
    double r[4];
    for (int j = 0; j < 4; j++)
        r[j] = (double)in[0] * m[0][j] + (double)in[1] * m[1][j] + (double)in[2] * m[2][j] + (double)in[3] * m[3][j];
    for (int j = 0; j < 4; j++) {
        const double v = r[j] > 2147483647.0 ? 2147483647.0 : r[j] < -2147483647.0 ? -2147483647.0 : r[j];
        out[j] = (int32_t)llround(v);
    }
    if (out[3] <= 0) out[3] = 1;
}

// Where a clip position is on a 256 x 192 screen (for the fit's error, in DS pixels).
static inline void ffcc_union_screen(const int32_t p[4], double* x, double* y) {
    const double w = p[3] > 0 ? (double)p[3] : 1.0;
    *x = ((double)p[0] / w + 1.0) * 128.0;
    *y = (1.0 - (double)p[1] / w) * 96.0;
}

// A X = Y for 4x4 X (Gauss-Jordan with partial pivoting). 0 when A is singular.
static inline int ffcc_union_solve4(double A[4][4], double Y[4][4], double X[4][4]) {
    double M[4][8];
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) M[i][j] = A[i][j], M[i][4 + j] = Y[i][j];
    double scale = 0;
    for (int i = 0; i < 4; i++) scale = fmax(scale, fabs(A[i][i]));
    if (scale <= 0) return 0;
    for (int c = 0; c < 4; c++) {
        int pr = c;
        for (int r = c + 1; r < 4; r++)
            if (fabs(M[r][c]) > fabs(M[pr][c])) pr = r;
        if (fabs(M[pr][c]) < scale * 1e-12) return 0;
        if (pr != c)
            for (int j = 0; j < 8; j++) {
                const double t = M[c][j];
                M[c][j] = M[pr][j], M[pr][j] = t;
            }
        for (int r = 0; r < 4; r++)
            if (r != c) {
                const double f = M[r][c] / M[c][c];
                for (int j = 0; j < 8; j++) M[r][j] -= f * M[c][j];
            }
    }
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) X[i][j] = M[i][4 + j] / M[i][i];
    return 1;
}

enum { FFCC_UNION_SLOTS = 8192 };  // the key table (the touch screen's list: at most half of it)
enum { FFCC_UNION_PAIRS = 2048 };  // polygons to fit on

static inline int ffcc_union_cmp_double(const void* a, const void* b) {
    const double x = *(const double*)a, y = *(const double*)b;
    return x < y ? -1 : x > y ? 1 : 0;
}

// Fits `m` (top clip position x m = touch clip position) on the polygons both lists have (by key; a key the touch
// list has more than once is not used). The lists are a frame apart, and share what moved between them (the boss, Link)
// or hangs on each screen's own camera (pieces of sky): a fit over all of them is pulled off, and most polygons then
// disagree with it. So, as LinkFarore's (union_add_top): fit, keep what lands within the median error (1.5 pixels at
// least), fit again, five times. Keeps the last `m` when there are too few. Marks in `top_only` (nt entries) the top
// list's polygons the touch list does not have. Returns 1 when the halves are one camera: at least 8 shared polygons
// where the fit puts them, and half of all.
static inline int ffcc_union_merge_counted(const FfccUPoly* B, int nb, const FfccUPoly* T, int nt, double m[4][4],
                                           unsigned char* top_only, int* matched_out, int* inliers_out) {
    static uint64_t keys[FFCC_UNION_SLOTS];
    static int idx[FFCC_UNION_SLOTS];
    const unsigned mask = FFCC_UNION_SLOTS - 1;
    memset(keys, 0, sizeof keys);
    if (nb > FFCC_UNION_SLOTS / 2) nb = FFCC_UNION_SLOTS / 2;
    for (int i = 0; i < nb; i++) {
        unsigned j = (unsigned)B[i].key & mask;
        while (keys[j] && keys[j] != B[i].key) j = (j + 1) & mask;
        if (!keys[j]) keys[j] = B[i].key, idx[j] = i;
        else idx[j] = -1;  // (more than one)
    }
    // The polygons to fit on: in both lists, once in the touch list, whole in both.
    static int ti[FFCC_UNION_PAIRS], bi[FFCC_UNION_PAIRS];
    static unsigned char use[FFCC_UNION_PAIRS];
    static double err[FFCC_UNION_PAIRS], sorted[FFCC_UNION_PAIRS];
    int matched = 0, inliers = 0;
    for (int i = 0; i < nt && matched < FFCC_UNION_PAIRS; i++) {
        if (T[i].clipped) continue;
        unsigned j = (unsigned)T[i].key & mask;
        while (keys[j] && keys[j] != T[i].key) j = (j + 1) & mask;
        if (!keys[j] || idx[j] < 0) continue;
        const FfccUPoly* b = &B[idx[j]];
        if (b->clipped || b->nv != T[i].nv) continue;
        ti[matched] = i, bi[matched] = idx[j], use[matched] = 1, matched++;
    }
    for (int pass = 0; pass < 5 && matched >= 8; pass++) {
        double A[4][4] = {{0}}, Y[4][4] = {{0}}, X[4][4];
        int rows = 0;
        for (int i = 0; i < matched; i++) {
            if (!use[i]) continue;
            const FfccUPoly *t = &T[ti[i]], *b = &B[bi[i]];
            for (int k = 0; k < t->nv; k++, rows++)
                for (int r = 0; r < 4; r++)
                    for (int q = 0; q < 4; q++)
                        A[r][q] += (double)t->pos[k][r] * t->pos[k][q], Y[r][q] += (double)t->pos[k][r] * b->pos[k][q];
        }
        if (rows < 24 || !ffcc_union_solve4(A, Y, X)) break;
        memcpy(m, X, sizeof X);
        for (int i = 0; i < matched; i++) {
            const FfccUPoly *t = &T[ti[i]], *b = &B[bi[i]];
            double e = 0;
            for (int k = 0; k < t->nv; k++) {
                int32_t q[4];
                double tx, ty, bx, by;
                ffcc_union_map((const double(*)[4])m, t->pos[k], q);
                ffcc_union_screen(q, &tx, &ty);
                ffcc_union_screen(b->pos[k], &bx, &by);
                e = fmax(e, fabs(tx - bx) + fabs(ty - by));
            }
            err[i] = sorted[i] = e;
        }
        qsort(sorted, (size_t)matched, sizeof sorted[0], ffcc_union_cmp_double);
        const double lim = fmax(1.5, sorted[matched / 2]);
        inliers = 0;
        for (int i = 0; i < matched; i++) use[i] = err[i] <= lim, inliers += err[i] <= 1.5;
    }
    for (int i = 0; i < nt; i++) {
        unsigned j = (unsigned)T[i].key & mask;
        while (keys[j] && keys[j] != T[i].key) j = (j + 1) & mask;
        top_only[i] = keys[j] ? 0 : 1;
    }
    if (matched_out) *matched_out = matched;
    if (inliers_out) *inliers_out = inliers;
    return inliers >= 8 && inliers * 10 >= matched * 5;
}

// Copies of one model (the Shooting Range's targets): the same key, so the merge above takes the top list's one for the
// touch list's one when they are two different ones, and leaves it out. Here a top polygon counts as the touch list's only
// where `m` puts it on one of the same key (its middle at most FFCC_UNION_COPY pixels away: the lists are a frame apart),
// each of those taken once; the others are marked in `top_only` too. What the view cut has no middle of its own to compare
// and stays as it was, and so does a picture always turned to the camera (the fairy's: all corners at one distance), which
// the two halves draw in two places: it would be there twice. Not for a boss, which may move further than that in a frame and would be drawn twice.
#define FFCC_UNION_COPY 8.0
static inline void ffcc_union_middle(const int32_t* const* pos, int nv, const double (*m)[4], double* x, double* y) {
    *x = *y = 0;
    for (int k = 0; k < nv; k++) {
        int32_t q[4];
        double px, py;
        if (m) ffcc_union_map(m, pos[k], q);
        else memcpy(q, pos[k], sizeof q);
        ffcc_union_screen(q, &px, &py);
        *x += px / nv, *y += py / nv;
    }
}
static inline int ffcc_union_facing(const FfccUPoly* p) {
    for (int k = 1; k < p->nv; k++)
        if (p->pos[k][3] != p->pos[0][3]) return 0;
    return 1;
}
static inline void ffcc_union_copies(const FfccUPoly* B, int nb, const FfccUPoly* T, int nt, const double m[4][4],
                                     unsigned char* top_only) {
    static int head[FFCC_UNION_SLOTS], next[FFCC_UNION_SLOTS / 2];
    static unsigned char taken[FFCC_UNION_SLOTS / 2];
    const unsigned mask = FFCC_UNION_SLOTS - 1;
    if (nb > FFCC_UNION_SLOTS / 2) nb = FFCC_UNION_SLOTS / 2;
    for (int i = 0; i < FFCC_UNION_SLOTS; i++) head[i] = -1;
    for (int i = nb - 1; i >= 0; i--) {
        const unsigned j = (unsigned)B[i].key & mask;
        next[i] = head[j], head[j] = i, taken[i] = 0;
    }
    for (int i = 0; i < nt; i++) {
        if (top_only[i] || T[i].clipped || T[i].nv <= 0 || ffcc_union_facing(&T[i])) continue;
        double x, y, best = FFCC_UNION_COPY;
        int at = -1, cut = 0;
        ffcc_union_middle(T[i].pos, T[i].nv, m, &x, &y);
        for (int j = head[(unsigned)T[i].key & mask]; j >= 0 && !cut; j = next[j]) {
            if (B[j].key != T[i].key) continue;
            if (B[j].clipped || B[j].nv != T[i].nv) cut = 1;
            if (cut || taken[j]) continue;
            double bx, by;
            ffcc_union_middle(B[j].pos, B[j].nv, NULL, &bx, &by);
            const double d = fmax(fabs(bx - x), fabs(by - y));
            if (d <= best) best = d, at = j;
        }
        if (cut) continue;
        if (at >= 0) taken[at] = 1;
        else top_only[i] = 1;
    }
}

// Spirit Tracks gives each model a polygon ID as it draws it, counted anew for each screen: the same model has another
// ID, so another key, in each list, and the merge above adds it a second time. One that stands still is drawn on itself;
// one that moves fast (Phytops's spit) is a little off, the lists being a frame apart, and is seen twice. Here the keys
// are without the ID (`kb`, `kt`; 0: cut by the view, not compared): a top polygon marked in `top_only` that `m` puts on
// one of the touch list's of the same key (its middle at most FFCC_UNION_DOUBLE pixels away), each of those taken once,
// is that one, and its mark is taken off. The nearest first (within 1 pixel, then 2, 4...), so that of a body's pieces that
// look alike none takes its neighbour's place. All others stay as they were.
#define FFCC_UNION_DOUBLE 16.0
static inline void ffcc_union_doubles(const FfccUPoly* B, int nb, const uint64_t* kb, const FfccUPoly* T, int nt,
                                      const uint64_t* kt, const double m[4][4], unsigned char* top_only) {
    static int head[FFCC_UNION_SLOTS], next[FFCC_UNION_SLOTS / 2];
    static double mx[FFCC_UNION_SLOTS / 2], my[FFCC_UNION_SLOTS / 2];
    const unsigned mask = FFCC_UNION_SLOTS - 1;
    if (nb > FFCC_UNION_SLOTS / 2) nb = FFCC_UNION_SLOTS / 2;
    for (int i = 0; i < FFCC_UNION_SLOTS; i++) head[i] = -1;
    for (int i = nb - 1; i >= 0; i--) {
        if (!kb[i] || B[i].nv <= 0) continue;
        const unsigned j = (unsigned)kb[i] & mask;
        next[i] = head[j], head[j] = i;
        ffcc_union_middle(B[i].pos, B[i].nv, NULL, &mx[i], &my[i]);
    }
    for (double within = 1.0; within <= FFCC_UNION_DOUBLE; within *= 2.0)
    for (int i = 0; i < nt; i++) {
        if (!top_only[i] || !kt[i] || T[i].nv <= 0 || head[(unsigned)kt[i] & mask] < 0) continue;
        double x, y, best = within;
        int* at = NULL;
        ffcc_union_middle(T[i].pos, T[i].nv, m, &x, &y);
        for (int* j = &head[(unsigned)kt[i] & mask]; *j >= 0; j = &next[*j]) {
            if (kb[*j] != kt[i] || B[*j].nv != T[i].nv) continue;
            const double d = fmax(fabs(mx[*j] - x), fabs(my[*j] - y));
            if (d <= best) best = d, at = j;
        }
        if (at) *at = next[*at], top_only[i] = 0;  // (taken: out of its row)
    }
}

// The top screen's reach (ffcc_union_ytop; LinkFarore's gpu3d.c, union_add_top): the vertices the top screen itself
// showed, mapped by `m` into the touch screen's view; both lists are in the seam camera's view, widened `s` times and
// moved `cy` screen heights. Its nearly highest one, in `*reach`; false, and nothing changed, with too few or when it is
// out of any screen's reach.
static inline int ffcc_union_reach(const FfccUPoly* T, int nt, const double m[4][4], double s, double cy, float* reach) {
    static double ys[4096];
    int n = 0;
    for (int i = 0; i < nt && n < 4096; i++)
        for (int k = 0; k < T[i].nv && n < 4096; k++) {
            const int32_t* p = T[i].pos[k];
            int32_t q[4];
            if (p[3] <= 0) continue;
            const double x = (double)p[0] / p[3] * s, y = (double)p[1] / p[3] * s - cy;  // (the top screen's own)
            if (x < -1 || x > 1 || y < -1 || y > 1) continue;
            ffcc_union_map(m, p, q);
            ys[n++] = (double)q[1] / q[3] * s + cy;
        }
    if (n < 16) return 0;
    qsort(ys, (size_t)n, sizeof ys[0], ffcc_union_cmp_double);
    const double top = ys[n * 995 / 1000 < n ? n * 995 / 1000 : n - 1];
    if (!(top > -1 && top < 5)) return 0;  // (nowhere a screen is: the frame of a cut, its halves from two shots)
    *reach = (float)top;
    return 1;
}

// The halves as one camera with only the seam between them: the same x, z and w, y moved by b w (the two screens'
// views are one camera's, each moved its own fixed amount: ntr/seam_camera.h). b is the median, over the vertices of
// the polygons both lists have (by key; a key the touch list has more than once is not used), of how far y moved; a
// polygon counts where it lands within 1.5 DS pixels. The 4x4 fit (ffcc_union_merge) has no hold on what is off the
// plane its polygons lie in (a room's floor and water: a boss above them, only on the top screen, was mapped out of
// sight); this one has none to lose, and is tried first (seam_union_melonds.hpp). Returns 1, and `m` the shift, when at least 8 polygons both lists have, 60% of them
// in place.
static inline int ffcc_union_shift_fit(const FfccUPoly* B, int nb, const FfccUPoly* T, int nt, double m[4][4],
                                       int* matched_out, int* inliers_out) {
    static uint64_t keys[FFCC_UNION_SLOTS];
    static int idx[FFCC_UNION_SLOTS];
    static double d[4096];
    const unsigned mask = FFCC_UNION_SLOTS - 1;
    memset(keys, 0, sizeof keys);
    if (nb > FFCC_UNION_SLOTS / 2) nb = FFCC_UNION_SLOTS / 2;
    for (int i = 0; i < nb; i++) {
        unsigned j = (unsigned)B[i].key & mask;
        while (keys[j] && keys[j] != B[i].key) j = (j + 1) & mask;
        if (!keys[j]) keys[j] = B[i].key, idx[j] = i;
        else idx[j] = -1;
    }
    int nd = 0;
    for (int pass = 0; pass < 2; pass++) {
        int matched = 0, inliers = 0;
        double b = 0;
        if (pass == 1) {
            if (nd == 0) break;
            qsort(d, (size_t)nd, sizeof d[0], ffcc_union_cmp_double);
            b = d[nd / 2];
        }
        for (int i = 0; i < nt; i++) {
            if (T[i].clipped) continue;
            unsigned j = (unsigned)T[i].key & mask;
            while (keys[j] && keys[j] != T[i].key) j = (j + 1) & mask;
            if (!keys[j] || idx[j] < 0) continue;
            const FfccUPoly* p = &B[idx[j]];
            if (p->clipped || p->nv != T[i].nv) continue;
            matched++;
            double e = 0;
            for (int k = 0; k < T[i].nv; k++) {
                const int32_t* t = T[i].pos[k];
                const int32_t* q = p->pos[k];
                const double wt = t[3] > 0 ? (double)t[3] : 1.0, wq = q[3] > 0 ? (double)q[3] : 1.0;
                if (pass == 0) {
                    if (nd < 4096) d[nd++] = (double)q[1] / wq - (double)t[1] / wt;
                } else {
                    e = fmax(e, fabs((double)q[0] / wq - (double)t[0] / wt) * 128.0 +
                                    fabs((double)q[1] / wq - ((double)t[1] / wt + b)) * 96.0);
                }
            }
            if (pass == 1 && e <= 1.5) inliers++;
        }
        if (pass == 1) {
            if (matched_out) *matched_out = matched;
            if (inliers_out) *inliers_out = inliers;
            if (!(matched >= 8 && inliers * 10 >= matched * 6)) return 0;
            for (int r = 0; r < 4; r++)
                for (int c = 0; c < 4; c++) m[r][c] = r == c ? 1.0 : 0.0;
            m[3][1] = b;  // (y' = y + b w)
            return 1;
        }
    }
    return 0;
}
static inline int ffcc_union_merge(const FfccUPoly* B, int nb, const FfccUPoly* T, int nt, double m[4][4],
                                   unsigned char* top_only) {
    return ffcc_union_merge_counted(B, nb, T, nt, m, top_only, NULL, NULL);
}

// A fit that failed with plenty of shared polygons and near-zero inliers (< 4%, e.g. two different cameras in Gleeok
// Phase 2: matched ~672, inliers 0-1) contradicts one camera, unlike a weak/low-data fit or fast camera motion.
static inline int ffcc_union_contradicts(int matched, int inliers) {
    return matched >= 50 && inliers * 25 < matched;
}

// Which map the merge uses after a fit (`good`: the fit's verdict): the fit's own when good (it becomes the last good
// one); the last good one when the fit is not good, `keep`, one was made, and the fit did not contradict one camera;
// else none (0: nothing is added, and the fit counts as bad).
static inline const double (*ffcc_union_pick(int good, int keep, int matched, int inliers, int* have_good,
                                             double fit[4][4], double last_good[4][4]))[4] {
    if (good) {
        memcpy(last_good, fit, sizeof(double) * 16);
        *have_good = 1;
        return (const double(*)[4])fit;
    }
    if (keep && *have_good && !ffcc_union_contradicts(matched, inliers)) return (const double(*)[4])last_good;
    return 0;
}

#ifdef __cplusplus
}
#endif
