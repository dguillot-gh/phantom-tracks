// Fast travel in Phantom Hourglass (fast_travel.hpp): to a Golden Frog's place by its symbol on the Cyclone Slate, as
// the player would - the ship's Menu bar, the Slate, the symbol drawn a point a frame - so the game plays its own
// cyclone and loads the place itself. Only the frogs the game says are known: struck by the cannon, with that quarter's
// chart found, and the Slate in the bag.
//
// The game's side is the Slate's object (overlay 15, the sea; USA addresses, the release the adventure menu is for):
//   0x0217E5CC  its update, r0 the object: +0x0C its state (SlateState), +0x1C the frog it read (6: none)
//   0x0217EBDC  ... its state 6 goes through the six frogs, leaves out those 0x0217F3FC says are not the player's,
//               and keeps the best match in r8, stored at 0x0217EC70. While a warp of ours is on, a hook there makes
//               it the frog chosen, so a stroke the game reads as another's still goes to the right place.
//   0x0218E658  the frogs' table, 40 bytes each: +0x18 the AdventureFlag
#pragma once

#include "ph_game_memory.hpp"

#include <cstdint>
#include <functional>
#include <vector>

#include "fast_travel.hpp"
#include "touch_seq.hpp"

struct NtrCpu;

namespace ph::travel {

using Peek = std::function<uint32_t(uint32_t)>;

enum SlateState : int {
    kSlateClosed = 0, kSlateOpening = 1, kSlateReady = 3, kSlateDrawing = 4, kSlateReading = 6, kSlateRefused = 7,
    kSlateTaken = 8, kSlateWarp = 10, kSlateClosing = 11,
};

// A frog's symbol: the stylus's path over a box of 60 x 60, as the game keeps it (up to 8 points).
struct Symbol {
    int count;
    struct Point {
        int x, y;
    } at[8];
};
const Symbol& symbol(int frog);
// The path on the touch screen, a point a frame: the symbol in the middle of the part of the Slate that takes it.
std::vector<ntr::TouchPoint> stroke(int frog);

class FrogTravel final : public ntr::IFastTravelAdapter {
public:
    // What the frontend knows of the game, set each frame before TickFrame.
    struct Now {
        bool sailing = false;  // on the S.S. Linebeck, at sea
        bool free = false;     // the game's own Menu bar is the player's (no scene, message, shop, cannon, touch)
        bool bar_up = false;   // (the ship's Menu bar is open)
        bool battle = false;   // the ship's fight with Bellum's Ghost Ship, not at sea (for WhyNot's words only)
    };
    explicit FrogTravel(Peek peek, uint32_t game_mode = game_memory::kUsa.game_mode)
        : peek_(std::move(peek)), game_mode_(game_mode) {}
    void set_now(const Now& n) { now_ = n; }
    const Now& now() const { return now_; }

    bool CanFastTravelNow() const override;
    const char* WhyNot() const override;
    const char* LockedHint() const override { return "Hit this Golden Frog with the cannon first."; }
    std::vector<ntr::FastTravelDestination> GetDestinations() const override;
    bool StartWarp(int dest_id) override;
    void TickFrame() override;
    bool IsWarpInProgress() const override { return step_ != Step::Idle; }

    // The touch screen this frame, while a warp is in progress.
    ntr::TouchPoint touch() const { return touch_; }
    // Given up (a state loaded, a restart): the controls are the player's at once.
    void cancel();

private:
    enum class Step { Idle, OpenSlate, Draw, Judge, Leave };
    void open_slate();
    void go(Step s);
    void fail(const char* why);
    bool unlocked(int frog) const;
    Peek peek_;
    uint32_t game_mode_;
    Now now_;
    Step step_ = Step::Idle;
    int frog_ = -1, frames_ = 0, tries_ = 0;
    int stale_ = 0;  // frames since the Slate's object last ran
    uint32_t seen_ = 0;
    size_t at_ = 0;
    ntr::TouchSeq seq_;
    std::vector<ntr::TouchPoint> path_;
    ntr::TouchPoint touch_;
};

// The Slate's object, from the hook on its update, and how many times it has run.
struct Slate {
    uint32_t object = 0;
    uint32_t updates = 0;
};
Slate slate();
void slate_updated(uint32_t object);  // (the hook's)
int chosen_frog();                    // the frog the Slate must read, -1: whatever is drawn

}  // namespace ph::travel
