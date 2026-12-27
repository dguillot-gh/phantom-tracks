// Symbols drawn for the player on a page the game judges itself (a door opened by a symbol, a sign that wants a number):
// the lines played on the touch screen a point a frame, as a hand would, so the game's own check, scenes and sounds follow.
// Which page is up, which symbol belongs on it and whether the player may have it come from the game's own profile; nothing
// here knows a game. Plain logic (engine/tests/test_symbol_draw.cpp). Game thread only.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "touch_seq.hpp"

namespace ntr {

// A symbol's corners in a box of 64 by 64, as the DS's pattern recogniser keeps them. kPenUp: the pen lifts there.
struct SymbolPoint {
    int8_t x = 0, y = 0;
};
constexpr SymbolPoint kPenUp{-1, -1};

struct Symbol {
    const char* name = "";
    const SymbolPoint* at = nullptr;
    size_t count = 0;
};

// Where it goes on the touch screen (DS pixels: the middle of the box, and its size), and how fast. Both games look at the
// stylus every second frame: a corner and an end last long enough to be seen.
struct SymbolPlace {
    float cx = 128, cy = 96, size = 80;
    float per_frame = 4;
    int corner = 2;  // frames more at a corner
    int ends = 4;    // at each end of a line
    int lift = 8;    // the pen up between two lines
};

inline std::vector<TouchPoint> symbol_path(const Symbol& s, const SymbolPlace& p) {
    std::vector<TouchPoint> path;
    const auto at = [&](float x, float y) {
        return TouchPoint{true, int(std::lround(p.cx + (x - 31.5f) * p.size / 63)), int(std::lround(p.cy + (y - 31.5f) * p.size / 63))};
    };
    const auto up = [&](size_t i) { return i >= s.count || s.at[i].x < 0; };
    for (size_t i = 0; i < s.count; i++) {
        if (up(i)) {
            path.insert(path.end(), size_t(p.lift), TouchPoint{});
            continue;
        }
        const float x = float(s.at[i].x), y = float(s.at[i].y);
        const bool first = i == 0 || up(i - 1), last = up(i + 1);
        if (!first) {
            const float x0 = float(s.at[i - 1].x), y0 = float(s.at[i - 1].y);
            const int n = std::max(1, int(std::ceil(std::hypot(x - x0, y - y0) * p.size / 63 / p.per_frame)));
            for (int k = 1; k <= n; k++) path.push_back(at(x0 + (x - x0) * float(k) / float(n), y0 + (y - y0) * float(k) / float(n)));
        }
        path.insert(path.end(), size_t(first || last ? p.ends : p.corner), at(x, y));
    }
    return path;
}

// The page as the profile sees it this frame.
struct SymbolPage {
    static constexpr int kMax = 10;
    bool open = false;               // the game takes the pen on it now
    uint32_t id = 0;                 // which page (never 0 while open): the tries counted are this one's
    const Symbol* options[kMax] = {};  // what the player may have drawn on it: a number's ten digits, a door's symbol
    int count = 0;                   // ...none: they draw it by hand
    int found = 0, total = 0;        // ...because clues are missing: how many of them they have seen (total 0: not that)
    int first = 0;                   // the one shown first
    bool judged_once = true;         // a drawing not taken counts as a try (a sign that says nothing does not)
    TouchPoint clear;                // tapped first, to wipe what is on the page (on: there is such a button)
    SymbolPlace place;
};

// A draws it, once: `go`, then the pen has it to the end. If the game did not take the drawing the page comes back, and A
// draws it again; after kTries of them the page is the player's (the pointer), so a symbol misread never holds anyone.
class SymbolDrawer {
public:
    static constexpr int kTries = 2;

    struct Out {
        TouchPoint touch;
        bool drawing = false;             // the pen is this one's: nothing else touches
        const Symbol* offered = nullptr;  // A draws this one now (its prompt; the pointer stays away until asked for)
        bool more = false;                // ...and the D-pad picks another
    };

    // Once a frame. `allowed`: the setting on, and no finger, mouse or pointer on the page (one of them stops it at once).
    // `go`: A went down. `dir`: the way held to pick another, -1, 0 or 1.
    Out step(const SymbolPage& page, bool allowed, bool go, int dir) {
        if (page.open && page.id != id_) id_ = page.id, tries_ = 0, pick_ = -1;
        Out o;
        if (!path_.empty()) {
            // (the page closes by itself once the pen lifts; before that something else took it away)
            if (!allowed || (!page.open && path_[at_].on)) return stop(), o;
            o.touch = path_[at_++], o.drawing = true;
            // (the next frame offers it again: one with neither would bring the pointer up, as if the player had asked for it)
            if (at_ >= path_.size()) stop();
            return o;
        }
        if (!page.open) return settled_ = 0, pick_ = -1, o;
        if (settled_ < kSettle) settled_++;
        if (page.count <= 0 || !allowed || tries_ >= kTries) return o;
        if (pick_ < 0 || pick_ >= page.count) pick_ = std::clamp(page.first, 0, page.count - 1);
        if (dir != dir_) dir_ = dir, held_ = 0;
        else held_++;
        if (dir && page.count > 1 && (held_ == 0 || (held_ >= kDelay && (held_ - kDelay) % kRepeat == 0)))
            pick_ = (pick_ + dir + page.count) % page.count;
        o.offered = page.options[pick_], o.more = page.count > 1;
        if (!go || settled_ < kSettle || !o.offered) return o;  // (the A that closed the text before the page is not this one)
        path_.clear(), at_ = 0;
        if (page.clear.on) {
            path_.insert(path_.end(), 4, page.clear);
            path_.insert(path_.end(), kAfterClear, TouchPoint{});
        }
        const std::vector<TouchPoint> line = symbol_path(*o.offered, page.place);
        path_.insert(path_.end(), line.begin(), line.end());
        path_.insert(path_.end(), kAfter, TouchPoint{});
        if (page.judged_once) tries_++;
        settled_ = 0, o.drawing = true, o.offered = nullptr;
        return o;
    }
    bool busy() const { return !path_.empty(); }
    bool given_up() const { return tries_ >= kTries; }
    // Another room, save or state: the tries counted are forgotten.
    void reset() { stop(), id_ = 0, tries_ = 0, settled_ = 0, pick_ = -1, dir_ = 0, held_ = 0; }

private:
    static constexpr int kSettle = 6, kDelay = 24, kRepeat = 8;
    static constexpr size_t kAfterClear = 10, kAfter = 4;
    void stop() { path_.clear(), at_ = 0; }
    std::vector<TouchPoint> path_;
    size_t at_ = 0;
    uint32_t id_ = 0;
    int tries_ = 0, settled_ = 0;
    int pick_ = -1, dir_ = 0, held_ = 0;
};

}  // namespace ntr
