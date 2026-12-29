// Which the player last used, a controller or the keyboard and mouse: the hints on the screen name that one's buttons
// (a controller plugged in but left alone does not count). Plain logic, no SDL (engine/tests/test_last_input.cpp).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>

namespace ntr {

class LastInput {
public:
    // The hints name the controller's buttons. Until anything is used, a controller that is there is taken to be the
    // player's (the Steam Deck's title screen).
    bool pad() const { return pad_; }
    // The last thing used was a finger on the glass or a mouse button: the stylus's own hand, not a button's.
    bool stylus() const { return stylus_; }

    void pad_button() { pad_ = true, stylus_ = false; }
    void keyboard() { pad_ = false, stylus_ = false; }  // a key pressed
    void mouse() { pad_ = false, stylus_ = true; }      // a mouse button (the hints name the keyboard's keys)
    void finger() { stylus_ = true; }                   // (the hints stay as they are)

    // A stick's or trigger's position, -32768..32767. Only pushing it out counts: one that rests off its centre, or
    // that shakes a little, is nobody's hand. (Let go below half as far, it may count again.)
    void pad_axis(uint32_t id, int axis, int value) {
        if (axis < 0 || axis >= kAxes) return;
        const auto it = out_.try_emplace(id).first;
        bool& out = it->second[size_t(axis)];
        const int far = value < 0 ? -value : value;
        if (!out && far > kOut) out = true, pad_ = true, stylus_ = false;
        else if (out && far < kOut / 2) out = false;
    }
    void pad_removed(uint32_t id) { out_.erase(id); }

private:
    static constexpr int kAxes = 6, kOut = 16384;
    std::map<uint32_t, std::array<bool, kAxes>> out_;  // the axes pushed out now, of each controller
    bool pad_ = true, stylus_ = false;
};

}  // namespace ntr
