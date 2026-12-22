#include "touch_zones.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ntr {

bool VehicleLayout::add(const Zone& z) {
    if (count >= kMaxZones || z.rect.w <= 0 || z.rect.h <= 0) return false;
    zones[size_t(count++)] = z;
    return true;
}

int VehicleLayout::hit(float x, float y) const {
    for (int i = 0; i < count; i++)
        if (zones[size_t(i)].rect.contains(x, y)) return i;
    return -1;
}

int VehicleLayout::find(ZoneKind kind, uint32_t button) const {
    for (int i = 0; i < count; i++)
        if (zones[size_t(i)].kind == kind && (button == 0 || zones[size_t(i)].button == button)) return i;
    return -1;
}

namespace {

Zone area_zone(ZoneKind kind, const Rect& r) {
    Zone z;
    z.kind = kind;
    z.rect = r;
    return z;
}

Zone button_zone(const Rect& r, uint32_t bit, const char* label) {
    Zone z;
    z.kind = ZoneKind::Button;
    z.rect = r;
    z.button = bit;
    z.label = label;
    return z;
}

}  // namespace

VehicleLayout vehicle_layout(VehicleMode mode, float win_w, float win_h, const Rect& touch, const VehicleOverlay& o) {
    VehicleLayout l;
    l.opacity = std::clamp(o.opacity, 0.05f, 1.0f);
    l.touch = touch;
    if (mode == VehicleMode::None || win_w <= 0 || win_h <= 0) return l;
    const float u = std::min(win_w, win_h) * 0.1f * std::clamp(o.scale, 0.5f, 2.0f);
    const float m = 0.25f * u;
    l.ds_px = touch.h > 0 ? touch.h / 192.0f : u / 10.0f;
    const bool have_view = touch.w > 0 && touch.h > 0;
    if (mode != VehicleMode::Train || o.classic_stylus) {
        // The chart, rail map, conversation, ship, or Classic stylus: the stylus alone, as on the DS.
        if (have_view) l.add(area_zone(ZoneKind::DsPassthrough, touch));
        return l;
    }
    // Picture-anchored, never window-anchored: under the picture when the block truly fits there (portrait,
    // Both included), else beside the touch picture itself (never centred on the Both seam), scaled to the
    // picture height when that is smaller. No picture (Top, Single peek) still gets the full controls, so
    // there is no state where the train runs and nothing controls it. Bars are used as they are: a wide rail
    // in the bar when there is one, an edge overlay only when there is nowhere else.
    const float below = have_view ? win_h - (touch.y + touch.h) : 0.0f;
    const bool under = have_view && below >= 4.4f * u;
    float block_h = 4.6f * u;
    if (under) block_h = std::min(block_h, below - m);
    else if (have_view) block_h = std::min(block_h, touch.h);
    block_h = std::max(block_h, std::min(win_h, 2.0f * u));
    const float v = block_h / 4.6f;  // the block's own unit
    float top = under ? touch.y + touch.h + (below - block_h) / 2
                      : (have_view ? touch.y + (touch.h - block_h) / 2 : (win_h - block_h) / 2);
    top = std::clamp(top, 0.0f, std::max(0.0f, win_h - block_h));
    const float rw = 2.0f * u, bw = 2.8f * u;
    Zone rail;
    rail.kind = ZoneKind::ThrottleRail;
    rail.rect = {o.throttle_left ? m : win_w - m - rw, top, rw, block_h};
    rail.notches = 4;
    rail.notch_labels = {"REV", "STOP", "SLOW", "FAST"};
    l.add(rail);
    const float x0 = o.throttle_left ? win_w - m - bw : m;
    const float gap = 0.14f * v, half = (bw - gap) / 2;
    float y = top;
    auto row = [&](float h) { const float at = y; y += h + gap; return at; };
    l.add(button_zone({x0, row(1.05f * v), bw, 1.05f * v}, kVbWhistle, "WHISTLE"));
    const float sw_y = row(1.05f * v);
    l.add(button_zone({x0, sw_y, half, 1.05f * v}, kVbSwitchLeft, "LEFT"));
    l.add(button_zone({x0 + half + gap, sw_y, half, 1.05f * v}, kVbSwitchRight, "RIGHT"));
    const float rm_y = row(0.95f * v);
    l.add(button_zone({x0, rm_y, half, 0.95f * v}, kVbMap, "ROUTE"));
    l.add(button_zone({x0 + half + gap, rm_y, half, 0.95f * v}, kVbMenu, "MENU"));
    l.add(button_zone({x0, y, bw, 0.95f * v}, kVbBoost, "BOOST"));
    if (have_view) l.add(area_zone(ZoneKind::DsPassthrough, touch));
    return l;
}

