// NitroSDK's VBlank count (OS_GetVBlankCount: the word at 0x027FFC3C) is counted by the ARM7, in its own VBlank IRQ
// handler. Both games pace their tick by it (PH's Game::Run, zeldaret/ph: wait until the count has gone up by the
// tick's frames, 2 in the field for a 30 Hz tick, then swap the 3D). On the DS the ARM7 has counted a VBlank before
// the ARM9, woken by the same VBlank, is through its handler and back in the game thread.
//
// Here the ARM9 runs at 4 times the DS's clock and ahead of the ARM7 by a scheduler slice, so the game thread woke,
// found the count not raised yet and slept to the next VBlank: a tick of 3 or 4 VBlanks instead of 2, the game at 20
// or 15 Hz instead of 30 while the DS ran its 60 frames (issue #204: Link in slow motion, music normal; --fps-probe
// showed "new 3D 20/60" in both games).
//
// So the ARM9 takes a VBlank IRQ only once the ARM7 has counted that VBlank, waiting (as if halted) at most
// kMaxWaitCycles. Only while the count is seen to tick once a frame (a NitroSDK game, the ARM7 awake).
#pragma once

#include <cstdint>

namespace ntr {

class VBlankCountGate {
public:
    static constexpr uint32_t kAddress = 0x027FFC3Cu;          // HW_VBLANK_COUNT_BUF
    static constexpr uint64_t kMaxWaitCycles = 4 * 2130;       // 4 scanlines of the 33 MHz system clock
    static constexpr int kVBlankLine = 192;

    // At the end of each frame (after its VBlank lines): the count then.
    void frame_end(uint32_t count) {
        live_ = valid_ && count != last_;
        last_ = count;
        valid_ = true;
        decided_ = false;
    }

    // A VBlank IRQ is about to be taken on line `vcount` with the count at `count`: whether to hold the ARM9 until the
    // count moves. Decided once a frame (a wait that runs out is not retried).
    bool should_wait(int vcount, uint32_t count) {
        if (decided_ || vcount < kVBlankLine) return false;
        decided_ = true;
        return live_ && count == last_;
    }

    // Whether the ARM7 has counted this frame's VBlank.
    bool counted(uint32_t count) const { return count != last_; }

    bool live() const { return live_; }

    // After a save state loads: nothing known until two frames have ended.
    void reset() { *this = VBlankCountGate{}; }

private:
    uint32_t last_ = 0;
    bool valid_ = false, live_ = false, decided_ = false;
};

}  // namespace ntr
