// The Fast Travel tab's rows, cursor and taps (frontend/src/fast_travel.hpp).
#include <cstdio>
#include <cstring>

#include "fast_travel.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

using namespace ntr::travel;

namespace {
struct Game final : ntr::IFastTravelAdapter {
    bool can = true;
    bool CanFastTravelNow() const override { return can; }
    const char* WhyNot() const override { return can ? "" : "Available while sailing."; }
    const char* LockedHint() const override { return "Find it first."; }
    std::vector<ntr::FastTravelDestination> GetDestinations() const override {
        return {{7, "A1", "A", false}, {3, "A2", "A", true}, {4, "B1", "B", true},
                {5, "C1", "C", false}, {6, "C2", "C", true}, {9, "D1", "D", true}};
    }
    bool StartWarp(int) override { return false; }
    void TickFrame() override {}
    bool IsWarpInProgress() const override { return false; }
};
}  // namespace

int main() {
    Game game;
    View v = view(game);
    CHECK(v.places.size() == 6 && v.can && v.why.empty());
    // A panel for each region, in the order given.
    const int panels[6] = {0, 0, 1, 2, 2, 3};
    for (int i = 0; i < 6; i++) CHECK(panel_of(v, i) == panels[i]);
    CHECK(panel_of(v, 6) == -1 && panel_of(v, -1) == -1);
    CHECK(!std::strcmp(panel_title(v, 2), "C") && !*panel_title(v, 4));
    // Each row in its panel, none over another, and a tap in it finds it.
    for (int i = 0; i < 6; i++) {
        const Box b = row_box(v, i), p = panel_box(v, panels[i]);
        CHECK(b.x >= p.x && b.x + b.w <= p.x + p.w && b.y >= p.y && b.y + b.h <= p.y + p.h);
        CHECK(row_at(v, b.x + 3, b.y + 3) == i);
        for (int k = 0; k < i; k++) CHECK(row_box(v, k).x != b.x || row_box(v, k).y + row_box(v, k).h <= b.y);
    }
    CHECK(row_at(v, 1, 1) == -1);
    // (a full panel fits, too)
    View full;
    for (int i = 0; i < kRowsInPanel; i++) full.places.push_back({i, "X", "X", true});
    CHECK(row_box(full, kRowsInPanel - 1).y + row_box(full, kRowsInPanel - 1).h <= panel_box(full, 0).y + panel_box(full, 0).h);
    // One region: its panel in the middle, and no other.
    CHECK(panel_box(full, 0).x * 2 + panel_box(full, 0).w == 640 && panel_box(full, 1).w == 0 && panel_box(v, 3).w > 0);
    // ...any number of rows inside it, apart, each found by a tap; two columns only when one is too short.
    for (int n = 1; n <= 24; n++) {
        View one;
        for (int i = 0; i < n; i++) one.places.push_back({i, "X", "X", true});
        const Box p = panel_box(one, 0);
        CHECK(p.x * 2 + p.w == 640 && p.x >= 28 && p.y >= 44 && p.y + p.h <= kLineY - 10);
        for (int i = 0; i < n; i++) {
            const Box b = row_box(one, i);
            CHECK(b.x >= p.x && b.x + b.w <= p.x + p.w && b.y > p.y + kTitleY && b.y + b.h <= p.y + p.h);
            CHECK(row_at(one, b.x + 3, b.y + 3) == i && row_at(one, b.x + b.w - 3, b.y + b.h - 2) == i);
            CHECK((b.x == row_box(one, 0).x) == (n <= 12 || i < (n + 1) / 2));
        }
        if (n == 17) {  // (nine and eight: across to the row beside, from the ninth to the last)
            CHECK(move(one, 0, 4) == 9 && move(one, 9, 3) == 0 && move(one, 8, 4) == 16 && move(one, 8, 2) == 0);
            CHECK(move(one, 16, 2) == 9 && move(one, 9, 1) == 16);
        }
    }
    // The cursor: down and up a column and round it, across to the nearest row.
    CHECK(move(v, 0, 2) == 1 && move(v, 1, 2) == 3 && move(v, 4, 2) == 0 && move(v, 0, 1) == 4);
    CHECK(move(v, 1, 4) == 2 && move(v, 2, 3) == 0 && move(v, 4, 4) == 5 && move(v, 5, 2) == 2);
    CHECK(move(v, 99, 1) == first_row(v) && first_row(v) == 1);
    // Only an unlocked place, and only when the game lets it.
    CHECK(!usable(v, 0) && usable(v, 1) && !usable(v, 6) && !usable(v, -1));
    CHECK(line(v, 0) == "Find it first." && line(v, 1) == "Travel to A2");
    game.can = false;
    v = view(game);
    CHECK(!usable(v, 1) && line(v, 1) == "Available while sailing.");
    CHECK(move(View{}, 0, 2) == 0 && first_row(View{}) == 0 && line(View{}, 0).empty());
    if (failures) return std::fprintf(stderr, "%d failure(s)\n", failures), 1;
    std::puts("fast travel: ok");
}