Rect minimap_clear_of_controls(const Rect& mini, const VehicleLayout& l, const Rect& picture) {
    const auto drawn = [](const Zone& z) {
        return z.kind != ZoneKind::None && z.kind != ZoneKind::Viewport && z.kind != ZoneKind::DsPassthrough;
    };
    const auto touches = [](const Rect& a, const Rect& b) {
        return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
    };
    if (mini.w <= 0 || mini.h <= 0 || picture.w <= 0 || picture.h <= 0) return mini;
    bool over = false;
    for (int i = 0; i < l.count; i++) over |= drawn(l.zones[size_t(i)]) && touches(mini, l.zones[size_t(i)].rect);
    if (!over) return mini;
    // The control columns either side of the picture's middle; the minimap goes between them, on its own side.
    float left_end = picture.x, right_start = picture.x + picture.w;
    for (int i = 0; i < l.count; i++) {
        const Zone& z = l.zones[size_t(i)];
        if (!drawn(z)) continue;
        if (z.rect.x + z.rect.w / 2 < picture.x + picture.w / 2) left_end = std::max(left_end, z.rect.x + z.rect.w);
        else right_start = std::min(right_start, z.rect.x);
    }
    const float m = picture.h * 0.025f;  // (the minimap's own margin, single_screen.hpp)
    const float room = right_start - left_end - 2 * m;
    if (room <= 0) return {};
    Rect r = mini;
    if (r.w > room) r.h *= room / r.w, r.w = room;
    r.x = left_end + m;
    r.y = std::clamp(r.y, picture.y, std::max(picture.y, picture.y + picture.h - r.h));
    return r;
}


// ---- TouchZones ----------------------------------------------------------------------------------------------------

TouchZones::Finger* TouchZones::find(uint64_t id) {
    for (Finger& f : fingers_)
        if (f.used && f.id == id) return &f;
    return nullptr;
}

int TouchZones::notch_at(const Finger& f, float y) const {
    const int n = std::max(1, f.z.notches);
    const float cell = f.z.rect.h / float(n);
    if (cell <= 0) return 0;
    return std::clamp(int(std::floor((f.z.rect.y + f.z.rect.h - y) / cell)), 0, n - 1);
}

void TouchZones::down(uint64_t id, float x, float y, uint64_t ms) {
    if (find(id)) up(id, x, y, ms);  // (a down for a finger thought down: the old touch ended unseen)
    const int zi = layout_.hit(x, y);
    if (zi < 0) return;
    Finger* f = nullptr;
    for (Finger& c : fingers_)
        if (!c.used) {
            f = &c;
            break;
        }
    if (!f) return;
    *f = {};
    f->used = true;
    f->id = id;
    f->zone = zi;
    f->z = layout_.zones[size_t(zi)];
    f->ds_px = std::max(0.01f, layout_.ds_px);
    f->x0 = f->x = x, f->y0 = f->y = y;
    f->t0 = ms;
    switch (f->z.kind) {
        case ZoneKind::ThrottleRail:
            f->notch = notch_at(*f, y);
            out_.throttle = f->notch;
            break;
        case ZoneKind::Button:
            if (f->z.toggle) latched_ ^= f->z.button;
            else out_.pressed |= f->z.button;
            break;
        case ZoneKind::DsPassthrough: {
            bool other = false;
            for (const Finger& c : fingers_)
                if (&c != f && c.used && c.stylus) other = true;
            f->stylus = !other;  // (one stylus: a second finger there does nothing, so the stylus never jumps)
            break;
        }
        default: break;
    }
    update_held();
}

