#include "ph_boat.hpp"
#include "ph_prompt.hpp"

#include <algorithm>
#include <cmath>

#include "ph_adventure.hpp"
#include "ph_freecam.hpp"
#include "ph_game_memory.hpp"

namespace ph::boat {

Addresses addresses_for(Release release, int revision) {
    (void)revision;
    // USA: the sprite buffer the game fills before it goes to the OAM; the lever's lit half was at 0x02063F9C and
    // 0x02063FAC in every state measured (the window scanned is wider: the sprites before it vary). Europe: the same
    // buffer 0x80 on, 0x0206401C and 0x0206402C (two states, Go and Stop), inside the same window.
    // The Hand Setting: the byte 2 on in overlay 0's data_ov000_020ec754 (its Europe address; zeldaret/ph config/usa, eur),
    // 0 right-handed, 1 left-handed. USA: the only byte of main RAM that was 0 and 1 with the setting in three saves, each loaded
    // both ways. Europe: from the decompilation's tables, not run.
    if (release == Release::Usa) return {0x02063C00, 0x02064400, release, 0x020EC6F4, freecam::kCameraTableUsa};
    if (release == Release::Europe) return {0x02063C00, 0x02064400, release, 0x020EC754};
    // Korea: the same buffer 0xB2C on, 0x02064AC8 and 0x02064AD8 (four states at sea, Go and Stop); the setting from the
    // same code's references, 0 in every state (right-handed).
    if (release == Release::Korea) return {0x0206472C, 0x02064F2C, release, 0x020ED640, freecam::kCameraTableKorea};
    return {};
}

namespace {
Addresses g_addresses;
constexpr int kLit = 222, kLitLeft = 2;  // the lever's lit half: its x, right- and left-handed
}  // namespace

void set_release(Release release, int revision) { g_addresses = addresses_for(release, revision); }
const Addresses& release_addresses() { return g_addresses; }

bool left_handed(const Addresses& a, const std::function<uint32_t(uint32_t)>& peek) {
    return a.hand && peek && ((peek(a.hand) >> 16) & 0xFF) == 1;
}

Readback read(const Addresses& a, const std::function<uint32_t(uint32_t)>& peek) {
    Readback r;
    if (!a.oam_lo || a.oam_hi <= a.oam_lo || !peek) return r;
    r.valid = true;
    // A sprite: attribute 0 (y, bits 8-9 the affine / hidden flags), 1 (x), 2 (tile, palette in the top 4 bits).
    for (uint32_t p = a.oam_lo; p + 8 <= a.oam_hi; p += 4) {
        const uint32_t w0 = peek(p);
        const uint32_t a0 = w0 & 0xFFFF, a1 = w0 >> 16;
        const int x = int(a1 & 0x1FF);
        // (at the left edge only a wide sprite, as the lit half is: other things pass there)
        const bool left = x == kLitLeft && (a0 >> 14) == 1;
        if ((x != kLit && !left) || (a0 & 0x300) == 0x200) continue;
        const uint32_t y = a0 & 0xFF, pal = (peek(p + 4) & 0xFFFF) >> 12;
        if (y < 80 || y > 135 || (pal != 8 && pal != 9)) continue;
        r.lever = true;
        r.going = pal == 8;
        r.left = left;
        break;
    }
    return r;
}

int deck_from_screen(const std::vector<ntr::ObjRect>& objs) {
    for (const ntr::ObjRect& o : objs) {
        if (o.affine) continue;
        const int x = int(std::lround(o.x0)), y = int(std::lround(o.y0)), w = int(std::lround(o.w())),
                  h = int(std::lround(o.h()));
        if (y == 168 && w == 32 && h == 16 && (o.a2 & 0x3FF) == 0x013 && x >= -24 && x <= 8) return 1;  // (Menu)
        if ((x == kLit || (x == kLitLeft && w == 32)) && y >= 80 && y <= 135 && (o.palette == 8 || o.palette == 9))
            return 1;  // (the lever)
    }
    return 0;
}

bool jump_shown(const std::vector<ntr::ObjRect>& objs) {
    for (const ntr::ObjRect& o : objs)
        if (std::lround(o.x0) == 127 && std::lround(o.y0) == 176 && std::lround(o.w()) == 32 && std::lround(o.h()) == 16 &&
            (o.a2 & 0x3FF) == 0x089)
            return true;
    return false;
}

bool route_shown(const std::vector<ntr::ObjRect>& objs) {
    for (const ntr::ObjRect& o : objs)
        if (o.x0 >= 200 && o.x0 < 256 && o.y0 >= 160 && o.y0 < 192) return true;
    return false;
}

ntr::TouchPoint Crane::step(const In& in) {
    if (!in.active) {
        *this = {};
        return {};
    }
    const float push = std::fabs(in.along) > in.dead ? in.along : 0.0f;
    const float at = std::fabs(in.speed);
    gear_ = at > kPushed ? (in.speed < 0 ? -1 : 1) : at < kLet ? 0 : gear_;
    const bool on = push != 0 || gear_ != 0;
    rest_ = on ? 0 : rest_ + 1;
    if (wait_ > 0) wait_--;
    if (!down_) {
        if (!on || wait_ > 0) return {};
        down_ = true, held_ = lost_ = 0, x_ = float(in.lever);
    } else if (rest_ > kRests) {
        down_ = false, wait_ = kWaits;
        return {};
    }
    held_++;
    int y = 0;
    if (held_ > kGrabs) {
        x_ = std::clamp(x_ + push * kAlong, float(-kEnd), float(kEnd));
        y = gear_ < 0 ? kSlow : gear_ > 0 ? kFast : 0;
        const int gear = in.gear < 0 ? -1 : in.gear > 0 ? 1 : 0;
        lost_ = std::fabs(x_ - float(in.lever)) > 5.0f || gear != gear_ ? lost_ + 1 : 0;
        if (lost_ > kLost) {  // (knocked loose: let go, and take it where it is now)
            down_ = false, wait_ = kWaits;
            return {};
        }
    }
    return {true, kMiddle + int(std::lround(x_)), kLever + y};
}

Crane::In read_crane(uint32_t screen, bool blocked, const std::function<uint32_t(uint32_t)>& peek) {
    Crane::In in;
    if (screen != Crane::kScreen || blocked || !peek) return in;
    constexpr uint32_t kWho = 0x027E0F90u, kAlong = 0x32Cu, kAbove = 0x330u, kState = 0x334u;
    const uint32_t who = peek(kWho);
    if (who < 0x02000000u || who >= 0x02400000u || peek(who + kState) > 5u) return in;
    in.active = true;
    in.lever = int(int32_t(peek(who + kAlong)));
    in.gear = int(int32_t(peek(who + kAbove)));
    return in;
}

bool control_at(int x, int y, bool lever, bool left, Bottom bottom) {
    if (x < 0 || x > 255) return false;  // (a widescreen margin)
    if (y >= kBottomY)  // (Menu, Jump, Route; the Menu bar)
        return bottom == Bottom::Bar || (x >= kJumpFrom && x < kJumpEnd) ||
               (bottom != Bottom::Jump && x < kMenuEnd) || (bottom == Bottom::Buttons && x >= kRouteFrom);
    return lever && (left ? x <= 255 - 214 : x >= 214) && y >= 64 && y < 138;
}

bool has_cannon(const std::function<uint32_t(uint32_t)>& peek) {
    namespace adv = ph::adventure;
    // (the item flags are at the same addresses on every release, the game mode is not)
    if (!g_addresses.known() || !peek || peek(game_memory::for_release(g_addresses.release).game_mode) != 2u) return true;
    const uint32_t im = peek(adv::kItemManagerPtr);
    if (im - 0x02000000u >= 0x400000u || (im & 3)) return true;
    return peek(im + adv::kImFlags + uint32_t(adv::kCannon >> 5) * 4) >> (adv::kCannon & 31) & 1;
}

void sight_tap(float ox, float oy, float sx, float sy, int& tx, int& ty) {
    ntr::edge_safe_touch(ox, oy, sx, sy, tx, ty);
}

ntr::VehicleMode mode(int course, const Readback& rb, int deck) {
    if (rb.valid) {
        if (course == 0 && deck == 0) return ntr::VehicleMode::Map;  // (the chart, the slate: a lever read is not shown)
        if (rb.lever) return ntr::VehicleMode::Boat;
        if ((course == 0 || course == kShipBattle || course == kCannonGame) && deck == 1) return ntr::VehicleMode::Boat;  // (the deck with no route: no lever)
        return course == 0 ? ntr::VehicleMode::Map : ntr::VehicleMode::None;
    }
    if (course == kShipBattle || course == kCannonGame) return deck == 0 ? ntr::VehicleMode::None : ntr::VehicleMode::Boat;
    return course == 0 ? ntr::VehicleMode::Boat : ntr::VehicleMode::None;  // (not read: the sea is the ship's)
}

namespace {
float q12(uint32_t v) { return float(int32_t(v)) / 4096.0f; }
}  // namespace

void cannon_targets(const std::function<uint32_t(uint32_t)>& peek, uint32_t cam, bool game_targets, int wide_extra,
                    std::vector<ntr::CannonTarget>& out) {
    constexpr float kFar = 30.0f;
    out.clear();
    const auto in_ram = [](uint32_t a) { return a >= 0x02000000 && a < 0x02400000; };
    const auto byte = [&](uint32_t a) { return peek(a & ~3u) >> (8 * (a & 3)) & 0xFF; };
    const uint32_t manager = peek(prompt::kActorManager);
    if (!in_ram(manager) || !in_ram(cam)) return;
    const uint32_t table = peek(manager + 0x10), count = std::min(peek(manager) & 0xFFFF, 512u);
    const float half = std::tan(float(int16_t(peek(cam + 4) & 0xFFFF)) * (6.2831853f / 65536.0f));
    const float ex = q12(peek(cam + 0x260)), ey = q12(peek(cam + 0x264)), ez = q12(peek(cam + 0x268));
    float fx = q12(peek(cam + 0x26C)) - ex, fy = q12(peek(cam + 0x270)) - ey, fz = q12(peek(cam + 0x274)) - ez;
    const float far = std::sqrt(fx * fx + fy * fy + fz * fz), flat = std::hypot(fx, fz);
    if (!in_ram(table) || half <= 0.01f || far < 1e-4f || flat < 1e-4f) return;
    const float rx = -fz / flat, rz = fx / flat;  // (the view's right; its up is right x forward)
    fx /= far, fy /= far, fz /= far;
    const float ux = -rz * fy, uy = rz * fx - rx * fz, uz = rx * fy;
    const auto place = [&](float x, float y, float z, float& sx, float& sy) {
        const float dx = x - ex, dy = y - ey, dz = z - ez, depth = dx * fx + dy * fy + dz * fz;
        if (depth < 0.05f) return false;
        sx = 128.0f + 96.0f * (dx * rx + dz * rz) / depth / half;
        sy = (1.0f - (dx * ux + dy * uy + dz * uz) / depth / half) * (4096.0f / 42.0f);
        return true;
    };
    const float px = q12(peek(prompt::kPlayerPos)), pz = q12(peek(prompt::kPlayerPos + 8));
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t a = peek(table + 4 * i);
        if (!in_ram(a) || byte(a + 0x12C) != 2 || !byte(a + 0x118) || !byte(a + 0x11A)) continue;
        const uint32_t type = peek(a + 4);
        if (game_targets && type >> 8 != 0x534D54u) continue;  // (SMT?)
        bool skip = false;
        for (const uint32_t no : {0x4B4D4D45u, 0x47464953u, 0x424A4653u, 0x4C4F4E44u, 0x42554949u, 0x53544E44u, 0x434E424Cu})
            skip = skip || type == no;  // (KMME, GFIS, BJFS, LOND, BUII, STND, CNBL)
        if (skip) continue;
        const float x = q12(peek(a + 0x48)), y = q12(peek(a + 0x4C)), z = q12(peek(a + 0x50));
        ntr::CannonTarget t;
        t.id = a;
        if (std::hypot(x - px, z - pz) > kFar || !place(x, y + 0.45f, z, t.x, t.y) || !place(x, y + 0.1f, z, t.tap_x, t.tap_y)) continue;
        const float side = 248.0f + float(wide_extra);
        if (t.tap_x < 256.0f - side || t.tap_x > side || t.tap_y < 8.0f || t.tap_y > 176.0f) continue;
        out.push_back(t);
    }
}

