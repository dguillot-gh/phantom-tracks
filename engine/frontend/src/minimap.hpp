// The minimap on PC: the DS screen not shown, drawn small in a corner of the window (the game thread draws it from
// ntr::pad::map_x/y/w/h, pad_input.hpp). Where it is, how big, and what the mouse and the edit mode do to it; the same
// model as the Android app's (DsPad.java, "lay_land_map"), so a resized window keeps it in its place. No SDL here: the
// frontend feeds it window pixels and seconds (tests/test_minimap.cpp).
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

#include "layout.hpp"

namespace ntr {

// Where the minimap is. Not custom: the default place (bottom left). Custom: its centre is mx window heights from the
// nearer side edge (side -1 left, 1 right) and my window heights from the top, and it is `scale` times the default size.
struct MapPlace {
    int side = -1;
    float mx = 0, my = 0, scale = 1;
    bool custom = false;
    float lift = 0;  // the default place only, not saved: this much higher (window heights), off a button of the game's
    bool operator==(const MapPlace& o) const {
        return custom == o.custom && (!custom || (side == o.side && mx == o.mx && my == o.my && scale == o.scale));
    }
    bool operator!=(const MapPlace& o) const { return !(*this == o); }
};

namespace minimap {

constexpr float kMargin = 0.015f;   // from the window's edges, in window heights (DsPad's)
constexpr float kHeight = 0.22f;    // the default height, in window heights
constexpr float kMinScale = 0.5f, kMaxScale = 2.5f;
constexpr float kCorner = 0.12f;    // the corner grips (resize), in the minimap's heights
constexpr float kDragStart = 0.01f; // a press becomes a drag past this, in window heights
constexpr float kTouchDragStart = 0.02f;  // ...a finger's (MapTouch.java's)
constexpr float kMoveSpeed = 0.6f;  // the edit mode: window heights a second, the stick all the way
constexpr float kGrowSpeed = 1.8f;  // ...and size: this factor a second

// `aspect`: the hidden screen's width / height ((256 + 2 * widescreen extra) / 192), so the picture fills the rectangle.
inline Rect default_rect(float win_w, float win_h, float aspect) {
    (void)win_w;
    const float m = win_h * kMargin, h = win_h * kHeight;
    return {m, win_h - m - h, h * aspect, h};
}

// How much higher the default place must be to stay off the game's own button there (`button`, window pixels): just above
// it, 0 where they do not meet.
inline float lift_over(const Rect& button, float win_w, float win_h, float aspect) {
    const Rect d = default_rect(win_w, win_h, aspect);
    if (win_h <= 0 || button.w <= 0 || button.h <= 0) return 0;
    if (d.x >= button.x + button.w || button.x >= d.x + d.w || d.y >= button.y + button.h || button.y >= d.y + d.h) return 0;
    return std::clamp(d.y + d.h + win_h * kMargin - button.y, 0.0f, std::max(0.0f, d.y)) / win_h;
}

// The place with its centre at (cx, cy) (window pixels), `scale` times the default size.
inline MapPlace at(float cx, float cy, float scale, float win_w, float win_h) {
    MapPlace p;
    p.custom = true;
    p.side = cx < win_w / 2 ? -1 : 1;
    p.mx = (p.side < 0 ? cx : win_w - cx) / win_h;
    p.my = cy / win_h;
    p.scale = scale;
    return p;
}

// The rectangle as saved, not kept on screen (clamp does that).
inline Rect raw_rect(const MapPlace& p, float win_w, float win_h, float aspect) {
    if (!p.custom) {
        Rect r = default_rect(win_w, win_h, aspect);
        r.y -= p.lift * win_h;
        return r;
    }
    const Rect d = default_rect(win_w, win_h, aspect);
    const float w = d.w * p.scale, h = d.h * p.scale;
    const float cx = p.side < 0 ? p.mx * win_h : win_w - p.mx * win_h, cy = p.my * win_h;
    return {cx - w / 2, cy - h / 2, w, h};
}

// The size kept to 0.5-2.5 times the default (and to the window), the whole rectangle on screen.
inline MapPlace clamp(const MapPlace& p, float win_w, float win_h, float aspect) {
    if (!p.custom || win_w <= 0 || win_h <= 0) return p;
    const Rect d = default_rect(win_w, win_h, aspect);
    float scale = std::clamp(p.scale, kMinScale, kMaxScale);
    if (d.w > 0 && d.h > 0) scale = std::max(kMinScale, std::min({scale, win_w / d.w, win_h / d.h}));
    const MapPlace sized{p.side, p.mx, p.my, scale, true};
    const Rect r = raw_rect(sized, win_w, win_h, aspect);
    const float cx = std::clamp(r.x + r.w / 2, std::min(r.w / 2, win_w / 2), std::max(win_w - r.w / 2, win_w / 2));
    const float cy = std::clamp(r.y + r.h / 2, std::min(r.h / 2, win_h / 2), std::max(win_h - r.h / 2, win_h / 2));
    return at(cx, cy, scale, win_w, win_h);
}

// Where it is drawn: the place, kept on screen in this window.
inline Rect rect(const MapPlace& p, float win_w, float win_h, float aspect) {
    return raw_rect(clamp(p, win_w, win_h, aspect), win_w, win_h, aspect);
}

// Moved by (dx, dy) window pixels (the side is picked again: the nearer edge to the new centre).
inline MapPlace moved(const MapPlace& p, float dx, float dy, float win_w, float win_h, float aspect) {
    const Rect r = rect(p, win_w, win_h, aspect);
    const float scale = p.custom ? p.scale : 1.0f;
    return clamp(at(r.x + r.w / 2 + dx, r.y + r.h / 2 + dy, scale, win_w, win_h), win_w, win_h, aspect);
}

// The place as it is shown, spelled out (what a drag or a resize starts from): also when it is the default one.
inline MapPlace settled(const MapPlace& p, float win_w, float win_h, float aspect) {
    return moved(p, 0, 0, win_w, win_h, aspect);
}

// `factor` times its size, about its centre.
inline MapPlace scaled(const MapPlace& p, float factor, float win_w, float win_h, float aspect) {
    const Rect r = rect(p, win_w, win_h, aspect);
    const float scale = (p.custom ? p.scale : 1.0f) * factor;
    return clamp(at(r.x + r.w / 2, r.y + r.h / 2, scale, win_w, win_h), win_w, win_h, aspect);
}

// The edit mode, one step of `dt` seconds: move_x / move_y (-1..1, a stick or the arrows) move it, grow (-1..1) sizes it.
inline MapPlace nudged(const MapPlace& p, float move_x, float move_y, float grow, float dt, float win_w, float win_h,
                       float aspect) {
    MapPlace q = p;
    if (move_x != 0 || move_y != 0)
        q = moved(q, move_x * kMoveSpeed * win_h * dt, move_y * kMoveSpeed * win_h * dt, win_w, win_h, aspect);
    if (grow != 0) q = scaled(q, std::pow(kGrowSpeed, grow * dt), win_w, win_h, aspect);
    return q;
}

// settings.ini: "side,mx,my,scale" (as the phone's lay_land_map). False (p unchanged) when it is not that.
inline bool parse(const std::string& text, MapPlace& p) {
    int side = 0;
    float mx = 0, my = 0, scale = 0;
    char tail = 0;
    if (std::sscanf(text.c_str(), "%d,%f,%f,%f%c", &side, &mx, &my, &scale, &tail) != 4) return false;
    if ((side != -1 && side != 1) || !std::isfinite(mx) || !std::isfinite(my) || !std::isfinite(scale) || scale <= 0)
        return false;
    p = MapPlace{side, mx, my, std::clamp(scale, kMinScale, kMaxScale), true};
    return true;
}

inline std::string format(const MapPlace& p) {
    if (!p.custom) return "";
    char text[64];
    std::snprintf(text, sizeof text, "%d,%.4f,%.4f,%.3f", p.side, p.mx, p.my, p.scale);
    return text;
}

}  // namespace minimap

enum class MapAction { None, Swap, Changed, Commit };

// The mouse on the minimap: a click swaps the screens, a drag moves it, a drag from a corner sizes it (about its
// centre, as a pinch). The frontend calls down() for a left press inside the minimap as shown (`shown`: where it is
// drawn, which may be higher than its place: a text box under it), then move() while the button is held and up().
class MapMouse {
public:
    enum class Mode { Idle, Press, Drag, Resize };