void TouchZones::move(uint64_t id, float x, float y, uint64_t ms) {
    Finger* f = find(id);
    if (!f) return;
    switch (f->z.kind) {
        case ZoneKind::ThrottleRail: {
            const int n = notch_at(*f, y);
            if (n != f->notch) f->notch = n, out_.throttle = n;
            break;
        }
        case ZoneKind::Viewport:
            if (!f->drag) {
                const float d = std::hypot(x - f->x0, y - f->y0) / f->ds_px;
                if (d >= tuning_.tap_ds || ms - f->t0 > tuning_.tap_ms) {
                    f->drag = true;  // (from where it went down: none of the motion is lost)
                    out_.cam_dx += (x - f->x0) / f->ds_px, out_.cam_dy += (y - f->y0) / f->ds_px;
                }
            } else {
                out_.cam_dx += (x - f->x) / f->ds_px, out_.cam_dy += (y - f->y) / f->ds_px;
            }
            break;
        default: break;
    }
    f->x = x, f->y = y;
    update_held();
}

void TouchZones::up(uint64_t id, float x, float y, uint64_t ms) {
    Finger* f = find(id);
    if (!f) return;
    move(id, x, y, ms);
    if (f->z.kind == ZoneKind::Viewport && !f->drag && ms - f->t0 <= tuning_.tap_ms) {
        if (out_.taps < TouchOutput::kMaxTaps) out_.tap_points[size_t(out_.taps)] = {f->x0, f->y0};
        out_.taps = std::min(out_.taps + 1, TouchOutput::kMaxTaps);
        out_.tap_x = f->x0, out_.tap_y = f->y0;  // (where it went down: the point aimed at)
    }
    f->used = false;
    update_held();
}

void TouchZones::cancel(uint64_t id) {
    if (Finger* f = find(id)) f->used = false;
    update_held();
}

void TouchZones::lift() {
    for (Finger& f : fingers_) f.used = false;
    update_held();
}

void TouchZones::clear() {
    for (Finger& f : fingers_) f.used = false;
    out_ = {};
    latched_ = 0;
}

void TouchZones::update_held() {
    out_.buttons = 0;
    out_.stick_x = out_.stick_y = 0;
    out_.stylus = false;
    uint64_t stick_t = 0;
    bool stick_found = false;
    for (const Finger& f : fingers_) {
        if (!f.used) continue;
        if (f.z.kind == ZoneKind::Button && !f.z.toggle) out_.buttons |= f.z.button;
        if (f.z.kind == ZoneKind::DsPassthrough && f.stylus) out_.stylus = true, out_.stylus_x = f.x, out_.stylus_y = f.y;
        if (f.z.kind == ZoneKind::LeftControl && (!stick_found || f.t0 >= stick_t)) {  // (the newest one steers)
            stick_found = true, stick_t = f.t0;
            const float r = std::max(1e-3f, tuning_.stick_ds * f.ds_px);
            float sx = (f.x - f.x0) / r, sy = (f.y - f.y0) / r;
            const float len = std::hypot(sx, sy);
            if (len > 1.0f) sx /= len, sy /= len;
            out_.stick_x = sx, out_.stick_y = sy;
        }
    }
}

TouchOutput TouchZones::take() {
    const TouchOutput o = out_;
    out_.cam_dx = out_.cam_dy = 0;
    out_.throttle = -1;
    out_.taps = 0;
    out_.pressed = 0;
    return o;
}

int TouchZones::fingers() const {
    int n = 0;
    for (const Finger& f : fingers_) n += f.used ? 1 : 0;
    return n;
}

uint32_t TouchZones::held_zones() const {
    uint32_t bits = 0;
    for (const Finger& f : fingers_)
        if (f.used && f.zone >= 0 && f.zone < 32) bits |= 1u << f.zone;
    return bits;
}

int TouchZones::rail_notch() const {
    for (const Finger& f : fingers_)
        if (f.used && f.z.kind == ZoneKind::ThrottleRail) return f.notch;
    return -1;
}

bool TouchZones::stick(float& cx, float& cy, float& x, float& y) const {
    const Finger* best = nullptr;
    for (const Finger& f : fingers_)
        if (f.used && f.z.kind == ZoneKind::LeftControl && (!best || f.t0 >= best->t0)) best = &f;
    if (!best) return false;
    cx = best->x0, cy = best->y0, x = best->x, y = best->y;
    return true;
}

