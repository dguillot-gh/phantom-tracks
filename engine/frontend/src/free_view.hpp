// A view of the player's own on the numpad (PC): the game's 3D seen from beside, above, nearer or farther than its
// camera (Runtime::set_view_offset). 4 / 6 turn about what the camera looks at, 8 / 2 tilt, 7 / 9 closer / farther,
// 1 / 3 left / right, - / + down / up, 5 back to the game's view. The game still draws only what its own camera sees,
// and the stylus still aims with it. The main loop and scripts write, the game thread reads.
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <mutex>

#include <SDL3/SDL.h>

namespace ntr {

class FreeView {
public:
    using Offset = std::array<double, 5>;  // yaw, pitch (degrees), x, y, dolly (the game's units)

    // Once a main loop. `taken(key)`: the player's keys have that numpad key for something else (left to it).
    template <class Taken>
    void keys(const bool* held, bool on, Taken taken) {
        const uint64_t now = SDL_GetTicksNS();
        const double dt = last_ns_ ? std::min(0.1, double(now - last_ns_) / 1e9) : 0.0;
        last_ns_ = now;
        if (!on) return;
        const auto down = [&](SDL_Scancode k) { return held[k] && !taken(k); };
        const auto axis = [&](SDL_Scancode minus, SDL_Scancode plus) {
            return (down(plus) ? 1.0 : 0.0) - (down(minus) ? 1.0 : 0.0);
        };
        std::lock_guard<std::mutex> lock(mutex_);
        at_[0] += 90 * dt * axis(SDL_SCANCODE_KP_4, SDL_SCANCODE_KP_6);
        at_[1] = std::clamp(at_[1] + 60 * dt * axis(SDL_SCANCODE_KP_2, SDL_SCANCODE_KP_8), -80.0, 80.0);
        at_[2] += 8 * dt * axis(SDL_SCANCODE_KP_3, SDL_SCANCODE_KP_1);
        at_[3] += 8 * dt * axis(SDL_SCANCODE_KP_PLUS, SDL_SCANCODE_KP_MINUS);
        at_[4] += 12 * dt * axis(SDL_SCANCODE_KP_9, SDL_SCANCODE_KP_7);
        if (down(SDL_SCANCODE_KP_5)) at_ = {};
    }
    void set(const Offset& o) {
        std::lock_guard<std::mutex> lock(mutex_);
        at_ = o;
    }
    // The game thread: true when it changed since the last call, with the new one in `o`.
    bool take(Offset& o) {
        std::lock_guard<std::mutex> lock(mutex_);
        if (at_ == sent_) return false;
        o = sent_ = at_;
        return true;
    }

private:
    std::mutex mutex_;
    Offset at_{}, sent_{};
    uint64_t last_ns_ = 0;
};

}  // namespace ntr
