// The ARM7 as recompiled code (pure NDS mode). See arm7core.hpp.
#include "arm7core.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "remaster_tap.hpp"

namespace ntr {

namespace {

constexpr u32 kIrqVector7 = 0x03FFFFFCu;  // BIOS jumps to [0x03FFFFFC] (ARM7 WRAM mirror of 0x0380FFFC)
constexpr u32 kIntrCheck7 = 0x0380FFF8u;  // BIOS IRQ flags (IntrWait), set by the game's IRQ handlers

// Standard CRC-16/Modbus 4-bit lookup table (poly 0xA001).
constexpr u16 kCrc16ModbusTab[16] = {
    0x0000, 0xCC01, 0xD801, 0x1400, 0xF001, 0x3C00, 0x2800, 0xE401,
    0xA001, 0x6C00, 0x7800, 0xB401, 0x5000, 0x9C01, 0x8801, 0x4400
};

struct FreeBiosSwiLayout {
    u32 ret_branch = 0;   // ldmia sp!, {lr}
    u32 crc_tab = 0;      // 16-entry u16 table
    u32 crc_start = 0;    // stmdb sp!, {r5}
    u32 crc_beq = 0;      // beq crc_zero_exit
    u32 crc_pop = 0;      // ldmia sp!, {r5}
    u32 crc_b_ret = 0;    // b ret_branch
    u32 vol_sub = 0;      // sub r1, pc, #0x320
    u32 vol_ldrb = 0;     // ldrb r0, [r1, r0]
    u32 vol_b_ret = 0;    // b ret_branch
    u32 vol_table = 0;    // base address computed by vol_sub
};

// Verified against melonDS FreeBIOS_Data.h (bios_ntr_arm7, size 0x2030).
constexpr FreeBiosSwiLayout kNtrFreeBiosLayout{
    0x112Cu, 0x132Cu, 0x134Cu, 0x1364u, 0x13E4u, 0x13E8u,
    0x1FC8u, 0x1FCCu, 0x1FD0u, 0x1CB0u,
};

bool g_swi_0e_enabled = false;
bool g_swi_1c_enabled = false;
u32 g_vol_table_base = 0;

u32 rd_le32(const u8* b, size_t sz, size_t off) {
    if (!b || off + 4 > sz) return 0u;
    return u32(b[off]) | (u32(b[off + 1]) << 8) | (u32(b[off + 2]) << 16) | (u32(b[off + 3]) << 24);
}
u16 rd_le16(const u8* b, size_t sz, size_t off) {
    if (!b || off + 2 > sz) return 0u;
    return u16(b[off]) | u16(u16(b[off + 1]) << 8);
}
u32 arm_b_target(u32 addr, u32 insn) {
    const int32_t simm = (int32_t(insn << 8)) >> 6;
    return u32(int32_t(addr + 8u) + simm);
}
u32 arm_rot_imm(u32 insn) {
    const u32 imm = insn & 0xFFu;
    const u32 rot = ((insn >> 8) & 0xFu) * 2u;
    return rot ? ((imm >> rot) | (imm << (32u - rot))) : imm;
}

}  // namespace

void arm7_swi_hle_disable(u32 num, const char* reason) {
    if (num == 0x0Eu && g_swi_0e_enabled) {
        g_swi_0e_enabled = false;
        log("ARM7 SWI HLE: DISABLING SWI 0x0E (falling back to interpreter): %s\n", reason);
    } else if (num == 0x1Cu && g_swi_1c_enabled) {
        g_swi_1c_enabled = false;
        log("ARM7 SWI HLE: DISABLING SWI 0x1C (falling back to interpreter): %s\n", reason);
    }
}

bool arm7_swi_hle_enabled(u32 num) {
    if (num == 0x0Eu) return g_swi_0e_enabled;
    if (num == 0x1Cu) return g_swi_1c_enabled;
    return false;
}

void arm7_swi_hle_check_bios(const u8* bios, size_t size) {
    g_swi_0e_enabled = false;
    g_swi_1c_enabled = false;
    g_vol_table_base = 0;
    const auto& L = kNtrFreeBiosLayout;
    if (!bios || size < L.vol_b_ret + 4u) {
        log("ARM7 SWI HLE: BIOS image too small (%zu bytes); SWI 0x0E/0x1C HLE disabled, using interpreter\n", size);
        return;
    }
    const u32 vec08 = rd_le32(bios, size, 0x0008u);
    const bool disp_ok = ((vec08 & 0xFF000000u) == 0xEA000000u && arm_b_target(0x0008u, vec08) == 0x1080u) &&
                         (rd_le32(bios, size, 0x1080u) == 0xE92D5010u) &&      // stmdb sp!, {r4, r12, lr}
                         (rd_le32(bios, size, 0x1088u) == 0xE92D0010u) &&      // stmdb sp!, {r4} (spsr)
                         (rd_le32(bios, size, 0x109Cu) == 0xE92D4000u) &&      // stmdb sp!, {lr}
                         (rd_le32(bios, size, L.ret_branch) == 0xE8BD4000u);   // ldmia sp!, {lr}
    if (!disp_ok) {
        log("ARM7 SWI HLE: FreeBIOS NTR dispatcher mismatch (vec08=%08x); SWI 0x0E/0x1C HLE disabled\n", vec08);
        return;
    }

    // Verify SWI 0x1C (GetVolumeTable): sub r1, pc, #imm -> vol_table; ldrb r0, [r1, r0]; b ret_branch
    const u32 i_sub = rd_le32(bios, size, L.vol_sub);
    const u32 i_ldrb = rd_le32(bios, size, L.vol_ldrb);
    const u32 i_b = rd_le32(bios, size, L.vol_b_ret);
    const bool swi1c_ok = ((i_sub & 0xFFFFF000u) == 0xE24F1000u) &&
                          ((L.vol_sub + 8u - arm_rot_imm(i_sub)) == L.vol_table) &&
                          (i_ldrb == 0xE7D10000u) &&
                          ((i_b & 0xFF000000u) == 0xEA000000u && arm_b_target(L.vol_b_ret, i_b) == L.ret_branch) &&
                          (L.vol_table + 0x100u <= size);
    if (swi1c_ok) {
        g_swi_1c_enabled = true;
        g_vol_table_base = L.vol_table;
    } else {
        log("ARM7 SWI HLE: FreeBIOS NTR SWI 0x1C signature mismatch; HLE disabled\n");
    }

    // Verify SWI 0x0E (GetCRC16): CRC table, push {r5}, beq pop, pop {r5}, b ret_branch.
    bool tab_ok = true;
    for (size_t i = 0; i < 16; ++i) {
        if (rd_le16(bios, size, L.crc_tab + i * 2) != kCrc16ModbusTab[i]) {
            tab_ok = false;
            break;
        }
    }
    const u32 i_push = rd_le32(bios, size, L.crc_start);
    const u32 i_beq = rd_le32(bios, size, L.crc_beq);
    const u32 i_pop = rd_le32(bios, size, L.crc_pop);
    const u32 i_ret = rd_le32(bios, size, L.crc_b_ret);
    const bool swi0e_ok = tab_ok && (i_push == 0xE92D0020u) &&
                          ((i_beq & 0xFF000000u) == 0x0A000000u && arm_b_target(L.crc_beq, i_beq) == L.crc_pop) &&
                          (i_pop == 0xE8BD0020u) &&
                          ((i_ret & 0xFF000000u) == 0xEA000000u && arm_b_target(L.crc_b_ret, i_ret) == L.ret_branch);
    if (swi0e_ok) {
        g_swi_0e_enabled = true;
    } else {
        log("ARM7 SWI HLE: FreeBIOS NTR SWI 0x0E signature mismatch; HLE disabled\n");
    }
    log("ARM7 SWI HLE: NTR FreeBIOS check complete (0x0E=%s, 0x1C=%s)\n",
        g_swi_0e_enabled ? "on" : "off", g_swi_1c_enabled ? "on" : "off");
}

bool arm7_hle_swi(RecompNDS& n, u32 num, u32 r[4]) {
    if (num == 0x0Eu) {
        if (!g_swi_0e_enabled) return false;
        const u32 halfwords = r[2] >> 1;
        u32 crc = r[0] & 0xFFFFu;
        if (halfwords == 0) {
            // FreeBIOS NTR clears upper 16 bits of r0, sets r2 = 0, and branches to pop {r5}; return.
            r[0] = crc;
            r[2] = 0;
            return true;
        }
        u32 addr = r[1];
        u32 last_hw = 0;
        for (u32 i = 0; i < halfwords; ++i) {
            const u32 hw = n.ARM7Read16(addr);
            addr += 2;
            last_hw = hw;
            crc = (crc >> 4) ^ kCrc16ModbusTab[(crc & 0xFu) ^ (hw & 0xFu)];
            crc = (crc >> 4) ^ kCrc16ModbusTab[(crc & 0xFu) ^ ((hw >> 4) & 0xFu)];
            crc = (crc >> 4) ^ kCrc16ModbusTab[(crc & 0xFu) ^ ((hw >> 8) & 0xFu)];
            crc = (crc >> 4) ^ kCrc16ModbusTab[(crc & 0xFu) ^ ((hw >> 12) & 0xFu)];
        }
        r[0] = crc & 0xFFFFu;
        r[1] = addr;
        r[2] = 0;
        r[3] = last_hw;
        return true;
    }
    if (num == 0x1Cu) {
        if (!g_swi_1c_enabled) return false;
        const auto& bios = n.GetARM7BIOS();
        const u32 addr = g_vol_table_base + r[0];
        r[1] = g_vol_table_base;
        r[0] = (addr < bios.size()) ? u32(bios[addr]) : 0u;
        return true;
    }
    return false;
}

Arm7Core::Arm7Core(RecompNDS& nds, const FunctionIndex& functions)
    : nds_(nds), functions_(functions) {
    cpu.runtime = static_cast<GuestCore*>(this);
    read_pages_.assign(1u << 20, nullptr);
    write_pages_.assign(1u << 20, nullptr);
    cpu.read_pages = read_pages_.data();
    cpu.write_pages = write_pages_.data();
    if (const char* e = std::getenv("NTR_ARM7_HANDOVER")) hand_over_after_ = std::strtoull(e, nullptr, 10);
}

// The IRQ vector's handler, in Nintendo's BIOS and in FreeBIOS: stmdb sp!, {r0-r3, r12, lr}, a call through
// [0x04000000 - 4], ldmia sp!, {r0-r3, r12, lr}, subs pc, lr, #4. take_irq() does the same, with the same frame.
bool Arm7Core::check_bios(const u8* bios, size_t size) {
    const u32 vector = rd_le32(bios, size, 0x18);
    if ((vector & 0xFF000000u) != 0xEA000000u) return false;
    const u32 at = arm_b_target(0x18, vector);
    if (rd_le32(bios, size, at) != 0xE92D500Fu) return false;
    for (u32 a = at + 4; a < at + 0x20; a += 4)
        if (rd_le32(bios, size, a) == 0xE510F004u && rd_le32(bios, size, a + 4) == 0xE8BD500Fu &&
            rd_le32(bios, size, a + 8) == 0xE25EF004u) {
            bios_irq_return_ = a + 4;
            return true;
        }
    return false;
}

Arm7Core::~Arm7Core() {
    for (GuestFiber& f : fibers_)
        if (f.fiber) fiber_destroy(f.fiber);
}

void Arm7Core::reset_for_load() {
    for (GuestFiber& f : fibers_)
        if (f.fiber) fiber_destroy(f.fiber);
    fibers_.clear();
    current_fiber_ = 0;
    started_ = false;
    taking_over_ = loaded_ = true;
    halt_pc_ = 0;
    pages_key_valid_ = false;
}

bool Arm7Core::begin_save() {
    if (!started_) return true;  // (melonDS runs it, and has its state)
    const GuestFiber& idle = fibers_[current_fiber_];
    if (!halt_pc_ || (cpu.cpsr_ctrl & 0x1F) != 0x1F || idle.hle_depth) return false;
    map_pages();
    save_patches_.clear();
    for (u32 k = 0; k < fibers_.size(); k++) {
        const GuestFiber& f = fibers_[k];
        if (k == current_fiber_ || !f.alive || !f.fiber) continue;
        if (!f.saved || !f.voluntary || f.hle_depth) return false;  // (an IRQ switched away from it: its PC is not known)
        const u32 token = kFiberToken7Base + k * 8 + 4, slot = f.ctx + 0x40;  // OSContext: the PC + 4
        if (ntr_rd32(&cpu, slot) != token) continue;  // its OSContext is gone: nothing resumes it
        save_patches_.push_back({slot, token, (f.resume_lr & ~1u) + 4});
        const u32 psr = ntr_rd32(&cpu, f.ctx);
        if (f.resume_lr & 1) save_patches_.push_back({f.ctx, psr, psr | 0x20u});
    }
    for (const Patch& p : save_patches_) ntr_wr32(&cpu, p.addr, p.real);
    to_melon();
    nds_.ARM7.CPSR &= ~0x20u;
    nds_.ARM7.JumpTo(halt_pc_);
    return true;
}

void Arm7Core::end_save() {
    for (const Patch& p : save_patches_) ntr_wr32(&cpu, p.addr, p.token);
    save_patches_.clear();
}

// Runs the interpreter instruction by instruction, up to `target`, until the idle thread is back from its halt call.
bool Arm7Core::take_over(u64 target) {
    melonDS::ARMv4& a = nds_.ARM7;
    while (nds_.ARM7Timestamp < target) {
        const bool thumb = a.CPSR & 0x20;
        const u32 pc = a.R[15] - (thumb ? 2 : 4);
        if ((a.CPSR & 0x9F) == 0x1F && pc >= 0x02000000u && pc < 0x04000000u &&
            (thumb ? ntr_rd16(&cpu, pc - 2) == 0xDF06u : ntr_rd32(&cpu, pc - 4) == 0xEF060000u))
            return true;
        if (a.Halted == 1 && !nds_.HaltInterrupted(1)) {
            nds_.ARM7Timestamp = target;
            return false;
        }
        nds_.ARM7Target = nds_.ARM7Timestamp + 1;
        a.Execute<melonDS::CPUExecuteMode::Interpreter>();
        map_pages();
        if (nds_.CPUStop & (melonDS::CPUStop_DMA7 | melonDS::CPUStop_Sleep)) return false;
    }
    return false;
}

void Arm7Core::trace_enter(NtrCpu* c, u32 addr) {
    entries_[entry_pos_++ % 32] = {current_fiber_, addr, c->r[14], c->r[13]};
    entry_counts_[addr]++;
}

void Arm7Core::report() {
    melonDS::ARMv4& a = nds_.ARM7;
    log("ARM7 report: thread %u/%zu, halted %d, IME %u IE %08x IF %08x, IntrCheck %08x, cpsr %08x, lr %08x, sp %08x, interp %llu\n",
        current_fiber_, fibers_.size(), int(a.Halted), nds_.IME[1], nds_.IE[1], nds_.IF[1], ntr_rd32(&cpu, kIntrCheck7),
        cpsr(), cpu.r[14], cpu.r[13], (unsigned long long)interp_entries_);
    log("  r0-r7 %08x %08x %08x %08x %08x %08x %08x %08x\n", cpu.r[0], cpu.r[1], cpu.r[2], cpu.r[3], cpu.r[4],
        cpu.r[5], cpu.r[6], cpu.r[7]);
    std::vector<std::pair<u64, u32>> v;
    for (auto& [ad, n] : entry_counts_) v.push_back({n, ad});
    std::sort(v.rbegin(), v.rend());
    for (size_t i = 0; i < v.size() && i < 12; i++) log("  %08x x%llu\n", v[i].second, (unsigned long long)v[i].first);
    entry_counts_.clear();
    for (u32 i = entry_pos_ > 32 ? entry_pos_ - 32 : 0; i < entry_pos_; i++) {
        const Entry& e = entries_[i % 32];
        log("    t%u %08x lr %08x sp %08x\n", e.fiber, e.addr, e.lr, e.sp);
    }
}

// ---- back to melonDS ----

// Where a thread's token stands: after its OS_SaveContext call, or where an interrupt switched away from it.
u32 Arm7Core::real_pc(u32 token) const {
    const u32 k = (token - kFiberToken7Base) / 8;
    if (k >= fibers_.size()) return token;
    const GuestFiber& f = fibers_[k];
    if (!f.voluntary && !f.irqs.empty()) return f.irqs.back().pc;
    return f.resume_lr ? f.resume_lr : f.start_pc;
}

void Arm7Core::real_pcs() {
    std::vector<Patch> psr;  // (a context saved by OS_SaveContext has no Thumb bit: the token's PC knows)
    for (u32 k = 0; k < fibers_.size(); k++) {
        const GuestFiber& f = fibers_[k];
        if (f.voluntary && (f.resume_lr & 1) && ntr_rd32(&cpu, f.ctx + 0x40) == kFiberToken7Base + k * 8 + 4)
            psr.push_back({f.ctx, 0, ntr_rd32(&cpu, f.ctx) | 0x20u});
    }
    // An interrupt's own frame first: with several open on one thread, each came somewhere else.
    for (u32 k = 0; k < fibers_.size(); k++)
        for (const GuestFiber::IrqFrame& i : fibers_[k].irqs)
            if (ntr_rd32(&cpu, i.slot) == kFiberToken7Base + k * 8 + 4) ntr_wr32(&cpu, i.slot, (i.pc & ~1u) + 4);
    for (const Patch& p : psr) ntr_wr32(&cpu, p.addr, p.real);

    const u32 end = kFiberToken7Base + u32(fibers_.size()) * 8;
    const auto real = [&](u32 v) { return v >= kFiberToken7Base && v < end && !(v & 3) ? (real_pc(v) & ~1u) + (v & 4) : v; };
    const auto block = [&](u8* p, size_t size) {
        for (size_t o = 0; o + 4 <= size; o += 4) {
            u32 v;
            std::memcpy(&v, p + o, 4);
            if (const u32 r = real(v); r != v) std::memcpy(p + o, &r, 4);
        }
    };
    block(nds_.MainRAM, size_t(nds_.MainRAMMask) + 1);
    block(nds_.SharedWRAM, nds_.SharedWRAMSize);
    block(nds_.ARM7WRAM, nds_.ARM7WRAMSize);
    for (int i = 0; i < 15; i++) cpu.r[i] = real(cpu.r[i]);
    for (u32* b : {bank_usr_, bank_svc_, bank_abt_, bank_irq_, bank_und_, bank_fiq_ + 5}) b[0] = real(b[0]), b[1] = real(b[1]);
}

void Arm7Core::hand_over(const char* what, u32 pc, u32 detail) {
    report();
    if (is_token(pc & ~1u)) pc = real_pc(pc & ~1u);
    log("ARM7: %s (at %08x, %08x; thread %u of %zu, cpsr %08x, lr %08x): melonDS's ARM7 goes on from here\n", what, pc, detail,
        current_fiber_, fibers_.size(), cpsr(), cpu.r[14]);
    real_pcs();
    to_melon();
    nds_.ARM7.CPSR &= ~0x20u;
    nds_.ARM7Timestamp = u64(cpu.cycles);
    nds_.ARM7.JumpTo(pc);
    leave();
}

void Arm7Core::leave() {
    handed_over_ = true;
    for (;;) fiber_switch(fibers_[current_fiber_].fiber, caller_);  // (never resumed)
}

// ---- memory (pure NDS ARM7 map) ----

void Arm7Core::map_pages() {
    melonDS::NDS& d = nds_;
    PagesKey key{};
    key.main = d.MainRAM;
    key.main_mask = d.MainRAMMask;
    key.wram = d.ARM7WRAM;
    key.wram_size = d.ARM7WRAMSize;
    key.swram = d.SWRAM_ARM7.Mem;
    key.swram_mask = d.SWRAM_ARM7.Mask;
    if (pages_key_valid_ && std::memcmp(&key, &pages_key_, sizeof key) == 0) return;
    pages_key_ = key;
    pages_key_valid_ = true;
    std::fill(read_pages_.begin(), read_pages_.end(), nullptr);
    std::fill(write_pages_.begin(), write_pages_.end(), nullptr);
    for (u32 a = 0x02000000; a < 0x03000000; a += 0x1000)
        read_pages_[a >> 12] = write_pages_[a >> 12] = d.MainRAM + (a & d.MainRAMMask);
    for (u32 a = 0x03000000; a < 0x04000000; a += 0x1000) {
        uint8_t* p;
        if (a < 0x03800000 && d.SWRAM_ARM7.Mem) p = d.SWRAM_ARM7.Mem + (a & d.SWRAM_ARM7.Mask);
        else p = d.ARM7WRAM + (a & (d.ARM7WRAMSize - 1));
        read_pages_[a >> 12] = write_pages_[a >> 12] = p;
    }
}

u32 Arm7Core::bus_read32(u32 a) {
    nds_.ARM7Timestamp = u64(cpu.cycles);
    return nds_.ARM7Read32(a);
}
u32 Arm7Core::bus_read16(u32 a) {
    nds_.ARM7Timestamp = u64(cpu.cycles);
    return nds_.ARM7Read16(a);
}
u32 Arm7Core::bus_read8(u32 a) {
    nds_.ARM7Timestamp = u64(cpu.cycles);
    return nds_.ARM7Read8(a);
}
void Arm7Core::bus_write32(u32 a, u32 v) {
    nds_.ARM7Timestamp = u64(cpu.cycles);
    const bool sound = sound_tap_ && a >= 0x04000400u && a < 0x04000520u;
    if (sound) sound_tap_->write(a, v, 4);
    nds_.ARM7Write32(a, v);
    if (sound) sound_tap_->written();
    after_io_write(a);
}
void Arm7Core::bus_write16(u32 a, u32 v) {
    nds_.ARM7Timestamp = u64(cpu.cycles);
    const bool sound = sound_tap_ && a >= 0x04000400u && a < 0x04000520u;
    if (sound) sound_tap_->write(a, v, 2);
    nds_.ARM7Write16(a, u16(v));
    if (sound) sound_tap_->written();
    after_io_write(a);
}
void Arm7Core::bus_write8(u32 a, u32 v) {
    nds_.ARM7Timestamp = u64(cpu.cycles);
    const bool sound = sound_tap_ && a >= 0x04000400u && a < 0x04000520u;
    if (sound) sound_tap_->write(a, v, 1);
    nds_.ARM7Write8(a, u8(v));
    if (sound) sound_tap_->written();
    after_io_write(a);
}

void Arm7Core::after_io_write(u32 addr) {
    if ((addr >> 24) != 0x04) {
        if ((addr >> 24) == 0x03) map_pages();
        return;
    }
    cpu.cycles = int64_t(nds_.ARM7Timestamp);
    if (nds_.ARM7.Halted || (nds_.CPUStop & melonDS::CPUStop_DMA7)) wait(), cpu.next_event = 0;  // (an IRQ: at the next poll)
    else if ((addr & 0xFFFFF000u) == 0x04000000u && (addr & 0xFFF) >= 0x208 && (addr & 0xFFF) < 0x220) cpu.next_event = 0;
    else if ((addr & 0xFFFFF000u) == 0x04000000u && (addr & 0xFFF) >= 0x240 && (addr & 0xFFF) < 0x250) map_pages();
}

// ---- scheduling ----

void Arm7Core::start() {
    melonDS::ARMv4& a = nds_.ARM7;
    const bool thumb = a.CPSR & 0x20;
    const u32 pc = a.R[15] - (thumb ? 2 : 4);
    from_melon();
    fibers_.push_back({fiber_create(1u << 20, &Arm7Core::fiber_main, this), pc | (thumb ? 1u : 0u), true, false});
    current_fiber_ = 0;
    cpu.cycles = int64_t(nds_.ARM7Timestamp);
    started_ = true;
    log("ARM7: recompiled code takes over at %08x (cpsr %08x)\n", pc, cpsr());
}

void Arm7Core::fiber_main(void* arg) {
    Arm7Core* self = static_cast<Arm7Core*>(arg);
    RuntimeImpl::cleanup_dead_fibers(self->fibers_);
    const u32 pc = self->fibers_[self->current_fiber_].start_pc;
    const u32 lr = self->cpu.r[14];
    // A thread of a loaded state is in the middle of a function: at the return address of its OS_SaveContext call, at
    // that function's last instruction, or after the halt call. The interpreter runs it, handing every call it makes to
    // the recompiled code, until the thread ends.
    if (self->loaded_ && (!self->lookup(pc) || (lr & ~1u) == (pc & ~1u))) {
        self->interpret(pc, kNoReturn);
        self->hand_over("a resumed thread returned", self->cpu.r[14], pc);
    }
    self->call(pc);
    self->call(lr);
    self->hand_over("a thread ran past its exit function", self->cpu.r[14], lr);
}

void Arm7Core::run_until(u64 target, Fiber* caller) {
    map_pages();
    if (taking_over_) {
        if (!take_over(target)) return;
        taking_over_ = false;
        log("ARM7: a loaded state is back in its idle thread\n");
    }
    if (!started_) start();
    melonDS::ARMv4& a = nds_.ARM7;
    if (a.Halted) {
        if (a.Halted == 2) a.Halted = 0;
        else if (nds_.HaltInterrupted(1)) a.Halted = 0;
        else {
            nds_.ARM7Timestamp = target;
            return;
        }
    }
    target_ = target;
    caller_ = caller;
    cpu.cycles = int64_t(nds_.ARM7Timestamp);
    cpu.next_event = 0;
    fiber_switch(caller, fibers_[current_fiber_].fiber);
}

void Arm7Core::yield() {
    if (nds_.ARM7.Halted && cpu.cycles < int64_t(target_)) cpu.cycles = int64_t(target_);
    nds_.ARM7Timestamp = u64(cpu.cycles);
    fiber_switch(fibers_[current_fiber_].fiber, caller_);
    cpu.cycles = int64_t(nds_.ARM7Timestamp);
}

void Arm7Core::wait() {
    while (cpu.cycles >= int64_t(target_) || nds_.ARM7.Halted || (nds_.CPUStop & melonDS::CPUStop_DMA7)) yield();
}

void Arm7Core::poll() { poll_at(cpu.r[15]); }  // (from recompiled code: POLL_AT)

void Arm7Core::poll_at(u32 pc) {
    wait();
    if (hand_over_after_ && !--hand_over_after_) hand_over("NTR_ARM7_HANDOVER", pc, 0);
    if (irq_pending()) take_irq(pc);
    cpu.next_event = int64_t(target_);
}

void Arm7Core::halt(u32 return_pc) {
    nds_.ARM7.Halt(1);
    halt_pc_ = return_pc;
    while (nds_.ARM7.Halted || cpu.cycles >= int64_t(target_)) yield();
    halt_pc_ = 0;
    poll_at(return_pc);
}

bool Arm7Core::irq_pending() const { return nds_.ARM7.IRQ && !(cpu.cpsr_ctrl & 0x80); }

void Arm7Core::take_irq(u32 pc) {
    const u32 was_thumb = cpu.cpsr_ctrl & 0x20;  // (recompiled code does not keep the bit; the guest's data must have it)
    const u32 old = (cpsr() & ~0x20u) | ((pc & 1) << 5);
    swap_banks(old & 0x1F, 0x12);
    cpu.cpsr_ctrl = 0x92 | (old & 0x40);
    bank_irq_[2] = old;
    fibers_[current_fiber_].saved = true;
    fibers_[current_fiber_].voluntary = false;
    fibers_[current_fiber_].hle_depth++;
    cpu.r[14] = current_token() + 4;
    u32 sp = cpu.r[13] - 24;
    const u32 frame[6] = {cpu.r[0], cpu.r[1], cpu.r[2], cpu.r[3], cpu.r[12], cpu.r[14]};
    for (int i = 0; i < 6; i++) ntr_wr32(&cpu, sp + 4 * i, frame[i]);
    const u32 self = current_fiber_;
    fibers_[self].irqs.push_back({pc, sp + 20});
    cpu.r[13] = sp;
    cpu.r[0] = 0x04000000;
    cpu.r[14] = bios_irq_return_;
    call(ntr_rd32(&cpu, kIrqVector7));
    if ((cpu.cpsr_ctrl & 0x1F) != 0x12) hand_over("IRQ handler returned in another mode", bios_irq_return_, cpu.cpsr_ctrl);
    fibers_[current_fiber_].saved = true;  // (an interrupt nested in this one has ended, and cleared it)
    sp = cpu.r[13];
    cpu.r[0] = ntr_rd32(&cpu, sp);
    cpu.r[1] = ntr_rd32(&cpu, sp + 4);
    cpu.r[2] = ntr_rd32(&cpu, sp + 8);
    cpu.r[3] = ntr_rd32(&cpu, sp + 12);
    cpu.r[12] = ntr_rd32(&cpu, sp + 16);
    cpu.r[14] = ntr_rd32(&cpu, sp + 20);
    cpu.r[13] = sp + 24;
    const u32 next = cpu.r[14] - 4;
    const u32 spsr = bank_irq_[2];
    set_cpsr(spsr, 0xFFFFFFFF);
    fibers_[current_fiber_].hle_depth--;
    resume_at(next | ((spsr >> 5) & 1));
    fibers_[self].irqs.pop_back();
    cpu.cpsr_ctrl = (cpu.cpsr_ctrl & ~0x20u) | was_thumb;
}

// ---- CPU modes ----

void Arm7Core::swap_banks(u32 old_mode, u32 new_mode) {
    old_mode &= 0x1F;
    new_mode &= 0x1F;
    if (old_mode == new_mode) return;
    auto bank = [&](u32 mode) -> u32* {
        switch (mode) {
        case 0x11: return &bank_fiq_[5];
        case 0x12: return bank_irq_;
        case 0x13: return bank_svc_;
        case 0x17: return bank_abt_;
        case 0x1B: return bank_und_;
        default: return bank_usr_;
        }
    };
    if (old_mode == 0x11)
        for (int i = 0; i < 5; i++) {
            bank_fiq_[i] = cpu.r[8 + i];
            cpu.r[8 + i] = fiq_usr_[i];
        }
    u32* ob = bank(old_mode);
    ob[0] = cpu.r[13];
    ob[1] = cpu.r[14];
    u32* nb = bank(new_mode);
    cpu.r[13] = nb[0];
    cpu.r[14] = nb[1];
    if (new_mode == 0x11)
        for (int i = 0; i < 5; i++) {
            fiq_usr_[i] = cpu.r[8 + i];
            cpu.r[8 + i] = bank_fiq_[i];
        }
}

void Arm7Core::set_cpsr(u32 value, u32 mask) {
    const u32 old = cpsr();
    const u32 nv = (old & ~mask) | (value & mask);
    cpu.n = nv >> 31;
    cpu.z = (nv >> 30) & 1;
    cpu.c = (nv >> 29) & 1;
    cpu.v = (nv >> 28) & 1;
    cpu.q = 0;
    swap_banks(old & 0x1F, nv & 0x1F);
    cpu.cpsr_ctrl = nv & 0xFF;
    if ((old & 0x80) && !(nv & 0x80)) cpu.next_event = 0;
}

u32* Arm7Core::spsr_slot() {
    static u32 dummy;
    switch (cpu.cpsr_ctrl & 0x1F) {
    case 0x11: return &bank_fiq_[7];
    case 0x12: return &bank_irq_[2];
    case 0x13: return &bank_svc_[2];
    case 0x17: return &bank_abt_[2];
    case 0x1B: return &bank_und_[2];
    default: dummy = cpsr(); return &dummy;
    }
}

u32 Arm7Core::user_reg(u32 r) {
    const u32 mode = cpu.cpsr_ctrl & 0x1F;
    if (mode == 0x10 || mode == 0x1F) return cpu.r[r];
    if (r >= 13 && r <= 14) return bank_usr_[r - 13];
    if (mode == 0x11 && r >= 8 && r <= 12) return fiq_usr_[r - 8];
    return cpu.r[r];
}

void Arm7Core::set_user_reg(u32 r, u32 v) {
    const u32 mode = cpu.cpsr_ctrl & 0x1F;
    if (mode == 0x10 || mode == 0x1F) cpu.r[r] = v;
    else if (r >= 13 && r <= 14) bank_usr_[r - 13] = v;
    else if (mode == 0x11 && r >= 8 && r <= 12) fiq_usr_[r - 8] = v;
    else cpu.r[r] = v;
}

void Arm7Core::exception_return(u32 target) {
    const u32 spsr = *spsr_slot(), from = cpsr();
    set_cpsr(spsr, 0xFFFFFFFF);
    hand_over("exception return", (target & ~1u) | ((spsr >> 5) & 1), from);
}

void Arm7Core::from_melon() {
    melonDS::ARMv4& a = nds_.ARM7;
    for (int i = 0; i < 15; i++) cpu.r[i] = a.R[i];
    const u32 c = a.CPSR, mode = c & 0x1F;
    cpu.n = c >> 31;
    cpu.z = (c >> 30) & 1;
    cpu.c = (c >> 29) & 1;
    cpu.v = (c >> 28) & 1;
    cpu.q = 0;
    cpu.cpsr_ctrl = c & 0xFF;
    if (mode == 0x11) {
        for (int i = 0; i < 5; i++) fiq_usr_[i] = a.R_FIQ[i];
        bank_usr_[0] = a.R_FIQ[5];
        bank_usr_[1] = a.R_FIQ[6];
    } else {
        for (int i = 0; i < 7; i++) bank_fiq_[i] = a.R_FIQ[i];
    }
    bank_fiq_[7] = a.R_FIQ[7];
    struct B { u32 mode; u32* ours; u32* theirs; } banks[] = {
        {0x12, bank_irq_, a.R_IRQ}, {0x13, bank_svc_, a.R_SVC}, {0x17, bank_abt_, a.R_ABT}, {0x1B, bank_und_, a.R_UND}};
    for (B& b : banks) {
        if (mode == b.mode) {
            bank_usr_[0] = b.theirs[0];
            bank_usr_[1] = b.theirs[1];
        } else {
            b.ours[0] = b.theirs[0];
            b.ours[1] = b.theirs[1];
        }
        b.ours[2] = b.theirs[2];
    }
}

void Arm7Core::to_melon() {
    melonDS::ARMv4& a = nds_.ARM7;
    for (int i = 0; i < 15; i++) a.R[i] = cpu.r[i];
    const u32 c = cpsr(), mode = c & 0x1F;
    a.CPSR = c;
    if (mode == 0x11) {
        for (int i = 0; i < 5; i++) a.R_FIQ[i] = fiq_usr_[i];
        a.R_FIQ[5] = bank_usr_[0];
        a.R_FIQ[6] = bank_usr_[1];
    } else {
        for (int i = 0; i < 7; i++) a.R_FIQ[i] = bank_fiq_[i];
    }
    a.R_FIQ[7] = bank_fiq_[7];
    struct B { u32 mode; u32* ours; u32* theirs; } banks[] = {
        {0x12, bank_irq_, a.R_IRQ}, {0x13, bank_svc_, a.R_SVC}, {0x17, bank_abt_, a.R_ABT}, {0x1B, bank_und_, a.R_UND}};
    for (B& b : banks) {
        if (mode == b.mode) {
            b.theirs[0] = bank_usr_[0];
            b.theirs[1] = bank_usr_[1];
        } else {
            b.theirs[0] = b.ours[0];
            b.theirs[1] = b.ours[1];
        }
        b.theirs[2] = b.ours[2];
    }
}

// ---- calls ----

const NtrFuncEntry* Arm7Core::lookup(u32 target) const {
    static const std::vector<std::pair<u32, u32>> interp_ranges = [] {
        std::vector<std::pair<u32, u32>> v;
        if (const char* e = std::getenv("NTR_ARM7_INTERP")) {
            for (const char* p = e; *p;) {
                char* end = nullptr;
                const u32 lo = u32(std::strtoul(p, &end, 16));
                if (*end != '-') break;
                const u32 hi = u32(std::strtoul(end + 1, &end, 16));
                v.push_back({lo, hi});
                p = *end == ',' ? end + 1 : end;
            }
        }
        return v;
    }();
    for (auto [lo, hi] : interp_ranges)
        if ((target & ~1u) >= lo && (target & ~1u) < hi) return nullptr;
    auto it = functions_.find(target);
    return it == functions_.end() || it->second.empty() ? nullptr : it->second[0];
}

void Arm7Core::call(u32 target) {
    if (is_token(target & ~1u)) hand_over("jump to a parked thread", target, cpu.r[14]);
    if (const NtrFuncEntry* e = lookup(target)) {
        e->fn(&cpu);
        return;
    }
    interpret(target, cpu.r[14]);
}

void Arm7Core::jump(u32 target, u32 from, u32 entry_lr) {
    if (lookup(target)) {
        cpu.tail_lr = entry_lr;
        call(target);
        cpu.tail_lr = 0;
        return;
    }
    (void)from;
    interpret(target, entry_lr);
}

void Arm7Core::interpret(u32 target, u32 stop) {
    melonDS::ARMv4& a = nds_.ARM7;
    const u32 a_target = target & ~1u;
    if (!(a_target < 0x00010000u || (a_target >= 0x02000000u && a_target < 0x04000000u)) || is_token(a_target))
        hand_over("no code at this address", target, stop);
    static const bool quiet = std::getenv("NTR_INTERP_QUIET") != nullptr;
    const bool boot_trampoline = (a_target >= 0x03800000u && a_target <= 0x03800024u) ||
                                 (a_target >= 0x0380fb78u && a_target <= 0x0380fb7cu);
    if (interp_seen_[target]++ == 0 && !quiet && !boot_trampoline && stop != kNoReturn)
        log("interpreter fallback: ARM7 pc=0x%08x (no recompiled code at this address)\n", target);
    interp_entries_++;
    // (The Thumb bit in cpu stays the caller's, which does not look at it.)
    const u32 mode = cpu.cpsr_ctrl & 0x1F, caller_t = cpu.cpsr_ctrl & 0x20, stop_sp = cpu.r[13];
    stop &= ~1u;
    auto load = [&](u32 pc) {
        to_melon();
        a.CPSR = cpsr() & ~0x20u;
        nds_.ARM7Timestamp = u64(cpu.cycles);
        a.JumpTo(pc);
    };
    auto store = [&] {
        from_melon();
        cpu.cpsr_ctrl = (cpu.cpsr_ctrl & ~0x20u) | caller_t;
        cpu.cycles = int64_t(nds_.ARM7Timestamp);
    };
    auto pc_of = [&] { return a.R[15] - ((a.CPSR & 0x20) ? 2 : 4); };
    load(target);
    u32 expect = ~0u;
    u32 ring_pc[32], ring_lr[32], ring_n = 0;
    for (;;) {
        const u32 pc = pc_of();
        ring_pc[ring_n & 31] = pc | ((a.CPSR >> 5) & 1);
        ring_lr[ring_n++ & 31] = a.R[14];
        if ((a.CPSR & 0x1F) != mode) {
            const u32 at = pc | ((a.CPSR >> 5) & 1);
            store();
            hand_over("interpreted code changed mode", at, target);
        }
        if (pc == stop && a.R[13] >= stop_sp) break;
        if (pc < 0x02000000u || pc >= 0x04000000u) {
            const u32 at = pc | ((a.CPSR >> 5) & 1);
            store();
            for (u32 i = ring_n > 32 ? ring_n - 32 : 0; i < ring_n; i++)
                log("  interpreted %08x (lr %08x)\n", ring_pc[i & 31], ring_lr[i & 31]);
            hand_over("interpreted code left guest code", at, target);
        }
        if (pc != expect && pc != (target & ~1u)) {
            const u32 thumb_bit = (a.CPSR >> 5) & 1;
            const u32 key = lookup(pc | thumb_bit) ? (pc | thumb_bit) : lookup(pc) ? pc : ~0u;
            if (key != ~0u) {
                store();
                const u32 ret = cpu.r[14];
                call(key);
                if ((ret & ~1u) == stop && cpu.r[13] >= stop_sp) return;
                load(ret);
                expect = ~0u;
                continue;
            }
        }
        {
            const bool thumb = a.CPSR & 0x20;
            int number = -1;
            if (thumb) {
                const u32 op = ntr_rd16(&cpu, pc);
                if ((op & 0xFF00u) == 0xDF00u) number = int(op & 0xFF);
            } else {
                const u32 op = ntr_rd32(&cpu, pc);
                if ((op & 0x0F000000u) == 0x0F000000u && op < 0xF0000000u && a.CheckCondition(op >> 28))
                    number = int((op >> 16) & 0xFF);
            }
            if (number >= 0) {
                store();
                cpu.cpsr_ctrl = (cpu.cpsr_ctrl & ~0x20u) | (thumb ? 0x20u : 0u);
                swi(u32(number), pc);
                cpu.cpsr_ctrl = (cpu.cpsr_ctrl & ~0x20u) | caller_t;
                load((pc + (thumb ? 2 : 4)) | (thumb ? 1u : 0u));
                expect = pc + (thumb ? 2 : 4);
                continue;
            }
        }
        const u64 saved = nds_.ARM7Target;
        nds_.ARM7Target = nds_.ARM7Timestamp + 1;
        const u32 old_r14 = a.R[14], old_irq[3] = {a.R_IRQ[0], a.R_IRQ[1], a.R_IRQ[2]};
        const bool was_irq_mode = (a.CPSR & 0x1F) == 0x12;
        a.Execute<melonDS::CPUExecuteMode::Interpreter>();
        nds_.ARM7Target = saved;
        if ((a.CPSR & 0x1F) == 0x12 && pc_of() == 0x18 && !(a.CPSR & 0x20)) {
            const u32 ret = a.R[14] - 4;
            a.JumpTo(ret, true);
            if (was_irq_mode) a.R[14] = old_r14;
            for (int i = 0; i < 3; i++) a.R_IRQ[i] = old_irq[i];
            const u32 resume = pc_of() | ((a.CPSR >> 5) & 1);
            store();
            poll_at(resume);
            load(resume);
            expect = ~0u;
            continue;
        }
        expect = pc + ((a.CPSR & 0x20) ? 2 : 4);
        if (a.Halted || int64_t(nds_.ARM7Timestamp) >= cpu.next_event || (nds_.CPUStop & melonDS::CPUStop_DMA7)) {
            const u32 resume = pc_of() | ((a.CPSR >> 5) & 1);
            store();
            poll_at(resume);
            load(resume);
        }
    }
    store();
}

// ---- BIOS calls ----

void Arm7Core::swi(u32 number, u32 pc) {
    NtrCpu* c = &cpu;
    const u32 thumb = (ntr_rd16(c, pc) & 0xFF00u) == 0xDF00u;  // (an ARM one's low half is its comment's, 0)
    const u32 after = thumb ? (pc + 2) | 1u : pc + 4;
    switch (number) {
    case 0x03:  // WaitByLoop
        cpu.cycles += int64_t(cpu.r[0]) * 3;
        if (cpu.cycles >= cpu.next_event) poll_at(after);
        return;
    case 0x04:    // IntrWait(discard, flags)
    case 0x05: {  // VBlankIntrWait
        const u32 discard = number == 0x05 ? 1 : cpu.r[0], flags = number == 0x05 ? 1 : cpu.r[1];
        bus_write32(0x04000208, 1);
        if (discard) ntr_wr32(c, kIntrCheck7, ntr_rd32(c, kIntrCheck7) & ~flags);
        for (;;) {
            const u32 v = ntr_rd32(c, kIntrCheck7);
            if (v & flags) {
                ntr_wr32(c, kIntrCheck7, v & ~(v & flags));
                return;
            }
            nds_.ARM7.Halt(1);
            while (nds_.ARM7.Halted || cpu.cycles >= int64_t(target_)) yield();
            if (nds_.ARM7.IRQ) {
                const u32 saved = cpu.cpsr_ctrl;
                cpu.cpsr_ctrl &= ~0x80u;
                take_irq(pc | thumb);  // (melonDS, if it ever goes on there, waits again)
                cpu.cpsr_ctrl = (cpu.cpsr_ctrl & ~0x80u) | (saved & 0x80u);
            }
        }
    }
    case 0x06:  // Halt
        halt(after);
        return;
    case 0x0F:  // IsDebugger
        cpu.r[0] = 0;
        return;
    default:
        bios_swi(number, pc);
        return;
    }
}

void Arm7Core::bios_swi(u32 number, u32 pc) {
    melonDS::ARMv4& a = nds_.ARM7;
    if ((number == 0x0Eu || number == 0x1Cu) && arm7_swi_hle_enabled(number)) {
        static const bool swi_verify = [] {
            const char* v = std::getenv("NTR_SWI_VERIFY");
            return v && v[0] && std::string(v) != "0";
        }();
        static bool verified_0e = false;
        static bool verified_1c = false;
        bool& already_verified = (number == 0x0Eu) ? verified_0e : verified_1c;

        const u32 w = ntr_rd32(&cpu, pc & ~3u);
        const bool arm = !(pc & 3) && (w & 0x0F000000u) == 0x0F000000u && ((w >> 16) & 0xFFu) == number;
        const bool thumb = !arm;
        const u32 old = (cpsr() & ~0x20u) | (thumb ? 0x20u : 0u);
        const u32 ret = pc + (thumb ? 2 : 4);
        const u32 mode = old & 0x1Fu;
        const u32 sp_svc = (mode == 0x13u) ? cpu.r[13] : bank_svc_[0];
        const u32 sp_sys = (mode == 0x1Fu || mode == 0x10u) ? cpu.r[13] : bank_svc_[0];
        const u32 lr_sys = (mode == 0x1Fu || mode == 0x10u) ? cpu.r[14] : 0u;

        if (swi_verify && !already_verified) {
            already_verified = true;
            const u32 saved_r[16] = {
                cpu.r[0], cpu.r[1], cpu.r[2], cpu.r[3], cpu.r[4], cpu.r[5], cpu.r[6], cpu.r[7],
                cpu.r[8], cpu.r[9], cpu.r[10], cpu.r[11], cpu.r[12], cpu.r[13], cpu.r[14], cpu.r[15]
            };
            const u32 saved_ctrl = cpu.cpsr_ctrl;
            const u32 saved_n = cpu.n, saved_z = cpu.z, saved_c = cpu.c, saved_v = cpu.v;
            const int64_t saved_cycles = cpu.cycles;
            const u32 saved_bank_svc[3] = {bank_svc_[0], bank_svc_[1], bank_svc_[2]};
            const u32 saved_bank_irq[3] = {bank_irq_[0], bank_irq_[1], bank_irq_[2]};
            const u32 saved_bank_usr[2] = {bank_usr_[0], bank_usr_[1]};
            const u32 saved_arm_cpsr = a.CPSR;
            const int32_t saved_arm_cycles = a.Cycles;
            const u8 saved_arm_irq = a.IRQ;
            const u8 saved_arm_halted = a.Halted;
            u32 saved_arm_r[16];
            for (int i = 0; i < 16; ++i) saved_arm_r[i] = a.R[i];
            const u64 saved_ts = nds_.ARM7Timestamp;
            const u64 saved_target = nds_.ARM7Target;
            u32 saved_svc_mem[16], saved_sys_mem[16];
            for (u32 i = 0; i < 16; ++i) {
                saved_svc_mem[i] = ntr_rd32(&cpu, sp_svc - (i + 1) * 4);
                saved_sys_mem[i] = ntr_rd32(&cpu, sp_sys - (i + 1) * 4);
            }

            set_cpsr((old & ~0xFFu) | 0x93, 0xFFu);
            bank_svc_[2] = old;
            cpu.r[14] = ret;
            to_melon();
            a.CPSR = (old & ~0xFFu) | 0x93;
            nds_.ARM7Timestamp = u64(saved_cycles);
            a.JumpTo(0x00000008);
            auto pc_of = [&] { return a.R[15] - ((a.CPSR & 0x20) ? 2 : 4); };
            u64 steps = 0;
            while (!(pc_of() == ret && (a.CPSR & 0x1F) == mode)) {
                const u64 st = nds_.ARM7Target;
                nds_.ARM7Target = nds_.ARM7Timestamp + 1;
                const u8 irq = a.IRQ;
                a.IRQ = 0;
                a.Execute<melonDS::CPUExecuteMode::Interpreter>();
                a.IRQ = irq;
                nds_.ARM7Target = st;
                if (++steps > 50000000 || a.Halted) fatal("ARM7: SWI verify: BIOS call %02x at %08x does not return", number, pc);
            }
            const u32 interp_r[4] = {a.R[0], a.R[1], a.R[2], a.R[3]};
            const int64_t interp_cycles = int64_t(nds_.ARM7Timestamp) - saved_cycles;
            u32 interp_svc_mem[16], interp_sys_mem[16];
            for (u32 i = 0; i < 16; ++i) {
                interp_svc_mem[i] = ntr_rd32(&cpu, sp_svc - (i + 1) * 4);
                interp_sys_mem[i] = ntr_rd32(&cpu, sp_sys - (i + 1) * 4);
            }

            for (int i = 0; i < 16; ++i) cpu.r[i] = saved_r[i];
            cpu.cpsr_ctrl = saved_ctrl;
            cpu.n = saved_n; cpu.z = saved_z; cpu.c = saved_c; cpu.v = saved_v;
            cpu.cycles = saved_cycles;
            for (int i = 0; i < 3; ++i) { bank_svc_[i] = saved_bank_svc[i]; bank_irq_[i] = saved_bank_irq[i]; }
            for (int i = 0; i < 2; ++i) bank_usr_[i] = saved_bank_usr[i];
            for (int i = 0; i < 16; ++i) a.R[i] = saved_arm_r[i];
            a.CPSR = saved_arm_cpsr;
            a.Cycles = saved_arm_cycles;
            a.IRQ = saved_arm_irq;
            a.Halted = saved_arm_halted;
            nds_.ARM7Timestamp = saved_ts;
            nds_.ARM7Target = saved_target;
            for (u32 i = 0; i < 16; ++i) {
                ntr_wr32(&cpu, sp_svc - (i + 1) * 4, saved_svc_mem[i]);
                ntr_wr32(&cpu, sp_sys - (i + 1) * 4, saved_sys_mem[i]);
            }

            u32 hle_r[4] = {saved_r[0], saved_r[1], saved_r[2], saved_r[3]};
            nds_.ARM7Timestamp = u64(saved_cycles);
            const bool ok = arm7_hle_swi(nds_, number, hle_r);
            const u32 halfwords = saved_r[2] >> 1;
            const int64_t hle_cycles = (number == 0x1Cu) ? 49 : (halfwords > 0 ? int64_t(55u + 50u * halfwords) : 0);
            bool match = ok;
            char reason[256] = {};
            if (!ok) {
                std::snprintf(reason, sizeof(reason), "HLE declined SWI");
            } else {
                for (int i = 0; i < 4; ++i) {
                    if (hle_r[i] != interp_r[i]) {
                        match = false;
                        std::snprintf(reason, sizeof(reason), "r%d hle=%08x interp=%08x", i, hle_r[i], interp_r[i]);
                        break;
                    }
                }
                if (match && hle_cycles != interp_cycles) {
                    match = false;
                    std::snprintf(reason, sizeof(reason), "cycles hle=%lld interp=%lld",
                                  (long long)hle_cycles, (long long)interp_cycles);
                }
                if (match && number == 0x0Eu) {
                    const u32 exp_svc[4] = {ret, saved_r[12], saved_r[4], old};
                    for (int i = 0; i < 4; ++i) {
                        if (exp_svc[i] != interp_svc_mem[i]) {
                            match = false;
                            std::snprintf(reason, sizeof(reason), "stack_svc[-%d] hle=%08x interp=%08x",
                                          (i + 1) * 4, exp_svc[i], interp_svc_mem[i]);
                            break;
                        }
                    }
                    if (match && (mode == 0x1Fu || mode == 0x10u)) {
                        if (lr_sys != interp_sys_mem[0] || saved_r[5] != interp_sys_mem[1]) {
                            match = false;
                            std::snprintf(reason, sizeof(reason), "stack_sys hle=(%08x,%08x) interp=(%08x,%08x)",
                                          lr_sys, saved_r[5], interp_sys_mem[0], interp_sys_mem[1]);
                        }
                    }
                }
            }
            if (!match) arm7_swi_hle_disable(number, reason);
            else log("SWI verify: SWI 0x%02X PASS (cycles=%lld)\n", number, (long long)interp_cycles);
        }

        if (arm7_swi_hle_enabled(number)) {
            u32 r[4] = {cpu.r[0], cpu.r[1], cpu.r[2], cpu.r[3]};
            nds_.ARM7Timestamp = u64(cpu.cycles);
            if (arm7_hle_swi(nds_, number, r)) {
                const u32 orig_len = cpu.r[2];
                for (int i = 0; i < 4; i++) cpu.r[i] = r[i];
                if (number == 0x1Cu) {
                    cpu.cycles += 49;
                    if (cpu.cycles >= cpu.next_event) poll_at(ret | (thumb ? 1u : 0u));
                } else {
                    ntr_wr32(&cpu, sp_svc - 4, ret);
                    ntr_wr32(&cpu, sp_svc - 8, cpu.r[12]);
                    ntr_wr32(&cpu, sp_svc - 12, cpu.r[4]);
                    ntr_wr32(&cpu, sp_svc - 16, old);
                    if (mode == 0x1Fu || mode == 0x10u) {
                        ntr_wr32(&cpu, sp_sys - 4, lr_sys);
                        ntr_wr32(&cpu, sp_sys - 8, cpu.r[5]);
                    }
                    const u32 halfwords = orig_len >> 1;
                    if (halfwords > 0) {
                        cpu.cycles += int64_t(55u + 50u * halfwords);
                        if (cpu.cycles >= cpu.next_event) poll_at(ret | (thumb ? 1u : 0u));
                    }
                }
                return;
            }
        }
    }

    const u32 w = ntr_rd32(&cpu, pc & ~3u);
    const bool arm = !(pc & 3) && (w & 0x0F000000u) == 0x0F000000u && ((w >> 16) & 0xFFu) == number;
    const bool thumb = !arm;
    const u32 caller_t = cpsr() & 0x20u;
    const u32 old = (cpsr() & ~0x20u) | (thumb ? 0x20u : 0u);
    const u32 ret = pc + (thumb ? 2 : 4);
    set_cpsr((old & ~0xFFu) | 0x93, 0xFFu);
    bank_svc_[2] = old;
    cpu.r[14] = ret;
    to_melon();
    a.CPSR = (old & ~0xFFu) | 0x93;
    nds_.ARM7Timestamp = u64(cpu.cycles);
    a.JumpTo(0x00000008);
    auto pc_of = [&] { return a.R[15] - ((a.CPSR & 0x20) ? 2 : 4); };
    u64 steps = 0;
    while (!(pc_of() == ret && (a.CPSR & 0x1F) == (old & 0x1F))) {
        const u64 saved = nds_.ARM7Target;
        nds_.ARM7Target = nds_.ARM7Timestamp + 1;
        const u8 irq = a.IRQ;
        a.IRQ = 0;
        a.Execute<melonDS::CPUExecuteMode::Interpreter>();
        a.IRQ = irq;
        nds_.ARM7Target = saved;
        if (++steps > 50000000 || a.Halted) {  // (melonDS is in the middle of it already)
            const u32 in_bios = pc_of() | ((a.CPSR >> 5) & 1);
            from_melon();
            cpu.cycles = int64_t(nds_.ARM7Timestamp);
            hand_over("a BIOS call does not return", in_bios, pc);
        }
    }
    from_melon();
    cpu.cpsr_ctrl = (cpu.cpsr_ctrl & ~0x20u) | caller_t;
    cpu.cycles = int64_t(nds_.ARM7Timestamp);
    if (cpu.cycles >= cpu.next_event) poll_at(ret | (thumb ? 1u : 0u));
}

// ---- guest threads ----

void Arm7Core::resume_at(u32 pc) {
    u32 k;
    if (is_token(pc & ~1u)) {
        k = ((pc & ~1u) - kFiberToken7Base) / 8;
        if (k == current_fiber_) {
            fibers_[k].saved = fibers_[k].voluntary = false;
            return;
        }
        if (k >= fibers_.size() || !fibers_[k].alive) hand_over("resume of a dead guest thread", pc, k);
    } else {
        k = u32(fibers_.size());
        fibers_.push_back({fiber_create(1u << 20, &Arm7Core::fiber_main, this), pc, true, false});
    }
    const u32 prev = current_fiber_;
    if (!fibers_[prev].saved) fibers_[prev].alive = false;
    current_fiber_ = k;
    fibers_[k].saved = fibers_[k].voluntary = false;
    fiber_switch(fibers_[prev].fiber, fibers_[k].fiber);
    RuntimeImpl::cleanup_dead_fibers(fibers_);
}

void Arm7Core::discard_token(u32 pc) {
    if (!is_token(pc & ~1u)) return;
    const u32 k = ((pc & ~1u) - kFiberToken7Base) / 8;
    if (k < fibers_.size() && k != current_fiber_) fibers_[k].alive = false;
    RuntimeImpl::cleanup_dead_fibers(fibers_);
}

void Arm7Core::irq_dispatch(u32 table, u32 table2, u32 save_area, u32 thread_switch) {
    NtrCpu* c = &cpu;
    const u32 entry_lr = cpu.r[14];
    cpu.r[13] -= 4;
    ntr_wr32(c, cpu.r[13], entry_lr);
    u32 ip = 0x04000210;
    if (!ntr_rd32(c, 0x04000208)) {
        cpu.r[13] += 4;
        return;
    }
    u32 pending = ntr_rd32(c, 0x04000210) & ntr_rd32(c, 0x04000214), tbl = table;
    if (!pending && table2) {
        ip = 0x04000218;
        pending = ntr_rd32(c, 0x04000218) & ntr_rd32(c, 0x0400021C);
        tbl = table2;
    }
    if (!pending) {
        cpu.r[13] += 4;
        return;
    }
    u32 index = 0;
    while (!((pending >> index) & 1)) index++;
    ntr_wr32(c, ip + 4, 1u << index);
    const u32 handler = ntr_rd32(c, tbl + index * 4);
    if (save_area) {
        for (int i = 4; i <= 11; i++) ntr_wr32(c, save_area + u32(i - 4) * 4, cpu.r[i]);
        ntr_wr32(c, save_area + 32, cpu.r[13]);
    }
    cpu.r[0] = handler;
    cpu.r[1] = tbl;
    cpu.r[2] = save_area ? save_area : 1u << index;
    cpu.r[3] = 1;
    cpu.r[12] = ip;
    cpu.r[14] = thread_switch;
    call(handler);
    cpu.r[14] = entry_lr;
    call(thread_switch);
}

}  // namespace ntr