// ---- VehicleTouchLink ----------------------------------------------------------------------------------------------

void VehicleTouchLink::publish(bool on, const TouchZones& z, const TouchOutput& out, const TapDs& tap_ds) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!on) {
        stick_x_ = stick_y_ = cam_dx_ = cam_dy_ = 0;
        buttons_ = pressed_ = 0;
        throttle_ = -1;
        taps_.clear();
        draw_ = {};
        on_ = false;
        return;
    }
    stick_x_ = out.stick_x, stick_y_ = out.stick_y;
    buttons_ = out.buttons;
    pressed_ |= out.pressed;  // edges latch: a down and up between game frames is still a press
    cam_dx_ += out.cam_dx, cam_dy_ += out.cam_dy;
    if (out.throttle >= 0) throttle_ = out.throttle;
    for (int i = 0; i < out.taps && taps_.size() < 16; i++) taps_.push_back(tap_ds[size_t(i)]);
    draw_.layout = z.layout();
    draw_.held_zones = z.held_zones();
    draw_.rail_notch = z.rail_notch();
    draw_.latched = z.latched();
    draw_.stick = z.stick(draw_.stick_cx, draw_.stick_cy, draw_.stick_x, draw_.stick_y);
    on_ = true;
}

bool VehicleTouchLink::take(VehicleRaw& raw) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!on_) return false;
    raw.touch_x = stick_x_, raw.touch_y = stick_y_;
    raw.touch_buttons |= buttons_;
    raw.touch_pressed |= pressed_;
    raw.touch_cam_dx += cam_dx_, raw.touch_cam_dy += cam_dy_;
    if (throttle_ >= 0) raw.throttle = throttle_;
    if (!taps_.empty()) {  // one a frame, each with its own edge and point; the rest wait, none collapse
        raw.touch_buttons |= kVbFire;
        raw.touch_pressed |= kVbFire;
        raw.aim_x = float(taps_.front().first), raw.aim_y = float(taps_.front().second), raw.aim_valid = true;
        taps_.pop_front();
    }
    cam_dx_ = cam_dy_ = 0;
    throttle_ = -1;
    pressed_ = 0;
    return true;
}

bool VehicleTouchLink::drawn(VehicleDraw& d) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!on_) return false;
    d = draw_;
    return true;
}

// ---- drawing -------------------------------------------------------------------------------------------------------

namespace {

uint32_t with_alpha(uint32_t rgb, float a) {
    return (uint32_t(std::clamp(a, 0.0f, 1.0f) * 255.0f + 0.5f) << 24) | (rgb & 0xFFFFFFu);
}

float corner(const Rect& r) { return std::clamp(0.16f * std::min(r.w, r.h), 6.0f, 22.0f); }
float edge_w(const Rect& r) { return std::clamp(0.025f * std::min(r.w, r.h), 1.5f, 3.0f); }
float strong_w(const Rect& r) { return std::clamp(0.045f * std::min(r.w, r.h), 2.5f, 5.0f); }
Rect inset(const Rect& r, float by) { return {r.x + by, r.y + by, std::max(0.0f, r.w - 2 * by), std::max(0.0f, r.h - 2 * by)}; }

}  // namespace

