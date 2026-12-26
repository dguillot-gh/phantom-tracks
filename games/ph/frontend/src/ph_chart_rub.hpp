// The first sea chart's puzzle: after the first visit to the Temple of the Ocean King, Oshus shows the Southwestern Sea
// chart and the player rubs its lower right corner until the Isle of Ember's mark appears. Nothing but the touch screen
// does that, so with a controller or the keyboard the rubbing is done here for them: once Oshus's text has been read, the
// stylus sweeps over the mark until the game says it is there. A finger or the mouse takes over at once (and keeps the
// chart until a button, a key or a stick is used again). Header only (tests/test_chart_rub.cpp).
//
// What the game does (USA ov026 0x02175F18, ov041 0x0218975C), read from RAM. The variables are in DTCM, at the same
// addresses on both releases, with the same structures behind them:
// - The touch screen's mode (0x027E077C, the next one at +4) is 56 in this scene and nowhere else. The dusty Northwestern
//   chart, blown clean, is 57.
// - The stylus draws on the chart as it does on any map, but not while a message is up (gMessageManager's own count).
// - Each frame it counts the pixels drawn in the 30 x 30 square round the mark (the chart's object 2). Above 92% of them
//   it sets a byte in the scene's object: done. Oshus's scene goes on from there, with its sound and Ciela's words.
#pragma once

#include <algorithm>
#include <cstdint>

#include "touch_seq.hpp"

namespace ph::chart_rub {

constexpr uint32_t kTouchMode = 0x027E077Cu;    // ph_assist.hpp's; the next mode at +4
constexpr uint32_t kRubMode = 56;
constexpr uint32_t kMessages = 0x027E0C68u;     // gMessageManager: +0x30 its text, whose s16 at +0x15C counts what is up
constexpr uint32_t kMapScreens = 0x027E103Cu;   // the map screen: +0 its parts, u8 +0x26 which one, u8 +0x27 no drawing
constexpr uint32_t kScene = 0x4C;               // in its parts: this scene's object, u8 +0 hidden, u8 +1 done
constexpr uint32_t kChartObjects = 0x027E0F7Cu; // +0x10 their list, object n at +4 + 4n, its place on the chart at +8, +0xC
constexpr uint32_t kMark = 2;                   // the Isle of Ember's mark
constexpr uint32_t kChartView = 0x027E0D3Cu;    // +0 the view, when it can scroll: +8 scale, +0xC and +0x10 its centre (fx12)

constexpr int kWaitFrames = 45;   // the chart left in peace this long first
constexpr int kReach = 21;        // pixels swept each way from the mark (the game counts 15)
constexpr int kStep = 7;          // pixels a frame, along a stroke
constexpr int kLine = 2;          // pixels from one stroke to the next
constexpr int kLiftFrames = 8;    // the stylus up between two sweeps

struct Seen {
    bool rubbing = false;  // the game takes the stylus on the chart now, and the mark is not there yet
    int x = 0, y = 0;      // the mark on the touch screen, DS pixels
};

template <class Peek32>
Seen read(Peek32&& peek32) {
    if (peek32(kTouchMode) != kRubMode || peek32(kTouchMode + 4) != kRubMode) return {};  // (nothing else is read elsewhere)
    const auto ram = [](uint32_t p) { return p >= 0x02000000u && p < 0x02800000u; };
    const auto byte = [&](uint32_t a) { return (peek32(a & ~3u) >> (8 * (a & 3u))) & 0xFFu; };
    const uint32_t text = peek32(kMessages + 0x30);
    if (!ram(text) || int16_t(peek32(text + 0x15C) & 0xFFFFu) > 0) return {};
    const uint32_t screens = peek32(kMapScreens);
    if (!ram(screens) || byte(screens + 0x26) != 1 || byte(screens + 0x27) != 0) return {};
    const uint32_t parts = peek32(screens);
    const uint32_t scene = ram(parts) ? peek32(parts + kScene) : 0;
    if (!ram(scene) || byte(scene) != 0 || byte(scene + 1) != 0) return {};
    const uint32_t objects = peek32(kChartObjects);
    const uint32_t list = ram(objects) ? peek32(objects + 0x10) : 0;
    const uint32_t mark = ram(list) ? peek32(list + 4 + 4 * kMark) : 0;
    if (!ram(mark)) return {};
    int x = int(peek32(mark + 8)), y = int(peek32(mark + 0xC));
    const uint32_t chart = peek32(kChartView);
    const uint32_t view = ram(chart) ? peek32(chart) : 0;
    if (ram(view)) {
        const auto round = [](int64_t v) { return int((v + 0x800) >> 12); };
        const int64_t scale = int32_t(peek32(view + 8));
        x = round((x - round(int32_t(peek32(view + 0xC)))) * scale) + 128;
        y = round((y - round(int32_t(peek32(view + 0x10)))) * scale) + 96;
    }
    if (x < 0 || x >= 256 || y < 0 || y >= 192) return {};
    return {true, x, y};
}

// Once a frame. `hand`: not now - a finger or the mouse is on the touch screen, or was used last (last_input.hpp's
// stylus()), or the "Stylus puzzles" setting says By hand (setting_defaults.hpp).
class AutoRub {
public:
    ntr::TouchPoint step(const Seen& s, bool hand) {
        if (!s.rubbing || hand) {
            wait_ = 0, sweep_ = 0, frame_ = 0;
            return {};
        }
        if (wait_ < kWaitFrames) return wait_++, ntr::TouchPoint{};
        // Strokes there and back, each one kLine further: across for one sweep, down for the next, a pixel aside, so what
        // one leaves out the other covers. Again until the game is content.
        constexpr int kStroke = 2 * kReach / kStep + 1, kStrokes = 2 * kReach / kLine + 1;
        if (frame_ >= kStroke * kStrokes) {
            if (++frame_ > kStroke * kStrokes + kLiftFrames) sweep_++, frame_ = 0;
            return {};
        }
        const int stroke = frame_ / kStroke, at = frame_ % kStroke;
        frame_++;
        const int along = -kReach + kStep * (stroke & 1 ? kStroke - 1 - at : at);
        const int across = -kReach + kLine * stroke + (sweep_ / 2) % kLine;
        const int dx = sweep_ & 1 ? across : along, dy = sweep_ & 1 ? along : across;
        return {true, std::clamp(s.x + dx, 0, 255), std::clamp(s.y + dy, 0, 191)};
    }

private:
    int wait_ = 0;   // frames the chart has waited
    int sweep_ = 0;  // sweeps over the whole square
    int frame_ = 0;  // of this sweep
};

}  // namespace ph::chart_rub
