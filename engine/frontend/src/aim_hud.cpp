#include "aim_hud.hpp"

#include <algorithm>
#include <cmath>

#include "gl_present.hpp"

namespace ntr {

void draw_reticle(GlPresenter& gl, const Rect& bottom, int extra, float x, float y) {
    float cx = 0, cy = 0;
    from_ds(bottom, extra, x, y, cx, cy);
    const float u = std::max(1.0f, bottom.h / 192.0f);  // one DS pixel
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

void draw_cannon_reticle(GlPresenter& gl, const Rect& bottom, int extra, float x, float y) {
    float cx = 0, cy = 0;
    from_ds(bottom, extra, x, y, cx, cy);
    const float u = std::max(1.0f, bottom.h / 192.0f);  // one DS pixel
    const float inner = 3.5f * u, len = 6.0f * u;
    const float t_bg = 3.0f * u, t_fg = 1.2f * u;
    const uint32_t bg = 0xC8000000u, fg = 0xFFFFD050u;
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
    if (hud.line) dotted(gl, bottom, extra, hud.line_x, hud.line_y, hud.x, hud.y, 6.0f, 0xC0FFFFFFu);
    for (int i = 0; i < hud.trail; i++) dot(gl, bottom, extra, hud.trail_x[i], hud.trail_y[i], 2.0f, 0xD0FFE070u);
    if (hud.mark) {
        dot(gl, bottom, extra, hud.mark_x, hud.mark_y, 4.0f, 0xFFFFE070u);
        dotted(gl, bottom, extra, hud.mark_x, hud.mark_y, hud.x, hud.y, 4.0f, 0xD0FFE070u);
    }
    if (hud.lag) dot(gl, bottom, extra, hud.lag_x, hud.lag_y, 2.0f, 0x80FFFFFFu);
    draw_reticle(gl, bottom, extra, hud.x, hud.y);
    if (hud.down) dot(gl, bottom, extra, hud.x, hud.y, 3.0f, 0xFFFFE070u);  // (the pen on the screen: a gold centre)
}

}  // namespace ntr