// ---- hooks on the ARM7 SDK's OS functions (for per-game hooks.txt) ----

using ntr::Arm7Core;

namespace {
Arm7Core& a7(NtrCpu* c) { return static_cast<Arm7Core&>(ntr::core(c)); }
constexpr uint32_t kCtxCpsr = 0x00, kCtxR0 = 0x04, kCtxPcPlus4 = 0x40, kCtxSpSvc = 0x44;
}  // namespace

extern "C" {

void ntr_arm7_save_context(NtrCpu* c) {
    Arm7Core& r = a7(c);
    const uint32_t ctx = c->r[0];
    ntr_wr32(c, ctx + kCtxCpsr, r.cpsr() & ~0x20u);
    const bool svc = (c->cpsr_ctrl & 0x1F) == 0x13;
    uint32_t sp_svc = svc ? c->r[13] : 0;
    if (!svc) {
        const uint32_t saved = r.cpsr();
        r.set_cpsr(0xD3, 0xFF);
        sp_svc = c->r[13];
        r.set_cpsr(saved, 0xFF);
    }
    ntr_wr32(c, ctx + kCtxSpSvc, sp_svc);
    ntr_wr32(c, ctx + kCtxR0, 1);
    for (uint32_t i = 1; i < 15; i++) ntr_wr32(c, ctx + kCtxR0 + i * 4, c->r[i]);
    ntr_wr32(c, ctx + kCtxPcPlus4, r.current_token() + 4);
    c->r[0] = 0;
    r.note_saved_context(ctx, c->r[14]);
}

void ntr_arm7_load_context(NtrCpu* c) {
    Arm7Core& r = a7(c);
    const uint32_t ctx = c->r[0];
    const uint32_t cpsr = ntr_rd32(c, ctx + kCtxCpsr);
    r.set_cpsr((r.cpsr() & ~0x1Fu) | 0xD3, 0xFF);
    *r.spsr_slot() = cpsr;
    c->r[13] = ntr_rd32(c, ctx + kCtxSpSvc);
    c->r[14] = ntr_rd32(c, ctx + kCtxPcPlus4);
    const uint32_t pc = c->r[14] - 4;
    for (uint32_t i = 0; i < 15; i++) r.set_user_reg(i, ntr_rd32(c, ctx + kCtxR0 + i * 4));
    r.set_cpsr(cpsr, 0xFFFFFFFF);
    r.resume_at(pc | ((cpsr >> 5) & 1));
}

void ntr_arm7_init_context(NtrCpu* c) {
    Arm7Core& r = a7(c);
    const uint32_t ctx = c->r[0], pc = c->r[1], stack = c->r[2];
    r.discard_token(ntr_rd32(c, ctx + kCtxPcPlus4) - 4);
    ntr_wr32(c, ctx + kCtxPcPlus4, pc + 4);
    ntr_wr32(c, ctx + kCtxSpSvc, stack);
    uint32_t sp = stack - 0x40;
    if (sp & 4) sp -= 4;
    ntr_wr32(c, ctx + 0x38, sp);
    ntr_wr32(c, ctx + kCtxCpsr, (pc & 1) ? 0x3F : 0x1F);
    for (uint32_t i = 0; i < 13; i++) ntr_wr32(c, ctx + kCtxR0 + i * 4, 0);
    ntr_wr32(c, ctx + 0x3C, 0);
    c->r[1] = (pc & 1) ? 0x3F : 0x1F;
    c->r[2] = sp;
}

// NitroSDK's handler ends in `ldr lr, =thread_switch; bx r0`, then its two literals: the IRQ table and the thread switch.
// Reading them there serves every game and release with one hook. (The handler is at the hook's own address, r[15]: the
// IRQ vector may lead to it through a patch's code.)
void ntr_arm7_irq_handler(NtrCpu* c) {
    Arm7Core& r = a7(c);
    static uint32_t at = 0, table = 0, thread_switch = 0;
    const uint32_t handler = c->r[15];
    if (handler != at) {
        uint32_t p = handler;
        while (p < handler + 0x100 && ntr_rd32(c, p) != 0xE12FFF10u) p += 4;
        table = ntr_rd32(c, p + 4), thread_switch = ntr_rd32(c, p + 8);
        if (p == handler + 0x100 || (table >> 24) != 0x03 || (thread_switch >> 24) != 0x03)
            at = 0, r.hand_over("not the IRQ handler this hook is for", handler, table);
        at = handler;
    }
    r.irq_dispatch(table, 0, 0, thread_switch);
}

// The wrapper the game puts around its interrupts (so that they nest) ends in `bx r0` to the thread switch, which does
// not come back to it: it pops the BIOS's return address, which the wrapper pushed, and goes there. As host functions the
// switch has to return through the wrapper: it runs with that address as its LR, then the wrapper's own `ldm sp!, {pc}`,
// which follows, pops the same word again.
int ntr_arm7_nested_switch(NtrCpu* c) {
    if (!c->z) return 0;  // (`bxeq`, or reached only when equal: no switch while an outer interrupt is still open)
    c->r[14] = ntr_rd32(c, c->r[13]);
    ntr_call(c, c->r[0]);
    c->r[13] -= 4;
    return 1;
}

}  // extern "C"

namespace ntr::arm7 {
void irq_dispatch(NtrCpu* c, uint32_t table, uint32_t table2, uint32_t save_area, uint32_t thread_switch) {
    a7(c).irq_dispatch(table, table2, save_area, thread_switch);
}
}  // namespace ntr::arm7
