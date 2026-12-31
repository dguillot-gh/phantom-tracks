// Drawing for the radial Item/Potion Quick-Wheel and native Save dialog / toast (quick_wheel_draw.hpp).
#include "quick_wheel_draw.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

#include "gl_present.hpp"
#include "tr.hpp"

namespace ntr {

namespace {

uint32_t argb(uint8_t a, uint8_t r, uint8_t g, uint8_t b) {
    return (uint32_t(a) << 24) | (uint32_t(r) << 16) | (uint32_t(g) << 8) | uint32_t(b);
}

void draw_card(GlPresenter& gl, float x, float y, float w, float h, float radius, uint32_t bg, uint32_t border,
               float border_w) {
    const Rect r{x, y, w, h};
    gl.round_rect(r, radius, bg, 0.0f);
    if (border_w > 0.0f) gl.round_rect(r, radius, border, border_w);
}

// At 640 x 360 and up as designed; a smaller window gets it smaller, never past its edges.
float overlay_scale(int win_w, int win_h) {
    const float fit = std::min(float(win_w) / 400.0f, float(win_h) / 280.0f);  // (the wheel's own size and a margin)
    return std::min(fit, std::clamp(std::min(float(win_w) / 640.0f, float(win_h) / 360.0f), 1.0f, 3.0f));
}

struct SaveLayout {
    float x = 0, y = 0, w = 0, h = 0;
    float save_x = 0, save_y = 0, btn_w = 0, btn_h = 0;
    float cancel_x = 0, cancel_y = 0;
    float scale = 1.0f;
};

SaveLayout save_layout(int win_w, int win_h) {
    SaveLayout l;
    l.scale = overlay_scale(win_w, win_h);
    l.w = 296.0f * l.scale;
    l.h = 114.0f * l.scale;
    l.x = (float(win_w) - l.w) * 0.5f;
    l.y = (float(win_h) - l.h) * 0.5f;
    l.btn_w = 108.0f * l.scale;
    l.btn_h = 32.0f * l.scale;
    const float gap = 18.0f * l.scale;
    const float bx = l.x + (l.w - (l.btn_w * 2.0f + gap)) * 0.5f;
    const float by = l.y + l.h - l.btn_h - 18.0f * l.scale;
    l.save_x = bx;
    l.save_y = by;
    l.cancel_x = bx + l.btn_w + gap;
    l.cancel_y = by;
    return l;
}

}  // namespace

void draw_quick_wheel_plain(GlPresenter& gl, int win_w, int win_h, const QuickWheel& wheel,
                            const std::vector<QuickWheelSlot>& slots) {
    if (!wheel.is_open() || slots.empty() || win_w <= 0 || win_h <= 0) return;
    gl.fill({0, 0, float(win_w), float(win_h)}, argb(140, 10, 8, 5));
    const int n = int(slots.size());
    const QuickWheelLayout l = QuickWheelLayout::at(win_w, win_h, n);
    for (int i = 0; i < n; i++) {
        const QuickWheelSlot& s = slots[size_t(i)];
        const bool on = i == wheel.selected();
        float x, y;
        l.slot_center(i, n, x, y);
        draw_card(gl, x - l.icon * 0.5f, y - l.icon * 0.5f, l.icon, l.icon, 6.0f * l.scale, argb(230, 42, 36, 26),
                  on ? argb(255, 255, 214, 64) : argb(240, 184, 153, 92), (on ? 2.5f : 1.2f) * l.scale);
        const std::string name = say(s.name), word = ui_korean() ? name : name.substr(0, name.find(' '));
        gl.ui_text(x, y, 9.0f * l.scale, word, argb(255, 250, 242, 224), 1);
        if (s.count >= 0) gl.ui_text(x, y + l.icon * 0.32f, 9.0f * l.scale, std::to_string(s.count), argb(255, 209, 235, 255), 1);
    }
    const int sel = wheel.selected();
    if (sel >= 0 && sel < n) gl.ui_text(l.cx, l.cy, 15.0f * l.scale, say(slots[size_t(sel)].name), argb(255, 255, 242, 184), 1);
}

void draw_save_overlay(GlPresenter& gl, int win_w, int win_h, const SaveFlow& flow) {
    if (win_w <= 0 || win_h <= 0) return;

    if (flow.dialog_open()) {
        gl.round_rect(Rect{0.0f, 0.0f, float(win_w), float(win_h)}, 0.0f, argb(120, 0, 0, 0), 0.0f);
        const SaveLayout l = save_layout(win_w, win_h);
        draw_card(gl, l.x, l.y, l.w, l.h, 8.0f * l.scale,
                  argb(246, 36, 28, 20), argb(255, 217, 184, 97), 2.0f * l.scale);
        const std::string detail = say(flow.detail());
        gl.ui_text(l.x + l.w * 0.5f, l.y + (detail.empty() ? 32.0f : 24.0f) * l.scale, 16.0f * l.scale, say(flow.question()),
                   argb(255, 255, 245, 220), 1);
        if (!detail.empty())
            gl.ui_text(l.x + l.w * 0.5f, l.y + 45.0f * l.scale, 11.0f * l.scale, detail, argb(255, 214, 200, 168), 1);

        const bool save_sel = flow.choice() == 0;
        draw_card(gl, l.save_x, l.save_y, l.btn_w, l.btn_h, 6.0f * l.scale,
                  save_sel ? argb(246, 86, 72, 28) : argb(240, 52, 42, 30),
                  save_sel ? argb(255, 255, 220, 76) : argb(255, 166, 148, 97),
                  (save_sel ? 2.2f : 1.0f) * l.scale);
        gl.ui_text(l.save_x + l.btn_w * 0.5f, l.save_y + l.btn_h * 0.5f, 15.0f * l.scale, say(flow.yes()),
                   argb(255, 255, 245, 214), 1);

        const bool cancel_sel = flow.choice() == 1;
        draw_card(gl, l.cancel_x, l.cancel_y, l.btn_w, l.btn_h, 6.0f * l.scale,
                  cancel_sel ? argb(246, 86, 72, 28) : argb(240, 52, 42, 30),
                  cancel_sel ? argb(255, 255, 220, 76) : argb(255, 166, 148, 97),
                  (cancel_sel ? 2.2f : 1.0f) * l.scale);
        gl.ui_text(l.cancel_x + l.btn_w * 0.5f, l.cancel_y + l.btn_h * 0.5f, 15.0f * l.scale, say("Cancel"),
                   argb(255, 255, 245, 214), 1);
        return;
    }

    if (flow.toast_visible()) {
        const float scale = overlay_scale(win_w, win_h);
        const float tw = 168.0f * scale;
        const float th = 34.0f * scale;
        const float tx = (float(win_w) - tw) * 0.5f;
        const float ty = 22.0f * scale;
        const bool ok = flow.state() == SaveFlow::State::Done;
        draw_card(gl, tx, ty, tw, th, 7.0f * scale,
                  ok ? argb(236, 26, 62, 32) : argb(236, 68, 26, 26),
                  ok ? argb(255, 140, 235, 140) : argb(255, 230, 115, 90),
                  std::max(1.0f, scale));
        gl.ui_text(tx + tw * 0.5f, ty + th * 0.5f, 15.0f * scale, say(flow.toast_text()),
                   argb(255, 255, 250, 235), 1);
    }
}

int save_dialog_hit_test(int win_w, int win_h, int px, int py) {
    const SaveLayout l = save_layout(win_w, win_h);
    if (float(px) >= l.save_x && float(px) < l.save_x + l.btn_w &&
        float(py) >= l.save_y && float(py) < l.save_y + l.btn_h) {
        return 0;
    }
    if (float(px) >= l.cancel_x && float(px) < l.cancel_x + l.btn_w &&
        float(py) >= l.cancel_y && float(py) < l.cancel_y + l.btn_h) {
        return 1;
    }
    return -1;
}

}  // namespace ntr
