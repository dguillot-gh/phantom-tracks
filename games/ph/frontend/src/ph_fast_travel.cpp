// Fast travel by the Cyclone Slate (ph_fast_travel.hpp).
#include "ph_fast_travel.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "ph_adventure.hpp"

namespace ph::travel {

namespace {
// (the ship's Menu button and its bar's Cyclone Slate: as the adventure menu's own Cyclone Slate button, main.cpp)
constexpr int kMenuX = 20, kMenuY = 182, kSlateX = 161, kSlateY = 178;
constexpr int kOpenFrames = 360, kJudgeFrames = 240, kLeaveFrames = 1200;  // (then the controls go back regardless)
constexpr int kAgainFrames = 100;
constexpr int kAwayFrames = 30;  // (after the symbol is taken, before the arrival is looked for)
constexpr int kStaleFrames = 4;  // (the Slate's object not run for this long: it is not there to be read)

constexpr uint32_t kSlateStateAt = 0x0C, kSlateFrogAt = 0x1C;

Slate g_slate;
int g_chosen = -1;

struct Frog {
    int chart;           // the quarter's chart, without which the game does not take the symbol
    const char* region;
};
// By the game's own order, FrogGlyph_* flags 0x137 ... 0x13C.
constexpr Frog kFrog[ph::adventure::kFrogs] = {
    {ph::adventure::kChartSW, "Southwestern Sea"}, {ph::adventure::kChartSW, "Southwestern Sea"},
    {ph::adventure::kChartNW, "Northwestern Sea"}, {ph::adventure::kChartSE, "Southeastern Sea"},
    {ph::adventure::kChartSE, "Southeastern Sea"}, {ph::adventure::kChartNE, "Northeastern Sea"}};
// The rows' order: the charts as they lie, northwest first.
constexpr int kRows[ph::adventure::kFrogs] = {2, 5, 0, 1, 3, 4};

constexpr Symbol kSymbols[ph::adventure::kFrogs] = {
    {4, {{0, 0}, {60, 60}, {0, 60}, {60, 0}}},                          // Mercay Island: an hourglass on its side
    {6, {{30, 0}, {0, 15}, {30, 30}, {60, 15}, {30, 0}, {30, 60}}},     // Molida Island
    {4, {{0, 0}, {0, 60}, {60, 0}, {60, 60}}},                          // Bannan Island: an N
    {6, {{0, 60}, {30, 60}, {0, 0}, {60, 0}, {30, 60}, {60, 60}}},      // Dee Ess Island
    {6, {{0, 0}, {15, 60}, {30, 0}, {45, 60}, {60, 0}, {0, 0}}},        // Isle of Frost: a W, closed
    {5, {{0, 0}, {60, 0}, {60, 60}, {0, 60}, {60, 0}}},                 // the northeast
};
// The Slate takes a stroke at x 32 to 224, y 48 to 160: the symbol is 80 across, in the middle of it.
constexpr float kCx = 128, kCy = 104, kSize = 80, kPerFrame = 4.5f;
constexpr int kHoldFrames = 3;  // (at each end of the stroke, and a frame at each corner)
}  // namespace

Slate slate() { return g_slate; }
void slate_updated(uint32_t object) { g_slate.object = object, g_slate.updates++; }
int chosen_frog() { return g_chosen; }

const Symbol& symbol(int frog) { return kSymbols[frog >= 0 && frog < ph::adventure::kFrogs ? frog : 0]; }

std::vector<ntr::TouchPoint> stroke(int frog) {
    std::vector<ntr::TouchPoint> path;
    if (frog < 0 || frog >= ph::adventure::kFrogs) return path;
    const Symbol& s = kSymbols[frog];
    const auto put = [&](float x, float y) {
        path.push_back({true, int(std::lround(kCx + (x - 30) * kSize / 60)), int(std::lround(kCy + (y - 30) * kSize / 60))});
    };
    for (int i = 0; i < kHoldFrames; i++) put(float(s.at[0].x), float(s.at[0].y));
    for (int i = 1; i < s.count; i++) {
        const float x0 = float(s.at[i - 1].x), y0 = float(s.at[i - 1].y), x1 = float(s.at[i].x), y1 = float(s.at[i].y);
        const int n = std::max(1, int(std::ceil(std::hypot(x1 - x0, y1 - y0) * kSize / 60 / kPerFrame)));
        for (int k = 1; k <= n; k++) put(x0 + (x1 - x0) * float(k) / float(n), y0 + (y1 - y0) * float(k) / float(n));
        put(x1, y1);
    }
    for (int i = 0; i < kHoldFrames; i++) put(float(s.at[s.count - 1].x), float(s.at[s.count - 1].y));
    return path;
}

bool FrogTravel::unlocked(int frog) const {
    namespace adv = ph::adventure;
    const adv::Inventory inv = adv::read(peek_, game_mode_);
    return frog >= 0 && frog < adv::kFrogs && inv.valid && inv.has(adv::kCycloneSlate) &&
           inv.adventure_flag(adv::kFrogFlag0 + frog) && inv.has(kFrog[frog].chart);
}

bool FrogTravel::CanFastTravelNow() const { return !*WhyNot(); }

const char* FrogTravel::WhyNot() const {
    const ph::adventure::Inventory inv = ph::adventure::read(peek_, game_mode_);
    if (!inv.valid || !inv.has(ph::adventure::kCycloneSlate)) return "Requires the Cyclone Slate.";
    if (!now_.sailing) return now_.battle ? "Not available during this battle." : "From your ship, out at sea.";
    if (!now_.free || IsWarpInProgress()) return "Not available right now.";
    return "";
}

std::vector<ntr::FastTravelDestination> FrogTravel::GetDestinations() const {
    std::vector<ntr::FastTravelDestination> all;
    for (const int f : kRows) all.push_back({f, ph::adventure::frog_place(f), kFrog[f].region, unlocked(f)});
    return all;
}

bool FrogTravel::StartWarp(int dest_id) {
    if (!CanFastTravelNow() || !unlocked(dest_id)) return false;
    frog_ = dest_id, tries_ = 0;
    path_ = stroke(frog_);
    open_slate();
    g_chosen = frog_;
    go(Step::OpenSlate);
    std::fprintf(stderr, "fast travel: to %s\n", ph::adventure::frog_place(frog_));
    return true;
}

void FrogTravel::open_slate() {
    seq_.cancel();
    if (!now_.bar_up) seq_.tap(kMenuX, kMenuY), seq_.wait(24);
    seq_.tap(kSlateX, kSlateY, 3);
}

void FrogTravel::go(Step s) { step_ = s, frames_ = 0, at_ = 0; }

void FrogTravel::cancel() {
    seq_.cancel();
    touch_ = {};
    g_chosen = -1;
    go(Step::Idle);
}

void FrogTravel::fail(const char* why) {
    std::fprintf(stderr, "fast travel: given up: %s\n", why);
    cancel();
}

void FrogTravel::TickFrame() {
    touch_ = {};
    if (step_ == Step::Idle) return;
    frames_++;
    const Slate s = slate();
    stale_ = s.updates == seen_ ? stale_ + 1 : 0, seen_ = s.updates;
    const int state = s.object && stale_ < kStaleFrames ? int(peek_(s.object + kSlateStateAt)) : -1;
    switch (step_) {
        case Step::OpenSlate:
            touch_ = seq_.resolve({});
            if (!seq_.busy() && state == kSlateReady) go(Step::Draw);
            else if (frames_ > kOpenFrames) fail("the Slate did not open");
            // (the bar was on its way in or out as the trip began, and the taps went wrong: again, by what is there now)
            else if (!seq_.busy() && state <= kSlateClosed && frames_ % kAgainFrames == 0) open_slate();
            break;
        case Step::Draw:
            // (a point a frame: the game keeps each one it sees)
            if (at_ < path_.size()) touch_ = path_[at_++];
            else go(Step::Judge);
            break;
        case Step::Judge:
            if (state >= kSlateTaken && state <= kSlateWarp) {
                std::fprintf(stderr, "fast travel: the Slate took it (frog %d)\n", int(peek_(s.object + kSlateFrogAt)));
                go(Step::Leave);
            } else if (frames_ > 8 && state == kSlateReady && tries_ == 0) {  // (not taken as a stroke: once more)
                tries_++;
                go(Step::Draw);
            } else if (frames_ > kJudgeFrames) {
                fail("the Slate did not take the symbol");
            }
            break;
        case Step::Leave: {
            // The cyclone, and the sea loaded again there: over when the ship is the player's.
            if (frames_ > kAwayFrames && now_.sailing && now_.free && state <= kSlateClosed) {
                std::fprintf(stderr, "fast travel: arrived (%d frames)\n", frames_);
                cancel();
            } else if (frames_ > kLeaveFrames) {
                fail("no arrival");
            }
            break;
        }
        default: break;
    }
}

}  // namespace ph::travel