int64_t newest_ball(const std::function<uint32_t(uint32_t)>& peek) {
    if (!release_addresses().known()) return -1;
    const auto in_ram = [](uint32_t a) { return a >= 0x02000000 && a < 0x02400000; };
    const uint32_t manager = peek(prompt::kActorManager);
    if (!in_ram(manager)) return -1;
    const uint32_t table = peek(manager + 0x10), count = std::min(peek(manager) & 0xFFFF, 512u);
    if (!in_ram(table)) return -1;
    int64_t newest = 0;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t actor = peek(table + 4 * i);
        if (in_ram(actor) && peek(actor + 4) == 0x434E424Cu) newest = std::max(newest, int64_t(peek(actor + 8)));  // CNBL
    }
    return newest;
}

bool ShotAgain::step(bool shot, int& x, int& y, int64_t ball, bool tapping) {
    since_ball_ = std::min(since_ball_ + 1, kReload);
    if (watch_ > 0) {
        watch_--;
        if (ball_ >= 0 && ball > ball_) on_ = false, since_ball_ = 0, ball_ = ball;  // (taken)
    }
    if (shot) {
        if (watch_ == 0 || ball_ < 0) ball_ = ball;
        watch_ = kReload;
        // (still loading: the tap may be lost for that, and says nothing of the place)
        on_ = ball >= 0 && since_ball_ >= kReload;
        x_ = x, y_ = y, quiet_ = 0;
        return false;
    }
    if (!on_) return false;
    if (tapping) return quiet_ = 0, false;
    if (++quiet_ < kWait) return false;
    for (const int row : kRows)
        if (row < y_) {
            x = x_, y = y_ = row, quiet_ = 0;
            return true;
        }
    return on_ = false;
}

