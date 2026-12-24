// Fast travel's guest side (st_fast_travel.hpp): the gate event given to the train. Here, so that the logic has no need
// of the runtime in its test.
#include <cstdio>
#include <cstring>

#include "ntr/recomp.h"
#include "st_fast_travel.hpp"
#include "st_hooks.hpp"
#include "st_showcase.hpp"

namespace st::travel {

namespace {
constexpr uint32_t kTrainEntrance = 0x13C;  // (the train)
constexpr uint32_t kEntranceSpawn = 0x0B;                                        // (EntranceInfo)
constexpr uint32_t kTriggerKind = 0x07, kTriggerParam = 0x08, kGateKind = 41;    // (its trigger)
// (main RAM, or the DTCM: the train is in it)
bool in_ram(uint32_t a) { return a - 0x02000000u < 0x00400000u || a - 0x027E0000u < 0x4000u; }
constexpr uint32_t kTrainFrames = 0x0C;                // (the train: how long in this state)
constexpr uint32_t kGateShot = 0x3FB, kThroughShot = 0x3FC, kShotLength = 0x18;
int g_shots = 0;  // the train is going in, by us: its camera shots still to be cut short

// The two shots of the train going into a gate, each near its end at once: there is no gate where the train is, and the picture is
// white (st_fast_travel.hpp). The states still end themselves, on their shot's last frame.
void cut_shot(NtrCpu* c, uint32_t train) {
    const uint32_t state = g_shots == 2 ? st::addresses().train_into_gate : kTrainThroughGate;
    if (ntr_rd32(c, train + kTrainNow) != state || ntr_rd32(c, train + kTrainNext) != 0) return;
    const uint32_t number = g_shots-- == 2 ? kGateShot : kThroughShot;
    uint32_t saved[16];
    std::memcpy(saved, c->r, sizeof saved);
    c->r[13] = (saved[13] - 0x100u) & ~7u, c->r[0] = number;
    ntr_call(c, st::addresses().camera_shot);
    const uint32_t shot = c->r[0];
    std::memcpy(c->r, saved, sizeof saved);
    if (!in_ram(shot)) return;
    const uint32_t length = ntr_rd32(c, shot + kShotLength) & 0xFFFFu, at = ntr_rd32(c, train + kTrainFrames);
    if (length > 600 || at + 2 >= length) return;
    ntr_wr32(c, train + kTrainFrames, length - 2);
    std::fprintf(stderr, "fast travel: the gate's shot cut from %u frames to %u\n", unsigned(length), unsigned(at + 2));
}
}  // namespace

// Called by the hook before the adventure update (st_warp_adv_update), once a game frame, on land and on the train.
void guest_update(NtrCpu* c) {
    Request r;
    const bool asked = take(r);
    if (g_shots && answered() != Answer::Taken) g_shots = 0;  // (given up, or a state loaded)
    if (!asked && !g_shots) return;
    const uint32_t fn = st::addresses().train_event, into_gate = st::addresses().train_into_gate;
    const uint32_t player = ntr_rd32(c, st::showcase::kPlayerStatePtr);
    const uint32_t train = in_ram(player) ? ntr_rd32(c, player + st::showcase::kPsTrain) : 0;
    if (!asked) {
        if (in_ram(train)) cut_shot(c, train);
        return;
    }
    answer(Answer::Refused);
    if (!fn || !in_ram(train)) {
        std::fprintf(stderr, "fast travel: no train (player %08X)\n", unsigned(player));
        return;
    }
    uint32_t saved[16];
    std::memcpy(saved, c->r, sizeof saved);
    // (the trigger is built on the guest stack, below the hook's sp)
    const uint32_t sp = (saved[13] - 0x100u) & ~7u, trigger = sp + 0x40u;
    for (uint32_t i = 0; i < 0x20u; i += 4) ntr_wr32(c, trigger + i, 0);
    ntr_wr8(c, trigger + kTriggerKind, uint8_t(kGateKind));
    ntr_wr32(c, trigger + kTriggerParam, uint32_t(r.warp) << 16);
    const uint32_t was = ntr_rd32(c, train + kTrainNow);
    c->r[13] = sp, c->r[0] = train, c->r[1] = 0, c->r[2] = trigger, c->r[3] = 0;
    ntr_call(c, fn);
    std::memcpy(c->r, saved, sizeof saved);
    // (the state asked for is the next one, or already the one now: its start says whether it waits)
    const uint32_t now = ntr_rd32(c, train + kTrainNow), next = ntr_rd32(c, train + kTrainNext);
    const bool taken = was != into_gate && (now == into_gate || next == into_gate);
    if (taken) {
        ntr_wr32(c, train + kTrainEntrance, uint32_t(r.scene));
        ntr_wr8(c, train + kTrainEntrance + kEntranceSpawn, uint8_t(r.spawn));
        answer(Answer::Taken);
        g_shots = 2;
    }
    std::fprintf(stderr, "fast travel: gate %02X to scene %d spawn %d %s (train state %08X -> %08X, next %08X)\n", r.warp, r.scene,
                 r.spawn, taken ? "taken" : "refused", unsigned(was), unsigned(now), unsigned(next));
}

}  // namespace st::travel
