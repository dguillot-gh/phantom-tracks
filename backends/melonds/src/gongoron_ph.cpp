#include "gongoron_ph.hpp"

#include <algorithm>
#include <cmath>

namespace ph::gongoron {

namespace {
using ntr::remaster::CompanionContext;
using ntr::remaster::CompanionKind;

constexpr uint32_t kPlayerPos = 0x027E0F94, kPlayerAngle = 0x027E0FAC, kPlayerLink = 0x027E0FC8;
constexpr uint32_t kControlData = 0x027E0FCC, kControlDatas = 0x027E0FD8;
constexpr uint32_t kLinkState = 0x027E0FD0, kLinkStates = 0x027E0FDC, kActorManager = 0x027E0FE4;
constexpr uint32_t kHud = 0x027E103C, kHudMode = 0x24, kHudPortrait = 0x30;  // (the mode: the byte at +0x26)
constexpr uint32_t kPortraitShown = 0xA0;  // (the byte at +0xA3)
constexpr uint32_t kSwapWord = 0x5C, kSwapBit = 0x100;  // (the byte at +0x5D)
constexpr uint32_t kType = 0x04, kPos = 0x48, kHitboxSize = 0x88, kCategory = 0x12C, kEnemy = 2;
constexpr uint32_t kDummy = 0x504C444D;  // 'PLDM'
constexpr int kRoll = 4, kRollSub = 9, kHurt = 5, kScene = 6;
constexpr uint32_t kMaxActors = 512;

// An enemy he rolls at: this near (4096 to a unit), about on his level, and this near the way he is to go.
constexpr double kReach = 12.0 * 4096, kLevel = 2.0 * 4096, kAhead = 0.5;
constexpr double kTurn = 65536.0 / 6.283185307179586;

bool ram(uint32_t a) { return a >= 0x02000000u && a < 0x02400000u && !(a & 3); }

template <class F>
void each_actor(const Mem& m, F&& f) {
    const uint32_t mgr = m.rd(kActorManager);
    if (!ram(mgr)) return;
    const uint32_t n = std::min(m.rd(mgr) & 0xFFFF, kMaxActors), table = m.rd(mgr + 0x10);
    if (!ram(table)) return;
    for (uint32_t i = 0; i < n; i++)
        if (const uint32_t a = m.rd(table + 4 * i); ram(a)) f(a);
}
}  // namespace

CompanionContext GongoronAdapter::companion() {
    CompanionContext c;
    if (!f_.build_ok || (f_.course != kGoronTemple && f_.course != kDongorongo) || !m_.rd) return c;
    const uint32_t link = r32(kPlayerLink), data = r32(kControlData), datas = r32(kControlDatas);
    if (!ram(link) || !ram(data) || !ram(datas)) return c;
    const uint32_t his = r32(datas + 4);
    if (!ram(his)) return c;
    bool dummy = false;  // (in this very room)
    each_actor(m_, [&](uint32_t a) { dummy |= r32(a + kType) == kDummy; });
    if (!dummy) return c;
    const uint32_t now = r32(kLinkState), states = r32(kLinkStates);
    if (!ram(now) || !ram(states)) return c;
    int state = -1;
    for (int i = 0; i < 7; i++)
        if (r32(states + 4 * uint32_t(i)) == now) state = i;
    if (state < 0) return c;
    c.kind = CompanionKind::PhGongoron;
    c.is_companion_active = data == his;
    c.is_rolling = c.is_companion_active && state == kRoll && r32(now + 4) == uint32_t(kRollSub);
    c.is_busy_or_locked = state == kHurt || state == kScene;
    c.can_control_now = f_.free;
    return c;
}

// The game's portrait is up, so a tap on it would count. It hides it where a swap would spoil things: once Dongorongo is
// beaten the first time and the bridge is down, it is Link who has to cross.
bool GongoronAdapter::portrait() const {
    const uint32_t hud = r32(kHud);
    if (!ram(hud)) return false;
    const uint32_t mode = (r32(hud + kHudMode) >> 16) & 0xFF, parts = r32(hud);
    if (mode < 1 || mode > 3 || !ram(parts)) return false;
    const uint32_t p = r32(parts + kHudPortrait);
    return ram(p) && (r32(p + kPortraitShown) >> 24) != 0;
}

void GongoronAdapter::ask_swap() {
    const uint32_t link = r32(kPlayerLink);
    if (!ram(link) || !portrait()) return;
    const uint32_t v = r32(link + kSwapWord);
    if (!(v & 0xFF00)) m_.wr(link + kSwapWord, v | kSwapBit);
}

bool GongoronAdapter::strike(float sx, float sy) {
    fresh_ = false;
    if (target_ && f_.refused == target_) target_ = 0, straight_ = true;  // (not on the screen: where he is steered)
    if (target_) return true;  // (the game is at it)
    // The way he is to go: the stick's, as the screen shows it, else the way he faces.
    double way = double(r32(kPlayerAngle) & 0xFFFF);
    const bool steered = std::hypot(sx, sy) > 0.3f && f_.camera >= 0;
    if (steered) way = std::atan2(sx, sy) * kTurn + f_.camera;
    else if (strike_ >= 0) way = strike_;  // (on as he went: his own angle lags behind in a turn)
    const double dx = std::sin(way / kTurn), dz = std::cos(way / kTurn);
    const auto at = [&](uint32_t a) { return double(int32_t(r32(a))); };
    const double x = at(kPlayerPos), y = at(kPlayerPos + 4), z = at(kPlayerPos + 8);
    double best = kReach;
    target_ = 0;
    if (!straight_) each_actor(m_, [&](uint32_t a) {
        const double size = at(a + kHitboxSize);
        if (r32(a + kCategory) != kEnemy || size <= 0) return;
        const double ex = at(a + kPos) - x, ez = at(a + kPos + 8) - z, d = std::hypot(ex, ez);
        if (std::abs(at(a + kPos + 4) - y) > kLevel || d < 1 || (ex * dx + ez * dz) / d < kAhead) return;
        if (const double edge = std::max(d - size, 0.0); edge < best) best = edge, target_ = a;
    });
    strike_ = int(std::lround(way)) & 0xFFFF;
    return fresh_ = target_ != 0;
}

}  // namespace ph::gongoron
