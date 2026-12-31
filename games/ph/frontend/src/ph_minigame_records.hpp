// The minigames' own records, for the trophies about them (achievements.cpp): read from the games' objects, which are
// there only while their overlay is. Each is known by its class (the first word) before anything in it is believed: other
// overlays use the same memory.
#pragma once

#include "ph_game_memory.hpp"

#include <algorithm>
#include <cstdint>

namespace ph::minigame_records {

struct Reached {
    bool goron_30s = false;     // #49: the Goron Game finished in 30.00 s or less
    bool hits_90 = false;       // #52: 90 hits in the sword training since the last one taken
    bool cannon_2640 = false;   // #53: the Cannon Game's score came to 2640
    bool hits_over_200 = false; // #56: more than 200 hits in one sword training
    bool combo_25 = false;      // #57: 25 targets of the Shooting Range in a row
};

class Tracker {
public:
    template <class Peek>
    Reached step(const Peek& peek, uint32_t course, const game_memory::Minigames& at) {
        Reached out;
        if (!at.goron) return out;
        if (course == 27) goron(peek, at, out); else goron_ = {};
        if (course == 1) cannon(peek, at, out); else cannon_ = {};
        if (course == 7) training(peek, at, out); else training_ = {};
        if (course == 12) range(peek, at, out); else range_ = {};
        return out;
    }

private:
    static bool ram(uint32_t a, uint32_t size) { return a >= 0x02000000u && a < 0x02400000u - size && !(a & 3u); }
    template <class Peek>
    static uint32_t u8(const Peek& peek, uint32_t a) { return (peek(a & ~3u) >> (8 * (a & 3u))) & 0xFFu; }
    template <class Peek>
    static uint32_t u16(const Peek& peek, uint32_t a) { return (peek(a & ~3u) >> (8 * (a & 2u))) & 0xFFFFu; }

    // The clock (30 a second) stops, and +0x11 is set, at the goal; not when the time is up (+0x10) or at a give-up (+0x12).
    template <class Peek>
    void goron(const Peek& peek, const game_memory::Minigames& at, Reached& out) {
        const uint32_t p = peek(at.goron);
        if (!ram(p, 0x14) || peek(p) != at.goron_class) return void(goron_ = {});
        const bool done = u8(peek, p + 0x11) == 1;
        const uint32_t ticks = u16(peek, at.goron + 4);
        out.goron_30s = goron_.object == p && !goron_.done && done && !u8(peek, p + 0x10) && !u8(peek, p + 0x12) &&
                        peek(at.goron_targets) == 0 && ticks >= 1 && ticks <= 900;
        goron_ = {p, done};
    }

    // The last game's score is still there for the first frames, before the object is.
    template <class Peek>
    void cannon(const Peek& peek, const game_memory::Minigames& at, Reached& out) {
        const uint32_t p = peek(at.cannon);
        if (!ram(p, 4) || peek(p) != at.cannon_class) return void(cannon_ = {});
        const uint32_t score = u16(peek, at.cannon + 4);
        out.cannon_2640 = cannon_.object == p && cannon_.score < 2640 && score >= 2640 && score <= 9999;
        cannon_ = {p, score};
    }

    // The trainer is an actor ("FLNK"): +0x480 what it does, +0x4DC the hits, +0x4E2 the times Link was hit (3 end it; his
    // hearts are not touched), +0x4E3 the lesson (4: the training itself).
    template <class Peek>
    void training(const Peek& peek, const game_memory::Minigames& at, Reached& out) {
        const uint32_t actor = trainer(peek, at);
        if (!actor) return void(training_ = {});
        const uint32_t doing = peek(actor + 0x480), hits = u16(peek, actor + 0x4DC), taken = u8(peek, actor + 0x4E2);
        const bool talking = doing <= 1 || doing == 11 || doing == 12;
        if (u8(peek, actor + 0x4E3) != 4 || talking || hits > 999) return void(training_ = {});
        Training now{actor, hits, taken, taken ? 0u : hits};
        if (training_.actor == actor && hits >= training_.hits) {
            const uint32_t more = hits - training_.hits;
            if (taken && taken == training_.taken) now.streak = training_.streak + more;
            out.hits_90 = more && now.streak >= 90;
            out.hits_over_200 = more && hits > 200;
        }
        training_ = now;
    }

    template <class Peek>
    static uint32_t trainer(const Peek& peek, const game_memory::Minigames& at) {
        const uint32_t actors = peek(0x027E0FE4u);  // gActorManager
        if (!ram(actors, 0x14)) return 0;
        const uint32_t table = peek(actors + 0x10);
        const uint32_t count = std::min({peek(actors) & 0xFFFFu, peek(actors + 4) + 1u, 1024u});
        if (!ram(table, count * 4)) return 0;
        for (uint32_t i = 0; i < count; i++) {
            const uint32_t a = peek(table + i * 4);
            if (ram(a, 0x4E8) && peek(a + 4) == 0x464C4E4Bu)
                return peek(a) == at.trainer_class && peek(a + 0x474) == at.trainer_states ? a : 0;
        }
        return 0;
    }

    // +0x58 the score, +0x5A what the last hit was worth: 10 more each time up to 50, and 0 again at a miss or a red target.
    // That worth is the game's own idea of a row; it does not count them.
    // An arrow shot away from the targets does not end it there, nor here.
    template <class Peek>
    void range(const Peek& peek, const game_memory::Minigames& at, Reached& out) {
        const uint32_t p = peek(at.range);
        if (!ram(p, 0x68) || peek(p) != at.range_class || u8(peek, p + 0x64) != 1 || u8(peek, p + 0x65) != 0)
            return void(range_ = {});
        const uint32_t score = u16(peek, p + 0x58), worth = u16(peek, p + 0x5A), left = peek(p + 0x5C);
        Range now{p, score, worth, left, 0};
        if (range_.object == p && left <= range_.left && score >= range_.score && worth) {
            const uint32_t more = score - range_.score;
            if (more && worth == 10) now.row = 1;  // the first of a row, even when the miss was in the same frame
            else if (worth >= range_.worth) now.row = range_.row + (more > worth ? 2 : more ? 1 : 0);  // (two arrows at once)
            out.combo_25 = now.row >= 25 && now.row > range_.row;
        }
        range_ = now;
    }

    struct Goron { uint32_t object = 0; bool done = false; } goron_;
    struct Cannon { uint32_t object = 0, score = 0; } cannon_;
    struct Training { uint32_t actor = 0, hits = 0, taken = 0, streak = 0; } training_;
    struct Range { uint32_t object = 0, score = 0, worth = 0, left = 0, row = 0; } range_;
};

}  // namespace ph::minigame_records
