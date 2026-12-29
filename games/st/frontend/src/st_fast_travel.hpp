// Fast travel in Spirit Tracks (fast_travel.hpp): to any Warp Gate the player has opened, by the game's own gate: the
// train is given the event a gate gives it, plays its own way into the light where it stands on the rails, and comes out
// of the gate chosen. A gate and its partner open together, by one AdventureFlag (the whistle blown at a gate): the
// eight flags are 0x183 to 0x18A, and only their gates can be chosen.
//
// The game's side (USA addresses, the release the adventure menu is for; the gates' WARP and PLYR entries from the
// realms' own maps, t_area0 to t_area3):
//   *(*0x027E0CE0 + 0x38)   the train: +0x04 its state now, +0x08 the next, +0x13C the EntranceInfo it leaves by
//   ov026 0x020DEA58        the train's trigger events (r0 train, r2 the trigger: s8 +7 the kind, 41 a gate; +8 the
//                           gate's WARP id << 16); in a state that takes no gate it does nothing
//   ov026 0x02138E44        the state "driving", stopped or not: the only one a warp starts from
//   ov026 0x02138ED4        the state "into a gate", which the event sets as the next: camera shot 0x3FB, on a gate
//                           that is not there
//   ov026 0x02138E34        the next, "through the gate": shot 0x3FC, then the realm is left. Both end when the state's
//                           frames (train +0x0C) are the shot's length (s16 +0x18 of what 0x02077570 gives for it)
//   *(*0x027E0CD8 + 0x10)   the realm's map in squares, as the game's own actors ask it (ov026 0x02131A04, 0x020E95F4):
//                           u16 +4 and +6 its size, +8 a square's side, +0x0C and +0x10 its origin, +0x14 a pointer
//                           for each column, 20 bytes a square, whose first is the kind: 6 is a tunnel
// The train's Menu bar stops all this, the train standing still under it with the state it was given, so a trip never
// starts under it: it is closed first (the menu opens over it, too), and again should it ever be there on the way.
// So the picture fades to white before the train is given the event, both shots are cut short under it, and the game's
// own white (MASTER_BRIGHT), as the realm is left, takes over.
#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include "fast_travel.hpp"

struct NtrCpu;

namespace st::travel {

using Peek = std::function<uint32_t(uint32_t)>;

constexpr uint32_t kTrainNow = 0x04, kTrainNext = 0x08;  // (the train's state, and the next)
constexpr uint32_t kTrainDriving = 0x02138E44, kTrainThroughGate = 0x02138E34;
constexpr uint32_t kTrainX = 0x1C, kTrainZ = 0x24;  // (20.12 fixed point)
constexpr uint32_t kRealmMapPtr = 0x027E0CD8, kRealmMap = 0x10;
constexpr int kTunnelSquare = 6;

constexpr int kGateFlag0 = 0x183, kGatePairs = 8, kGates = 16;
struct Gate {
    int flag;            // AdventureFlag: open, with its partner
    int realm;           // scene t_area0 + realm: 0 Forest, 1 Snow, 2 Ocean, 3 Fire
    int spawn;           // where a train comes out of it (the realm's PLYR entry)
    int warp;            // its own WARP entry in its realm's map (the way to its partner)
    const char* name;    // where it is, by the nearest place on the Rail Map
};
const Gate& gate(int id);
const char* realm_name(int realm);

class GateTravel final : public ntr::IFastTravelAdapter {
public:
    // What the frontend knows of the game, set each frame before TickFrame.
    struct Now {
        bool driving = false;  // on the Spirit Train
        bool free = false;     // the train's own Menu bar is the player's (no scene, talk, song, touch)
        int scene = -1;        // (st_scenes.hpp)
        bool white = false;    // the game's own fade has its screens white
        bool bar = false;      // the train's Menu bar is open, or on its way: the train stands still under it
        bool map = false;      // a map is open on the touch screen (the route's opens by itself out of a gate)
    };
    explicit GateTravel(Peek peek) : peek_(std::move(peek)) {}
    void set_now(const Now& n) { now_ = n; }

    bool CanFastTravelNow() const override { return !*WhyNot(); }
    const char* WhyNot() const override;
    const char* LockedHint() const override { return "Open this Warp Gate with the train's whistle first."; }
    std::vector<ntr::FastTravelDestination> GetDestinations() const override;
    bool StartWarp(int dest_id) override;
    void TickFrame() override;
    bool IsWarpInProgress() const override { return step_ != Step::Idle; }
    void cancel();
    // The bar is to be closed (a tap on its Menu button): the frontend's to do, with the bar at rest.
    bool wants_bar_closed() const { return step_ != Step::Idle && now_.bar && frames_ % kBarEvery == kBarTap; }
    float white() const { return white_; }  // how much of the picture the white over it hides, 0 to 1

private:
    static constexpr int kBarEvery = 40, kBarTap = 2;  // (tapped again if it is still there: a tap may come too early)
    enum class Step { Idle, Bar, Fade, Ask, Leave };
    void give_up(const char* why);
    bool unlocked(int id) const;
    bool on_the_rails() const;
    bool in_tunnel() const;
    Peek peek_;
    Now now_;
    Step step_ = Step::Idle;
    int id_ = -1, frames_ = 0;
    float white_ = 0;
    bool covered_ = false;  // (the white is wanted: until the game's own)
    bool left_ = false;  // (the realm it left from is gone: the next one is loading)
};

// The request for the game's side: queued by StartWarp, taken by the hook on the adventure update (once a game frame).
struct Request {
    int warp = 0;             // a WARP entry of the realm the train is in: the gate it goes into
    int scene = 0, spawn = 0; // where it comes out
};
enum class Answer { Waiting, Taken, Refused };
void ask(const Request& r);
bool take(Request& r);  // (the hook's)
void answer(Answer a);
Answer answered();
void drop();
void guest_update(NtrCpu* c);  // (st_fast_travel_hook.cpp)

}  // namespace st::travel
