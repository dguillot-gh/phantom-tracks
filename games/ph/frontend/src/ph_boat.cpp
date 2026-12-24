#include "ph_boat.hpp"

#include <algorithm>
#include <cmath>

#include "ph_adventure.hpp"

namespace ph::boat {

Addresses addresses_for(const std::string& game_code, int revision) {
    (void)revision;
    // USA: the sprite buffer the game fills before it goes to the OAM; the lever's lit half was at 0x02063F9C and
    // 0x02063FAC in every state measured (the window scanned is wider: the sprites before it vary). Europe: the same
    // buffer 0x80 on, 0x0206401C and 0x0206402C (two states, Go and Stop), inside the same window.
    if (game_code == "AZEE" || game_code == "AZEP") return {0x02063C00, 0x02064400, game_code == "AZEE"};
    return {};
}

namespace {
Addresses g_release;
}  // namespace

void set_release(const std::string& game_code, int revision) { g_release = addresses_for(game_code, revision); }
const Addresses& release_addresses() { return g_release; }

Readback read(const Addresses& a, const std::function<uint32_t(uint32_t)>& peek) {
    Readback r;
    if (!a.oam_lo || a.oam_hi <= a.oam_lo || !peek) return r;
    r.valid = true;
    // A sprite: attribute 0 (y, bits 8-9 the affine / hidden flags), 1 (x), 2 (tile, palette in the top 4 bits).
    for (uint32_t p = a.oam_lo; p + 8 <= a.oam_hi; p += 4) {
        const uint32_t w0 = peek(p);
        const uint32_t a0 = w0 & 0xFFFF, a1 = w0 >> 16;
        if ((a1 & 0x1FF) != 222 || (a0 & 0x300) == 0x200) continue;
        const uint32_t y = a0 & 0xFF, pal = (peek(p + 4) & 0xFFFF) >> 12;
        if (y < 80 || y > 135 || (pal != 8 && pal != 9)) continue;
        r.lever = true;
        r.going = pal == 8;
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
        if (x == 222 && y >= 80 && y <= 135 && (o.palette == 8 || o.palette == 9)) return 1;            // (the lever)
    }
    return 0;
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

bool control_at(int x, int y, bool lever) {
    if (x < 0 || x > 255) return false;  // (a widescreen margin)
    if (y >= 168) return true;           // (Menu, its bar, Jump, Route)
    return lever && x >= 214 && y >= 64 && y < 138;
}

bool has_cannon(const std::function<uint32_t(uint32_t)>& peek) {
    namespace adv = ph::adventure;
    // (the item flags' addresses are the USA release's: Europe's are elsewhere)
    if (!g_release.usa || !peek || peek(adv::kGameModeId) != 2u) return true;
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
        if ((course == 0 || course == kShipBattle) && deck == 1) return ntr::VehicleMode::Boat;  // (the deck with no route: no lever)
        return course == 0 ? ntr::VehicleMode::Map : ntr::VehicleMode::None;
    }
    if (course == kShipBattle) return deck == 0 ? ntr::VehicleMode::None : ntr::VehicleMode::Boat;
    return course == 0 ? ntr::VehicleMode::Boat : ntr::VehicleMode::None;  // (not read: the sea is the ship's)
}

void Boat::reset() {
    going_ = false;
    want_ = -1;
    attempts_ = settle_ = fire_wait_ = 0;
    looking_ = false;
    look_frames_ = look_held_ = 0;
}

void Boat::start(ntr::TouchSeq& seq) {
    // (a tap must start as a new touch, not slide on from the view's: the stylus up a few frames first, or the game
    // still takes the new touch for the drag's end and lets the tap go)
    if (looking_) seq.wait(kLookGap);
    looking_ = false;
}

void Boat::step(const ntr::VehicleIntent& in, const Readback& rb, ntr::TouchSeq& seq, ntr::TouchPoint& look) {
    look = {};
    fired_ = false;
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
            seq.tap(kLeverX, want_ == 1 ? kLeverGoY : kLeverStopY, kTapFrames);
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
        else start(seq);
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
    if (!seq.busy()) {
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