void draw_vehicle_layout(const VehicleDraw& d, const VehicleHud& hud, const VehiclePainter& paint) {
    const VehicleLayout& l = d.layout;
    const float a = l.opacity;
    // "Chart and rail", the menu's own look (menu_detail.hpp, which is not for other files, so the values are
    // copied here): ink navy panels, a brass accent, a signal's green. The player's opacity is the idle
    // panel's; a state being shown is a little more solid, as it always was.
    constexpr uint32_t kPanel = 0x121A22, kMuted = 0xA9B8C4, kText = 0xEDF2F5, kBrass = 0xE8B84B, kInk = 0x161106,
                       kSignal = 0x8FD07A, kDanger = 0xFF8A7A, kDivider = 0x2E4356;
    const float lit = std::min(1.0f, a + 0.2f), words = std::min(1.0f, a + 0.3f);
    const int rail_gear = hud.valid ? hud.gear + 1 : -1;
    const int rail_target = hud.valid ? hud.target_gear + 1 : -1;
    for (int i = 0; i < l.count; i++) {
        const Zone& z = l.zones[size_t(i)];
        const bool held = ((d.held_zones >> i) & 1u) || (z.toggle && (d.latched & z.button));
        const Rect& r = z.rect;
        if (z.kind == ZoneKind::Button) {
            const bool queued = hud.valid && ((z.button == kVbSwitchLeft && hud.queued_switch < 0) ||
                                              (z.button == kVbSwitchRight && hud.queued_switch > 0));
            if (held) {
                paint.round(r, corner(r), with_alpha(kBrass, lit), 0);
            } else {
                paint.round(r, corner(r), with_alpha(kPanel, a), 0);
                paint.round(r, corner(r), with_alpha(queued ? kBrass : kMuted, queued ? words : a * 0.85f),
                            queued ? strong_w(r) : edge_w(r));
            }
            if (queued && !held) {  // chosen ahead: a short brass bar under the word, well inside the button
                const float bh = std::clamp(r.h * 0.06f, 3.0f, 7.0f), bw = r.w * 0.36f;
                const Rect bar{r.x + (r.w - bw) / 2, r.y + r.h - std::max(6.0f, r.h * 0.12f) - bh, bw, bh};
                paint.round(bar, bh / 2, with_alpha(kBrass, words), 0);
            }
            if (!z.label.empty())
                paint.label(r, r.h * 0.34f, z.label,
                            with_alpha(held ? kInk : queued ? kBrass : kText, words));
        } else if (z.kind == ZoneKind::ThrottleRail) {
            paint.round(r, corner(r), with_alpha(kPanel, a), 0);
            paint.round(r, corner(r), with_alpha(kMuted, a * 0.85f), edge_w(r));
            const int n = std::max(1, z.notches);
            const float cell = r.h / float(n), line = std::clamp(cell * 0.02f, 1.0f, 3.0f);
            for (int k = 1; k < n; k++)  // thin dividers between the notches, stopped short of the edges
                paint.fill({r.x + r.w * 0.10f, r.y + float(k) * cell - line / 2, r.w * 0.80f, line},
                           with_alpha(kDivider, words));
            for (int k = 0; k < n; k++) {
                const Rect c{r.x, r.y + r.h - float(k + 1) * cell, r.w, cell};
                // One state a notch, in the old order: the finger on it, the gear the train is in, the gear
                // asked for, reverse armed by the detent.
                uint32_t word = kMuted;
                const Rect chip = inset(c, std::clamp(0.07f * std::min(c.w, c.h), 3.0f, 10.0f));
                const float cr = std::clamp(0.14f * std::min(chip.w, chip.h), 5.0f, 16.0f);
                if (k == d.rail_notch) {
                    paint.round(chip, cr, with_alpha(kBrass, lit), 0);
                    word = kInk;
                } else if (k == rail_gear) {
                    paint.round(chip, cr, with_alpha(kSignal, lit), 0);
                    word = kInk;
                } else if (k == rail_target) {
                    paint.round(chip, cr, with_alpha(kBrass, words), strong_w(c));
                    word = kBrass;
                } else if (k == 0 && hud.valid && hud.reverse_armed) {
                    paint.round(chip, cr, with_alpha(kDanger, words), strong_w(c));
                    word = kDanger;
                }
                const char* s = k < int(z.notch_labels.size()) ? z.notch_labels[size_t(k)] : nullptr;
                if (s) paint.label(c, cell * 0.30f, s, with_alpha(word, words));
            }
        }
    }
    if (d.stick) {  // the floating stick: a ring at its centre, a knob at the finger
        const float r = TouchTuning{}.stick_ds * l.ds_px, t = std::max(2.0f, r * 0.08f);
        paint.round({d.stick_cx - r, d.stick_cy - r, 2 * r, 2 * r}, r, with_alpha(kMuted, a * 0.8f), t);
        float kx = d.stick_x - d.stick_cx, ky = d.stick_y - d.stick_cy;
        const float len = std::hypot(kx, ky);
        if (len > r) kx = kx / len * r, ky = ky / len * r;
        const float k = r * 0.35f;
        paint.round({d.stick_cx + kx - k, d.stick_cy + ky - k, 2 * k, 2 * k}, k, with_alpha(kBrass, lit), 0);
    }
}

}  // namespace ntr
