// Which clues of the puzzles the player has seen, where the game itself keeps no flag of it ("Auto Puzzle Solve": After the
// clues). Up to 32 of them a game, a bit each; what they are is the game's own profile's (ph_symbols.hpp, st_symbols.hpp).
//
// - In play they live in the port's own memory beside the game's (ntr/recomp.h), which a save state keeps: a state from
//   before a clue was read does not count it as read, and one from before there was such a memory has none.
// - With the game's save: nothing of ours goes into it. A file of ours keeps them beside a fingerprint of the save slot as the
//   game wrote it. A slot loaded gets them back only if it is that very save: a new game, an erased or another slot, and a
//   save from a console have no line there and start with none. (A copied slot is the same play, and matches.)
// Plain logic (engine/tests/test_clue_memory.cpp). Game thread only, but for ClueText.
#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "ntr/recomp.h"

namespace ntr {

// In the port memory's last bytes, which nothing else there may use (NTR_PORT_MEM_KEEP).
class ClueMemory {
public:
    static constexpr uint32_t kAt = NTR_PORT_MEM_BASE + NTR_PORT_MEM_SIZE - NTR_PORT_MEM_KEEP;
    static constexpr uint32_t kMagic = 0x53554C43u;  // "CLUS"

    template <class Peek>
    static uint32_t get(const Peek& peek) {
        const uint32_t bits = peek(kAt + 4);
        return peek(kAt) == kMagic && peek(kAt + 8) == ~bits ? bits : 0;
    }
    template <class Poke>
    static void set(const Poke& poke, uint32_t bits) {
        poke(kAt, kMagic), poke(kAt + 4, bits), poke(kAt + 8, ~bits);
    }
};

// The save slots' lines: a fingerprint and its clues, the newest last.
class ClueBook {
public:
    // Large enough that saving repeatedly on Slot 2 does not evict Slot 1 (copied slots can share a fingerprint,
    // so we refresh on load instead of dropping the previous settled hash).
    static constexpr size_t kMost = 512;

    static uint64_t fingerprint(const uint8_t* data, size_t size) {
        uint64_t h = 0xCBF29CE484222325u;
        for (size_t i = 0; i < size; i++) h = (h ^ data[i]) * 0x100000001B3u;
        return h;
    }
    uint32_t find(uint64_t save) const {
        for (const auto& [k, bits] : lines_)
            if (k == save) return bits;
        return 0;
    }
    // Move an existing entry to the newest end (LRU) without changing its bits.
    void touch(uint64_t save) {
        for (auto it = lines_.begin(); it != lines_.end(); ++it) {
            if (it->first == save) {
                const auto entry = *it;
                lines_.erase(it);
                lines_.push_back(entry);
                return;
            }
        }
    }
    // (true: the book changed. A save with no clue seen needs no line.)
    bool put(uint64_t save, uint32_t bits) {
        if (find(save) == bits) return false;
        drop(save);
        if (bits) lines_.push_back({save, bits});
        if (lines_.size() > kMost) lines_.erase(lines_.begin());
        return true;
    }
    void drop(uint64_t save) { std::erase_if(lines_, [&](const auto& l) { return l.first == save; }); }
    size_t size() const { return lines_.size(); }

    std::string text() const {
        std::string out = "clues 1\n";
        char line[40];
        for (const auto& [k, bits] : lines_) {
            std::snprintf(line, sizeof line, "%016llx %08x\n", static_cast<unsigned long long>(k), unsigned(bits));
            out += line;
        }
        return out;
    }
    void read(const std::string& text) {
        lines_.clear();
        size_t at = 0;
        if (text.rfind("clues 1\n", 0) == 0) at = 8;
        else if (text.rfind("clues 1\r\n", 0) == 0) at = 9;
        else return;
        while (at < text.size()) {
            const size_t end = std::min(text.find('\n', at), text.size());
            unsigned long long k = 0;
            unsigned bits = 0;
            if (std::sscanf(text.substr(at, end - at).c_str(), "%16llx %8x", &k, &bits) == 2 && bits) put(k, bits);
            at = end + 1;
        }
    }

private:
    std::vector<std::pair<uint64_t, uint32_t>> lines_;
};

// The two together, once a frame.
class ClueKeeper {
public:
    static constexpr int kSettle = 60;  // frames without another write: the game is done saving

