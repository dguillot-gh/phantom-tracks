#include "ph_lock.hpp"

#include <algorithm>
#include <cmath>

namespace ph::lock {
namespace {

float q12(uint32_t v) { return float(int32_t(v)) / 4096.0f; }
bool in_ram(uint32_t a) { return a >= 0x02000000 && a < 0x02400000; }
uint32_t byte_at(const Peek& peek, uint32_t a) { return peek(a & ~3u) >> (8 * (a & 3)) & 0xFF; }

// An enemy as it stands in the actor table (ph_prompt.cpp's reading of it): alive, drawn, with a hit cylinder.
bool alive(const Peek& peek, uint32_t a) { return in_ram(a) && byte_at(peek, a + 0x118) && int32_t(peek(a + 0x88)) > 0; }
bool drawn(const Peek& peek, uint32_t a) { return byte_at(peek, a + 0x11A) != 0; }
// How far up its middle is: its hit cylinder's (as A aims at it).
float middle(const Peek& peek, uint32_t a) { return std::clamp(q12(peek(a + 0x80)), 0.25f, 2.0f); }

bool on_screen(const Peek& peek, const In& in, float x, float y, float z, float& sx, float& sy) {
    return ph::prompt::project(peek, in.cam, x, y, z, sx, sy) && sx >= -in.margin && sx < 256.0f + in.margin && sy >= 0 &&
           sy < 192.0f;
}

struct Link {
    float x, y, z, fx, fz;
    explicit Link(const Peek& peek) {
        x = q12(peek(prompt::kPlayerPos)), y = q12(peek(prompt::kPlayerPos + 4)), z = q12(peek(prompt::kPlayerPos + 8));
        const uint32_t a = peek(prompt::kPlayerAngle & ~3u) >> (8 * (prompt::kPlayerAngle & 3)) & 0xFFFF;
        fx = std::sin(float(a) * (6.2831853f / 65536.0f)), fz = std::cos(float(a) * (6.2831853f / 65536.0f));
    }
};

}  // namespace

uint32_t LockOn::pick(const Peek& peek, const In& in, int but) const {
    const uint32_t am = peek(prompt::kActorManager);
    if (!in_ram(am)) return 0;
    const uint32_t n = std::min<uint32_t>(peek(am) & 0xFFFF, 512), tab = peek(am + 0x10);
    const Link link(peek);
    uint32_t found = 0;
    float best = 1e9f;
    for (uint32_t i = 0; in_ram(tab) && i < n; i++) {
        const uint32_t a = peek(tab + 4 * i);
        if (!alive(peek, a) || !drawn(peek, a) || !prompt::is_enemy(peek, a)) continue;
        const float x = q12(peek(a + 0x48)), y = q12(peek(a + 0x4C)), z = q12(peek(a + 0x50));
        const float d = std::hypot(x - link.x, z - link.z);
        if (d > kFar || std::fabs(y - link.y) > kHigh) continue;
        bool had = false;
        for (int k = 0; k < but && k < befores_; k++)
            had = had || a == before_[k] ||
                  (alive(peek, before_[k]) && peek(before_[k] + 8) == before_id_[k] &&
                   std::hypot(x - q12(peek(before_[k] + 0x48)), z - q12(peek(before_[k] + 0x50))) < kSame);
        if (had) continue;
        float sx, sy;
        if (!on_screen(peek, in, x, y + middle(peek, a), z, sx, sy)) continue;
        const float s = score(d, d > 0.05f ? ((x - link.x) * link.fx + (z - link.z) * link.fz) / d : 1.0f);
        if (s < best) best = s, found = a;
    }
    return found;
}

void LockOn::lock(const Peek& peek, uint32_t actor) {
    if (actor_) {
        for (int k = kBefore - 1; k > 0; k--) before_[k] = before_[k - 1], before_id_[k] = before_id_[k - 1];
        before_[0] = actor_, before_id_[0] = id_, befores_ = std::min(befores_ + 1, kBefore);
    }
    actor_ = actor, id_ = actor ? peek(actor + 8) : 0, shown_ = false;
}

bool LockOn::look(const Peek& peek, const In& in) {
    if (!alive(peek, actor_) || peek(actor_ + 8) != id_) return false;
    const Link link(peek);
    const float y = q12(peek(actor_ + 0x4C)), up = middle(peek, actor_);
    x_ = q12(peek(actor_ + 0x48)), z_ = q12(peek(actor_ + 0x50));
    distance_ = std::hypot(x_ - link.x, z_ - link.z);
    if (distance_ > kLost || std::fabs(y - link.y) > kLostHigh) return false;
    if (distance_ > 0.05f) angle_ = std::atan2(x_ - link.x, z_ - link.z);
    shown_ = on_screen(peek, in, x_, y + up, z_, mx_, my_) && drawn(peek, actor_) &&
             ph::prompt::project(peek, in.cam, x_, y + 2 * up + 0.35f, z_, tx_, ty_);
    return true;
}

void LockOn::frame(const Peek& peek, const In& in, uint64_t frame) {
    const bool pressed = in.held && !held_;
    held_ = in.held;
    if (!in.able || !in.held) {
        if (actor_) lock(peek, 0), left_ = in.able ? frame : 0;
        return;
    }
    if (pressed) {
        // (again at once: another one, when there is)
        if (!left_ || frame - left_ > kAgain) befores_ = 0;
        uint32_t a = pick(peek, in, befores_);
        if (!a && befores_) {  // (all of them had: round again)
            a = pick(peek, in, 1), befores_ = 1;
            if (!a) a = pick(peek, in, 0);
        }
        lock(peek, a), seen_ = frame;
    }
    if (!actor_) return;
    if (look(peek, in)) {
        if (shown_ || in.item) seen_ = frame;
        if (frame - seen_ <= kUnseen) return;
    }
    lock(peek, 0);
    lock(peek, pick(peek, in, 1)), seen_ = frame;
    if (actor_ && !look(peek, in)) lock(peek, 0);
}

}  // namespace ph::lock