void Boat::reset() {
    going_ = false;
    want_ = -1;
    attempts_ = settle_ = fire_wait_ = 0;
    looking_ = false;
    look_frames_ = look_held_ = rest_ = 0;
    since_look_ = kRouteGap;
}

void Boat::start(ntr::TouchSeq& seq, int gap) {
    // (a tap must start as a new touch, not slide on from the view's: the stylus up a few frames first, or the game
    // still takes the new touch for the drag's end and lets the tap go)
    if (since_look_ < gap) seq.wait(gap - since_look_);
    looking_ = false;
}

void Boat::step(const ntr::VehicleIntent& in, const Readback& rb, ntr::TouchSeq& seq, ntr::TouchPoint& look) {
    look = {};
    fired_ = false;
    since_look_ = looking_ ? 0 : std::min(since_look_ + 1, kRouteGap);
    if (settle_ > 0) settle_--;
    if (fire_wait_ > 0) fire_wait_--;
    const bool readable = rb.valid && rb.lever;
    if (readable && settle_ == 0) going_ = rb.going;

    // Go / stop: the lever flips with any tap, so it is tapped only when it shows the other way (read back), at most
    // twice for one ask. Not read: each ask is one tap, taken as made.
    int ask = -1;
    if (in.throttle == 0 || in.throttle == 1) ask = in.throttle;
    else if (in.gear_step > 0) ask = 1;
    else if (in.gear_step < 0) ask = 0;
    if (ask >= 0 && ask != want_) want_ = ask, attempts_ = 0;
    if (want_ >= 0 && !seq.busy() && settle_ == 0) {
        if (readable && going_ == (want_ == 1)) {
            want_ = -1;
        } else if (readable && attempts_ >= 2) {
            want_ = -1;  // (the lever did not move: leave it to the player)
        } else if (rb.valid && !rb.lever) {
            want_ = -1;  // (no lever on the screen now: the chart, a scene)
        } else {
            start(seq);
            seq.tap(rb.left ? kLeverLeftX : kLeverX, want_ == 1 ? kLeverGoY : kLeverStopY, kTapFrames);
            attempts_++, settle_ = kLeverSettle;
            if (!rb.valid) going_ = want_ == 1, want_ = -1;
        }
    }

    // The jump and the chart: a tap on the game's own button.
    if (in.jump_pressed) {
        if (seq.busy()) seq.release();
        else start(seq);
        seq.tap(kJumpX, kJumpY, kTapFrames);
    }
    if (in.map_pressed) {
        if (seq.busy()) seq.release();
        else start(seq, kRouteGap);
        seq.tap(kRouteX, kRouteY, kTapFrames);
    }

    // A tap on the view (the touch zones) is the game's where it was: the cannon fires there, the game's buttons take
    // it. The Fire button shoots straight ahead, again every kFireGap frames while held.
    if (in.fire_pressed && in.aim_valid) {
        if (seq.busy()) seq.release();
        else start(seq);
        seq.tap(int(in.aim_x), int(in.aim_y));
        fire_wait_ = kFireGap, fired_ = true;
    } else if (in.fire && !in.aim_valid && fire_wait_ == 0 && !seq.busy()) {
        start(seq);
        seq.tap(kAheadX, kAheadY);
        fire_wait_ = kFireGap, fired_ = true;
    }

    // The view: a touch held at the screen's edge the stick (or the mouse) points to, the stronger way.
    // (after a tap the stylus is seen up first: the game looks every other frame, and one that slides on to the view was
    // no tap - the stick held, Go did nothing)
    if (seq.busy()) rest_ = kTapGap;
    else if (rest_ > 0) rest_--;
    if (!seq.busy() && rest_ == 0) {
        const float dx = invert_view_ ? -in.cam_dx : in.cam_dx, dy = in.cam_dy;
        // (a stick resting a little off centre - drift - must not touch the sea: a touch let go at once is the game's
        // tap, a shot at the screen's edge, and one held turns the view on its own. So the stick must ask a few frames
        // running, and once down the touch is held long enough to read as the view's drag, never a tap.)
        const bool ask_look = std::max(std::fabs(dx), std::fabs(dy)) > 0.5f;
        look_frames_ = ask_look ? std::min(look_frames_ + 1, kLookStart) : 0;
        if ((ask_look && look_frames_ >= kLookStart) || (looking_ && look_held_ < kLookMinHold)) {
            const int* p = !ask_look && looking_ ? last_look_
                           : std::fabs(dx) >= std::fabs(dy) ? (dx < 0 ? kLookLeft : kLookRight)
                                                            : (dy < 0 ? kLookUp : kLookDown);
            look = {true, p[0], p[1]};
            last_look_ = p;
        }
    }
    look_held_ = look.on ? look_held_ + 1 : 0;
    looking_ = look.on;
}

ntr::VehicleHud Boat::hud() const {
    ntr::VehicleHud h;
    h.gear = (want_ >= 0 ? want_ == 1 : going_) ? 1 : 0;
    return h;
}

}  // namespace ph::boat
