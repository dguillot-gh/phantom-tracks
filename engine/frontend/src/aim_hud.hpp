// What the touch screen's pointers look like, drawn over the game (both games): Button actions' pointer (pointer.hpp)
// and, with the item-aware aiming (item_aim.hpp), the item's reticle, its aim line, range and path. Made of
// GlPresenter::fill rectangles only, placed through from_ds (layout.hpp) on the bottom screen as shown - whatever the
// window's shape, the layout (one screen, both, a second display), stretched or not, 4:3 or any widescreen width.
#pragma once

#include "layout.hpp"
#include "target_hud.hpp"

namespace ntr {

class GlPresenter;

// The item-aware aiming's marks for one frame, in DS pixels of the touch screen (0..255 x 0..191: the game's world,
// which the widescreen margins only widen). Plain data: ItemAim fills it, draw_aim_hud draws it.
struct AimHud {
    static constexpr int kTrail = 48;
    bool shown = false;
    float x = 128, y = 96;  // the reticle: the pen, or where it would go down
    bool down = false;      // the pen is on the screen (the reticle drawn solid)
    bool lag = false;       // the pen catches up with where it is wanted (a faint mark there)
    float lag_x = 0, lag_y = 0;
    bool far_on = false;    // the line goes on past the reticle to here, the mark drawn there (y above 0: over a top screen
    float far_x = 0, far_y = 0;  // joined to this one)
    bool line = false;      // a dotted aim line from here to the reticle
    float line_x = 0, line_y = 0;
    bool ring = false;      // the item's reach around here
    float ring_x = 0, ring_y = 0, ring_r = 0;
    bool mark = false;      // a stroke's start held (a tightrope's first peg)
    float mark_x = 0, mark_y = 0;
    int trail = 0;          // the path drawn so far (oldest first)
    float trail_x[kTrail] = {}, trail_y[kTrail] = {};
};

// Button actions' pointer: a ring with a dot, dark edged, at (x, y) on the touch screen drawn at `bottom` (`extra`:
// its wide pixels each side; x in -extra..255 + extra, DS pixels). At an edge it is drawn just inside the picture.
// `within`: kept inside this instead (a view joined above it).
void draw_reticle(GlPresenter& gl, const Rect& bottom, int extra, float x, float y, const Rect* within = nullptr);
// Vehicle cannon crosshair: distinct from draw_reticle's stylus ring (four outer ticks around an open centre, warm
// amber over a dark outline) at (x, y) on the touch screen drawn at `bottom` (`extra` as above).
void draw_cannon_reticle(GlPresenter& gl, const Rect& bottom, int extra, float x, float y, bool on_target = false);
// What Link is locked on to: four corners round its middle (x, y) and an arrow over its head (tx, ty), `extra` as above;
// `beat` 0 to 1 moves the arrow.
void draw_lock_mark(GlPresenter& gl, const Rect& bottom, int extra, float x, float y, float tx, float ty, float beat);
// The item-aware aiming's marks (above), on the touch screen drawn at `bottom` (`extra` as above).
void draw_aim_hud(GlPresenter& gl, const Rect& bottom, int extra, const AimHud& hud);
// Target selection marks (target_hud.hpp), drawn with GlPresenter::fill rectangles.
void draw_target_hud(GlPresenter& gl, const Rect& bottom, int extra, const TargetHudState& state);

}  // namespace ntr
