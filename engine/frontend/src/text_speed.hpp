// Faster text (the Text speed setting, off by default): the game's own step that types a message is run again in the
// same frame, once more for Fast, twice for Faster. Here is when it may be. Only plain letters are typed early: a line
// break, a code (a pause, a colour, a page's end: 0x1A) and the text's end keep the game's own pace, so a page's last
// letters never run on into the next page. Pure, no SDL (engine/tests/test_text_speed.cpp).
//
// The steps, their fields and the lost letters are from LinkFarore's PH-PC-Recomp (runtime/src/hle_enh.c, assist.c's
// text_speed_frame, commit 18e9e066) and ST-PC-Recomp (commit 039f0f44); the rule here is this program's own.
#pragma once

#include <atomic>
#include <cstdint>

namespace ntr::text_speed {

inline std::atomic<int> g_setting{0};  // 0 as on the DS, 1 Fast, 2 Faster (written by the main loop, read by the game)

constexpr bool plain(uint32_t ch) { return ch >= 0x20 && ch != 0xFFFF; }

// Whether the next `count` characters at `p` are plain letters.
template <class Peek16>
bool plain_ahead(uint32_t p, int count, const Peek16& peek16) {
    if (!p) return false;
    for (int i = 0; i < count; i++)
        if (!plain(peek16(p + 2u * uint32_t(i)))) return false;
    return true;
}

// One game's step types a few letters a call, over line breaks too, and fills the page in one call when the
// player skips it. After such a call nothing is typed early: what follows can be the next page's.
class PageGuard {
public:
    static constexpr uint32_t kMost = 6;   // letters a call types at most, when it is typing
    static constexpr int kAhead = 5;       // plain letters a call typed early needs before it

    // After the game's own call: `p` the next character. Whether the step may run again this frame.
    template <class Peek16>
    bool own_call(uint32_t p, const Peek16& peek16) {
        const uint32_t from = last_;
        last_ = p;
        if (p < from || p - from > 2 * kMost) return false;  // (another page or message, or the page was filled)
        for (uint32_t q = from; q < p; q += 2)
            if (!plain(peek16(q))) return false;
        return plain_ahead(p, kAhead, peek16);
    }
    // After a call typed early.
    template <class Peek16>
    bool early_call(uint32_t p, const Peek16& peek16) {
        last_ = p;
        return plain_ahead(p, kAhead, peek16);
    }

private:
    uint32_t last_ = 0;
};

// Spirit Tracks' step types one letter a call. What is typed early in the frame of a page's first letter is lost, so
// that letter keeps the game's pace: the early calls begin at the second letter after a break, a code or a jump.
class FirstLetterGuard {
public:
    static constexpr uint32_t kMost = 2;  // letters the game's own call types at most
    static constexpr int kAhead = 2;      // (the last letter before a break or a code keeps the game's pace too)

    // After the game's own call: `p` the next character. Whether the step may run again this frame.
    template <class Peek16>
    bool own_call(uint32_t p, const Peek16& peek16) {
        const uint32_t from = last_;
        last_ = p;
        if (p <= from || p - from > 2 * kMost) return false;  // (another page or message)
        for (uint32_t q = from - 2; q < p; q += 2)
            if (!plain(peek16(q))) return false;
        return plain_ahead(p, kAhead, peek16);
    }
    // After a call typed early.
    template <class Peek16>
    bool early_call(uint32_t p, const Peek16& peek16) {
        last_ = p;
        return plain_ahead(p, kAhead, peek16);
    }

private:
    uint32_t last_ = 0;
};

}  // namespace ntr::text_speed