    Mode mode() const { return mode_; }
    bool active() const { return mode_ != Mode::Idle; }

    // True: the press is the minimap's (it was inside `shown`).
    bool down(float x, float y, const Rect& shown, const MapPlace& place, float win_w, float win_h, float aspect) {
        if (!shown.contains(x, y) || shown.w <= 0 || shown.h <= 0) return false;
        start_ = minimap::settled(place, win_w, win_h, aspect);
        was_ = place;
        x0_ = x, y0_ = y;
        cx_ = shown.x + shown.w / 2, cy_ = shown.y + shown.h / 2;
        const float zone = shown.h * minimap::kCorner;
        const bool near_x = x < shown.x + zone || x >= shown.x + shown.w - zone;
        const bool near_y = y < shown.y + zone || y >= shown.y + shown.h - zone;
        dist0_ = std::hypot(x - cx_, y - cy_);
        mode_ = near_x && near_y && dist0_ > 1 ? Mode::Resize : Mode::Press;
        return true;
    }

    // The pointer at (x, y), the button still held: `place` follows a drag or a resize (Changed when it did).
    MapAction move(float x, float y, MapPlace& place, float win_w, float win_h, float aspect) {
        if (mode_ == Mode::Press && std::hypot(x - x0_, y - y0_) > minimap::kDragStart * win_h) mode_ = Mode::Drag;
        MapPlace to = place;
        if (mode_ == Mode::Drag) to = minimap::moved(start_, x - x0_, y - y0_, win_w, win_h, aspect);
        else if (mode_ == Mode::Resize)
            to = minimap::scaled(start_, std::hypot(x - cx_, y - cy_) / dist0_, win_w, win_h, aspect);
        else return MapAction::None;
        if (to == place) return MapAction::None;
        place = to;
        return MapAction::Changed;
    }

