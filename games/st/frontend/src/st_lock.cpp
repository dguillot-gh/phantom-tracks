#include "st_lock.hpp"

#include <algorithm>
#include <cmath>

namespace st::lock {
namespace {
bool on_screen(const prompt::Matrices* cam, const In& in, float x, float y, float z, float& sx, float& sy) {
    return cam && prompt::project(*cam, x, y, z, sx, sy) && sx >= -in.margin && sx < 256.0f + in.margin && sy >= 0 && sy < 192.0f;
}
}  // namespace

uint32_t LockOn::pick(const prompt::Here& link, const prompt::Matrices* cam, const In& in, int but) const {
    const float fx = std::sin(link.facing), fz = std::cos(link.facing);
    uint32_t found = 0, unseen = 0;
    float best = 1e9f, best_unseen = 1e9f;
    for (const prompt::Foe& e : foes_) {
        const float d = std::hypot(e.x - link.x, e.z - link.z);
        if (d > kFar || std::fabs(e.y - link.y) > kHigh) continue;
        bool had = false;
        for (int k = 0; k < but && k < befores_; k++) {
            had = had || e.ref == before_[k];
            for (const prompt::Foe& b : foes_) had = had || (b.ref == before_[k] && std::hypot(e.x - b.x, e.z - b.z) < kSame);
        }
        if (had) continue;
        float sx, sy;
        const bool seen = on_screen(cam, in, e.x, e.y + e.up, e.z, sx, sy);
        if (!seen && !in.around) continue;
        const float s = score(d, d > 0.05f ? ((e.x - link.x) * fx + (e.z - link.z) * fz) / d : 1.0f);
        if (seen && s < best) best = s, found = e.ref;
        if (!seen && s < best_unseen) best_unseen = s, unseen = e.ref;
    }
    return found ? found : unseen;
}

void LockOn::lock(uint32_t actor) {
    if (actor_) {
        for (int k = kBefore - 1; k > 0; k--) before_[k] = before_[k - 1];
        before_[0] = actor_, befores_ = std::min(befores_ + 1, kBefore);
    }
    actor_ = actor, shown_ = false;
}

bool LockOn::look(const Peek& peek, const prompt::Here& link, const prompt::Matrices* cam, const In& in) {
    // (struck it can be no one's aim for a moment, hidden or with no hit sphere: it is still there while it lives)
    prompt::Foe e;
    if (!prompt::foe_alive(peek, actor_, e)) return false;
    const bool there = std::any_of(foes_.begin(), foes_.end(), [&](const prompt::Foe& f) { return f.ref == actor_; });
    distance_ = std::hypot(e.x - link.x, e.z - link.z);
    if (distance_ > kLost || std::fabs(e.y - link.y) > kLostHigh) return false;
    if (distance_ > 0.05f) angle_ = std::atan2(e.x - link.x, e.z - link.z);
    shown_ = on_screen(cam, in, e.x, e.y + e.up, e.z, mx_, my_) && there &&
             prompt::project(*cam, e.x, e.y + 2 * e.up + 0.35f, e.z, tx_, ty_);
    return true;
}

void LockOn::frame(const Peek& peek, const prompt::Release& rel, const prompt::Matrices* cam, const In& in, uint64_t frame) {
    const bool pressed = in.held && !held_;
    held_ = in.held;
    prompt::Here link;
    if (!in.able || !in.held || !prompt::foes(peek, rel, link, foes_)) {
        if (actor_) lock(0), left_ = in.able ? frame : 0;
        return;
    }
    if (pressed) {
        // (again at once: another one, when there is)
        if (!left_ || frame - left_ > kAgain) befores_ = 0;
        uint32_t a = pick(link, cam, in, befores_);
        if (!a && befores_) {  // (all of them had: round again)
            a = pick(link, cam, in, 1), befores_ = 1;
            if (!a) a = pick(link, cam, in, 0);
        }
        lock(a), seen_ = frame;
    }
    if (!actor_) return;
    if (look(peek, link, cam, in)) {
        if (shown_ || in.item) seen_ = frame;
        if (frame - seen_ <= kUnseen) return;
    }
    lock(0);
    lock(pick(link, cam, in, 1)), seen_ = frame;
    if (actor_ && !look(peek, link, cam, in)) lock(0);
}

}  // namespace st::lock
