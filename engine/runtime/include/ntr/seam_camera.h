// The seam camera: a scene the DS splits over both screens (boss fights, some cutscenes: the game draws the top
// screen's view one frame and the touch screen's the next) shown in the Single layout as ONE 3D picture.
//
// One screen's view (screen `k`: 0 top, 1 touch) is widened by `s` and moved by `cy` screen heights towards the other
// screen, so that it takes in both: in clip space x' = x / s and y' = (y - c * w) / s, with c = +cy when the touch
// screen's view is used (moved up) and -cy for the top screen's (moved down). The geometry engine's clip matrix is
// rewritten so (melonDS GPU3D.cpp, engine/third_party/CMakeLists.txt), and the game's box and position tests see the
// same matrix, so its own culling follows the wider view. Only that screen's list is drawn: the other screen's 3D
// renders are skipped (melonDS GPU.cpp), so engine A's 3D always holds this view.
//
// The design is LinkFarore's (PH-PC-Recomp runtime/src/gpu3d.c `update_clip`, `g_3d_skip_parity`; single.c, the
// SEAM CAMERA block; GPL-2.0-or-later); this is a re-implementation for melonDS. His "union" (Phantom Hourglass: what
// only the top screen's list has, added through a fitted 4x4 map) is ntr/seam_union.h: there each list's view is moved
// its own screen's way (ffcc_seam_build_half), the touch screen's list is drawn, and the top screen's is kept.
//
// Plain C (melonDS's patched sources include it; so do the frontends and tests/test_seam_camera.cpp).
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// The view the game thread asks for (set between frames; read by the geometry engine): `k` -1 off, else the screen
// whose list is drawn; `s` and `cy` in 20.12 fixed point. melonDS keeps them (GPU3D.cpp).
extern int ffcc_seam_k;
extern int32_t ffcc_seam_s, ffcc_seam_cy;
// 1: the game reads its clip matrix back without the seam camera's change (the one camera, in any layout).
extern int ffcc_seam_raw_read;
// With the union (ntr/seam_union.h): the screen (0 top, 1 touch) whose list the geometry engine is filling, -1 not
// known. Each list's view is then moved its own screen's way (the top's down, the touch screen's up): GPU.cpp sets it
// when a render starts (the other screen's list is next), GPU3D.cpp turns it round at each buffer swap.
extern int ffcc_seam_build_half;

// The screen a list's view is moved for: the list being filled with the union, else the one the seam camera draws.
static inline int ffcc_seam_half(int k, int union_on, int build_half) {
    return union_on && build_half >= 0 ? build_half : k;
}

// The clip matrix (melonDS's layout: m[row * 4 + column], column 0 x, 1 y, 3 w; 20.12) moved to the seam camera's view.
static inline void ffcc_seam_clip(int32_t* m, int32_t s, int32_t cy, int k) {
    if (s < 0x400) s = 0x400;  // (at least a quarter: never a division by zero)
    const int64_t c = k ? (int64_t)cy : -(int64_t)cy;
    for (int r = 0; r < 4; r++) {
        int32_t* row = m + r * 4;
        row[0] = (int32_t)(((int64_t)row[0] * 4096) / s);
        row[1] = (int32_t)(((int64_t)row[1] * 4096 - c * (int64_t)row[3]) / s);
    }
}

// Widescreen: the seam camera's picture fills the wide texture (256 + 2 * `extra` pixels; the viewport is made to
// cover it, melonDS GPU3D.cpp FFCC_WIDE_VIEW). When the game did not widen its projection for the scene (a boss
// fight's camera may not be the one the widescreen hook widens), x is narrowed so the 256 DS pixels stay 256 and the
// extra columns show more of the scene at the sides, as LinkFarore's widescreen 3D does (gpu3d.c g_clip_xw): nothing
// is stretched. (Called after ffcc_seam_clip; the game's culling follows, as for the seam camera's own change.)
static inline void ffcc_seam_narrow_x(int32_t* m, int extra) {
    if (extra <= 0) return;
    for (int r = 0; r < 4; r++) m[r * 4] = (int32_t)(((int64_t)m[r * 4] * 256) / (256 + 2 * extra));
}

// Which 3D renders are made. The render starting now (VCount 215) is shown in the next frame, on the screen engine A
// is on then (POWCNT1 bit 15, `swap` 1: the top). The game sets that during VBlank, and with the recompiled ARM9 it may
// do so before or after the render starts; so each render's guess is checked against the screen engine A showed it on,
// and after 3 wrong guesses in a row the guess is turned round.
typedef struct {
    int flip;    // the guess is the other screen
    int last;    // the screen the last render was guessed for (-1: none)
    int misses;  // wrong guesses in a row
} FfccSeamSkip;

// The screen the render starting now is for (0 top, 1 touch). `swap_now`: POWCNT1's swap bit now; `swap_drawn`: the
// one the frame just shown was drawn with.
static inline int ffcc_seam_screen(FfccSeamSkip* st, int swap_now, int swap_drawn) {
    if (st->last >= 0) {
        const int drawn = swap_drawn ? 0 : 1;
        st->misses = drawn != st->last ? st->misses + 1 : 0;
        if (st->misses >= 3) st->flip ^= 1, st->misses = 0;
    }
    const int screen = (swap_now ? 0 : 1) ^ st->flip;
    st->last = screen;
    return screen;
}
static inline void ffcc_seam_reset(FfccSeamSkip* st) { st->last = -1, st->misses = 0; }

// 1: make this render (the seam camera on, `k` >= 0: only screen k's).
static inline int ffcc_seam_render(FfccSeamSkip* st, int k, int swap_now, int swap_drawn) {
    if (k < 0) {
        ffcc_seam_reset(st);
        return 1;
    }
    return ffcc_seam_screen(st, swap_now, swap_drawn) == k;
}

#ifdef __cplusplus
}
#endif