    // The button let go: Swap (a click), Commit (a drag or resize ended: save it), None.
    MapAction up() {
        const Mode m = mode_;
        mode_ = Mode::Idle;
        return m == Mode::Press ? MapAction::Swap : m == Mode::Idle ? MapAction::None : MapAction::Commit;
    }

    // Given up (the minimap went away mid-drag): the place as it was before the press.
    void cancel(MapPlace& place) {
        if (mode_ == Mode::Drag || mode_ == Mode::Resize) place = was_;
        mode_ = Mode::Idle;
    }

private:
    Mode mode_ = Mode::Idle;
    MapPlace start_, was_;
    float x0_ = 0, y0_ = 0, cx_ = 0, cy_ = 0, dist0_ = 1;
};

// Fingers on the minimap (a touch PC, the Steam Deck), as on the phone (MapTouch.java): a tap swaps the screens, a drag
// moves it, a second finger anywhere pinches its size about its centre. The frontend gives it every finger that goes
// down; the ones it takes (down() true) are not the game's.
class MapFingers {
public:
    bool active() const { return count_ > 0; }
    bool holds(uint64_t id) const { return (count_ > 0 && f_[0].id == id) || (count_ > 1 && f_[1].id == id); }

    // True: the finger is the minimap's (inside `shown`, or the second one of a pinch; a third does nothing).
    bool down(uint64_t id, float x, float y, const Rect& shown, const MapPlace& place, float win_w, float win_h,
              float aspect) {
        if (count_ == 2) return true;
        if (count_ == 0) {
            if (!shown.contains(x, y) || shown.w <= 0 || shown.h <= 0) return false;
            was_ = place;
            tap_ = true;
        } else {
            tap_ = false;
        }
        f_[count_++] = {id, x, y};
        begin(place, win_w, win_h, aspect);
        return true;
    }

