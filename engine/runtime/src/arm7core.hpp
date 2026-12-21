// The ARM7 as recompiled code (pure NDS mode). Like the ARM9's runtime it serves generated code (GuestCore), but the
// ARM9 scheduler (RuntimeImpl::advance) drives it by catching it up to a target time in place of ARM7.Execute.
// It runs on its own host fibers (one per ARM7 guest thread) and yields back when reaching the target, halting, or
// stalling for DMA7.
#pragma once

#include <array>
#include <unordered_map>
#include <vector>

#include "fiber.hpp"
#include "runtime_internal.hpp"

namespace ntr {

class Arm7Core final : public GuestCore {
public:
    using FunctionIndex = std::unordered_map<u32, std::vector<const NtrFuncEntry*>>;
    Arm7Core(RuntimeImpl& rt, RecompNDS& nds, const FunctionIndex& functions);
    ~Arm7Core() override;

    void start();
    bool started() const { return started_; }
    void run_until(u64 target, Fiber* caller);

    // Sync ARM7 registers into melonDS (called before savestate capture).
    void sync_to_melon() {
        if (started_) to_melon();
    }
    // Discard ARM7 fibers when loading a save state so the loaded ARM7 PC resumes cleanly via interpreter.
    void reset_for_load();

    // ---- GuestCore ----
    u32 bus_read32(u32 a) override;
    u32 bus_read16(u32 a) override;
    u32 bus_read8(u32 a) override;
    void bus_write32(u32 a, u32 v) override;
    void bus_write16(u32 a, u32 v) override;
    void bus_write8(u32 a, u32 v) override;
    void call(u32 target) override;
    void jump(u32 target, u32 from, u32 entry_lr) override;
    void swi(u32 number, u32 pc) override;
    void poll() override;
    u32* spsr_slot() override;
    void set_cpsr(u32 value, u32 mask) override;
    void exception_return(u32 target) override;
    u32 user_reg(u32 r) override;
    void set_user_reg(u32 r, u32 v) override;
    u32 mrc(u32, u32, u32, u32, u32) override { return 0; }
    void mcr(u32, u32, u32, u32, u32, u32) override {}
    void trace_enter(NtrCpu*, u32 addr) override;

    // ---- SDK services (hooks on the ARM7 SDK's OS functions) ----
    u32 cpsr() const { return ntr_get_cpsr(const_cast<NtrCpu*>(&cpu)); }
    u32 current_token() const { return kFiberToken7Base + current_fiber_ * 4; }
    void mark_saved() { fibers_[current_fiber_].saved = true; }
    void resume_at(u32 pc);
    void discard_token(u32 pc);
    // OS_IrqHandler (ARM7, NitroSDK): lowest pending IRQ of IE/IF (or IE2/IF2 if table2 != 0), handler from table,
    // callee-saved registers stored at save_area, then thread_switch.
    void irq_dispatch(u32 table, u32 table2, u32 save_area, u32 thread_switch);

    NtrCpu cpu{};

    static constexpr u32 kFiberToken7Base = 0xEF000000u;

private:
    bool is_token(u32 a) const { return a >= kFiberToken7Base && a < kFiberToken7Base + 0x01000000u; }
    void map_pages();
    void after_io_write(u32 addr);
    void yield();
    void halt();
    bool irq_pending() const;
    void take_irq();
    void swap_banks(u32 old_mode, u32 new_mode);
    const NtrFuncEntry* lookup(u32 target) const;
    void interpret(u32 target, u32 stop);
    void bios_swi(u32 number, u32 pc);
    void to_melon();
    void from_melon();
    static void fiber_main(void* arg);
    void report();
    [[noreturn]] void die(const char* what, u32 a, u32 b);

    RuntimeImpl& rt_;
    RecompNDS& nds_;
    const FunctionIndex& functions_;
    bool started_ = false;
    u64 target_ = 0;
    Fiber* caller_ = nullptr;
    u32 bank_usr_[2]{}, bank_fiq_[8]{}, bank_svc_[3]{}, bank_abt_[3]{}, bank_irq_[3]{}, bank_und_[3]{}, fiq_usr_[5]{};
    std::vector<GuestFiber> fibers_;
    u32 current_fiber_ = 0;
    std::vector<uint8_t*> read_pages_, write_pages_;
    struct PagesKey {
        uint8_t* main;
        u32 main_mask;
        uint8_t* wram;
        u32 wram_size;
        uint8_t* swram;
        u32 swram_mask;
    };
    PagesKey pages_key_{};
    bool pages_key_valid_ = false;
    u64 interp_entries_ = 0;
    std::unordered_map<u32, u64> interp_seen_;
    struct Entry { u32 fiber, addr, lr, sp; };
    Entry entries_[32]{};
    u32 entry_pos_ = 0;
    std::unordered_map<u32, u64> entry_counts_;
};

// FreeBIOS SWI 0x0E (GetCRC16) and 0x1C (GetVolumeTable) self-check and fallback helpers.
void arm7_swi_hle_check_bios(const u8* bios, size_t size);
bool arm7_swi_hle_enabled(u32 num);
void arm7_swi_hle_disable(u32 num, const char* reason);
bool arm7_hle_swi(RecompNDS& n, u32 num, u32 r[4]);

}  // namespace ntr

namespace ntr::arm7 {
void irq_dispatch(NtrCpu* c, uint32_t table, uint32_t table2, uint32_t save_area, uint32_t thread_switch);
}  // namespace ntr::arm7
