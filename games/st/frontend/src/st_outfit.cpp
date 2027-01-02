// Spirit Tracks: Link's outfit hook (st_outfit.hpp).
// Caller return addresses (call_addr + 4, Thumb bit masked out on lookup) are derived from zeldaret/st
// relocations to _ZN9Inventory17HasRecruitUniformEv across USA (BKIE: 0x020A8660),
// Europe Rev 0 (BKIP: 0x020A8680), and Europe Rev 1 (BKIP rev 1: 0x020A86D4).
#include "st_outfit.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "ntr/recomp.h"

namespace st::outfit {
namespace {

struct CallerEntry {
    uint32_t ret_addr;  // call_addr + 4 (bit 0 cleared)
    Caller caller;
};

// BKIE (USA): _ZN9Inventory17HasRecruitUniformEv = 0x020A8660
constexpr CallerEntry kUsaCallers[] = {
    // Visual / model / render-state loaders (ov000)
    {0x0208C914u, Caller::PlayerModel},      // PlayerActorBase::func_ov000_0208c914 (call 0x0208C910)
    {0x0208D42Cu, Caller::PlayerModel},      // PlayerActorBase::func_ov000_0208d3fc (call 0x0208D428)
    {0x0208E844u, Caller::FileChoice},       // func_ov000_0208e858                  (call 0x0208E840)
    {0x0208EA6Cu, Caller::PlayerModel},      // func_ov000_0208ea70 (.NSBTX loader)  (call 0x0208EA68)
    {0x0208EDA6u, Caller::PlayerModel},      // func_ov000_0208ed64                  (call 0x0208EDA2)
    {0x0208EE16u, Caller::PlayerModel},      // func_ov000_0208ee28                  (call 0x0208EE12)
    // Train driver / train Link (ov001, ov026)
    {0x020BF756u, Caller::TrainDriver},      // UnkStruct_027e0d00::func_ov001_020bf768 (call 0x020BF752)
    {0x020DC61Cu, Caller::TrainDriver},      // UnkStruct_027e0ce0_38 ctor           (call 0x020DC618)
    // On-foot Link icon / sprite (ov031)
    {0x020DCCAAu, Caller::PlayerLandIcon},   // PlayerLinkActor::func_ov031_020dccbc (call 0x020DCCA6)
    // Inventory / Collection screen (ov002) -> keep true answer
    {0x020B80E2u, Caller::InventoryUi},      // func_ov002_020b7a50                  (call 0x020B80DE)
    {0x020B9C7Cu, Caller::InventoryUi},      // func_ov002_020b9c2c                  (call 0x020B9C78)
    // Dialogue / event / storyboard / unverified UI -> keep true answer
    {0x020B6636u, Caller::DialogueOrEvent},  // ov006 func_ov006_020b6574            (call 0x020B6632)
    {0x020B6B58u, Caller::DialogueOrEvent},  // ov011 func_ov011_020b6628            (call 0x020B6B54)
    {0x020B87ECu, Caller::DialogueOrEvent},  // ov011 func_ov011_020b86ec            (call 0x020B87E8)
    {0x021585B8u, Caller::DialogueOrEvent},  // ov062 ActorUnkNICO::func_ov062_02158530 (call 0x021585B4)
    {0x0216AD04u, Caller::DialogueOrEvent},  // ov088 ActorUnkDMCH::func_ov088_0216abf8 (call 0x0216AD00)
};

// BKIP (Europe Rev 0): _ZN9Inventory17HasRecruitUniformEv = 0x020A8680
constexpr CallerEntry kEurCallers[] = {
    {0x0208C934u, Caller::PlayerModel},
    {0x0208D44Cu, Caller::PlayerModel},
    {0x0208E864u, Caller::FileChoice},
    {0x0208EA8Cu, Caller::PlayerModel},
    {0x0208EDC6u, Caller::PlayerModel},
    {0x0208EE36u, Caller::PlayerModel},
    {0x020BF776u, Caller::TrainDriver},
    {0x020DC63Cu, Caller::TrainDriver},
    {0x020DCCCau, Caller::PlayerLandIcon},
    {0x020B8102u, Caller::InventoryUi},
    {0x020B9C9Cu, Caller::InventoryUi},
    {0x020B6656u, Caller::DialogueOrEvent},
    {0x020B6B78u, Caller::DialogueOrEvent},
    {0x020B880Cu, Caller::DialogueOrEvent},
    {0x021585D8u, Caller::DialogueOrEvent},
    {0x0216AD24u, Caller::DialogueOrEvent},
};

// BKIP1 (Europe Rev 1): _ZN9Inventory17HasRecruitUniformEv = 0x020A86D4
constexpr CallerEntry kEur1Callers[] = {
    {0x0208C984u, Caller::PlayerModel},
    {0x0208D4A0u, Caller::PlayerModel},
    {0x0208E8B8u, Caller::FileChoice},
    {0x0208EAE0u, Caller::PlayerModel},
    {0x0208EE1Au, Caller::PlayerModel},
    {0x0208EE8Au, Caller::PlayerModel},
    {0x020BF7B6u, Caller::TrainDriver},
    {0x020DC75Cu, Caller::TrainDriver},
    {0x020DCDEAu, Caller::PlayerLandIcon},
    {0x020B8142u, Caller::InventoryUi},
    {0x020B9CDCu, Caller::InventoryUi},
    {0x020B6696u, Caller::DialogueOrEvent},
    {0x020B6BB8u, Caller::DialogueOrEvent},
    {0x020B884Cu, Caller::DialogueOrEvent},
    {0x021586F8u, Caller::DialogueOrEvent},
    {0x0216AEA4u, Caller::DialogueOrEvent},
};

struct ReleaseTable {
    const CallerEntry* entries;
    std::size_t count;
};

constexpr ReleaseTable kNone = {nullptr, 0};
constexpr ReleaseTable kUsa = {kUsaCallers, sizeof(kUsaCallers) / sizeof(kUsaCallers[0])};
constexpr ReleaseTable kEur = {kEurCallers, sizeof(kEurCallers) / sizeof(kEurCallers[0])};
constexpr ReleaseTable kEur1 = {kEur1Callers, sizeof(kEur1Callers) / sizeof(kEur1Callers[0])};

std::atomic<const ReleaseTable*> g_table{&kNone};
std::atomic<int> g_mode{static_cast<int>(Mode::Story)};
std::atomic<bool> g_change{false};

}  // namespace

bool usable(const std::string& game_code, int revision) {
    if (game_code == "BKIE") return true;
    if (game_code == "BKIP" && (revision == 0 || revision == 1)) return true;
    return false;
}

bool set_release(const std::string& game_code, int revision) {
    if (game_code == "BKIE") {
        g_table.store(&kUsa, std::memory_order_release);
        return true;
    }
    if (game_code == "BKIP" && revision == 0) {
        g_table.store(&kEur, std::memory_order_release);
        return true;
    }
    if (game_code == "BKIP" && revision == 1) {
        g_table.store(&kEur1, std::memory_order_release);
        return true;
    }
    g_table.store(&kNone, std::memory_order_release);
    return false;
}

void set_mode(Mode m) {
    if (g_mode.exchange(to_index(m), std::memory_order_relaxed) != to_index(m)) want_change(true);
}

void want_change(bool on) { g_change.store(on, std::memory_order_release); }
bool change_wanted() { return g_change.load(std::memory_order_acquire); }

Release release() {
    const ReleaseTable* t = g_table.load(std::memory_order_acquire);
    return t == &kUsa ? Release::Usa : t == &kEur ? Release::Eur : t == &kEur1 ? Release::Eur1 : Release::None;
}

Mode mode() { return from_index(g_mode.load(std::memory_order_relaxed)); }

Caller classify_lr(uint32_t lr) {
    const ReleaseTable* t = g_table.load(std::memory_order_acquire);
    if (!t || !t->entries) return Caller::Unknown;
    const uint32_t ret = lr & ~1u;
    for (std::size_t i = 0; i < t->count; ++i) {
        if (t->entries[i].ret_addr == ret) return t->entries[i].caller;
    }
    return Caller::Unknown;
}

}  // namespace st::outfit

// Overlay 0 Inventory::HasRecruitUniform() `after` hook.
// Runs right after HasRecruitUniform() computes its real return value in c->r[0] without touching
// Inventory::mFlags or Inventory::mUnk_12. Only overrides c->r[0] for verified visual/driver callers.
extern "C" void st_outfit_has_uniform(NtrCpu* c, const uint32_t* /*args*/) {
    using namespace st::outfit;
    const Caller caller = classify_lr(c->r[14]);
    const bool game_answer = (c->r[0] & 0xFFu) != 0;
    bool answer = resolve(mode(), game_answer, caller);
    if (caller == Caller::PlayerModel || caller == Caller::PlayerLandIcon) {
        // data_027e0ce0 (the same in every release) +0x1C: the players' files, from +8 on; Link's 3 and 4.
        const uint32_t holder = ntr_rd32(c, 0x027E0CE0), files = holder ? ntr_rd32(c, holder + 0x1C) : 0;
        if (files) answer = there(answer, ntr_rd32(c, files + 0x14) != 0, ntr_rd32(c, files + 0x18) != 0);
    }
    if (answer != game_answer) c->r[0] = answer ? 1u : 0u;
}
