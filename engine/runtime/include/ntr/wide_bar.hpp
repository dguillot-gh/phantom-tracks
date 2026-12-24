// A bar of sprites as wide as the DS screen (Phantom Hourglass's Items and Menu bars), widened to the wide picture: cut
// once, its halves moved to the two edges and the opening filled with copies of the bar's own surface. After LinkFarore's
// PH-PC-Recomp (runtime/src/gpu2d.c, GPL-2.0-or-later). No melonDS here: the GPU renderer and the test both use it.
#pragma once
#include <algorithm>

namespace ntr {

struct BarPiece {
    int x0, y0, x1, y1;  // DS pixels
    int pal, tile;
    int dx = 0;  // out: where it goes, pixels right
};
struct BarCopy {
    int piece;  // which piece is drawn again
    int x;      // its left edge, DS pixels (as BarPiece::x0 + dx)
};

// The column nearest the middle no piece straddles; a seam inside one panel (the same palette on both sides) costs 1 a
// pair, a piece cut through 100.
inline int bar_cut(const BarPiece* p, int n) {
    int best = 128, best_cost = 1 << 30;
    for (int k = 0; k <= 64 && best_cost; k++)
        for (int sign = -1; sign <= 1; sign += 2) {
            const int c = 128 + sign * k;
            int cost = 0;
            for (int i = 0; i < n; i++) {
                if (p[i].x0 < c && p[i].x1 > c) {
                    cost += 100;
                    continue;
                }
                if (p[i].x1 < c - 1 || p[i].x1 > c) continue;
                for (int j = 0; j < n; j++)
                    if (j != i && p[j].x0 >= c && p[j].x0 <= c + 1 && p[j].pal == p[i].pal && p[j].y0 < p[i].y1 &&
                        p[i].y0 < p[j].y1)
                        cost++;
            }
            if (cost < best_cost) best_cost = cost, best = c;
            if (!k) break;
        }
    return best;
}

// A closed bar's tab (Menu at the left edge, Items at the right) as last seen: its pieces.
struct BarTab {
    BarPiece p[16];
    int n = 0;
    void see(const BarPiece* q, int count) {
        n = 0;
        for (int i = 0; i < count && n < 16; i++) p[n++] = q[i];
    }
};

// Whether the bar is still sliding in or out: it carries its tab with it (two of the tab's pieces, or its only one, moved
// by the same amount). It then goes as one piece to the side it comes from: cut in the middle of the slide, its things
// would jump to the other side for a step and back.
inline bool bar_sliding(const BarPiece* p, int n, const BarTab& tab) {
    if (tab.n <= 0) return false;
    const int need = std::min(2, tab.n);
    for (int i = 0; i < n; i++) {
        if (p[i].tile != tab.p[0].tile && (tab.n < 2 || p[i].tile != tab.p[1].tile)) continue;
        const BarPiece& t = p[i].tile == tab.p[0].tile ? tab.p[0] : tab.p[1];
        const int dx = p[i].x0 - t.x0;
        int same = 0;
        for (int k = 0; k < tab.n; k++)
            for (int j = 0; j < n; j++)
                if (p[j].tile == tab.p[k].tile && p[j].x0 - tab.p[k].x0 == dx && p[j].y0 == tab.p[k].y0) {
                    same++;
                    break;
                }
        if (same >= need) return true;
    }
    return false;
}

// Sets each piece's dx (`extra` DS pixels are added on each side) and lists the copies that fill the opening, at most
// `max`. Returns how many; `cut_out` is the column it was cut at.
inline int widen_bar(BarPiece* p, int n, int extra, BarCopy* out, int max, int* cut_out = nullptr) {
    constexpr int kWide = 1024;
    if (n <= 0 || n > 128 || extra <= 0 || 256 + 2 * extra > kWide) return 0;
    const int cut = bar_cut(p, n);
    if (cut_out) *cut_out = cut;
    int bx0 = 1 << 20, bx1 = -(1 << 20), by0 = 1 << 20, by1 = -(1 << 20);
    for (int i = 0; i < n; i++) {
        bx0 = std::min(bx0, p[i].x0), bx1 = std::max(bx1, p[i].x1);
        by0 = std::min(by0, p[i].y0), by1 = std::max(by1, p[i].y1);
    }
    // Two panels meet at the cut, each its own palette (the sea's Menu bar, green and blue): the left one's end goes
    // right with the other panel and the left one is widened, so each keeps its frame.
    int left_pal = -1;
    {
        int count[2][16] = {};
        for (int i = 0; i < n; i++)
            if (p[i].x1 <= cut) count[0][p[i].pal & 15]++;
            else if (p[i].x0 >= cut) count[1][p[i].pal & 15]++;
        const int l = int(std::max_element(count[0], count[0] + 16) - count[0]);
        const int r = int(std::max_element(count[1], count[1] + 16) - count[1]);
        if (l != r && count[0][l] >= 2 && count[1][r] >= 2 && !count[1][l]) left_pal = l;
    }
    for (int i = 0; i < n; i++) {
        p[i].dx = p[i].x0 + p[i].x1 < 2 * cut ? -extra : extra;
        if (left_pal >= 0 && (p[i].pal & 15) == left_pal && p[i].x1 >= cut - 2 && p[i].x1 <= cut) p[i].dx = extra;
    }
    int count = 0;
    static thread_local bool cover[kWide];
    const auto same = [&](int a, int b) {
        return p[a].tile == p[b].tile && p[a].y0 == p[b].y0 && p[a].y1 == p[b].y1 && p[a].x1 - p[a].x0 == p[b].x1 - p[b].x0;
    };
    // On each row the piece repeated most is the bar's surface there, when it spans a good part of the bar (not a few
    // bottles or digits): copies of it, at its own spacing, where the row is open.
    bool done[128] = {};
    for (int pass = 0; pass < 16; pass++) {
        int best = -1, times = 1;
        for (int i = 0; i < n; i++) {
            if (done[i] || (left_pal >= 0 && (p[i].pal & 15) != left_pal)) continue;
            int c = 0;
            for (int j = 0; j < n; j++) c += same(i, j);
            if (c > times) times = c, best = i;
        }
        if (best < 0) break;
        const int width = p[best].x1 - p[best].x0;
        int step = width, xs[128], nx = 0;
        for (int i = 0; i < n; i++)
            if (same(i, best)) done[i] = true, xs[nx++] = p[i].x0;
        if (times * width * 100 < 40 * (left_pal >= 0 ? cut - bx0 : bx1 - bx0)) continue;
        std::sort(xs, xs + nx);
        int gaps[128], ng = 0;
        for (int i = 1; i < nx; i++)
            if (xs[i] - xs[i - 1] >= 4) gaps[ng++] = xs[i] - xs[i - 1];
        std::sort(gaps, gaps + ng);
        if (ng) step = std::min(step, gaps[ng / 2]);
        std::fill(cover, cover + kWide, false);
        int lo = kWide, hi = 0;
        for (int i = 0; i < n; i++) {
            if (p[i].y1 <= p[best].y0 || p[i].y0 >= p[best].y1) continue;
            const int a = std::max(0, p[i].x0 + extra + p[i].dx), b = std::min(kWide, p[i].x1 + extra + p[i].dx);
            lo = std::min(lo, a), hi = std::max(hi, b);
            if (same(i, best))
                for (int x = a; x < b; x++) cover[x] = true;
        }
        // (a copy overlaps the one before as the game's own pieces do: its edge column is under its neighbour)
        const int over = std::max(0, width - step);
        for (int x = lo; x < hi && count < max; x++) {
            if (cover[x]) continue;
            out[count++] = {best, x - over - extra};
            for (int k = x; k < std::min(kWide, x + step); k++) cover[k] = true;
        }
    }
    // Still open in the middle row (a bar without such a piece): the slot left of the cut again and again, its surface
    // only (the palette that covers most of the bar, not its icons and digits).
    const int mid = (by0 + by1) / 2, open0 = cut, open1 = std::min(kWide, cut + 2 * extra);
    std::fill(cover, cover + kWide, false);
    const auto covers = [&](int i, int left) {
        if (p[i].y0 > mid || p[i].y1 <= mid) return;
        for (int x = std::max(0, left + extra); x < std::min(kWide, left + extra + p[i].x1 - p[i].x0); x++) cover[x] = true;
    };
    for (int i = 0; i < n; i++) covers(i, p[i].x0 + p[i].dx);
    for (int k = 0; k < count; k++) covers(out[k].piece, out[k].x);
    int bare = 0;
    for (int x = std::max(0, open0); x < open1; x++) bare += !cover[x];
    if (bare * 5 <= open1 - open0) return count;
    int area[16] = {};
    for (int i = 0; i < n; i++) area[p[i].pal & 15] += (p[i].x1 - p[i].x0) * (p[i].y1 - p[i].y0);
    const int surface = int(std::max_element(area, area + 16) - area);
    int slot = 999;
    for (int i = 0; i < n; i++)
        if ((p[i].pal & 15) == surface && p[i].x1 == cut) slot = std::min(slot, p[i].x1 - p[i].x0);
    if (slot < 4 || slot >= 999) return count;
    count = 0;
    for (int i = 0; i < n; i++) {
        if ((p[i].pal & 15) != surface || p[i].x0 < cut - slot || p[i].x1 > cut) continue;
        for (int k = 1; p[i].x0 + k * slot < open1 && count < max; k++) out[count++] = {i, p[i].x0 + k * slot - extra};
    }
    return count;
}

// Spirit Tracks' menu dock: a wooden frame from edge to edge of the DS screen with the Menu tab on its right end. Its
// middle stays, the end pieces go to the wide picture's edges with their own copies between (each under the one further
// out, which hides its outline), and the tab goes with the right end (after LinkFarore's ST-PC-Recomp, st_bar_sides,
// which paints the wood instead). Returns how many copies; `tab`: the tab's box before the move (x0 >= x1: none).
inline int widen_dock(BarPiece* p, int n, int extra, BarCopy* out, int max, BarPiece* tab = nullptr) {
    if (tab) *tab = {256, 192, 0, 0, 0, 0};
    if (n <= 0 || extra <= 0) return 0;
    int top = 192;  // the frame's top row: where it touches the screen's left edge
    for (int i = 0; i < n; i++)
        if (p[i].x0 <= 0) top = std::min(top, p[i].y0);
    int count = 0;
    for (int i = 0; i < n; i++) {
        if (p[i].y0 < top - 2) {
            p[i].dx = extra;
            if (tab)
                *tab = {std::min(tab->x0, p[i].x0), std::min(tab->y0, p[i].y0), std::max(tab->x1, p[i].x1),
                        std::min(top, std::max(tab->y1, p[i].y1)), 0, 0};
            continue;
        }
        const int side = p[i].x0 <= 0 ? -1 : p[i].x1 >= 256 ? 1 : 0;
        if (!side) continue;
        p[i].dx = side * extra;
        const int step = std::max(4, p[i].x1 - p[i].x0 - 8);  // (the outline and its rounded corner)
        for (int far = extra; far > 0 && count < max;) {
            far = std::max(0, far - step);
            out[count++] = {i, p[i].x0 + side * far};
        }
    }
    return count;
}

}  // namespace ntr
