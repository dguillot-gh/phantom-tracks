#include "ph_sailing.hpp"

#include <algorithm>
#include <cmath>

#include "ph_boat.hpp"

namespace ph::sailing {

namespace {
Addresses g_release;
constexpr uint32_t kRam = 0x02000000, kRamSize = 0x400000, kRoom = 0xC10;
bool in_ram(uint32_t a) { return a - kRam < kRamSize && (a & 3) == 0; }
}  // namespace

Point to_chart(int32_t x, int32_t z) { return {float(x) / 4096.0f + kChartX, float(z) / 4096.0f + kChartY}; }
int32_t world_x(float x) { return int32_t(std::lround((x - kChartX) * 4096.0f)); }
int32_t world_z(float y) { return int32_t(std::lround((y - kChartY) * 4096.0f)); }

float wrap_angle(float rad) {
    rad = std::fmod(rad + kPi, 2 * kPi);
    return (rad < 0 ? rad + 2 * kPi : rad) - kPi;
}

Addresses addresses_for(Release release) {
    if (release == Release::Usa) return {0x027E0F94u, 0x0218EE9Cu, 0x027E0FACu};
    if (release == Release::Europe) return {0x027E0F94u, 0x0218EF1Cu, 0x027E0FACu};  // (overlay 15: 0x80 further on)
    // Korea: the same three loads in overlay 15. The ship is in the DTCM the releases share.
    if (release == Release::Korea) return {0x027E0F94u, 0x02190390u, 0x027E0FACu};
    return {};
}
void set_release(Release release) { g_release = addresses_for(release); }
const Addresses& release_addresses() { return g_release; }

Route read_route(const Addresses& a, const Peek& peek) {
    Route r;
    if (!a.known()) return r;
    r.object = peek(a.route);
    if (!in_ram(r.object)) return r;
    r.points = peek(r.object + 4);
    if (!in_ram(r.points) || peek(r.object + 8) - r.points != kRoom) return r;
    const uint32_t at = peek(r.object + 0xC);
    r.last = int16_t(at & 0xFFFF), r.next = int16_t(at >> 16);
    r.ok = true;
    return r;
}

ph::boat::Readback lever_with_route(ph::boat::Readback rb, const Route& route) {
    if (route.ok && route.next < 0) rb.lever = rb.going = false;
    return rb;
}

bool write_route(const Route& r, const Point* p, int n, const Poke& poke) {
    if (!r.ok || n < 2 || n > kRoutePoints) return false;
    for (int i = 0; i < n; i++) {
        const uint32_t at = r.points + uint32_t(i) * 12;
        poke(at, uint32_t(world_x(p[i].x))), poke(at + 4, 0), poke(at + 8, uint32_t(world_z(p[i].y)));
    }
    return poke(r.object + 0xC, uint32_t(n - 1) | (1u << 16));
}

float camera_heading(uint32_t cam, const Peek& peek) {
    return wrap_angle(float(peek(cam + kCameraAngle - 2) >> 16) * (2 * kPi / 65536.0f) + kPi);
}

void turn_camera(uint32_t cam, float heading, const Peek& peek, const Poke& poke) {
    const uint32_t a = uint32_t(std::lround(wrap_angle(heading - kPi) * (65536.0f / (2 * kPi)))) & 0xFFFF;
    for (const uint32_t at : {cam + kCameraAngle - 2, cam + kCameraAngleTo - 2})
        poke(at, (peek(at) & 0xFFFF) | (a << 16));
}

float ship_heading(const Addresses& a, const Peek& peek) {
    return float(int16_t(peek(a.player_angle) & 0xFFFF)) * (2 * kPi / 65536.0f);
}

void turn_ship(const Addresses& a, float heading, const Peek& peek, const Poke& poke) {
    const uint32_t to = uint32_t(std::lround(wrap_angle(heading) * (65536.0f / (2 * kPi)))) & 0xFFFF;
    poke(a.player_angle, (peek(a.player_angle) & 0xFFFF0000u) | to);
}

Reverse::Out Reverse::step(const In& in) {
    const bool standing = have_ && std::hypot(in.ship.x - last_.x, in.ship.y - last_.y) < 0.002f;
    last_ = in.ship, have_ = true;
    if (!in.ready) return reset(), Out{};
    held_ = in.hold && (standing || on()) ? held_ + 1 : 0;
    speed_ = held_ > kHold ? std::min(kSpeed, speed_ + kRamp) : std::max(0.0f, speed_ - 2 * kRamp);
    if (!on()) return {};
    Out out;
    const float x = std::fabs(in.steer_x) > Helm::kDead ? in.steer_x : 0;
    out.heading = wrap_angle(in.heading + x * kTurn * speed_ / kSpeed);
    out.ship = {in.ship.x - std::sin(out.heading) * speed_, in.ship.y - std::cos(out.heading) * speed_};
    if (in.clear && !in.clear(in.ship, out.ship)) return speed_ = 0, held_ = kHold, Out{};
    last_ = out.ship;
    out.move = true;
    return out;
}

Helm::Out Helm::step(const In& in) {
    Out out;
    // The ship's course is where it goes (it keeps its last while it stands). A jump (another sea, a warp) is none.
    if (have_) {
        const float dx = in.ship.x - last_.x, dy = in.ship.y - last_.y, d = std::hypot(dx, dy);
        if (d > 0.01f && d < 1.0f) course_ = std::atan2(dx, dy);
    }
    last_ = in.ship, have_ = true;

    const bool push = std::hypot(in.steer_x, in.steer_y) > kDead;
    if (in.sailing && push) engaged_ = true;
    if (!in.sailing || (!engaged_ && !in.autopilot)) {
        steering_ = false;
        view_wait_ = 0;
        return out;
    }
    if (engaged_) {
        if (push) hold_ = wrap_angle(in.view - std::atan2(in.steer_x, -in.steer_y));
        else if (steering_) hold_ = course_;  // (let go: straight on from here)
        steering_ = push;
        const float to = course_ + std::clamp(wrap_angle(hold_ - course_), -kMaxLead, kMaxLead);
        out.steer = true;
        for (int i = 0; i < kPoints; i++)
            out.route[i] = {in.ship.x + std::sin(to) * kAhead * float(i), in.ship.y + std::cos(to) * kAhead * float(i)};
    }

    // The view comes round behind the ship, softly - not while the player looks about, nor with the stick pulled back
    // (that way is the view's: turning it would send the ship round and round).
    view_wait_ = in.looking ? kViewWait : std::max(0, view_wait_ - 1);
    const float off = wrap_angle(course_ - in.view);
    if (view_wait_ == 0 && !(push && in.steer_y > 0.3f) && std::fabs(off) > 0.01f) {
        const float most = 1.2f * kPi / 180;
        out.turn_view = true;
        out.view = wrap_angle(in.view + std::clamp(off * 0.05f, -most, most));
    }
    return out;
}

Point clear_way(Point from, float heading, float len, const std::function<bool(int, int)>& water) {
    for (int i = 0; i < 13; i++) {
        const float h = heading + float((i + 1) / 2) * (i & 1 ? 1.0f : -1.0f) * (kPi / 6);
        const Point d{std::sin(h), std::cos(h)};
        bool ok = true;
        for (float s = 0; s <= len && ok; s += 1) {
            const float x = from.x + d.x * s, y = from.y + d.y * s;
            ok = x >= 10 && x <= 245 && y >= 10 && y <= 181 && (s < 4 || !water || water(int(x), int(y)));
        }
        if (ok) return d;
    }
    // (hemmed in: toward the middle of the sea)
    const float dx = 128 - from.x, dy = 96 - from.y, m = std::max(1.0f, std::hypot(dx, dy));
    return {dx / m, dy / m};
}

bool Launch::started() {
    const bool s = started_;
    started_ = false;
    return s;
}

ntr::TouchPoint Launch::step(const In& in) {
    if (stage_ == Stage::Idle) return {};
    // (after GO! the ship is on its way: a touch then - A on the pointer, a finger - takes nothing over, and must not leave
    // it with the short line alone. The chart still up long after: GO! missed, and the player draws)
    if (in.player && (stage_ != Stage::Lever || (in.chart && t_ > kLeave))) return cancel(), ntr::TouchPoint{};
    if (in.lever) return cancel(), started_ = true, ntr::TouchPoint{};
    if (++t_ > kGiveUp) return cancel(), ntr::TouchPoint{};
    switch (stage_) {
        case Stage::Open:
            if (in.chart) return to(Stage::Chart), ntr::TouchPoint{};
            if (!in.deck && t_ > kTap + 60) t_ = std::max(t_, kGiveUp - 60);  // (neither: a scene)
            if (t_ <= kTap) return {true, ph::boat::kRouteX, ph::boat::kRouteY};
            break;
        case Stage::Chart:  // (the chart slides in)
            if (!in.chart) return cancel(), ntr::TouchPoint{};
            if (t_ < kChartWait) break;
            from_ = in.ship, dir_ = clear_way(in.ship, in.heading, kLine, in.water);
            to(Stage::Draw);
            [[fallthrough]];
        case Stage::Draw: {
            const float s = kLine * float(std::min(t_, kDraw)) / float(kDraw);
            if (t_ > kDraw + 2) return to(Stage::Go), ntr::TouchPoint{};
            return {true, int(std::lround(from_.x + dir_.x * s)), int(std::lround(from_.y + dir_.y * s))};
        }
        case Stage::Go:
            if (t_ <= kGoWait) break;
            if (t_ <= kGoWait + kTap) return {true, kGoX, kGoY};
            to(Stage::Lever);
            break;
        default: break;
    }
    return {};
}

}  // namespace ph::sailing
