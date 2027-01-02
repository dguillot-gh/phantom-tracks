// Fast travel: the tab's rows, cursor and taps (fast_travel.hpp).
#include "fast_travel.hpp"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace ntr::travel {

View view(const IFastTravelAdapter& game) {
    View v;
    v.places = game.GetDestinations();
    v.can = game.CanFastTravelNow();
    v.why = game.WhyNot();
    v.locked_hint = game.LockedHint();
    return v;
}

namespace {
// A list of one region: one box in the middle, its rows in one column, or in two when they do not fit in one.
constexpr int kColumnRows = 12, kColumnW = 288;
bool one_box(const View& v) {
    for (const auto& p : v.places)
        if (std::strcmp(p.region, v.places[0].region)) return false;
    return !v.places.empty();
}
int columns(const View& v) { return int(v.places.size()) > kColumnRows ? 2 : 1; }
int rows_in_column(const View& v) { return (int(v.places.size()) + columns(v) - 1) / columns(v); }

// The place's panel, and how many of its region come before it.
bool find(const View& v, int row, int& panel, int& line) {
    if (row < 0 || row >= int(v.places.size())) return false;
    panel = 0, line = 0;
    if (one_box(v)) return line = row, row < 2 * kColumnRows;
    for (int i = 1; i <= row; i++) {
        const bool same = !std::strcmp(v.places[size_t(i)].region, v.places[size_t(i - 1)].region);
        if (same) line++;
        else panel++, line = 0;
    }
    return panel < kPanels && line < kRowsInPanel;
}
}  // namespace

Box panel_box(const View& v, int panel) {
    if (one_box(v)) {
        if (panel) return {};
        const int w = 8 + columns(v) * kColumnW, h = 33 + 18 * std::min(rows_in_column(v), kColumnRows);
        return {320 - w / 2, (338 - h) / 2, w, h};
    }
    return {panel % 2 ? 324 : 28, panel / 2 ? 171 : 44, 288, 123};
}

int panel_of(const View& v, int row) {
    int panel = 0, line = 0;
    return find(v, row, panel, line) ? panel : -1;
}

const char* panel_title(const View& v, int panel) {
    for (int i = 0; i < int(v.places.size()); i++)
        if (panel_of(v, i) == panel) return v.places[size_t(i)].region;
    return "";
}

Box row_box(const View& v, int row) {
    int panel = 0, line = 0;
    if (!find(v, row, panel, line)) return {};
    const Box p = panel_box(v, panel);
    const int rows = one_box(v) ? rows_in_column(v) : kRowsInPanel;
    return {p.x + 10 + line / rows * kColumnW, p.y + 23 + line % rows * 18, one_box(v) ? 276 : 268, 17};
}

int row_at(const View& v, int x, int y) {
    for (int i = 0; i < int(v.places.size()); i++)
        if (row_box(v, i).contains(x, y)) return i;
    return -1;
}

int move(const View& v, int row, int dir) {
    const int n = int(v.places.size());
    if (n == 0) return 0;
    if (row < 0 || row >= n) return first_row(v);
    const Box at = row_box(v, row);
    int best = row, best_d = 1 << 20;
    for (int i = 0; i < n; i++) {
        const Box b = row_box(v, i);
        int d;
        if (dir == 1 || dir == 2) {
            if (b.x != at.x || i == row) continue;
            d = dir == 1 ? at.y - b.y : b.y - at.y;
            if (d < 0) d += 1000;  // (round to the other end)
        } else {
            if (b.x == at.x) continue;
            d = std::abs(b.y - at.y);
        }
        if (d < best_d) best = i, best_d = d;
    }
    return best;
}

int first_row(const View& v) {
    for (int i = 0; i < int(v.places.size()); i++)
        if (v.marked >= 0 && v.places[size_t(i)].id == v.marked) return i;
    for (int i = 0; i < int(v.places.size()); i++)
        if (v.places[size_t(i)].unlocked) return i;
    return 0;
}

bool usable(const View& v, int row) {
    return v.can && row >= 0 && row < int(v.places.size()) && v.places[size_t(row)].unlocked;
}

std::string line(const View& v, int row) {
    if (!v.can) return v.why;
    if (row < 0 || row >= int(v.places.size())) return "";
    if (!v.places[size_t(row)].unlocked) return v.locked_hint;
    const FastTravelDestination& d = v.places[size_t(row)];
    return std::string(v.go) + d.name + (d.note.empty() ? "" : ", " + d.note);
}

}  // namespace ntr::travel
