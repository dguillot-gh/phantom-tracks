// The quick wheel's logic (quick_wheel.hpp).
#include "quick_wheel.hpp"

#include <algorithm>
#include <cmath>

#include "ntr/runtime.hpp"

namespace ntr {

namespace {
constexpr float kTwoPi = 6.28318530717958647692f;
}  // namespace

QuickWheelLayout QuickWheelLayout::at(int win_w, int win_h, int count) {
    QuickWheelLayout l;
    const float w = float(win_w), h = float(win_h);
    // The whole ring, pictures and their frames, is 320 across at scale 1 and always fits the window.
    l.scale = std::clamp(std::min(w, h) / 330.0f, 0.3f, 4.0f);
    l.cx = w * 0.5f, l.cy = h * 0.5f;
    l.radius = 122.0f * l.scale;
    // (as large as the ring has room for)
    const float room = count > 1 ? 2.0f * 122.0f * std::sin(kTwoPi * 0.5f / float(count)) - 8.0f : 56.0f;
    l.icon = std::clamp(room, 30.0f, 56.0f) * l.scale;
    return l;
}

void QuickWheelLayout::slot_center(int i, int count, float& x, float& y) const {
    const float ang = kTwoPi * float(i) / float(std::max(count, 1));
    x = cx + std::sin(ang) * radius, y = cy - std::cos(ang) * radius;
}

int QuickWheelLayout::slot_at(float x, float y, int count) const {
    int best = -1;
    float best_d = icon * 0.62f;  // (a little past the picture: for a finger)
    for (int i = 0; i < count; i++) {
        float sx, sy;
        slot_center(i, count, sx, sy);
        if (const float d = std::hypot(x - sx, y - sy); d <= best_d) best = i, best_d = d;
    }
    return best;
}

void QuickWheel::open(const std::vector<QuickWheelSlot>& slots, bool tapped) {
    close();
    if (slots.empty()) return;
    open_ = true, staying_ = tapped, chose_ = false, was_held_ = !tapped, selected_ = 0;
    for (size_t i = 0; i < slots.size(); i++)
        if (slots[i].equipped) selected_ = int(i);
}

int QuickWheel::pick_wedge(float dx, float dy, int count, float deadzone) {
    if (count <= 0) return -1;
    if (std::hypot(dx, dy) < deadzone) return -1;
    // Angle clockwise from straight up (0 = -Y, pi/2 = +X, pi = +Y, 3pi/2 = -X).
    float ang = std::atan2(dx, -dy);
    if (ang < 0.0f) ang += kTwoPi;
    const float sector = kTwoPi / float(count);
    // Offset by half a sector so wedge 0 is centered at 12 o'clock.
    return int(std::floor((ang + sector * 0.5f) / sector)) % count;
}

QuickWheelOut QuickWheel::take(const std::vector<QuickWheelSlot>& slots) {
    QuickWheelOut out;
    const QuickWheelSlot& s = slots[size_t(selected_)];
    out.action = s.is_potion ? QuickWheelAction::DrinkPotion : QuickWheelAction::Equip;
    out.slot_index = selected_, out.item_id = s.id, out.potion_slot = s.potion_slot;
    close();
    return out;
}

QuickWheelOut QuickWheel::step(const In& in, const std::vector<QuickWheelSlot>& slots) {
    if (!open_) return {};
    const int n = int(slots.size());
    if (n == 0 || in.cancel) {
        close();
        return {};
    }
    selected_ = std::clamp(selected_, 0, n - 1);
    if (in.turn) selected_ = (selected_ + (in.turn > 0 ? 1 : n - 1)) % n, chose_ = true;
    // (the stick springs back before the button is let go: what it last pointed at stays chosen)
    if (const int w = pick_wedge(in.aim_x, in.aim_y, n); w >= 0) selected_ = w, chose_ = true;
    if (in.point >= 0 && in.point < n) selected_ = in.point, chose_ = true;
    if (in.press) {
        if (in.press_slot >= 0 && in.press_slot < n) {
            selected_ = in.press_slot;
            return take(slots);
        }
        close();
        return {};
    }
    if (in.accept) return take(slots);
    const bool let_go = was_held_ && !in.hold, pressed = !was_held_ && in.hold;
    was_held_ = in.hold;
    if (staying_) {
        if (pressed) close();  // (the button again)
    } else if (let_go) {
        if (chose_) return take(slots);
        if (in.ms <= kTapMs) staying_ = true;
        else close();
    }
    return {};
}

int QuickWheel::quick_cycle(const std::vector<QuickWheelSlot>& slots, int current_item_id, int dir) {
    std::vector<int> items;
    int cur = -1;
    for (const QuickWheelSlot& s : slots) {
        if (s.is_potion) continue;
        if (s.id == current_item_id) cur = int(items.size());
        items.push_back(s.id);
    }
    const int n = int(items.size());
    if (dir == 0 || n == 0 || (n == 1 && cur == 0)) return -1;
    if (cur < 0) return items[dir > 0 ? 0 : size_t(n - 1)];
    return items[size_t((cur + (dir > 0 ? 1 : n - 1)) % n)];
}

int QuickWheel::item_key_equip(const std::vector<QuickWheelSlot>& slots, int current_item_id, int requested_item_id) {
    if (requested_item_id < 0 || requested_item_id == current_item_id) return -1;
    for (const QuickWheelSlot& s : slots) {
        if (s.is_potion) continue;
        if (s.id == requested_item_id) return requested_item_id;
    }
    return -1;
}

QuickWheel::In QuickWheelInput::step(const Raw& raw, const QuickWheelLayout& layout, int count) {
    QuickWheel::In in;
    const uint32_t now = raw.held | raw.dpad, down = raw.pressed | (now & ~last_);
    last_ = now | raw.pressed;  // (a press seen before its button reads as held is not a second one)
    in.ms = raw.ms, in.hold = raw.button;
    in.accept = (down & KeyA) != 0;
    in.cancel = raw.back || (down & KeyB) != 0;
    in.turn = ((down & (KeyRight | KeyDown)) ? 1 : 0) - ((down & (KeyLeft | KeyUp)) ? 1 : 0);
    left_rested_ |= std::hypot(raw.left_x, raw.left_y) < 0.3f;
    right_rested_ |= std::hypot(raw.right_x, raw.right_y) < 0.3f;
    if (left_rested_) in.aim_x = raw.left_x, in.aim_y = raw.left_y;
    if (right_rested_ && std::hypot(raw.right_x, raw.right_y) >= QuickWheel::kDeadzone)
        in.aim_x = raw.right_x, in.aim_y = raw.right_y;
    if (raw.moved) in.point = layout.slot_at(raw.x, raw.y, count);
    if (raw.press) in.press = true, in.press_slot = layout.slot_at(raw.x, raw.y, count);
    return in;
}

DpadHold::Out DpadHold::step(uint32_t dpad, bool may) {
    Out out;
    const uint32_t down = dpad & ~last_;
    last_ = dpad;
    if (!may) {
        side_ = 0;
        return out;
    }
    if (down) side_ = 0;  // (another direction: the first is given up)
    if (down == KeyLeft || down == KeyRight) {
        side_ = down, frames_ = 1;
    } else if (down) {
        out.map = dpad == KeyUp, out.travel = dpad == KeyDown;
    } else if (side_ && !(dpad & side_)) {
        out.cycle = side_ == KeyRight ? 1 : -1, side_ = 0;
    } else if (side_ && ++frames_ >= kFrames) {
        (side_ == KeyLeft ? out.menu : out.wheel) = true, side_ = 0;
    }
    return out;
}

QuickWheelHold::Out QuickWheelHold::step(bool touching, bool may, bool at_once) {
    const bool begun = touching && !last_;
    last_ = touching;
    if (begun && may) {
        if (at_once) return Out::Open;
        frames_ = 1;
        return Out::Eat;
    }
    if (!frames_) return Out::None;
    if (!touching) {
        frames_ = 0;
        return Out::Tap;
    }
    if (++frames_ < kFrames) return Out::Eat;
    frames_ = 0;
    return Out::Open;
}

int WheelCycle::step(float y, bool flipped, int mode, bool menu_open, bool over_minimap) {
    if (mode <= 0 || mode > 2 || menu_open || over_minimap) {
        accum_ = 0.0f;
        return 0;
    }
    const float dy = flipped ? -y : y;
    const float dir = (mode == 2) ? dy : -dy;  // On (1): down (-y) -> next (+1); Reversed (2): opposite
    accum_ += dir;
    if (accum_ >= 1.0f) {
        accum_ = std::fmod(accum_, 1.0f);  // keep only fractional remainder; drop queued whole notches
        return 1;
    }
    if (accum_ <= -1.0f) {
        accum_ = std::fmod(accum_, 1.0f);
        return -1;
    }
    return 0;
}

}  // namespace ntr
