// Unit tests for find_os_context: a thread's OSContext is found by its token, whatever else holds the same number.
#include <cstdint>
#include <cstdio>
#include <vector>

#include "context_search.hpp"

static int g_fails = 0;
#define CHECK(cond) \
    do { if (!(cond)) std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond), g_fails++; } while (0)

int main() {
    constexpr uint32_t want = 0xEE000014u;
    std::vector<uint32_t> ram(0x1000);
    const auto put = [&](size_t at, uint32_t cpsr, uint32_t sp) { ram[at] = cpsr, ram[at + 14] = sp, ram[at + 16] = want; };
    const auto find = [&] { return ntr::find_os_context(ram.data(), ram.size(), want); };
    CHECK(find() == 0);
    put(0x100, 0x1F, 0x0204E7E0);
    CHECK(find() == 0x02000400u);
    put(0x100, 0x6000003F, 0x027E3F80);  // flags, Thumb, a stack in the DTCM
    CHECK(find() == 0x02000400u);
    // The sound in Papuchia Village (Spirit Tracks): the token's number inside sample data.
    put(0x800, 0x21AC9144, 0xF0011121);
    CHECK(find() == 0x02000400u);
    ram[5] = want;  // too near the start of the RAM to be a context's PC slot
    CHECK(find() == 0x02000400u);
    put(0x900, 0x1F, 0x0204E7E1);  // no stack pointer
    CHECK(find() == 0x02000400u);
    put(0xA00, 0x1F, 0x0204F000);  // a second real one: not sure which
    CHECK(find() == 0);
    ram[0x100 + 16] = ram[0xA00 + 16] = 0;
    CHECK(find() == 0);
    if (!g_fails) std::puts("context_search: all passed");
    return g_fails != 0;
}
