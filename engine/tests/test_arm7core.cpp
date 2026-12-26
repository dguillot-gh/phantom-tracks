// The recompiled ARM7's core (runtime/src/arm7core.cpp) when recompiled code cannot go on: melonDS's ARM7 must then have
// what it needs to go on, which is the PC, the registers of every mode, and the real PCs of the parked threads.
#undef NDEBUG
#include <cstdio>
#include <functional>
#include <cstring>
#include <memory>
#include <vector>

#include "Args.h"
#include "arm7core.hpp"
#include "ntr/nitro.h"

using ntr::Arm7Core;
using melonDS::u32;
using melonDS::u8;

static int failures = 0;
#define CHECK_EQ(a, b)                                                                                             \
    do {                                                                                                           \
        const unsigned long long x = (a), y = (b);                                                                 \
        if (x != y) std::fprintf(stderr, "FAIL line %d: %s is %llx, not %llx\n", __LINE__, #a, x, y), failures++;  \
    } while (0)

static std::function<void(NtrCpu*)> recompiled;  // the "recompiled" function at 02001000
static void function_1000(NtrCpu* c) { recompiled(c); }
static std::function<void(NtrCpu*)> irq_handler;  // and the IRQ handler at 02001100
static void function_1100(NtrCpu* c) { irq_handler(c); }

struct Console {
    std::unique_ptr<ntr::RecompNDS> console = std::make_unique<ntr::RecompNDS>(melonDS::NDSArgs{}, nullptr);  // (large)
    ntr::RecompNDS& nds = *console;
    NtrFuncEntry entries[2] = {{0x02001000, 3, &function_1000}, {0x02001100, 3, &function_1100}};
    Arm7Core::FunctionIndex functions{{0x02001000, {&entries[0]}}, {0x02001100, {&entries[1]}}};
    std::unique_ptr<Arm7Core> core;

    Console(std::initializer_list<u32> code) {
        nds.Reset();
        u32 a = 0x02000000;
        for (u32 w : code) nds.ARM7Write32(a, w), a += 4;
        nds.ARM7.CPSR = 0xDF;  // system mode
        nds.ARM7.R[13] = 0x02080000, nds.ARM7.R_IRQ[0] = 0x02040000;
        nds.ARM7.JumpTo(0x02000000);
        nds.ARM7.R[14] = 0x02000F00;
        nds.ARM7Timestamp = 0;
        core = std::make_unique<Arm7Core>(nds, functions);
        const auto& bios = nds.GetARM7BIOS();
        CHECK_EQ(core->check_bios(bios.data(), bios.size()), true);
    }
    void run(ntr::Fiber* self) { core->run_until(2000, self); }
    u32 pc() { return nds.ARM7.R[15] - ((nds.ARM7.CPSR & 0x20) ? 2 : 4); }
};

// Calls 02001000 and stays in a loop.
static const std::initializer_list<u32> kStart = {
    0xEB0003FE,  // bl 0x02001000
    0xEAFFFFFE,  // b .
};

int main() {
    ntr::Fiber* self = ntr::fiber_init_thread();

    {  // interpreted code calls recompiled code
        Console t(kStart);
        u32 cpsr = 0, sp = 0, lr = 0;
        recompiled = [&](NtrCpu* c) { cpsr = t.core->cpsr(), sp = c->r[13], lr = c->r[14]; };
        t.run(self);
        CHECK_EQ(cpsr & 0x1F, 0x1F);
        CHECK_EQ(sp, 0x02080000);
        CHECK_EQ(lr, 0x02000004);
        CHECK_EQ(t.core->handed_over(), false);
    }
    {  // interpreted code that changes the mode (a patch's start code): melonDS's ARM7 goes on after the change
        Console t({0xE3A000D3, 0xE121F000, 0xE3A05042, 0xEAFFFFFE});  // mov r0, #0xD3; msr cpsr_c, r0; ...
        t.nds.ARM7.R_SVC[0] = 0x02050000;
        t.run(self);
        CHECK_EQ(t.core->handed_over(), true);
        CHECK_EQ(t.pc(), 0x02000008);
        CHECK_EQ(t.nds.ARM7.CPSR & 0x1F, 0x13);
        CHECK_EQ(t.nds.ARM7.R[13], 0x02050000);
        CHECK_EQ(t.nds.ARM7.R_SVC[0], 0x02080000);  // (melonDS swaps: the system mode's)
    }
    {  // code that goes nowhere: melonDS's ARM7 goes on there, in the same state, and nothing aborts
        Console t({0xE3A05042, 0xE51FF004, 0x08000000});  // mov r5, #0x42; ldr pc, =0x08000000
        t.run(self);
        CHECK_EQ(t.core->handed_over(), true);
        CHECK_EQ(t.pc(), 0x08000000);
        CHECK_EQ(t.nds.ARM7.CPSR & 0x1F, 0x1F);
        CHECK_EQ(t.nds.ARM7.R[13], 0x02080000);
        CHECK_EQ(t.nds.ARM7.R[5], 0x42);
    }
    {  // a thread parked by OS_SaveContext, called from Thumb code: its context gets the PC and the Thumb bit
        Console t(kStart);
        const u32 ctx = 0x02003000;
        recompiled = [&](NtrCpu* c) {
            c->r[0] = ctx, c->r[14] = 0x02002001;
            ntr_arm7_save_context(c);
            c->r[4] = t.core->current_token() + 4;  // (as the thread switch holds it)
            t.core->stuck("test", 0x02002101, 0);
        };
        t.run(self);
        CHECK_EQ(t.core->handed_over(), true);
        CHECK_EQ(t.nds.ARM7Read32(ctx + 0x40), 0x02002004);
        CHECK_EQ(t.nds.ARM7Read32(ctx) & 0x3F, 0x3F);
        CHECK_EQ(t.nds.ARM7.R[4], 0x02002004);
        CHECK_EQ(t.pc(), 0x02002100);
        CHECK_EQ(t.nds.ARM7.CPSR & 0x3F, 0x3F);  // (system mode, Thumb)
        CHECK_EQ(t.nds.ARM7.R_IRQ[0], 0x02040000);
    }
    {  // inside an interrupt that came in Thumb code: the BIOS's frame has the PC it came at, and returns to the BIOS
        Console t(kStart);
        t.nds.ARM7Write32(0x0380FFFC, 0x02001100);
        u32 lr = 0;
        irq_handler = [&](NtrCpu* c) {
            lr = c->r[14];
            t.core->stuck("test", 0x02001100, 0);
        };
        recompiled = [&](NtrCpu* c) {
            t.core->set_cpsr(0x1F, 0xFF);
            t.nds.IE[1] = t.nds.IF[1] = 1, t.nds.IME[1] = 1;
            t.nds.UpdateIRQ(1);
            c->r[15] = 0x02002201;
            t.core->poll();
        };
        t.run(self);
        CHECK_EQ(t.core->handed_over(), true);
        CHECK_EQ(t.nds.ARM7.CPSR & 0x1F, 0x12);
        CHECK_EQ(t.nds.ARM7.R[13], 0x02040000 - 24);
        CHECK_EQ(t.nds.ARM7Read32(0x02040000 - 4), 0x02002204);  // (LR_irq: the PC + 4, in Thumb code too)
        CHECK_EQ(t.nds.ARM7.R_IRQ[2] & 0x3F, 0x3F);              // (SPSR: system mode, Thumb)
        u32 op = 0;
        std::memcpy(&op, &t.nds.GetARM7BIOS()[lr], 4);
        CHECK_EQ(op, 0xE8BD500F);  // the BIOS's ldmia sp!, {r0-r3, r12, lr}
        CHECK_EQ(t.pc(), 0x02001100);
    }
    {  // a BIOS with another interrupt handler is refused at the start
        Console t(kStart);
        const std::vector<u8> other(0x4000, 0);
        CHECK_EQ(t.core->check_bios(other.data(), other.size()), false);
    }
    {  // the ARM9 a step at a time (a loaded state's threads): one instruction each, Thumb's free ones too, so that a
       // BL is seen as the call it is, wherever it lies
        for (const u32 start : {0x02002000u, 0x02002002u}) {
            Console t(kStart);
            const melonDS::u16 code[] = {0x2001, 0x2002, 0xF000, 0xF87C, 0x2003, 0x2004};  // movs; movs; bl +0x100; movs; movs
            for (u32 i = 0; i < 6; i++) t.nds.ARM9Write16(start + i * 2, code[i]);
            t.nds.ARM9.CPSR = 0xDF;
            t.nds.ARM9Timestamp = 0;
            t.nds.ARM9.JumpTo(start | 1);
            t.nds.ARM9.Cycles = 0;
            const auto pc9 = [&] { return t.nds.ARM9.R[15] - 2; };
            for (u32 i = 0; i < 3; i++) {
                CHECK_EQ(pc9(), start + i * 2);
                t.nds.step_arm9();
                CHECK_EQ(t.nds.ARM9.R[0], i ? 2 : 1);
            }
            CHECK_EQ(pc9(), start + 6);
            t.nds.step_arm9();
            CHECK_EQ(pc9(), start + 8 + 0xF8);
            CHECK_EQ(t.nds.ARM9.R[14], (start + 8) | 1);
        }
    }
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    else std::printf("arm7core: all tests passed\n");
    return failures ? 1 : 0;
}
