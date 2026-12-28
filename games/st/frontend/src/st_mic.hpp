// When the game's microphone has stopped for good (the Whirlwind and the Spirit Flute then hear no blow at all).
//
// The game has one sampler, which loops over a small buffer all the time. The fortune teller's house (overlay 89) stops
// it to record a voice, then starts it again. The ARM7 answers the stop a few instructions before it counts as stopped,
// and refuses a start that arrives in between; the game does not look at the answer and marks the sampler running. From
// then on nothing is heard, in save states made later too. The sign: the sampler that should loop has not moved on.
#pragma once

#include <cstdint>

namespace st::mic {

class Watch {
public:
    // Every time the game asks for the blow, in frame `frame`. looping: the game has the looping sampler marked as
    // running (not a voice recording, which ends by itself). last: the address of the last sample. True: start it again.
    bool look(uint64_t frame, bool looping, uint32_t last) {
        const bool go_on = looping && seen_ && last == last_ && frame >= looked_ && frame - looked_ <= kGap;
        if (!go_on) since_ = frame;
        seen_ = looping;
        last_ = last;
        looked_ = frame;
        if (!go_on || frame - since_ < kStill) return false;
        since_ = frame;  // (and once more after as long, should that start be refused too)
        return true;
    }

private:
    // It takes some 70 samples a frame, so the same address twice means little and over six frames only one thing.
    static constexpr uint64_t kStill = 6;
    static constexpr uint64_t kGap = 4;  // frames without a question (the game may ask every second one): a new look
    bool seen_ = false;
    uint32_t last_ = 0;
    uint64_t looked_ = 0, since_ = 0;
};

}  // namespace st::mic
