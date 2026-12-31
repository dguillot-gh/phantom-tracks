#include "aim_hud.hpp"

#include <algorithm>
#include <cmath>

#include "gl_present.hpp"

namespace ntr {

void draw_reticle(GlPresenter& gl, const Rect& bottom, int extra, float x, float y, const Rect* within) {
    float cx = 0, cy = 0;
    from_ds(bottom, extra, x, y, cx, cy);
    const float u = std::max(1.0f, bottom.h / 192.0f);  // one DS pixel
    keep_inside(within ? *within : bottom, 6.0f * u, cx, cy);  // (at the very edge too: the whole mark is seen)
    auto ring = [&](float r, float t, uint32_t argb) {
        gl.fill({cx - r, cy - r, 2 * r, t}, argb);
        gl.fill({cx - r, cy + r - t, 2 * r, t}, argb);
        gl.fill({cx - r, cy - r, t, 2 * r}, argb);
        gl.fill({cx + r - t, cy - r, t, 2 * r}, argb);
    };
    ring(6.0f * u, 3.0f * u, 0xC0000000u);
    ring(5.0f * u, 1.0f * u, 0xFFFFFFFFu);
    gl.fill({cx - 1.5f * u, cy - 1.5f * u, 3.0f * u, 3.0f * u}, 0xC0000000u);
    gl.fill({cx - 0.5f * u, cy - 0.5f * u, 1.0f * u, 1.0f * u}, 0xFFFFFFFFu);
}

void draw_lock_mark(GlPresenter& gl, const Rect& bottom, int extra, float x, float y, float tx, float ty, float beat) {
    float cx = 0, cy = 0, ax = 0, ay = 0;
    from_ds(bottom, extra, x, y, cx, cy), from_ds(bottom, extra, tx, ty, ax, ay);
    const float u = std::max(1.0f, bottom.h / 192.0f);  // one DS pixel
    const uint32_t bg = 0xC8000000u, fg = 0xFFFFC020u;
    const float r = 11.0f * u, len = 5.0f * u;
    for (const float t : {2.6f * u, 1.2f * u}) {  // (its dark edge, then the corner)
        const float o = (t - 1.2f * u) / 2, l = len + 2 * o;
        const uint32_t argb = t > 2.0f * u ? bg : fg;
        for (const float sx : {-1.0f, 1.0f})
            for (const float sy : {-1.0f, 1.0f}) {
                const float px = cx + sx * r, py = cy + sy * r;
                gl.fill({sx < 0 ? px - o : px + o - l, sy < 0 ? py - o : py + o - t, l, t}, argb);
                gl.fill({sx < 0 ? px - o : px + o - t, sy < 0 ? py - o : py + o - l, t, l}, argb);
            }
    }
    // (kept inside the picture: the head may be over its top)
    ay = std::max(ay - 3.0f * u * beat, bottom.y + 9.0f * u);
    ax = std::clamp(ax, bottom.x + 7.0f * u, bottom.x + bottom.w - 7.0f * u);
    gl.triangle(ax - 6.5f * u, ay - 8.5f * u, ax + 6.5f * u, ay - 8.5f * u, ax, ay + 1.5f * u, bg);
    gl.triangle(ax - 4.5f * u, ay - 7.4f * u, ax + 4.5f * u, ay - 7.4f * u, ax, ay - 0.6f * u, fg);
}

void draw_cannon_reticle(GlPresenter& gl, const Rect& bottom, int extra, float x, float y, bool on_target) {
    float cx = 0, cy = 0;
    from_ds(bottom, extra, x, y, cx, cy);
    const float u = std::max(1.0f, bottom.h / 192.0f);  // one DS pixel
    const float inner = 3.5f * u, len = 6.0f * u;
    const float t_bg = 3.0f * u, t_fg = 1.2f * u;
    const uint32_t bg = 0xC8000000u, fg = on_target ? 0xFFFF6A20u : 0xFFFFD050u;  // (orange: on a target)
    // Four outer crosshair ticks (horizontal and vertical), leaving the centre open so targets stay visible.
    gl.fill({cx - inner - len - u, cy - 0.5f * t_bg, len + 2 * u, t_bg}, bg);
    gl.fill({cx + inner - u, cy - 0.5f * t_bg, len + 2 * u, t_bg}, bg);
    gl.fill({cx - 0.5f * t_bg, cy - inner - len - u, t_bg, len + 2 * u}, bg);
    gl.fill({cx - 0.5f * t_bg, cy + inner - u, t_bg, len + 2 * u}, bg);
    gl.fill({cx - inner - len, cy - 0.5f * t_fg, len, t_fg}, fg);
    gl.fill({cx + inner, cy - 0.5f * t_fg, len, t_fg}, fg);
    gl.fill({cx - 0.5f * t_fg, cy - inner - len, t_fg, len}, fg);
    gl.fill({cx - 0.5f * t_fg, cy + inner, t_fg, len}, fg);
    // Small bright centre pip.
    gl.fill({cx - 1.5f * u, cy - 1.5f * u, 3.0f * u, 3.0f * u}, bg);
    gl.fill({cx - 0.5f * u, cy - 0.5f * u, 1.0f * u, 1.0f * u}, 0xFFFFFFFFu);
}

namespace {
// A small square of `size` DS pixels centred on (x, y), dark edged.
void dot(GlPresenter& gl, const Rect& bottom, int extra, float x, float y, float size, uint32_t argb) {
    float cx = 0, cy = 0;
    from_ds(bottom, extra, x, y, cx, cy);
    const float u = std::max(1.0f, bottom.h / 192.0f), h = 0.5f * size * u;
    gl.fill({cx - h - 0.5f * u, cy - h - 0.5f * u, 2 * h + u, 2 * h + u}, 0x80000000u);
    gl.fill({cx - h, cy - h, 2 * h, 2 * h}, argb);
}
// Dots every `gap` DS pixels from (x0, y0) to (x1, y1), the ends left out.
void dotted(GlPresenter& gl, const Rect& bottom, int extra, float x0, float y0, float x1, float y1, float gap,
            uint32_t argb) {
    const float d = std::hypot(x1 - x0, y1 - y0);
    const int n = int(d / gap);
    for (int i = 1; i < n && i < 64; i++) {
        const float t = float(i) / float(n);
        dot(gl, bottom, extra, x0 + (x1 - x0) * t, y0 + (y1 - y0) * t, 1.5f, argb);
    }
}
}  // namespace

void draw_aim_hud(GlPresenter& gl, const Rect& bottom, int extra, const AimHud& hud) {
    if (!hud.shown) return;
    if (hud.ring && hud.ring_r > 1.0f) {  // (the reach: dots around it, one every 8 pixels or so)
        const int n = std::clamp(int(6.2831853f * hud.ring_r / 8.0f), 12, 64);
        for (int i = 0; i < n; i++) {
            const float a = 6.2831853f * float(i) / float(n);
            const float x = hud.ring_x + std::cos(a) * hud.ring_r, y = hud.ring_y + std::sin(a) * hud.ring_r;
            if (x >= 0 && x <= 255 && y >= 0 && y <= 191) dot(gl, bottom, extra, x, y, 1.0f, 0x60FFFFFFu);
        }
    }
    if (hud.far_on) dotted(gl, bottom, extra, hud.line_x, hud.line_y, hud.far_x, hud.far_y, 6.0f, 0xC0FFFFFFu);
    else if (hud.line) dotted(gl, bottom, extra, hud.line_x, hud.line_y, hud.x, hud.y, 6.0f, 0xC0FFFFFFu);
    for (int i = 0; i < hud.trail; i++) dot(gl, bottom, extra, hud.trail_x[i], hud.trail_y[i], 2.0f, 0xD0FFE070u);
    if (hud.mark) {
        dot(gl, bottom, extra, hud.mark_x, hud.mark_y, 4.0f, 0xFFFFE070u);
        dotted(gl, bottom, extra, hud.mark_x, hud.mark_y, hud.x, hud.y, 4.0f, 0xD0FFE070u);
    }
    if (hud.lag) dot(gl, bottom, extra, hud.lag_x, hud.lag_y, 2.0f, 0x80FFFFFFu);
    if (hud.far_on) {
        const Rect both{bottom.x, bottom.y - bottom.h, bottom.w, bottom.h * 2};
        draw_reticle(gl, bottom, extra, hud.far_x, hud.far_y, &both);
        if (hud.down) dot(gl, bottom, extra, hud.far_x, hud.far_y, 3.0f, 0xFFFFE070u);
        return;
    }
    draw_reticle(gl, bottom, extra, hud.x, hud.y);
    if (hud.down) dot(gl, bottom, extra, hud.x, hud.y, 3.0f, 0xFFFFE070u);  // (the pen on the screen: a gold centre)
}

void draw_target_hud(GlPresenter& gl, const Rect& bottom, int extra, const TargetHudState& state) {
    if (!state.visible) return;
    TargetHudDrawList dl;
    build_target_hud(state, {bottom.x, bottom.y, bottom.w, bottom.h, extra}, dl);
    auto pack_argb = [](const TargetHudColor& c) -> uint32_t {
        const auto ch = [](float v) { return uint32_t(std::clamp(int(std::lround(v * 255.0f)), 0, 255)); };
        return (ch(c.a) << 24) | (ch(c.r) << 16) | (ch(c.g) << 8) | ch(c.b);
    };
    // (only on the picture: a mark at its top or bottom edge would go on into a black bar)
    const auto fill = [&](float x, float y, float w, float h, uint32_t argb) {
        const float top = std::max(y, float(bottom.y)), end = std::min(y + h, float(bottom.y + bottom.h));
        if (end > top) gl.fill({x, top, w, end - top}, argb);
    };
    for (const auto& l : dl.lines) {
        const float dx = l.x1 - l.x0, dy = l.y1 - l.y0;
        const float len = std::hypot(dx, dy);
        if (len < 1.0f) continue;
        const float step = std::max(2.0f, l.thickness * 1.4f);
        const int n = std::clamp(int(len / step), 1, 96);
        const uint32_t argb = pack_argb(l.color);
        const float sz = std::max(1.5f, l.thickness);
        for (int i = 0; i <= n; ++i) {
            const float t = float(i) / float(n);
            const float px = l.x0 + dx * t - sz * 0.5f;
            const float py = l.y0 + dy * t - sz * 0.5f;
            fill(px, py, sz, sz, argb);
        }
    }
    for (const auto& q : dl.quads) {
        fill(q.x, q.y, q.w, q.h, pack_argb(q.color));
    }
}

}  // namespace ntr
