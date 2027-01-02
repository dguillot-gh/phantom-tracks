// Spirit Tracks: Link changes into the chosen outfit where he stands (st_outfit.hpp).
//
// The story has him change in place, with func_ov058_02152a24 and 02152968 (Europe's names), which are in the field's
// overlay only. The same steps are done here, all but its first: the flip of the "wears" bit, which the save keeps.
// Both of his files must be in memory for it. The game loads both only where the story needs them (scenes 40 and 47),
// so st_outfit_load_slot has it load both (some 27 KB; 108 KB were left in the fullest scene looked at), but not in the
// Tower, the temples and the boss scenes: their texture memory has no room for it (st_outfit.hpp, full_scene).
#include <atomic>
#include <cstdint>
#include <cstring>

#include "ntr/recomp.h"
#include "st_outfit.hpp"

namespace st::outfit {
namespace {

// The same in every release (data_027e09a4: scene +0, multiplayer +0x0C and +0x60; data_027e0d34 -> Link).
constexpr uint32_t kGameState = 0x027E09A4, kPlayerLink = 0x027E0D34;
constexpr uint32_t kHeapFree = 0x020011F5;  // (the heap): the bytes it can still give
constexpr uint32_t kNoModel = 0xFFFFFFFFu;  // the model's kind +8: none of the special ones (0x020EA848's)
constexpr uint32_t kIconCode = 0x1C04B510;  // push {r4, lr}; adds r4, r0, #0: the on-foot overlay is there

struct Functions {
    uint32_t heaps;                  // the heaps `new` takes from; [1] is the scene's
    uint32_t body, part, texture;    // (0, kind, 0): Link's two models and their texture, of the outfit he should wear
    uint32_t voice, icon, sounds;    // (Link): what else goes by the outfit
    uint32_t set_model, relink, set_texture;
    uint32_t anim_a, anim_b, apply;  // his animation, started again on the new model
};
constexpr Functions kUsa = {0x0204997C, 0x0208EABD, 0x0208EB25, 0x0208EA51, 0x0208C8F5, 0x020DCC9D, 0x0208D3DD,
                            0x0208C001, 0x02082DD9, 0x02083740, 0x020936F8, 0x0209376C, 0x020830B4};
constexpr Functions kEur = {0x0204999C, 0x0208EADD, 0x0208EB45, 0x0208EA71, 0x0208C915, 0x020DCCBD, 0x0208D3FD,
                            0x0208C021, 0x02082DF9, 0x02083760, 0x02093718, 0x0209378C, 0x020830D4};
constexpr Functions kEur1 = {0x0204999C, 0x0208EB31, 0x0208EB99, 0x0208EAC5, 0x0208C965, 0x020DCDDD, 0x0208D451,
                             0x0208C071, 0x02082E2D, 0x02083794, 0x0209376C, 0x020937E0, 0x02083108};

const Functions* functions() {
    switch (release()) {
        case Release::Usa: return &kUsa;
        case Release::Eur: return &kEur;
        case Release::Eur1: return &kEur1;
        case Release::None: break;
    }
    return nullptr;
}

uint32_t call(NtrCpu* c, uint32_t fn, uint32_t r0, uint32_t r1 = 0, uint32_t r2 = 0, uint32_t r3 = 0) {
    c->r[0] = r0, c->r[1] = r1, c->r[2] = r2, c->r[3] = r3;
    ntr_call(c, fn);
    return c->r[0];
}

// False: not now (he is on something with a model of its own), look again.
bool change(NtrCpu* c, const Functions& f, uint32_t link) {
    const uint32_t model = ntr_rd32(c, link + 0x70), state = ntr_rd32(c, link + 0xA0);
    if (!model || !state) return false;
    if (ntr_rd32(c, model + 4) != 0 || ntr_rd32(c, model + 8) != kNoModel || ntr_rd32(c, model + 0xDC) != 0) return false;
    const uint32_t a = ntr_rd32(c, model + 0x14), b = ntr_rd32(c, model + 0x18);
    if (!a || !b) return false;
    const uint32_t body = call(c, f.body, 0, kNoModel, 0);
    if (body == ntr_rd32(c, model + 0x0C)) return true;  // (he wears it)
    const uint32_t part = call(c, f.part, 0, kNoModel, 0), texture = call(c, f.texture, 0, kNoModel, 0);
    // Not in memory (a full scene, a save state from before, or no room): with the next area, which loads the chosen one.
    if (!body || !part || !texture) return true;
    call(c, f.voice, link);
    call(c, f.icon, link);
    call(c, f.sounds, link);
    ntr_wr32(c, model + 0x0C, body);
    ntr_wr32(c, model + 0x10, part);
    call(c, f.set_model, a, ntr_rd32(c, a + 0x60), body);
    call(c, f.set_model, b, ntr_rd32(c, b + 0x60), part);
    call(c, f.relink, model, 0);
    call(c, f.set_texture, model + 0x6C, texture);
    const uint32_t x = call(c, f.anim_a, state), y = call(c, f.anim_b, state);
    c->r[13] -= 8;
    ntr_wr32(c, c->r[13], 0);  // (a fifth argument)
    call(c, f.apply, model, ntr_rd16(c, link + 0x30), x, y);
    c->r[13] += 8;
    return true;
}

}  // namespace

void update(NtrCpu* c) {
    const Functions* f = change_wanted() ? functions() : nullptr;
    if (!f || ntr_rd32(c, f->icon & ~1u) != kIconCode) return;
    const uint32_t holder = ntr_rd32(c, kPlayerLink), link = holder ? ntr_rd32(c, holder) : 0;
    if (!link) return;
    const NtrCpu before = *c;
    want_change(false);  // (first: the menu may ask again meanwhile)
    if (!change(c, *f, link)) want_change(true);
    std::memcpy(c->r, before.r, sizeof c->r);
    c->n = before.n, c->z = before.z, c->c = before.c, c->v = before.v;
}

}  // namespace st::outfit

// func_ov000_0208e874 (Europe's name), `after`: whether a scene loads one of Link's files (r0 = his flags, r1 = the
// player, r2 = the file: 3 green, 4 uniform; r3 = 0 on the second pass, for the battles).
extern "C" void st_outfit_load_slot(NtrCpu* c, const uint32_t* args) {
    using namespace st::outfit;
    const Functions* f = functions();
    if (!f || (c->r[0] & 0xFF) != 0) return;
    const uint32_t gs = ntr_rd32(c, kGameState);
    if (!gs || ntr_rd32(c, gs + 0x60) == 1 || ntr_rd8(c, gs + 0x0C) == 1) return;  // (multiplayer: as the game has it)
    if (args[2] != 3 && args[2] != 4) return;
    uint32_t saved[16];
    std::memcpy(saved, c->r, sizeof saved);
    const uint32_t left = call(c, kHeapFree, ntr_rd32(c, f->heaps + 4));
    std::memcpy(c->r, saved, sizeof saved);
    if (load_both(ntr_rd32(c, gs), args[1], args[2], args[3], ntr_rd8(c, args[0]), left)) c->r[0] = 1;
}