    MapAction move(uint64_t id, float x, float y, MapPlace& place, float win_w, float win_h, float aspect) {
        if (!holds(id)) return MapAction::None;
        Finger& f = f_[f_[0].id == id ? 0 : 1];
        f.x = x, f.y = y;
        if (tap_ && std::hypot(x - x0_, y - y0_) > minimap::kTouchDragStart * win_h) tap_ = false;
        if (tap_) return MapAction::None;
        const MapPlace to = count_ == 2 ? minimap::scaled(start_, distance() / dist0_, win_w, win_h, aspect)
                                        : minimap::moved(start_, x - x0_, y - y0_, win_w, win_h, aspect);
        if (to == place) return MapAction::None;
        place = to;
        return MapAction::Changed;
    }

    // Swap (a tap), Commit (the last finger of a drag or a pinch), None (one finger of a pinch: the other goes on dragging).
    MapAction up(uint64_t id, const MapPlace& place, float win_w, float win_h, float aspect) {
        if (!holds(id)) return MapAction::None;
        if (count_ == 2) {
            if (f_[0].id == id) f_[0] = f_[1];
            count_ = 1;
            begin(place, win_w, win_h, aspect);
            return MapAction::None;
        }
        count_ = 0;
        return tap_ ? MapAction::Swap : MapAction::Commit;
    }

    // Given up (the minimap went away, the menu opened): the place as it was before the first finger.
    void cancel(MapPlace& place) {
        if (count_ > 0 && !tap_) place = was_;
        count_ = 0;
    }

private:
    struct Finger {
        uint64_t id = 0;
        float x = 0, y = 0;
    };
    float distance() const { return std::hypot(f_[1].x - f_[0].x, f_[1].y - f_[0].y); }
    void begin(const MapPlace& place, float win_w, float win_h, float aspect) {
        start_ = minimap::settled(place, win_w, win_h, aspect);
        x0_ = f_[0].x, y0_ = f_[0].y;
        dist0_ = count_ == 2 ? std::max(1.0f, distance()) : 1.0f;
    }

    Finger f_[2];
    int count_ = 0;
    bool tap_ = false;
    MapPlace start_, was_;
    float x0_ = 0, y0_ = 0, dist0_ = 1;
};


// The hidden screen faded out by the game for a while (Spirit Tracks with a letter open): the minimap would be a black
// box over what is read, so it is not drawn. Not for a scene change's short fade, where it would only blink.
class BlankScreen {
public:
    static constexpr int kFrames = 8;
    // One frame drawn; `fade`: the screen's brightness (0 black); `count`: a new game frame. True: leave it out.
    bool frame(float fade, bool count) {
        if (fade > 0.0f) black_ = 0;
        else if (count && black_ < kFrames) black_++;
        return black_ >= kFrames;
    }

private:
    int black_ = 0;
};

// How far a text box lifts the minimap (0, or up: negative), frame by frame. A box closes a few frames after its text is
// known to be gone, so the minimap stays up a little longer and does not come down over the last words.
class TextLift {
public:
    static constexpr int kHold = 8;  // (game frames)
    float frame(float lift, bool game_frame) {
        if (lift < 0) return left_ = kHold, held_ = lift;
        if (left_ > 0 && game_frame) left_--;
        return left_ > 0 ? held_ : 0.0f;
    }

private:
    float held_ = 0;
    int left_ = 0;
};

// A minimap whose default place is the layout's own, not the corner above (the Single layout's, larger, at the
// picture's top right or the train's left): the same drag, pinch, corner resize and thresholds as the other
// layouts' (MapMouse, MapFingers), starting from where it is shown. A tap or click is Swap and leaves the place
// as it was, so an unmoved minimap keeps following the scene (at sea, on the train); a drag commits a custom
// place in the same model and format as the other minimap's, kept apart so the two layouts do not move each other.
class PlacedMap {
public:
    bool active() const { return mouse_.active() || fingers_.active(); }
    bool holds(uint64_t id) const { return fingers_.holds(id); }

