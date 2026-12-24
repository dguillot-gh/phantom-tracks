// Fast travel's hooks on the Cyclone Slate (ph_fast_travel.hpp; config/azee/hooks.txt). Here, so that the logic has no
// need of the runtime in its test.
#include <cstdio>

#include "ntr/recomp.h"
#include "ph_fast_travel.hpp"

// Overlay 15 0x0217E5CC (r0: the Slate's object), before its update.
extern "C" void ph_slate_update(NtrCpu* c) { ph::travel::slate_updated(c->r[0]); }

// Overlay 15 0x0217EC70, the frog it read (r8; 6: none) about to be stored: the one chosen in the menu, while the menu's
// warp is on. (It is unlocked: StartWarp checked what the game checks.) The game's own code goes on.
extern "C" int ph_slate_frog(NtrCpu* c) {
    const int want = ph::travel::chosen_frog();
    if (want < 0) return 0;
    if (c->r[8] != uint32_t(want)) std::fprintf(stderr, "fast travel: the Slate read %u, not %d\n", unsigned(c->r[8]), want);
    c->r[8] = uint32_t(want);
    return 0;
}
