// Linebeck's sailing calls (ph_sea_calls.hpp).
#include "ph_sea_calls.hpp"

#include <atomic>
#include <cstdio>

#include "ntr/recomp.h"
#include "ph_pad_hooks.hpp"

namespace ph::seacalls {
namespace {
std::atomic<bool> g_quiet{false};
}
void set_quiet(bool quiet) { g_quiet.store(quiet, std::memory_order_relaxed); }
}  // namespace ph::seacalls

// Overlay 15 0x021859F0 (instead; r0: the message manager, r1: the call). Left out: 0, as when the game drops one.
extern "C" int ph_sea_call(NtrCpu* c) {
    const uint32_t call = c->r[1];
    const bool quiet = ph::seacalls::g_quiet.load(std::memory_order_relaxed) && ph::seacalls::routine(call);
    if (ph::padhooks::debug()) std::fprintf(stderr, "sea: Linebeck's call %u%s\n", unsigned(call), quiet ? " left out" : "");
    if (!quiet) return 0;
    c->r[0] = 0;
    return 1;
}
