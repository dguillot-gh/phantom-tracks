// Fast travel by the Warp Gates (st_fast_travel.hpp).
#include "st_fast_travel.hpp"

#include <algorithm>
#include <cstdio>
#include <string_view>

#include "st_scenes.hpp"
#include "st_showcase.hpp"

namespace st::travel {

namespace {
constexpr int kFadeFrames = 14, kAskFrames = 30, kBarFrames = 180;
constexpr int kCoverFrames = 180, kLeaveFrames = 1200;  // (then the picture, and the controls, come back regardless)

// The rows' order: the realms as they lie on the Rail Map (Snow and Fire above, Forest and Ocean below).
constexpr Gate kGateList[kGates] = {
    {0x189, 1, 13, 0x11, "North of Wellspring Station"},
    {0x185, 1, 12, 0x10, "East of Wellspring Station"},
    {0x184, 1, 11, 0x0F, "Bridge Worker's Home"},
    {0x183, 1, 10, 0x0E, "Anouki Village"},
    {0x186, 3, 18, 0x17, "Goron Village"},
    {0x189, 3, 20, 0x18, "Fire Temple"},
    {0x187, 3, 19, 0x16, "South of Fire Sanctuary"},
    {0x183, 0, 10, 0x11, "North of Whittleton"},
    {0x18A, 0, 13, 0x14, "South of Whittleton"},
    {0x186, 0, 12, 0x13, "South of Forest Sanctuary"},
    {0x185, 0, 11, 0x12, "Trading Post"},
    {0x188, 2, 11, 0x14, "East of Sand Temple"},
    {0x188, 2, 12, 0x15, "South of Sand Sanctuary"},
    {0x18A, 2, 13, 0x16, "East of Pirate Hideout"},
    {0x187, 2, 10, 0x13, "Ocean Temple"},
    {0x184, 2, 9, 0x12, "East of Ocean Sanctuary"},
};

Request g_request;
bool g_asked = false;
Answer g_answer = Answer::Waiting;

int realm_scene(int realm) {
    static const int first = [] {
        for (int i = 0; i < st::kSceneCount; i++)
            if (std::string_view(st::scene_name(i)) == "t_area0") return i;
        return -1;
    }();
    return first < 0 ? -1 : first + realm;
}
int realm_of(int scene) {
    const int r = scene - realm_scene(0);
    return r >= 0 && r < 4 ? r : -1;
}
}  // namespace

const Gate& gate(int id) { return kGateList[id >= 0 && id < kGates ? id : 0]; }

const char* realm_name(int realm) {
    static const char* const kNames[4] = {"Forest Realm", "Snow Realm", "Ocean Realm", "Fire Realm"};
    return realm >= 0 && realm < 4 ? kNames[realm] : "";
}

void ask(const Request& r) { g_request = r, g_asked = true, g_answer = Answer::Waiting; }
bool take(Request& r) {
    if (!g_asked) return false;
    g_asked = false, r = g_request;
    return true;
}
void answer(Answer a) { g_answer = a; }
Answer answered() { return g_answer; }
void drop() { g_asked = false; }

bool GateTravel::unlocked(int id) const {
    if (id < 0 || id >= kGates) return false;
    const st::showcase::Inventory inv = st::showcase::read(peek_);
    const int f = kGateList[id].flag;
    return inv.valid && inv.have_story && (inv.story[size_t(f >> 5)] >> (f & 31) & 1u);
}

bool GateTravel::on_the_rails() const {
    const uint32_t player = peek_(st::showcase::kPlayerStatePtr), train = player ? peek_(player + st::showcase::kPsTrain) : 0;
    return train && peek_(train + kTrainNow) == kTrainDriving && peek_(train + kTrainNext) == 0;
}

bool GateTravel::in_tunnel() const {
    const uint32_t player = peek_(st::showcase::kPlayerStatePtr), train = player ? peek_(player + st::showcase::kPsTrain) : 0;
    const uint32_t realm = peek_(kRealmMapPtr), map = realm ? peek_(realm + kRealmMap) : 0;
    if (!train || !map) return false;
    const uint32_t size = peek_(map + 4);
    const int32_t side = int32_t(peek_(map + 8));
    const int64_t x = int64_t(int32_t(peek_(train + kTrainX))) + int32_t(peek_(map + 0x0C));
    const int64_t z = int64_t(int32_t(peek_(train + kTrainZ))) + int32_t(peek_(map + 0x10));
    if (side <= 0 || x < 0 || z < 0 || x / side >= int64_t(size & 0xFFFF) || z / side >= int64_t(size >> 16)) return false;
    const uint32_t column = peek_(map + 0x14 + uint32_t(x / side) * 4);
    return column && int(peek_(column + uint32_t(z / side) * 20) & 0xFF) == kTunnelSquare;
}

const char* GateTravel::WhyNot() const {
    if (!now_.driving) return "From your train, out on the rails.";
    if (realm_of(now_.scene) < 0 || !now_.free || !on_the_rails() || IsWarpInProgress()) return "Not available right now.";
    if (in_tunnel()) return "Drive out of the tunnel first.";
    for (int i = 0; i < kGates; i++)
        if (unlocked(i)) return "";
    return "Open a Warp Gate with the train's whistle first.";
}

std::vector<ntr::FastTravelDestination> GateTravel::GetDestinations() const {
    std::vector<ntr::FastTravelDestination> all;
    for (int i = 0; i < kGates; i++)
        all.push_back({i, kGateList[i].name, realm_name(kGateList[i].realm), unlocked(i)});
    return all;
}

bool GateTravel::StartWarp(int dest_id) {
    if (!CanFastTravelNow() || !unlocked(dest_id)) return false;
    id_ = dest_id, frames_ = 0, left_ = false, covered_ = !now_.bar, step_ = now_.bar ? Step::Bar : Step::Fade;
    std::fprintf(stderr, "fast travel: to %s, %s\n", kGateList[id_].name, realm_name(kGateList[id_].realm));
    return true;
}

void GateTravel::cancel() {
    drop();
    step_ = Step::Idle, covered_ = false, white_ = 0;
}

void GateTravel::give_up(const char* why) {
    std::fprintf(stderr, "fast travel: given up: %s\n", why);
    const float white = white_;
    cancel();
    white_ = white;  // (it fades away)
}

void GateTravel::TickFrame() {
    const float step = 1.0f / kFadeFrames;
    white_ = covered_ ? std::min(1.0f, white_ + step) : std::max(0.0f, white_ - step);
    if (step_ == Step::Idle) return;
    frames_++;
    if (step_ == Step::Bar) {  // (the Menu bar was up: nothing moves until it is gone)
        if (!now_.bar && now_.free) covered_ = true, step_ = Step::Fade, frames_ = 0;
        else if (frames_ > kBarFrames) give_up("the Menu bar stays open");
        return;
    }
    if (step_ == Step::Fade) {
        if (now_.bar) {  // (it opened as the trip began)
            covered_ = false, step_ = Step::Bar, frames_ = 0;
            return;
        }
        if (frames_ < kFadeFrames) return;
        const int here = realm_of(now_.scene);
        if (here < 0 || !now_.driving || !on_the_rails() || in_tunnel()) return give_up("the train is not driving now");
        Request r;
        for (const Gate& g : kGateList)
            if (g.realm == here) r.warp = g.warp;  // (any of this realm's: where it leads is put right by the hook)
        r.scene = realm_scene(kGateList[id_].realm), r.spawn = kGateList[id_].spawn;
        ask(r);
        step_ = Step::Ask, frames_ = 0;
        return;
    }
    if (step_ == Step::Ask) {
        if (answered() == Answer::Taken) {
            step_ = Step::Leave, frames_ = 0;
        } else if (answered() == Answer::Refused || frames_ > kAskFrames) {
            give_up("the train takes no gate now");
        }
        return;
    }
    // Into the light, the realm loaded, out of the gate: over when the train is the player's again, or the route's map is
    // open: the game opens it by itself there, and waits for the player's route.
    if (covered_ && now_.white) covered_ = false, white_ = 0;  // (the game's own white is under it)
    if (frames_ > kCoverFrames) covered_ = false;
    if (!now_.driving || !now_.free) left_ = true;
    if (left_ && now_.driving && (now_.free || now_.map) && !now_.bar && now_.scene == realm_scene(kGateList[id_].realm)) {
        std::fprintf(stderr, "fast travel: arrived (%d frames)\n", frames_);
        cancel();
    } else if (frames_ > kLeaveFrames) {
        give_up("no arrival");
    }
}

}  // namespace st::travel