    struct In {
        bool title = false;    // the title or the file select
        bool playing = false;  // in the game
        bool saved = false;    // the game wrote to its save since the last frame
        const uint8_t* slot = nullptr;  // the slot being played, as the cartridge holds it now
        size_t slot_size = 0;
    };

    // True: the book changed, to be written.
    template <class Peek, class Poke>
    bool step(const In& in, const Peek& peek, const Poke& poke) {
        bool changed = false;
        if (in.title) {
            if (ClueMemory::get(peek)) ClueMemory::set(poke, 0);
            fresh_ = true, wrote_ = false, settle_ = 0;
            return false;
        }
        if (!in.playing) return false;
        if (fresh_ && in.slot) {
            fresh_ = false;
            const uint64_t save = ClueBook::fingerprint(in.slot, in.slot_size);
            book.touch(save);
            ClueMemory::set(poke, book.find(save));
        }
        if (in.saved) settle_ = kSettle;
        if (settle_ > 0 && in.slot && (in.saved || --settle_ == 0)) {
            const uint64_t save = ClueBook::fingerprint(in.slot, in.slot_size);
            // (a save takes the game a few frames: what the slot was in the middle of it is no save)
            if (wrote_ && save != last_) book.drop(last_), changed = true;
            changed |= book.put(save, ClueMemory::get(peek));
            wrote_ = settle_ > 0, last_ = save;
        }
        return changed;
    }
    // A save state was loaded: its memory came with it.
    void on_state_loaded() { fresh_ = false, wrote_ = false, settle_ = 0; }

    ClueBook book;

private:
    bool fresh_ = true;  // a slot is about to be loaded
    bool wrote_ = false;
    uint64_t last_ = 0;
    int settle_ = 0;
};

// The texts that are clues: the game's text hook tells of every message it is about to show (group: its file's number), and
// the ones watched for become bits, taken once a frame.
class ClueText {
public:
    struct Line {
        int group = 0, first = 0, last = 0;  // messages first to last...
        int bit = 0;                         // ...are the clues bit, bit + 1, ...
    };
    static void watch(const Line* lines, size_t count) { lines_ = lines, count_ = count; }
    static void shown(int group, int msg) {
        for (size_t i = 0; i < count_; i++)
            if (lines_[i].group == group && msg >= lines_[i].first && msg <= lines_[i].last)
                bits_.fetch_or(1u << (lines_[i].bit + msg - lines_[i].first));
    }
    static uint32_t take() { return bits_.exchange(0); }

private:
    static inline const Line* lines_ = nullptr;
    static inline size_t count_ = 0;
    static inline std::atomic<uint32_t> bits_{0};
};

// "2 of 5 clues found": up for a while as the page comes up, and not again for the same puzzle until another clue was found or
// the player has been away from it. (A door asks again after every drawing it does not take.)
class ClueNote {
public:
    static constexpr int kShown = 240, kAway = 900;

    // `open`: the page is up, for puzzle `id`, `total` clues to be found (0: nothing to say).
    bool step(bool open, uint32_t id, int found, int total) {
        if (away_ < kAway) away_++;
        if (!open || total <= 0) return left_ = 0, false;
        if (id != id_ || found != found_ || away_ >= kAway) left_ = kShown;
        id_ = id, found_ = found, away_ = 0;
        return left_ > 0 && left_-- > 0;
    }
    void reset() { id_ = 0, found_ = -1, left_ = 0, away_ = kAway; }

private:
    uint32_t id_ = 0;
    int found_ = -1, left_ = 0, away_ = kAway;
};

}  // namespace ntr