    // Where it is drawn: the custom place, kept on screen, or the layout's own.
    static Rect rect(const MapPlace& place, const Rect& own, float win_w, float win_h, float aspect) {
        return place.custom && own.w > 0 ? minimap::rect(place, win_w, win_h, aspect) : own;
    }
    // The place a shown rectangle is, spelled out in the model (its centre, its size against the default's).
    static MapPlace place_of(const Rect& shown, float win_w, float win_h, float aspect) {
        return minimap::clamp(minimap::at(shown.x + shown.w / 2, shown.y + shown.h / 2,
                                          win_h > 0 ? shown.h / (win_h * minimap::kHeight) : 1.0f, win_w, win_h),
                              win_w, win_h, aspect);
    }

    bool finger_down(uint64_t id, float x, float y, const Rect& shown, MapPlace& place, float win_w, float win_h,
                     float aspect) {
        if (mouse_.active()) return false;
        if (!fingers_.active()) {
            if (!shown.contains(x, y) || shown.w <= 0) return false;
            was_ = place;
            if (!place.custom) place = place_of(shown, win_w, win_h, aspect);
        }
        if (fingers_.down(id, x, y, shown, place, win_w, win_h, aspect)) return true;
        place = was_;
        return false;
    }
    MapAction finger_move(uint64_t id, float x, float y, MapPlace& place, float win_w, float win_h, float aspect) {
        return fingers_.move(id, x, y, place, win_w, win_h, aspect);
    }
    MapAction finger_up(uint64_t id, MapPlace& place, float win_w, float win_h, float aspect) {
        const MapAction a = fingers_.up(id, place, win_w, win_h, aspect);
        if (a == MapAction::Swap) place = was_;
        return a;
    }
    void finger_cancel(MapPlace& place) {
        fingers_.cancel(place);
        place = was_;
    }
    bool mouse_down(float x, float y, const Rect& shown, MapPlace& place, float win_w, float win_h, float aspect) {
        if (fingers_.active() || !shown.contains(x, y) || shown.w <= 0) return false;
        was_ = place;
        if (!place.custom) place = place_of(shown, win_w, win_h, aspect);
        if (mouse_.down(x, y, shown, place, win_w, win_h, aspect)) return true;
        place = was_;
        return false;
    }
    MapAction mouse_move(float x, float y, MapPlace& place, float win_w, float win_h, float aspect) {
        return mouse_.move(x, y, place, win_w, win_h, aspect);
    }
    MapAction mouse_up(MapPlace& place) {
        const MapAction a = mouse_.up();
        if (a == MapAction::Swap) place = was_;
        return a;
    }
    void cancel(MapPlace& place) {
        mouse_.cancel(place);
        fingers_.cancel(place);
        if (active()) return;
        place = was_;
    }
    // The wheel on it: sized about its centre, from where it is shown.
    static MapPlace wheeled(const Rect& shown, const MapPlace& place, float factor, float win_w, float win_h,
                            float aspect) {
        return minimap::scaled(place.custom ? place : place_of(shown, win_w, win_h, aspect), factor, win_w, win_h,
                               aspect);
    }

private:
    MapMouse mouse_;
    MapFingers fingers_;
    MapPlace was_;
};

}  // namespace ntr
