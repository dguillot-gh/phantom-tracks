// Core of the runtime: guest memory, the system scheduler, IRQ delivery, CPU modes and guest threads.
//
// Execution model: the recompiled ARM9 code is the master. It counts ARM9 cycles in NtrCpu::cycles (the same
// time base as melonDS's ARM9Timestamp) and calls ntr_poll() once that passes the next scheduled event. poll()
// then lets melonDS catch up: timers, the 3D engine, the ARM7 interpreter and every scheduled event up to now.
// IRQs are delivered by emulating the BIOS IRQ entry at a high level on top of the recompiled game handler.
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <cstdlib>
#include <cstring>
#include <fstream>

#include "ntr/recorded_mix.hpp"
#include "Args.h"
#include "arm7core.hpp"
#include "GPU.h"
#include "GPU_OpenGL.h"
#include "GPU_Soft.h"
#include "NDSCart.h"
#include "SPU.h"
#include "gx_hook.hpp"
#include "ntr/hash.hpp"
#include "ntr/log_redaction.hpp"
#include "ntr/rom.hpp"
#include "runtime_internal.hpp"
#include "sched_owner.hpp"
#include "sched_shadow.hpp"
#include "spi_shadow.hpp"

namespace melonDS {
// GPU3D_OpenGL.cpp: during the 3D hook, the depth texture without the translucent polygons.
extern unsigned FfccDofBackTex;
extern int FfccComputeOutputWidth;
extern int FfccDrawnScreenSwap;
extern s32 FfccMaxIterationCycles;  // (NDS.cpp: the NextTarget cap, option sync_cycles)
extern int FfccRtcBatch;  // (RTC.cpp: RTC ticks per event, option rtc_batch)
extern int FfccSpuBatch;  // (SPU.cpp: output samples per event, option spu_batch)
extern bool FfccSpiInstant;  // (SPI.cpp: touchscreen/mic SPI bytes complete at once, option spi_instant)
extern bool FfccMicIrqOff;  // (NDS.cpp SetIRQ: ARM7 timer-3 IRQ dropped while set, option mic_fast)
struct FfccInterpCensusTap {
    void* ctx;
    void (*execute)(void* ctx, u32 cpu, u32 entry_pc, u64 instructions);
};
extern FfccInterpCensusTap FfccInterpCensus;  // (ARM.cpp: opt-in interpreter attribution census)
extern bool FfccAudioPerChannel;
extern u32 FfccAudioMasterGainQ16;
extern u32 FfccAudioChannelGainQ16[16];
extern void* FfccAudioContext;
extern void (*FfccAudioTickHook)(void*);
extern void (*FfccAudioKeyOnHook)(void*, int ch, u32 src_addr);
}

namespace ntr {

using melonDS::CPUExecuteMode;

namespace {
void interp_census_execute(void* ctx, u32 cpu, u32 entry_pc, u64 instructions) {
    static_cast<InterpCensus*>(ctx)->record_execute(cpu == 9 ? InterpCpu::Arm9 : InterpCpu::Arm7, entry_pc,
                                                    instructions);
}
}  // namespace

void log(const char* fmt, ...) {
    va_list ap, again;
    va_start(ap, fmt);
    va_copy(again, ap);
    const int n = std::vsnprintf(nullptr, 0, fmt, ap);
    va_end(ap);
    if (n > 0) {
        std::string line(size_t(n) + 1, '\0');
        std::vsnprintf(line.data(), line.size(), fmt, again);
        line.pop_back();
        const std::string safe = redact_log_line(std::move(line));
        std::fwrite(safe.data(), 1, safe.size(), stderr);
    }
    va_end(again);
    std::fflush(stderr);
}

static std::string resolve_subsystem_mode(const char* name, const std::string& option, const char* env_var) {
    const char* env = std::getenv(env_var);
    std::string v = !option.empty() ? option : (env && *env ? std::string(env) : "melonds");
    if (v == "shadow") v = "compare";
    if (v == "melonds" || v == "compare" || v == "native") return v;
    log("%s: unknown mode '%s', falling back to melonds\n", name, v.c_str());
    return "melonds";
}

static char g_last_fatal[512];

const char* last_fatal() { return g_last_fatal; }

[[noreturn]] void fatal(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(g_last_fatal, sizeof g_last_fatal, fmt, ap);
    va_end(ap);
    const std::string safe = redact_log_line(g_last_fatal);
    std::snprintf(g_last_fatal, sizeof g_last_fatal, "%s", safe.c_str());
    std::fprintf(stderr, "fatal: %s\n", g_last_fatal);
    std::fflush(stderr);
    std::abort();
}

static bool is_token(u32 pc) { return (pc & kFiberTokenMask) == kFiberTokenBase; }

// ---------------------------------------------------------------------------------------------------------------
// Setup

std::unique_ptr<Runtime> Runtime::create(std::vector<uint8_t> rom, const GameCode& code, Host& host,
                                         RuntimeOptions options) {
    return std::make_unique<RuntimeImpl>(std::move(rom), code, host, std::move(options));
}

RuntimeImpl::RuntimeImpl(std::vector<uint8_t> rom, const GameCode& code, Host& h, RuntimeOptions opts)
    : host(h), options(std::move(opts)) {
    build_function_index(code);
    if (options.trace_files) {
        const Rom r = Rom::from_bytes(rom);
        for (const NitroFile& f : r.files()) rom_spans_.push_back({f.offset, f.offset + f.size, f.path});
        for (const OverlayEntry& ov : r.overlays9()) {
            const auto bytes = r.fat_file(ov.file_id);
            const u32 off = u32(bytes.data() - r.bytes().data());
            rom_spans_.push_back({off, off + u32(bytes.size()), "overlay " + std::to_string(ov.id)});
        }
    }

    set_fast_cart(options.fast_cart);
    // (sync_after_frame: melonDS's 64 through the boot handshakes — in PH they livelock at 256, the ARM7
    // spinning in the BIOS with the ARM9 waiting on it — then the setting from that frame on, in end_frame)
    melonDS::FfccMaxIterationCycles = options.sync_after_frame ? 64 : std::clamp(options.sync_cycles, 16, 4096);
    if (options.sync_cycles != 64)
        log("sync: CPU sync interval %d system cycles (melonDS default 64)%s\n", std::clamp(options.sync_cycles, 16, 4096),
            options.sync_after_frame ? " from sync_after_frame on" : "");
    melonDS::FfccRtcBatch = std::clamp(options.rtc_batch, 1, 64);
    melonDS::FfccSpuBatch = std::clamp(options.spu_batch, 1, 32);
    if (options.rtc_batch > 1 || options.spu_batch > 1)
        log("events: RTC ticks x%d, SPU samples x%d per event\n", melonDS::FfccRtcBatch, melonDS::FfccSpuBatch);
    melonDS::FfccSpiInstant = options.spi_instant;
    if (options.spi_instant) log("spi: touchscreen/mic SPI transfers complete at once\n");
    melonDS::FfccMicIrqOff = false;
    if (options.mic_fast) log("mic-fast: enabled (native silent mic sampler while the game samples and no mic input)\n");
    {
        bool want_arm7 = options.arm7_recomp;
        if (const char* e = std::getenv("NTR_ARM7"); e && e[0]) {
            if (std::strcmp(e, "recomp") == 0) want_arm7 = true;
            else if (std::strcmp(e, "interp") == 0) want_arm7 = false;
            else log("arm7: ignoring unknown NTR_ARM7='%s' (expected 'recomp' or 'interp')\n", e);
        }
        if (want_arm7 && functions7_.empty()) {
            log("arm7: recompiled ARM7 requested, but game module has no ARM7 table%s%s; using melonDS interpreter\n",
                code.arm7_note.empty() ? "" : ": ", code.arm7_note.c_str());
        } else if (want_arm7) {
            // (Spirit Tracks plays its clean, D-pad and QoL ROMs with one module, and the QoL patch changes the ARM7.)
            u32 at = 0, size = 0;
            if (rom.size() >= 0x40) std::memcpy(&at, &rom[0x30], 4), std::memcpy(&size, &rom[0x3C], 4);
            const bool there = size && u64(at) + size <= rom.size();
            const std::string sha1 = there ? to_hex(ntr::sha1({rom.data() + at, size})) : "";
            if (there && sha1 == code.arm7_sha1) arm7_recomp_ = true;
            else log("arm7: the game was built from a ROM with another ARM7 program (%s, this ROM %s); using melonDS "
                     "interpreter (build the game again from this ROM)\n", code.arm7_sha1.c_str(), sha1.c_str());
        }
    }
    if (!options.interp_census_path.empty()) {
        interp_census_path_ = options.interp_census_path;
    } else if (const char* p = std::getenv("NTR_INTERP_CENSUS"); p && p[0]) {
        interp_census_path_ = p;
    }
    if (!interp_census_path_.empty()) {
        interp_census_ = std::make_unique<InterpCensus>();
        melonDS::FfccInterpCensus.ctx = interp_census_.get();
        melonDS::FfccInterpCensus.execute = &interp_census_execute;
        log("interp-census: recording to %s\n", interp_census_path_.c_str());
    }
    audio_gain_.start({options.master_volume, options.music_volume, options.sfx_volume, options.beep_volume});
    if (const char* e = std::getenv("NTR_SOUND_TRACE")) sound_trace_ = e[0] == '1';
    melonDS::FfccAudioPerChannel = false;
    melonDS::FfccAudioMasterGainQ16 = 65536u;
    melonDS::FfccAudioContext = this;
    melonDS::FfccAudioTickHook = [](void* self) {
        static_cast<RuntimeImpl*>(self)->audio_gain_.tick(
            melonDS::FfccAudioMasterGainQ16, melonDS::FfccAudioPerChannel, melonDS::FfccAudioChannelGainQ16);
    };
    melonDS::FfccAudioKeyOnHook = [](void* self, int ch, u32) { static_cast<RuntimeImpl*>(self)->sound_starts(ch); };
    melonDS::NDSArgs args;
    args.JIT = std::nullopt;
    args.OutputSampleRate = 48000.0;
    {
        // The language the game plays in: the firmware's setting, in both copies of the user data.
        for (auto& user : args.Firmware.GetUserData()) {
            user.Settings = u16((user.Settings & ~7u) | (options.language & 7u));
            user.UpdateChecksum();
        }
        args.Firmware.UpdateChecksums();
    }
    if (!options.console_name.empty()) {
        // The console's nickname (the firmware's, which games may show): both copies of the firmware's user data.
        char16_t nick[10] = {};
        unsigned n = 0;
        for (size_t i = 0; i < options.console_name.size() && n < 10;) {
            const unsigned char c = (unsigned char)options.console_name[i];
            const int len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1;
            unsigned cp = len == 1 ? c : c & (0xFF >> (len + 1));
            for (int k = 1; k < len && i + k < options.console_name.size(); k++)
                cp = (cp << 6) | ((unsigned char)options.console_name[i + k] & 0x3F);
            nick[n++] = cp < 0x10000 ? char16_t(cp) : u'?';
            i += len;
        }
        for (auto& user : args.Firmware.GetUserData()) {
            std::memcpy(user.Nickname, nick, sizeof nick);
            user.NameLength = u16(n);
            user.UpdateChecksum();
        }
        args.Firmware.UpdateChecksums();
    }
    nds = std::make_unique<RecompNDS>(std::move(args), this);

    melonDS::NDSCart::NDSCartArgs cart_args;
    if (!options.save_data.empty()) {
        cart_args.SRAMLength = u32(options.save_data.size());
        cart_args.SRAM = std::make_unique<u8[]>(options.save_data.size());
        std::memcpy(cart_args.SRAM.get(), options.save_data.data(), options.save_data.size());
    }
    if (rebuild_secure_area(rom)) log("rom: encrypted secure area, its BIOS calls written anew\n");
    auto cart = melonDS::NDSCart::ParseROM(rom.data(), u32(rom.size()), this, std::move(cart_args));
    if (!cart) fatal("melonDS could not parse the ROM");
    nds->SetNDSCart(std::move(cart));
    if (const auto* c = nds->NDSCartSlot.GetCart(); c && c->GetROM())
        sound_groups_ = std::make_unique<SoundGroups>(std::span<const uint8_t>(nds->MainRAM, 0x400000),  // (a DS's 4 MB)
                                                      nds->ARM7WRAM, nds->ARM7WRAMSize,
                                                      std::span<const uint8_t>(c->GetROM(), c->GetROMLength()),
                                                      options.sound_rules);
    nds->Reset();
    nds->ReleaseScreen();
    apply_cpu_speed(options.cpu_speed);
    nds->SetupDirectBoot("game.nds");

    sched_mode_ = resolve_subsystem_mode("NTR_SCHED", options.sched_mode, "NTR_SCHED");
    spi_mode_ = resolve_subsystem_mode("NTR_SPI", options.spi_mode, "NTR_SPI");
    if (sched_mode_ == "native") {
        sched_owner_ = std::make_unique<SchedOwner>(nds->sched_list(), nds->sched_mask());
        log("sched: mode=native (ntr::Sched owns NDS scheduler)\n");
    } else if (sched_mode_ == "compare") {
        sched_shadow_ = std::make_unique<SchedShadow>();
        sched_shadow_->seed(nds->sched_list(), *nds->sched_mask());
        log("sched: mode=compare (shadowing melonDS scheduler)\n");
    }
    if (spi_mode_ == "native" || spi_mode_ == "compare") {
        const auto& fw = nds->GetFirmware();
        const bool is_dsi = nds->ConsoleType != 0;
        if (spi_mode_ == "native") {
            spi_native_ = std::make_unique<SpiNative>(nds.get(), is_dsi, fw.Buffer(), fw.Length(),
                                                      options.spi_instant);
            log("spi: mode=native (ntr::Spi owns SPI bus%s)\n", options.spi_instant ? ", instant_tsc" : "");
        } else {
            spi_shadow_ = std::make_unique<SpiShadow>(&frames_, is_dsi, fw.Buffer(), fw.Length(),
                                                      options.spi_instant);
            spi_shadow_->sync_from_nds(nds.get());
            log("spi: mode=compare (shadowing melonDS SPI%s)\n", options.spi_instant ? ", instant_tsc" : "");
        }
    }

    nds->Start();
    apply_video(options.video);
    if ((options.gx_probe || options.gx_check || options.gx_dump_at_frame) && !gx_) gx_ = std::make_unique<gx::Streams>(nds->GPU.GPU3D);
    if (gx_) {
        gx_->probe = options.gx_probe;
        gx_->check = options.gx_check;
        gx_->dump_at_vblank = options.gx_dump_at_frame;
        gx_->interpolate = video_.interpolate && !video_.display_rate && !options.gx_check;
        gx_->display_rate = video_.display_rate && !options.gx_check;
        gx_->smooth_cuts = video_.smooth_cuts && !options.gx_check;
    }

    read_pages_.assign(1u << 20, nullptr);
    write_pages_.assign(1u << 20, nullptr);
    cpu.read_pages = read_pages_.data();
    cpu.write_pages = write_pages_.data();
    cpu.runtime = static_cast<GuestCore*>(this);  // (core() reads it back as a GuestCore, the second base class)
    map_pages();

    // ARM9 state after the firmware hands over to the cartridge (see melonDS NDS::SetupDirectBoot).
    const u32 entry = nds->NDSCartSlot.GetCart()->GetHeader().ARM9EntryAddress;
    cpu.cpsr_ctrl = 0xD3;
    cpu.r[12] = entry;
    cpu.r[13] = 0x03002F7C;
    cpu.r[14] = entry;
    bank_usr_[0] = 0x03003FC0;
    bank_irq_[0] = 0x03003F80;
    bank_svc_[2] = bank_irq_[2] = bank_abt_[2] = bank_und_[2] = bank_fiq_[7] = 0x10;

    cpu.cycles = int64_t(nds->ARM9Timestamp);
    apply_clock(options.clock);
    nds->GPU.StartFrame();
    nds->ARM9Target = nds->next_target() << nds->ARM9ClockShift;
    cpu.next_event = int64_t(nds->ARM9Target);

    fibers_.push_back({nullptr, entry, true, false});
    if (arm7_recomp_) {
        arm7_ = std::make_unique<Arm7Core>(*nds, functions7_);
        const auto& bios7 = nds->GetARM7BIOS();
        if (arm7_->check_bios(bios7.data(), bios7.size())) {
            arm7_swi_hle_check_bios(bios7.data(), bios7.size());
            log("arm7: recompiled ARM7 enabled (%zu functions)\n", code.arm7_function_count);
        } else {
            log("arm7: this ARM7 BIOS handles interrupts in a way recompiled code does not know; using melonDS interpreter\n");
            arm7_.reset();
            arm7_recomp_ = false;
        }
    }
}

RuntimeImpl::~RuntimeImpl() {
    if (interp_census_) {
        if (melonDS::FfccInterpCensus.ctx == interp_census_.get()) melonDS::FfccInterpCensus = {};
        std::ofstream out(interp_census_path_, std::ios::binary | std::ios::trunc);
        std::string error;
        if (!out) {
            log("interp-census: cannot open %s\n", interp_census_path_.c_str());
        } else if (!interp_census_->write_summary(out, error)) {
            log("interp-census: %s\n", error.c_str());
        } else {
            out.close();
            if (!out) log("interp-census: failed writing %s\n", interp_census_path_.c_str());
            else log("interp-census: wrote %s\n", interp_census_path_.c_str());
        }
    }
    if (sched_shadow_) sched_shadow_->finish_compare();
    if (spi_shadow_) spi_shadow_->finish_compare();
    if (spi_native_) spi_native_->finish();
    sched_owner_.reset();
    sched_shadow_.reset();
    spi_shadow_.reset();
    spi_native_.reset();
    melonDS::FfccPost3DHook = nullptr;  // (cinema_ and lighting_ go with this object)
    melonDS::FfccPost3DContext = nullptr;
    if (melonDS::FfccAudioContext == this) {
        melonDS::FfccAudioTickHook = nullptr;
        melonDS::FfccAudioKeyOnHook = nullptr;
        melonDS::FfccAudioContext = nullptr;
        melonDS::FfccAudioPerChannel = false;
        melonDS::FfccAudioMasterGainQ16 = 65536u;
    }
    if (!options.profile_path.empty()) {
        if (FILE* f = std::fopen(options.profile_path.c_str(), "w")) {
            std::fprintf(f, "# address first_frame last_frame calls cycles (%llu frames)\n", (unsigned long long)frames_);
            std::vector<std::pair<u32, FuncProfile>> v(profile_.begin(), profile_.end());
            std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.first < b.first; });
            for (auto& [a, p] : v)
                std::fprintf(f, "%08x %llu %llu %llu %llu\n", a, (unsigned long long)p.first, (unsigned long long)p.last,
                             (unsigned long long)p.count, (unsigned long long)p.cycles);
            std::fclose(f);
        }
    }
    if (!interp_stats_.empty()) {
        std::vector<std::pair<u32, InterpStat>> v(interp_stats_.begin(), interp_stats_.end());
        std::sort(v.begin(), v.end(), [](auto& a, auto& b) { return a.second.steps > b.second.steps; });
        log("interpreter coverage: %zu entry points, %llu calls, %llu instructions\n", v.size(),
            (unsigned long long)interp_calls_, (unsigned long long)interp_steps_);
        for (auto& [a, st] : v)
            log("  %08x  %10llu calls  %12llu instructions\n", a, (unsigned long long)st.calls, (unsigned long long)st.steps);
    }
    for (GuestFiber& f : fibers_)
        if (f.fiber) fiber_destroy(f.fiber);
}

void RuntimeImpl::build_function_index(const GameCode& code) {
    for (size_t i = 0; i < code.function_count; i++) functions_[code.functions[i].addr].push_back(&code.functions[i]);
    if (code.arm7_functions)
        for (size_t i = 0; i < code.arm7_function_count; i++)
            functions7_[code.arm7_functions[i].addr].push_back(&code.arm7_functions[i]);
    for (size_t i = 0; i < code.overlay_count; i++) {
        const NtrOverlayInfo& ov = code.overlays[i];
        if (ov.id >= overlays_by_id_.size()) overlays_by_id_.resize(ov.id + 1, nullptr);
        overlays_by_id_[ov.id] = &ov;
        if (ov.flags & NTR_OVERLAY_INTERPRET) interpreted_.push_back(&ov);
    }
}

void RuntimeImpl::map_pages() {
    std::fill(read_pages_.begin(), read_pages_.end(), nullptr);
    melonDS::NDS& n = *nds;
    // Main RAM, mirrored across 0x02000000-0x02FFFFFF.
    for (u32 a = 0x02000000; a < 0x03000000; a += 0x1000) read_pages_[a >> 12] = n.MainRAM + (a & n.MainRAMMask);
    // DTCM and ITCM take priority over the bus (as in ARMv5::DataRead32).
    melonDS::ARMv5& arm9 = n.ARM9;
    if (arm9.DTCMMask) {
        u32 size = ~arm9.DTCMMask + 1;
        for (u32 off = 0; off < size; off += 0x1000)
            read_pages_[(arm9.DTCMBase + off) >> 12] = arm9.DTCM + (off & (melonDS::DTCMPhysicalSize - 1));
    }
    for (u32 a = 0; a < std::min<u32>(arm9.ITCMSize, 0x02000000); a += 0x1000)
        read_pages_[a >> 12] = arm9.ITCM + (a & (melonDS::ITCMPhysicalSize - 1));
    // Port memory (ntr/recomp.h): main RAM's array past what a DS uses (DS mode only: a DSi uses all of it).
    if (n.MainRAMMask + 1 <= NTR_PORT_MEM_RAM_OFFSET && NTR_PORT_MEM_RAM_OFFSET + NTR_PORT_MEM_SIZE <= n.MainRAMMaxSize)
        for (u32 off = 0; off < NTR_PORT_MEM_SIZE; off += 0x1000)
            read_pages_[(NTR_PORT_MEM_BASE + off) >> 12] = n.MainRAM + NTR_PORT_MEM_RAM_OFFSET + off;
    write_pages_ = read_pages_;
    cpu.read_pages = read_pages_.data();
    cpu.write_pages = write_pages_.data();
}

// ---------------------------------------------------------------------------------------------------------------
// Memory slow paths (I/O, VRAM, WRAM, BIOS, ...)

u32 RuntimeImpl::bus_read32(u32 a) {
    if ((a & ~3u) == 0x04000130u) keys_read_ = true;
    nds->ARM9Timestamp = u64(cpu.cycles);
    return nds->ARM9Read32(a);
}
u32 RuntimeImpl::bus_read16(u32 a) {
    if ((a & ~3u) == 0x04000130u) keys_read_ = true;
    nds->ARM9Timestamp = u64(cpu.cycles);
    return nds->ARM9Read16(a);
}
u32 RuntimeImpl::bus_read8(u32 a) {
    if ((a & ~3u) == 0x04000130u) keys_read_ = true;
    nds->ARM9Timestamp = u64(cpu.cycles);
    return nds->ARM9Read8(a);
}
void RuntimeImpl::bus_write32(u32 a, u32 v) {
    if (options.trace_files && (a & ~0xFu) == 0x040001A0u) trace_cart_write(a, v, 4);
    nds->ARM9Timestamp = u64(cpu.cycles);
    nds->ARM9Write32(a, v);
    sync_after_io(a);
}
void RuntimeImpl::bus_write16(u32 a, u32 v) {
    if (options.trace_files && (a & ~0xFu) == 0x040001A0u) trace_cart_write(a, v, 2);
    nds->ARM9Timestamp = u64(cpu.cycles);
    nds->ARM9Write16(a, u16(v));
    sync_after_io(a);
}
void RuntimeImpl::bus_write8(u32 a, u32 v) {
    if (options.trace_files && (a & ~0xFu) == 0x040001A0u) trace_cart_write(a, v, 1);
    nds->ARM9Timestamp = u64(cpu.cycles);
    nds->ARM9Write8(a, u8(v));
    sync_after_io(a);
}

void RuntimeImpl::trace_cart_write(u32 a, u32 v, u32 size) {
    bool start = false;
    for (u32 i = 0; i < size; i++) {
        const u32 b = a + i;
        const u8 byte = u8(v >> (8 * i));
        if (b >= 0x040001A8u && b < 0x040001B0u) cart_cmd_[b - 0x040001A8u] = byte;
        if (b == 0x040001A7u && (byte & 0x80)) start = true;  // ROMCTRL bit 31: start the transfer
    }
    if (!start || cart_cmd_[0] != 0xB7) return;
    const u32 off = u32(cart_cmd_[1]) << 24 | u32(cart_cmd_[2]) << 16 | u32(cart_cmd_[3]) << 8 | cart_cmd_[4];
    std::string name = "?";
    for (const RomSpan& s : rom_spans_)
        if (off >= s.begin && off < s.end) {
            name = s.name;
            break;
        }
    if (name == last_traced_file_) return;
    last_traced_file_ = name;
    log("frame %llu: cart read %08x  %s\n", (unsigned long long)frames_, off, name.c_str());
}

void RuntimeImpl::sync_after_io(u32 addr) {
    melonDS::NDS& n = *nds;
    // A started DMA or a full GX FIFO stalls the ARM9 until it is done: run the system until then.
    if (n.CPUStop & (melonDS::CPUStop_DMA9 | melonDS::CPUStop_GXStall)) {
        cpu.next_event = 0;
        advance();
    }
    cpu.cycles = int64_t(n.ARM9Timestamp);
    // Writes may have scheduled an earlier event (melonDS lowers ARM9Target) or unmasked an IRQ.
    cpu.next_event = std::min<int64_t>(cpu.next_event, int64_t(n.ARM9Target));
    if ((addr & 0xFFFFF000) == 0x04000000 && (addr & 0xFFF) >= 0x208 && (addr & 0xFFF) < 0x218) cpu.next_event = 0;
}

// ---------------------------------------------------------------------------------------------------------------
// Scheduler

void RuntimeImpl::advance() {
    melonDS::NDS& n = *nds;
    RecompNDS& r = *nds;
    if (u64(cpu.cycles) > n.ARM9Timestamp) n.ARM9Timestamp = u64(cpu.cycles);
    // (Asleep, the ARM9 is stopped as well: time goes by a frame at a time until the DS wakes.)
    const u32 arm9_stall = melonDS::CPUStop_DMA9 | melonDS::CPUStop_GXStall | melonDS::CPUStop_Sleep;
    while (n.ARM9Timestamp >= n.ARM9Target || (n.CPUStop & arm9_stall)) {
        if (n.CPUStop & melonDS::CPUStop_Sleep) {
            sleep_frame();
            continue;
        }
        if (n.CPUStop & melonDS::CPUStop_GXStall) {
            int32_t cycles = n.GPU.GPU3D.CyclesToRunFor();
            n.ARM9Timestamp = std::min(n.ARM9Target, n.ARM9Timestamp + (u64(cycles) << n.ARM9ClockShift));
        } else if (n.CPUStop & melonDS::CPUStop_DMA9) {
            for (int i = 0; i < 4; i++)
                if (!(n.CPUStop & melonDS::CPUStop_GXStall)) r.dma(i).Run();
        }
        n.RunTimers(0);
        n.GPU.GPU3D.Run();

        u64 target = n.ARM9Timestamp >> n.ARM9ClockShift;
        n.CurCPU = 1;
        while (n.ARM7Timestamp < target) {
            n.ARM7Target = target;
            if (n.CPUStop & melonDS::CPUStop_DMA7) {
                for (int i = 4; i < 8; i++) r.dma(i).Run();
            } else if (arm7_ && arm7_recomp_) {
                arm7_->run_until(target, fibers_[current_fiber_].fiber);
                if (arm7_->handed_over()) {  // (melonDS has its state, and runs it from now on)
                    arm7_.reset();
                    arm7_recomp_ = false;
                }
            } else {
                n.ARM7.Execute<CPUExecuteMode::Interpreter>();
            }
            n.RunTimers(1);
            // The ARM7 put the DS to sleep (HALTCNT): it stops here. (Executing it again would wake it at once:
            // melonDS's ARM7 leaves its sleep halt on the next Execute, its RunFrame never calls it while asleep.)
            if (n.CPUStop & melonDS::CPUStop_Sleep) break;
        }
        r.run_system(target);
        n.CurCPU = 0;
        if (n.GPU.CaptureEnable) probe_capture_ = true;  // cleared by the hardware when the capture ends

        if (n.GPU.TotalScanlines != 0) {
            end_frame();
            n.GPU.StartFrame();
        }
        n.ARM9Target = r.next_target() << n.ARM9ClockShift;
        // While stalled the ARM9 makes no progress, so time jumps to the next event.
        if ((n.CPUStop & arm9_stall) == 0) break;
    }
    cpu.cycles = int64_t(n.ARM9Timestamp);
    cpu.next_event = int64_t(n.ARM9Target);
}

void RuntimeImpl::sleep_frame() {
    melonDS::NDS& n = *nds;
    // A frame asleep counts as halted (the busy probe), and ends like any frame: the frontend stays live, the lid's
    // state is applied (open: the lid-open IRQ wakes the DS), a quit or a state load is taken.
    const u64 before = n.ARM9Timestamp;
    const bool whole = nds->run_sleep_frame();
    halted_cycles_ += n.ARM9Timestamp - before;
    if (whole) {
        end_frame();
        n.GPU.TotalScanlines = 0;  // (the LCD resumes mid-frame on waking, as in melonDS: no StartFrame)
    }
    if (!(n.CPUStop & melonDS::CPUStop_Sleep)) {
        n.CPUStop &= ~melonDS::CPUStop_Wakeup;
        n.ARM9Target = nds->next_target() << n.ARM9ClockShift;
    }
}


// mic_fast: PH's ARM7 runs the SDK mic auto-sampler all game: timer 3 at 8 kHz, each IRQ one SPI read of the
// touchscreen controller's mic channel into a 1 KB looping buffer in main RAM, ~134 IRQs a frame. With no mic input
// the samples are all 0x80. The ARM9 only reads that buffer back from the "last sampling address" the handler keeps in
// shared RAM (no full-buffer callback, no restart, no watchdog). So while the game samples and the player gives no
// mic input, the timer-3 IRQ is masked (FfccMicIrqOff) and this does the handler's stores once a frame, exactly as
// the handler would (8-bit mode: every second sample stores the byte pair and the pair's address). Any mismatch with
// the layout below (another build or mode), or mic input, and the real handler runs. The struct and the handler are
// in the ARM7 binary in the ROM, so the addresses are fixed for this game.
namespace micfast {
constexpr u32 kState = 0x0380AD9Cu;     // the ARM7 sampler's state
constexpr u32 kLastAddr = 0x027FFF90u;  // last sampling address (ARM9 reads it), u16 pair at +4
constexpr u32 kBuffer = 0x020EE800u, kSize = 0x400u;
constexpr u64 kFrameCycles = 560190;    // 33.51 MHz cycles per DS frame (263 lines x 2130)
}  // namespace micfast

void RuntimeImpl::mic_fast_frame() {
    melonDS::NDS& n = *nds;
    using namespace micfast;
    const char* why = nullptr;
    const melonDS::Timer& t3 = n.Timers[7];
    if (n.CPUStop & melonDS::CPUStop_Sleep) {
        // Asleep: the ARM7's timers are stopped, so there are no samples to write.
        melonDS::FfccMicIrqOff = false;
        mic_fast_acc_ = 0;
        return;
    }
    const u32 state = n.ARM7Read32(kState + 0x20);
    const u16 flags = n.ARM7Read16(kState + 0x24), mode = n.ARM7Read16(kState + 0x26);
    const u32 buf = n.ARM7Read32(kState + 0x28), size = n.ARM7Read32(kState + 0x30);
    if (state != 2) why = "not sampling";
    else if (!(flags & 0x10)) why = "not loop mode";
    else if (mode & 0x3) why = "not 8-bit unsigned";
    else if (buf != kBuffer || size != kSize) why = "buffer differs";
    else if ((t3.Cnt & 0xC0) != 0xC0) why = "timer 3 off or no IRQ";
    else if (ntr::mic_blow() || ntr::mic_sample_active() || ntr::mic_shout()) why = "mic input";
    const int want = why ? 0 : 1;
    if (want != mic_fast_state_ || (why && why != mic_fast_why_)) {
        if (mic_fast_frames_ < 36000 || (frames_ % 60) == 0)  // (rate limit: a flapping cause logs once a second)
            log("mic-fast: frame %llu %s%s%s\n", (unsigned long long)frames_, want ? "on" : "off", why ? ": " : "",
                why ? why : "");
        mic_fast_state_ = want;
        mic_fast_why_ = why;
    }
    melonDS::FfccMicIrqOff = want != 0;
    if (!want) { mic_fast_acc_ = 0; return; }

    static const u32 kPrescale[4] = {1, 64, 256, 1024};
    const u64 period = u64(0x10000u - t3.Reload) * kPrescale[t3.Cnt & 3];
    mic_fast_acc_ += kFrameCycles;
    u64 count = mic_fast_acc_ / period;
    mic_fast_acc_ %= period;
    u32 idx = n.ARM7Read32(kState + 0x2C);
    u16 prev = n.ARM7Read16(kState + 0x38);  // the pending even sample (the handler's r6)
    for (u64 i = 0; i < count; i++) {
        const u16 s = 0x80;
        if (idx & 1) {  // odd: store the pair at idx-1, publish its address and value
            const u16 pair = u16((prev & 0xFF) | (s << 8));
            n.ARM7Write16(buf + idx - 1, pair);
            n.ARM7Write32(kLastAddr, buf + idx - 1);
            n.ARM7Write16(kLastAddr + 4, pair);
        } else {
            prev = s;
        }
        idx++;
        if (idx >= size) idx = 0;  // (loop mode; the ARM7's "full" message has no ARM9 listener in PH)
    }
    n.ARM7Write16(kState + 0x38, prev);
    n.ARM7Write16(kState + 0x3A, 0x80);
    n.ARM7Write32(kState + 0x2C, idx);
    mic_fast_samples_ += count;
    if (++mic_fast_frames_ % 600 == 0)
        log("mic-fast: %llu native samples in %llu frames\n", (unsigned long long)mic_fast_samples_,
            (unsigned long long)mic_fast_frames_);
}

void RuntimeImpl::end_frame() {
    melonDS::NDS& n = *nds;
    frames_++;
    vblank_gate_.frame_end(vblank_count());
    const auto emulated_until = std::chrono::steady_clock::now();

    int avail = n.SPU.GetOutputSize();
    if (avail > 0) {
        audio_buf_.resize(size_t(avail) * 2);
        int got = n.SPU.ReadOutput(audio_buf_.data(), avail);
        if (got > 0) host.on_audio(audio_buf_.data(), size_t(got));
    }

    if (options.sync_after_frame && frames_ == options.sync_after_frame) {
        melonDS::FfccMaxIterationCycles = std::clamp(options.sync_cycles, 16, 4096);
        log("sync: frame %llu: CPU sync interval now %d system cycles\n", (unsigned long long)frames_,
            melonDS::FfccMaxIterationCycles);
    }
    if (options.mic_fast) mic_fast_frame();
    if (options.perf) report_perf();
    if (options.fps_probe) probe_frame();
    if (gx_) gx_->report(frames_);
    if (options.dump_at_frame && frames_ == options.dump_at_frame) dump_state();
    for (const auto& d : options.ram_dumps) {
        if (d.first != frames_) continue;
        if (FILE* f = std::fopen(d.second.c_str(), "wb")) {
            std::fwrite(n.MainRAM, 1, size_t(n.MainRAMMask) + 1, f);
            std::fclose(f);
        }
    }

    Frame frame;
    void* top = nullptr;
    void* bottom = nullptr;
    if (n.GPU.GetFramebuffers(&top, &bottom)) {
        frame.top = static_cast<const uint32_t*>(top);
        frame.bottom = static_cast<const uint32_t*>(bottom);
    } else {
        frame.gl_texture = *static_cast<const GLuint*>(top);
        frame.scale = video_.scale;
        frame.wide_extra = video_.wide_extra;
        // (POWCNT1 bit 15: engine A on the top screen; as the frame was drawn, third_party/CMakeLists.txt)
        const bool drawn_swap = melonDS::FfccDrawnScreenSwap >= 0 ? melonDS::FfccDrawnScreenSwap != 0 : n.GPU.ScreenSwap;
        frame.wide_layer = drawn_swap ? 0 : 1;
        frame.hud_absent = melonDS::FfccHudSeen;
        frame.no_3d = owed_3d_;
        owed_3d_ = melonDS::FfccOwed3D;
        // (Bars and blur coming in or going out: the 3D is drawn again with them even if the scene did not change.)
        if (lighting_) lighting_->frame();
        if (cinema_ && cinema_->frame(melonDS::FfccHudSeen > 20)) n.GPU.GPU3D.RenderFrameIdentical = false;
        if (melonDS::FfccHudEdges) {
            frame.hud_moves = std::clamp(melonDS::FfccHudMovedCount, 0, 32);
            for (int i = 0; i < frame.hud_moves; i++) {
                const int* m = melonDS::FfccHudMoved[i];
                frame.hud_move[i] = {m[0], m[1], m[2], m[3], m[4]};
            }
        }
    }
    // (the layer jobs this frame drew, and the read of their pixels; none with the software renderer)
    layer_jobs_.finish_frame(frame, !frame.top, video_.scale);
    for (int e = 0; e < 2; e++) {
        const melonDS::GPU2D& u = e ? n.GPU.GPU2D_B : n.GPU.GPU2D_A;
        frame.dispcnt[e] = u.DispCnt;
        for (int b = 0; b < 4; b++) frame.bgcnt[e][b] = u.BGCnt[b];
        frame.master_bright[e] = e ? n.GPU.MasterBrightnessB : n.GPU.MasterBrightnessA;
        int shown = 0;
        for (int i = 0; i < 128; i++) {
            const u8* o = &n.GPU.OAM[(e ? 0x400 : 0) + i * 8];
            if ((o[1] & 3) == 2 || (o[0] >= 192 && o[0] < 224)) continue;
            shown++;
        }
        frame.obj_count[e] = shown;
    }
    if (perf_mark_ != std::chrono::steady_clock::time_point{})
        frame.emu_ms = std::chrono::duration<double, std::milli>(emulated_until - perf_mark_).count();
    frame.render_ms = double(melonDS::FfccRenderNs) / 1e6;  // (0 unless set_render_timing)
    melonDS::FfccRenderNs = 0;
    frame.interp_steps = interp_steps_ - frame_steps_mark_;
    frame_steps_mark_ = interp_steps_;
    if (options.frame_hash) {
        // The main RAM and the two work RAMs hold everything the game computes; the clock catches a run that is
        // late or early without any memory differing yet.
        uint64_t h = ntr::hash64(n.MainRAM, size_t(n.MainRAMMask) + 1);
        h = ntr::hash64(n.SharedWRAM, n.SharedWRAMSize, h);
        h = ntr::hash64(n.ARM7WRAM, n.ARM7WRAMSize, h);
        const uint64_t clock[2] = {uint64_t(cpu.cycles), frames_};
        frame.state_hash = ntr::hash64(clock, sizeof clock, h);
    }
    if (!host.on_frame(frame)) {
        quit_ = true;
        fiber_switch(fibers_[current_fiber_].fiber, root_fiber_);
    }
    if (gx_) gx_->prepare_next();  // (the next frame's pictures, on another thread)
    // The input the host set during on_frame, which ends when the next frame is due: the freshest sample for the
    // frame about to run.
    // (Half a second without the game reading the keys counts as a read, so that no button can stay stuck.)
    const bool read = keys_read_ || ++frames_unread_ >= 30;
    if (read) frames_unread_ = 0;
    keys_read_ = false;
    const uint32_t keys = latch_.step(buttons_ & 0xFFF, presses_ & 0xFFF, read);
    presses_ = 0;
    n.SetKeyMask(~keys & 0xFFF);
    if (touch_x_ >= 0) {
        n.TouchScreen(u16(touch_x_), u16(touch_y_));
        if (spi_shadow_) spi_shadow_->set_touch_coords(u16(touch_x_), u16(touch_y_));
        if (spi_native_) spi_native_->set_touch_coords(u16(touch_x_), u16(touch_y_));
    } else {
        n.ReleaseScreen();
        if (spi_shadow_) spi_shadow_->set_touch_coords(0x000, 0xFFF);
        if (spi_native_) spi_native_->set_touch_coords(0x000, 0xFFF);
    }
    // The lid: held closed (ntr::set_lid_closed) or a tap (ntr::pulse_lid_close). Open while the DS is asleep, the
    // lid-open IRQ is raised every frame until the DS wakes: a lid opened just before the game went to sleep (a tap
    // shorter than its sleep handshake) still wakes it, as the hardware's lid switch would.
    const bool asleep = (n.CPUStop & melonDS::CPUStop_Sleep) != 0;
    const bool pulse = ntr::step_lid_pulse_frame();
    if (const bool closed = ntr::lid_closed() || pulse; closed != n.IsLidClosed() || (asleep && !closed))
        n.SetLidClosed(closed);
    if (asleep != asleep_) {
        asleep_ = asleep;
        log("sleep: frame %llu: the DS %s\n", (unsigned long long)frames_, asleep ? "is asleep" : "woke up");
    }
    ntr::set_sleeping(asleep);
    if (video_dirty_) {
        video_dirty_ = false;
        apply_video(pending_video_);
    }
    if (pending_cpu_speed_) {
        apply_cpu_speed(pending_cpu_speed_);
        pending_cpu_speed_ = 0;
    }
    if (const int hour = pending_clock_.exchange(kNoClock); hour != kNoClock) apply_clock(hour);
    perf_mark_ = std::chrono::steady_clock::now();  // the frontend's frame pacing is not emulation time
    age_save_request();
    if (load_requested_) {
        // A save state replaces every guest thread's host stack, this one's too: run() loads it.
        load_requested_ = false;
        load_pending_ = true;
        fiber_switch(fibers_[current_fiber_].fiber, root_fiber_);
    }
}

// The widescreen state the geometry engine keeps (third_party/CMakeLists.txt patch): a scene is drawn wide only while
// ffcc_wide_scene is counting down and ffcc_wide_block (a scene of orthographic geometry only) is not.
extern "C" int ffcc_wide_scene;
extern "C" int ffcc_wide_block;

void RuntimeImpl::probe_frame() {
    melonDS::NDS& n = *nds;
    probe_wide_ += ffcc_wide_block > 0 ? 'B' : ffcc_wide_scene > 0 ? 'W' : '4';
    // RenderFrameIdentical is false when this frame's VBlank swapped in a new polygon list (a geometry flush).
    const bool new3d = !n.GPU.GPU3D.RenderFrameIdentical;
    const bool top = n.GPU.ScreenSwap;  // POWCNT1 bit 15: engine A (the 3D one) on the top screen
    probe_pattern_ += new3d ? (probe_capture_ ? 'C' : '#') : (probe_capture_ ? 'c' : '.');
    // How busy the ARM9 was this frame (0-9, tenths of the frame not spent halted): a frame without a new scene and
    // a low digit is the game waiting on purpose, a high one is the game running out of time.
    const u64 now_cycles = u64(cpu.cycles);
    if (probe_cycles_mark_ && now_cycles > probe_cycles_mark_) {
        const double busy = 1.0 - double(halted_cycles_ - probe_halted_mark_) / double(now_cycles - probe_cycles_mark_);
        probe_busy_ += char('0' + std::clamp(int(busy * 10), 0, 9));
    }
    probe_cycles_mark_ = now_cycles;
    probe_halted_mark_ = halted_cycles_;
    probe_new3d_ += new3d;
    probe_capture_frames_ += probe_capture_;
    probe_top_ += top;
    probe_swaps_ += frames_ > 1 && top != probe_last_top_;
    probe_last_top_ = top;
    probe_capture_ = false;
    if (frames_ % 60) return;
    log("fps-probe: frame %llu: new 3D %d/60, capture %d/60, 3D on top %d/60, screen swaps %d  %s\n",
        (unsigned long long)frames_, probe_new3d_, probe_capture_frames_, probe_top_, probe_swaps_,
        probe_pattern_.c_str());
    log("fps-probe: frame %llu: ARM9 busy (tenths) %s\n", (unsigned long long)frames_, probe_busy_.c_str());
    log("fps-probe: frame %llu: 3D width (W wide, 4 = 4:3, B held at 4:3) %s\n", (unsigned long long)frames_,
        probe_wide_.c_str());
    probe_pattern_.clear();
    probe_busy_.clear();
    probe_wide_.clear();
    probe_new3d_ = probe_capture_frames_ = probe_top_ = probe_swaps_ = 0;
}

void RuntimeImpl::report_perf() {
    const auto now = std::chrono::steady_clock::now();
    if (perf_mark_ != std::chrono::steady_clock::time_point{}) {
        const double s = std::chrono::duration<double>(now - perf_mark_).count();
        perf_host_s_ += s;
        perf_max_s_ = std::max(perf_max_s_, s);
        // A frame that took most of a DS frame to emulate shows as a hitch: name it.
        if (s > 0.010) log("perf: frame %llu: slow, %.2f ms emulating\n", (unsigned long long)frames_, s * 1000.0);
    }
    constexpr u64 kFrames = 60;
    if (frames_ % kFrames) return;
    const double ms = perf_host_s_ * 1000.0 / kFrames;
    log("perf: frame %llu: %.2f ms/frame emulating (%.0f%% of a DS frame, slowest %.2f ms), interpreter %llu calls, "
        "%llu instructions/frame\n",
        (unsigned long long)frames_, ms, ms / (1000.0 / 59.8261) * 100.0, perf_max_s_ * 1000.0,
        (unsigned long long)(interp_calls_ - perf_calls_mark_), (unsigned long long)((interp_steps_ - perf_steps_mark_) / kFrames));
    perf_host_s_ = 0;
    perf_max_s_ = 0;
    perf_calls_mark_ = interp_calls_;
    perf_steps_mark_ = interp_steps_;
}

void RuntimeImpl::poll() {
    advance();
    if (irq_pending()) take_irq();
}

void RuntimeImpl::halt(bool from_os_halt) {
    // CP15 wait-for-interrupt: sleep until an enabled IRQ is raised (IME is not required to wake up).
    melonDS::NDS& n = *nds;
    while (!(n.IE[0] & n.IF[0])) {
        const int64_t before = cpu.cycles;
        cpu.cycles = std::max<int64_t>(cpu.cycles, int64_t(n.ARM9Target));
        halted_cycles_ += u64(cpu.cycles - before);
        advance();
    }
    cpu.next_event = 0;
    // The IRQ that woke the CPU, taken here (as the hardware does, right after the wait) rather than at the next
    // poll: the thread it interrupts is then at a known guest PC, OS_Halt's return, which lets a save state be taken
    // while the idle thread is the one interrupted (savestate.cpp).
    if (from_os_halt && irq_pending()) {
        halt_pc_ = os_halt_return_pc();
        take_irq();
        halt_pc_ = 0;
    }
}

u32 RuntimeImpl::vblank_count() const {
    u32 v;
    std::memcpy(&v, nds->MainRAM + (VBlankCountGate::kAddress & nds->MainRAMMask), 4);
    return v;
}

// The ARM9 is about to take an IRQ: if it is this frame's VBlank and the ARM7 has not counted it yet, the ARM9 waits
// (as if halted, the system and the ARM7 running on) until it has, or kMaxWaitCycles have gone by. See vblank_count.hpp.
void RuntimeImpl::await_vblank_count() {
    melonDS::NDS& n = *nds;
    if (!(n.IE[0] & n.IF[0] & (1u << melonDS::IRQ_VBlank))) return;
    if (!vblank_gate_.should_wait(int(n.GPU.VCount), vblank_count())) return;
    if (!vblank_gate_logged_) {
        vblank_gate_logged_ = true;
        log("vblank: the ARM9 takes VBlank after the ARM7 counts it (frame %llu)\n", (unsigned long long)frames_);
    }
    const int64_t deadline = cpu.cycles + int64_t(VBlankCountGate::kMaxWaitCycles << n.ARM9ClockShift);
    while (!vblank_gate_.counted(vblank_count()) && cpu.cycles < deadline) {
        const int64_t before = cpu.cycles;
        cpu.cycles = std::min(std::max<int64_t>(cpu.cycles, int64_t(n.ARM9Target)), deadline);
        halted_cycles_ += u64(cpu.cycles - before);
        advance();
    }
}

// OS_Halt's return address (cpu.r[14] in its mcr), if the call before it really is to NitroSDK's OS_Halt
// (mov r0, #0; mcr p15, 0, r0, c7, c0, 4; bx lr), else 0.
u32 RuntimeImpl::os_halt_return_pc() {
    const u32 lr = cpu.r[14];
    u32 target = 0;
    if (lr & 1) {  // a Thumb caller: BL or BLX, two halfwords
        const u32 at = (lr & ~1u) - 4;
        const u32 hi = ntr_rd16(&cpu, at), lo = ntr_rd16(&cpu, at + 2);
        if ((hi & 0xF800) != 0xF000 || (lo & 0xE800) != 0xE800) return 0;
        int32_t off = int32_t((hi & 0x7FF) << 21) >> 9;  // (sign-extended, << 12)
        off |= int32_t((lo & 0x7FF) << 1);
        target = at + 4 + u32(off);
        if ((lo & 0xF800) == 0xE800) target &= ~3u;  // BLX: to ARM
    } else {  // ARM: BL, or BLX with an immediate
        const u32 insn = ntr_rd32(&cpu, lr - 4);
        const int32_t off = int32_t(insn << 8) >> 6;
        if ((insn & 0x0F000000) == 0x0B000000 && (insn >> 28) != 0xF) target = lr - 4 + 8 + u32(off);
        else if ((insn & 0xFE000000) == 0xFA000000) target = lr - 4 + 8 + u32(off) + ((insn >> 23) & 2);
        else return 0;
    }
    const bool ok = ntr_rd32(&cpu, target) == 0xE3A00000u && ntr_rd32(&cpu, target + 4) == 0xEE070F90u &&
                    ntr_rd32(&cpu, target + 8) == 0xE12FFF1Eu;
    if (!halt_known_) {
        halt_known_ = ok ? 1 : -1;
        log(ok ? "state: OS_Halt at %08x (called from %08x)\n" : "state: halt from %08x not through a known OS_Halt\n",
            ok ? target : lr, lr);
    }
    return ok ? lr : 0;
}

bool RuntimeImpl::irq_pending() const {
    const melonDS::NDS& n = *nds;
    return (n.IME[0] & 1) && (n.IE[0] & n.IF[0]) && !(cpu.cpsr_ctrl & 0x80);
}

// BIOS IRQ entry at a high level:
//   stmfd sp!, {r0-r3, r12, lr}; r0 = DTCM end; lr = return; ldr pc, [r0, #-4]
//   ldmfd sp!, {r0-r3, r12, lr}; subs pc, lr, #4
// The interrupted "PC" is the current fiber's token, so if the game's handler switches threads (it rewrites
// this frame), the PC it returns to names the fiber to resume.
void RuntimeImpl::take_irq() {
    await_vblank_count();
    const u32 old = cpsr();
    swap_banks(old & 0x1F, 0x12);
    cpu.cpsr_ctrl = 0x92 | (old & 0x40);
    bank_irq_[2] = old;
    fibers_[current_fiber_].saved = true;
    fibers_[current_fiber_].voluntary = false;  // (if the handler switches threads, this one's PC is not guest code)
    fibers_[current_fiber_].irq_pc = halt_pc_;   // (unless the IRQ woke OS_Halt: then it is that return address)
    cpu.r[14] = current_token() + 4;

    u32 sp = cpu.r[13] - 24;
    const u32 frame[6] = {cpu.r[0], cpu.r[1], cpu.r[2], cpu.r[3], cpu.r[12], cpu.r[14]};
    for (int i = 0; i < 6; i++) ntr_wr32(&cpu, sp + 4 * i, frame[i]);
    cpu.r[13] = sp;

    const u32 dtcm_end = (nds->ARM9.DTCMSetting & 0xFFFFF000) + 0x4000;
    cpu.r[0] = dtcm_end;
    cpu.r[14] = kBiosIrqReturn;
    call(ntr_rd32(&cpu, dtcm_end - 4));

    if ((cpu.cpsr_ctrl & 0x1F) != 0x12) fatal("IRQ handler returned in mode %02x", cpu.cpsr_ctrl & 0x1F);
    sp = cpu.r[13];
    cpu.r[0] = ntr_rd32(&cpu, sp);
    cpu.r[1] = ntr_rd32(&cpu, sp + 4);
    cpu.r[2] = ntr_rd32(&cpu, sp + 8);
    cpu.r[3] = ntr_rd32(&cpu, sp + 12);
    cpu.r[12] = ntr_rd32(&cpu, sp + 16);
    cpu.r[14] = ntr_rd32(&cpu, sp + 20);
    cpu.r[13] = sp + 24;
    const u32 pc = cpu.r[14] - 4;
    const u32 spsr = bank_irq_[2];
    set_cpsr(spsr, 0xFFFFFFFF);
    resume_at(pc | ((spsr >> 5) & 1));
}

// ---------------------------------------------------------------------------------------------------------------
// CPU modes

void RuntimeImpl::swap_banks(u32 old_mode, u32 new_mode) {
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

void RuntimeImpl::set_cpsr(u32 value, u32 mask) {
    const u32 old = cpsr();
    const u32 nv = (old & ~mask) | (value & mask);
    cpu.n = nv >> 31;
    cpu.z = (nv >> 30) & 1;
    cpu.c = (nv >> 29) & 1;
    cpu.v = (nv >> 28) & 1;
    cpu.q = (nv >> 27) & 1;
    swap_banks(old & 0x1F, nv & 0x1F);
    cpu.cpsr_ctrl = nv & 0xFF;
    if ((old & 0x80) && !(nv & 0x80)) cpu.next_event = 0;  // IRQs unmasked: check for pending ones
}

u32* RuntimeImpl::spsr_slot() {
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

u32 RuntimeImpl::user_reg(u32 r) {
    const u32 mode = cpu.cpsr_ctrl & 0x1F;
    if (mode == 0x10 || mode == 0x1F) return cpu.r[r];
    if (r >= 13 && r <= 14) return bank_usr_[r - 13];
    if (mode == 0x11 && r >= 8 && r <= 12) return fiq_usr_[r - 8];
    return cpu.r[r];
}

void RuntimeImpl::set_user_reg(u32 r, u32 v) {
    const u32 mode = cpu.cpsr_ctrl & 0x1F;
    if (mode == 0x10 || mode == 0x1F)
        cpu.r[r] = v;
    else if (r >= 13 && r <= 14)
        bank_usr_[r - 13] = v;
    else if (mode == 0x11 && r >= 8 && r <= 12)
        fiq_usr_[r - 8] = v;
    else
        cpu.r[r] = v;
}

void RuntimeImpl::exception_return(u32 target) {
    fatal("exception return to %08x from mode %02x is not supported", target, cpu.cpsr_ctrl & 0x1F);
}

// ---------------------------------------------------------------------------------------------------------------
// Calls

bool RuntimeImpl::overlay_resident(const NtrOverlayInfo& ov) {
    for (u32 i = 0; i < ov.nprobes; i++)
        if (ntr_rd32(&cpu, ov.probe_addr[i]) != ov.probe_val[i]) return false;
    return true;
}

// Whether the part of `ov` that holds `target` is still in memory under a shorter overlay loaded over the rest: the
// probe words that differ are all in overlays that are resident and do not reach `target`, and two others match.
bool RuntimeImpl::overlay_part_resident(const NtrOverlayInfo& ov, u32 target) {
    u32 matched = 0;
    for (u32 i = 0; i < ov.nprobes; i++) {
        const u32 at = ov.probe_addr[i];
        if (ntr_rd32(&cpu, at) == ov.probe_val[i]) {
            matched++;
            continue;
        }
        bool covered = false;
        for (const NtrOverlayInfo* o : overlays_by_id_)
            if (o && o != &ov && o->nprobes && at - o->base < o->size && (target & ~1u) - o->base >= o->size && overlay_resident(*o)) {
                covered = true;
                break;
            }
        if (!covered) return false;
    }
    return matched >= 2;
}

const NtrFuncEntry* RuntimeImpl::lookup(u32 target) {
    for (const NtrOverlayInfo* ov : interpreted_)
        if ((target & ~1u) - ov->base < ov->size && overlay_resident(*ov)) return nullptr;
    auto it = functions_.find(target);
    if (it == functions_.end()) return nullptr;
    const auto& cands = it->second;
    const auto overlay_of = [&](const NtrFuncEntry* e) -> const NtrOverlayInfo* {
        const u32 id = e->module - NTR_MODULE_OVERLAY(0);
        return id < overlays_by_id_.size() ? overlays_by_id_[id] : nullptr;
    };
    // A resident overlay (or code region copied over static code) wins over the static module beneath it. A function of
    // one overlay only counts, too, only if that overlay is the one in memory. Overlays share run addresses, so another
    // one may be resident with real code there that the recompiler has no entry for; it is then interpreted. (Dragon
    // Quest IX: a call to 021d8e1c ran overlay 29's "function" there, which is data, while another overlay of the
    // 021d8a40 slot was loaded.)
    const NtrFuncEntry* fixed = nullptr;
    for (const NtrFuncEntry* e : cands) {
        if (e->module < NTR_MODULE_OVERLAY(0)) {
            fixed = e;
            continue;
        }
        const NtrOverlayInfo* ov = overlay_of(e);
        if (ov ? overlay_resident(*ov) : cands.size() == 1) return e;
    }
    if (fixed) return fixed;
    // Phantom Hourglass's last fight calls into the end of overlay 40 with the shorter overlay 39 loaded over its start.
    // (Interpreted, the message code there was slow, and what it calls ran without its hooks: the speech bubbles were
    // empty with HD text on.)
    for (const NtrFuncEntry* e : cands)
        if (const NtrOverlayInfo* ov = overlay_of(e); ov && overlay_part_resident(*ov, target)) return e;
    return nullptr;
}

void RuntimeImpl::call(u32 target) {
    if (is_token(target)) fatal("call to suspended-thread token %08x (lr %08x)", target, cpu.r[14]);
    const NtrFuncEntry* e = lookup(target);
    if (!e) {
        if (target == kBiosIrqReturn || target == kHleCallReturn)
            fatal("unbalanced return to %08x (sp %08x)", target, cpu.r[13]);
        if (!can_interpret(target)) {
            dump_state();
            fatal("no recompiled function at %08x (lr %08x, sp %08x)", target, cpu.r[14], cpu.r[13]);
        }
        interpret(target, cpu.r[14]);
        return;
    }
    if (options.trace_calls) log("call %08x\n", target);
    e->fn(&cpu);
}

namespace {
// Function entries recorded by generated code built with NTR_TRACE_ENTRY (fiber, address, lr, sp).
struct EntryRecord { u32 fiber, addr, lr, sp; };
EntryRecord g_entries[64];
u32 g_entry_pos = 0;
}  // namespace

void RuntimeImpl::dump_state() {
    log("thread %u, cpsr %08x, cycles %lld, frame %llu\n", current_fiber_, cpsr(), (long long)cpu.cycles, (unsigned long long)frames_);
    for (int i = 0; i < 16; i += 4)
        log("  r%-2d %08x  r%-2d %08x  r%-2d %08x  r%-2d %08x\n", i, cpu.r[i], i + 1, cpu.r[i + 1], i + 2, cpu.r[i + 2], i + 3, cpu.r[i + 3]);
    log("  banks: usr sp/lr %08x %08x  irq %08x %08x spsr %08x  svc %08x %08x spsr %08x\n", bank_usr_[0], bank_usr_[1],
        bank_irq_[0], bank_irq_[1], bank_irq_[2], bank_svc_[0], bank_svc_[1], bank_svc_[2]);
    u32 sp = cpu.r[13] & ~3u;
    for (int i = -8; i < 24; i += 4) {
        log("  [sp%+4d]", i * 4);
        for (int j = 0; j < 4; j++) log(" %08x", ntr_rd32(&cpu, sp + (i + j) * 4));
        log("\n");
    }
    if (g_entry_pos) {
        log("  last function entries (oldest first):\n");
        for (u32 i = g_entry_pos > 64 ? g_entry_pos - 64 : 0; i < g_entry_pos; i++) {
            const EntryRecord& e = g_entries[i % 64];
            log("    thread %u  %08x  lr %08x  sp %08x\n", e.fiber, e.addr, e.lr, e.sp);
        }
    }
}

void RuntimeImpl::jump(u32 target, u32 from, u32 entry_lr) {
    if (options.trace_calls) log("jump %08x -> %08x\n", from, target);
    if (lookup(target)) {
        call(target);
        return;
    }
    if (!can_interpret(target)) {
        dump_state();
        fatal("jump from %08x to %08x: no recompiled function there (lr %08x, sp %08x)", from, target, cpu.r[14], cpu.r[13]);
    }
    interpret(target, entry_lr);
}

bool RuntimeImpl::can_interpret(u32 target) const {
    // Guest code with no recompiled function: hand-written code reached through computed jumps and
    // continuation-style returns (the ITCM code that overlay 24 installs). Anywhere in RAM, ITCM or DTCM.
    const u32 a = target & ~1u;
    return a >= 0x01000000 && a < 0x03000000 && !is_token(a);
}

void RuntimeImpl::interpret(u32 target, u32 stop) {
    melonDS::ARMv5& arm = nds->ARM9;
    const u32 ctrl = cpu.cpsr_ctrl;
    const u32 stop_sp = cpu.r[13];
    stop &= ~1u;
    interp_calls_++;
    InterpStat& stat = interp_stats_[target];
    if (stat.calls++ == 0) log("interpreter: first entry at %08x (returns to %08x)\n", target, stop);
    const u64 steps_before = interp_steps_;
    if (options.trace_calls) log("interpret %08x until %08x\n", target, stop);

    auto load = [&](u32 pc) {
        for (int i = 0; i < 15; i++) arm.R[i] = cpu.r[i];
        // IRQs stay masked inside the interpreter; they are delivered by poll() through the HLE BIOS path.
        arm.CPSR = (cpsr() & ~0x20u) | 0x80;
        nds->ARM9Timestamp = u64(cpu.cycles);
        arm.Cycles = 0;
        arm.JumpTo(pc);
    };
    auto store = [&] {
        for (int i = 0; i < 15; i++) cpu.r[i] = arm.R[i];
        cpu.n = arm.CPSR >> 31 & 1;
        cpu.z = arm.CPSR >> 30 & 1;
        cpu.c = arm.CPSR >> 29 & 1;
        cpu.v = arm.CPSR >> 28 & 1;
        cpu.q = arm.CPSR >> 27 & 1;
        cpu.cpsr_ctrl = ctrl;
        cpu.cycles = int64_t(nds->ARM9Timestamp);
    };
    auto pc_of = [&] { return arm.R[15] - ((arm.CPSR & 0x20) ? 2 : 4); };

    load(target);
    const u32 stall = melonDS::CPUStop_DMA9 | melonDS::CPUStop_GXStall;
    for (;;) {
        const u32 pc = pc_of();
        if (pc == stop && arm.R[13] >= stop_sp) break;
        if ((arm.CPSR & 0x1F) != (ctrl & 0x1F) || pc >= 0xFFFF0000u) {
            store();
            dump_state();
            log("  cp15 control %08x, PU data rw %08x, regions:", arm.CP15Control, arm.PU_DataRW);
            for (u32 r : arm.PU_Region) log(" %08x", r);
            log("\n");
            fatal("interpreter left guest code at %08x (cpsr %08x), started at %08x", pc, arm.CPSR, target);
        }
        const u64 saved_target = nds->ARM9Target;
        nds->ARM9Target = nds->ARM9Timestamp + 1;
        arm.Execute<melonDS::CPUExecuteMode::Interpreter>();
        nds->ARM9Target = saved_target;
        interp_steps_++;
        if (arm.Halted) fatal("interpreted code halted the CPU at %08x", pc);
        if (int64_t(nds->ARM9Timestamp) >= cpu.next_event || (nds->CPUStop & stall)) {
            store();
            const u32 resume = pc_of() | ((arm.CPSR >> 5) & 1);
            poll();  // may run IRQ handlers and switch guest threads; `cpu` holds this thread's state again after
            load(resume);
        }
    }
    stat.steps += interp_steps_ - steps_before;  // unordered_map references stay valid across inserts
    store();
}

void RuntimeImpl::call_guest(u32 target) {
    const u32 lr = cpu.r[14];
    cpu.r[14] = kHleCallReturn;
    fibers_[current_fiber_].hle_depth++;
    call(target);
    fibers_[current_fiber_].hle_depth--;
    cpu.r[14] = lr;
}

// ---------------------------------------------------------------------------------------------------------------
// Guest threads

void RuntimeImpl::fiber_main(void* arg) {
    RuntimeImpl* self = static_cast<RuntimeImpl*>(arg);
    self->cleanup_dead_fibers();
    const u32 pc = self->fibers_[self->current_fiber_].start_pc;
    if (self->resume_pcs_.count(pc)) {  // a thread of a loaded save state, in the middle of a function
        self->interpret_resume(pc);
        fatal("resumed thread at %08x returned", pc);
    }
    const u32 lr = self->cpu.r[14];
    if (self->options.trace_threads)
        log("thread %u starts at %08x (lr %08x, sp %08x, cpsr %08x)\n", self->current_fiber_, pc, lr, self->cpu.r[13], self->cpsr());
    self->call(pc);
    if (self->options.trace_threads) log("thread %u returned to %08x\n", self->current_fiber_, lr);
    // The thread function returned to its initial LR (OS_ExitThread for NitroSDK threads).
    self->call(lr);
    fatal("guest thread started at %08x ran past its exit function %08x", pc, lr);
}

void RuntimeImpl::resume_at(u32 pc) {
    u32 k;
    if (is_token(pc & ~1u)) {
        k = ((pc & ~1u) - kFiberTokenBase) / 4;
        if (k == current_fiber_) {
            fibers_[k].saved = false;
            return;
        }
        if (k >= fibers_.size() || !fibers_[k].alive) fatal("resume of a dead guest thread (token %08x)", pc);
    } else {
        k = u32(fibers_.size());
        fibers_.push_back({fiber_create(1u << 20, &RuntimeImpl::fiber_main, this), pc, true, false});
    }
    const u32 prev = current_fiber_;
    if (!fibers_[prev].saved) fibers_[prev].alive = false;  // nothing can resume it any more
    if (options.trace_threads)
        log("switch thread %u -> %u (%s%08x)%s\n", prev, k, is_token(pc & ~1u) ? "resume " : "new at ", pc,
            fibers_[prev].alive ? "" : ", previous one ended");
    current_fiber_ = k;
    fibers_[k].saved = false;
    fiber_switch(fibers_[prev].fiber, fibers_[k].fiber);
    cleanup_dead_fibers();
}

void RuntimeImpl::discard_token(u32 pc) {
    if (!is_token(pc & ~1u)) return;
    u32 k = ((pc & ~1u) - kFiberTokenBase) / 4;
    if (k < fibers_.size() && k != current_fiber_) fibers_[k].alive = false;
    cleanup_dead_fibers();
}

void RuntimeImpl::cleanup_dead_fibers(std::vector<GuestFiber>& fibers) {
    for (GuestFiber& f : fibers) {
        if (!f.alive && f.fiber) {
            fiber_destroy(f.fiber);
            f.fiber = nullptr;
        }
    }
}

void RuntimeImpl::cleanup_dead_fibers() {
    for (u32 i = 0; i < fibers_.size(); i++) {
        GuestFiber& f = fibers_[i];
        if (!f.alive && f.fiber && i != current_fiber_) {
            fiber_destroy(f.fiber);
            f.fiber = nullptr;
        }
    }
}

int RuntimeImpl::run() {
    root_fiber_ = fiber_init_thread();
    fibers_[0].fiber = fiber_create(1u << 20, &RuntimeImpl::fiber_main, this);
    current_fiber_ = 0;
    fiber_switch(root_fiber_, fibers_[0].fiber);
    // Back here to quit, or to load a save state (end_frame): on this stack, as every guest thread's is replaced.
    while (!quit_ && load_pending_) {
        load_pending_ = false;
        std::string error;
        const bool ok = load_state_now(error);
        if (!ok) log("state: not loaded: %s\n", error.c_str());
        if (ok && gx_) gx_->reset();  // (3D interpolation: nothing from before the load is blended or put back)
        if (ok) vblank_gate_.reset();
        if (ok) apply_clock(clock_);  // (the state's own time is that of when it was taken)
        if (ok) sort_playing_sounds();
        host.on_state_loaded(ok, error);
        fiber_switch(root_fiber_, fibers_[current_fiber_].fiber);  // the loaded state's first thread, or the same one
    }
    if (sched_shadow_) sched_shadow_->finish_compare();
    if (spi_shadow_) spi_shadow_->finish_compare();
    if (spi_native_) spi_native_->finish();
    return exit_code_;
}

void RuntimeImpl::sound_starts(int channel) {
    if (!sound_groups_) return;
    // (what the console records of its own mix is no sound of its own: recorded_mix.hpp)
    const bool own_mix = (channel == 1 || channel == 3) && (nds->SPU.Read8(0x04000508 + u32(channel) / 2) & 0x80) &&
                         nds->SPU.Read32(0x04000510 + u32(channel) / 2 * 8) == nds->SPU.Read32(0x04000404 + u32(channel) * 16);
    if (own_mix) return audio_gain_.set_group(channel, SoundGroup::Unknown);
    const SoundGroups::Sound s = sound_trace_ ? sound_groups_->names(uint32_t(channel)) : sound_groups_->of(uint32_t(channel));
    audio_gain_.set_group(channel, s.group);
    if (!sound_trace_ || s == sound_traced_[size_t(channel)]) return;
    sound_traced_[size_t(channel)] = s;
    static constexpr const char* kGroups[] = {"no group", "music", "effect", "low health"};
    char what[48] = "stream";
    if (s.player >= 0 && s.song) std::snprintf(what, sizeof what, "song %d", s.number);
    else if (s.player >= 0) std::snprintf(what, sizeof what, "effect %d:%d", s.number, s.entry);
    if (recorded_mix.samples())
        log("sound: recorded mix: %u samples, rework %d, misfit %.4f, echo %u at %.4f\n", recorded_mix.samples(),
            int(recorded_mix.mode()), double(recorded_mix.misfit()), recorded_mix.echo_age(), double(recorded_mix.echo_gain()));
    log("sound: frame %llu channel %d player %d %s: %s (mixer %04x)\n", (unsigned long long)frames_, channel, s.player, what,
        kGroups[size_t(s.group)], unsigned(nds->SPU.Read16(0x04000500)));
}

void RuntimeImpl::sort_playing_sounds() {
    recorded_mix.forget();
    for (int ch = 0; ch < 16 && sound_groups_; ch++) {
        audio_gain_.set_group(ch, SoundGroup::Unknown);
        if (nds->SPU.Read32(0x04000400 + u32(ch) * 16) >> 31) sound_starts(ch);
    }
}

void RuntimeImpl::set_buttons(uint32_t held, uint32_t pressed) {
    buttons_ = held;
    presses_ |= pressed;
}

void RuntimeImpl::set_video(const VideoSettings& settings) {
    pending_video_ = settings;
    video_dirty_ = true;
}

void RuntimeImpl::set_fast_cart(bool on) {
    melonDS::FfccFastCart = on;  // (read when a transfer starts)
}

void RuntimeImpl::apply_clock(int hour) {
    if (hour < kClockLeft || hour > 23) return;
    clock_ = hour;
    if (hour == kClockLeft) return;
    const std::time_t now = std::time(nullptr);
    const std::tm* local = std::localtime(&now);
    if (!local) return;
    std::tm t = *local;
    if (hour >= 0) t.tm_hour = hour, t.tm_min = 0, t.tm_sec = 0;
    nds->RTC.SetDateTime(t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec);
    log("clock: %04d-%02d-%02d %02d:%02d\n", t.tm_year + 1900, t.tm_mon + 1, t.tm_mday, t.tm_hour, t.tm_min);
}

// The ARM9 clock as melonDS's shift from the system clock (33 MHz): 1 is the DS's 67 MHz. Timestamps are converted as
// melonDS does when the DSi changes its clock.
void RuntimeImpl::apply_cpu_speed(int multiplier) {
    melonDS::NDS& n = *nds;
    const u32 shift = multiplier >= 4 ? 3 : multiplier >= 2 ? 2 : 1;
    if (shift == n.ARM9ClockShift) return;
    n.ARM9Timestamp = (n.ARM9Timestamp >> n.ARM9ClockShift) << shift;
    n.ARM9Target = (n.ARM9Target >> n.ARM9ClockShift) << shift;
    n.ARM9ClockShift = shift;
    n.ARM9.UpdateRegionTimings(0x00000, 0x100000);  // (the interpreter's memory timings, in ARM9 cycles)
    log("cpu: ARM9 at %d times the DS's clock\n", 1 << (shift - 1));
    cpu.cycles = int64_t(n.ARM9Timestamp);
    cpu.next_event = int64_t(n.ARM9Target);
}

// Whether the compute renderer can run: desktop OpenGL 4.3, or on the phone OpenGL ES 3.1+ with its compute functions
// (the shaders are made GLSL ES by third_party/gles_compute_fixes.cmake). Logged once.
static bool compute_available() {
#ifdef __ANDROID__
    static int ok = -1;
    if (ok < 0) {
        GLint major = 0, minor = 0;
        glGetIntegerv(GL_MAJOR_VERSION, &major);
        glGetIntegerv(GL_MINOR_VERSION, &minor);
        const bool es31 = major > 3 || (major == 3 && minor >= 1);
        ok = es31 && glDispatchCompute && glDispatchComputeIndirect && glBindImageTexture && glMemoryBarrier && glTexBuffer;
        log("video: OpenGL ES %d.%d: the compute renderer is %s\n", int(major), int(minor), ok ? "available" : "not available");
    }
    return ok != 0;
#else
    return GLAD_GL_VERSION_4_3 != 0;
#endif
}

// Switches melonDS's renderer (between frames). Falls back to OpenGL when the context lacks compute shaders or the
// compute renderer does not start, and to Software when there is no usable context or the OpenGL one does not start.
void RuntimeImpl::apply_video(VideoSettings s) {
    melonDS::NDS& n = *nds;
    s.scale = std::clamp(s.scale, 1, 16);
    if (s.renderer != Renderer::Software && !glEnable) {
        log("video: no OpenGL context, using the software renderer\n");
        s.renderer = Renderer::Software;
    }
    if (s.renderer == Renderer::Compute && !compute_available()) {
        log("video: the compute renderer cannot run here (it needs OpenGL 4.3, or OpenGL ES 3.1), using OpenGL\n");
        s.renderer = Renderer::OpenGL;
    }
    // (The widescreen picture is made by the OpenGL and compute renderers only.)
    if (s.renderer != Renderer::Compute) melonDS::FfccComputeOutputWidth = 0;
    if (s.renderer == Renderer::Software) s.wide_extra = 0;
    s.wide_extra = std::clamp(s.wide_extra, 0, 512);
    melonDS::FfccWideExtra = s.wide_extra;
    melonDS::FfccStableUV = s.stable_textures;
    // (a change empties the texture cache, which decodes and filters each texture again: GPU3D_Texcache.h's patch)
    melonDS::FfccTexFilter = s.renderer == Renderer::OpenGL ? std::clamp(int(s.tex_filter), 0, 7) : 0;
    s.hud_scale = std::clamp(s.hud_scale, 50, 200);
    melonDS::FfccHudEdges = s.hud_edges && s.wide_extra;
    melonDS::FfccHudScale = s.hud_scale;
    melonDS::FfccHudSides = s.hud_sides && melonDS::FfccHudEdges;
    melonDS::FfccHudProfile = (s.hud_profile.menu_bar_right ? 1 : 0) | (s.hud_profile.hanging_from_top ? 2 : 0) |
                              (s.hud_profile.hearts_top_left ? 4 : 0);
    melonDS::FfccWideFollowScene = s.wide_follow_scene;
    // A new width needs the renderer's textures made again. The OpenGL renderer does that by itself (SetRenderSettings
    // below; a scene of the Single layout with a width of its own then comes without the pause of a new renderer, its
    // shaders compiled again); the others are made anew.
    const bool resize = video_applied_ && s.renderer == Renderer::OpenGL && video_.renderer == Renderer::OpenGL &&
                        s.wide_extra != video_.wide_extra && dynamic_cast<melonDS::GLRenderer*>(&n.GetRenderer());
    if (resize) layer_jobs_.reset(true);
    if (!resize && (!video_applied_ || s.renderer != video_.renderer || s.wide_extra != video_.wide_extra)) {
        // (the layer jobs' textures: deleted in the context they were made in while a GL renderer follows one; with
        // the software renderer next they are forgotten, as after Android's lost context)
        layer_jobs_.reset(video_applied_ && video_.renderer != Renderer::Software && s.renderer != Renderer::Software);
        // A GL renderer whose shaders do not compile or link does not start: try the next one (fallback_renderer).
        for (;;) {
            if (s.renderer == Renderer::Software) {
                n.SetRenderer(std::make_unique<melonDS::SoftRenderer>(n));
                break;
            }
            n.SetRenderer(std::make_unique<melonDS::GLRenderer>(n, s.renderer == Renderer::Compute));
            if (dynamic_cast<melonDS::GLRenderer*>(&n.GetRenderer())) break;
            const Renderer next = fallback_renderer(s.renderer);
            log("video: the %s renderer failed to start (a shader did not compile or link), using the %s renderer\n",
                renderer_name(s.renderer), renderer_name(next));
            s.renderer = next;
            if (s.renderer != Renderer::Compute) melonDS::FfccComputeOutputWidth = 0;
            if (s.renderer == Renderer::Software)
                s.wide_extra = 0, melonDS::FfccWideExtra = 0, melonDS::FfccHudEdges = 0, melonDS::FfccHudSides = 0;
            melonDS::FfccTexFilter = s.renderer == Renderer::OpenGL ? std::clamp(int(s.tex_filter), 0, 7) : 0;
        }
    }
    melonDS::RendererSettings rs{s.scale, s.threaded, s.hires_coordinates, s.better_polygons};
    n.GetRenderer().SetRenderSettings(rs);
    int current = 0, count = 0;
    while (n.GetRenderer().NeedsShaderCompile()) n.GetRenderer().ShaderCompileStep(current, count);
    if (s.renderer == Renderer::Software) s.scale = 1;
    s.display_rate = s.display_rate && s.interpolate && s.renderer != Renderer::Software;
    if ((s.interpolate || s.smooth_cuts) && !gx_) gx_ = std::make_unique<gx::Streams>(n.GPU.GPU3D);
    if (gx_) {
        gx_->interpolate = s.interpolate && !s.display_rate && !options.gx_check;
        gx_->display_rate = s.display_rate && !options.gx_check;
        gx_->smooth_cuts = s.smooth_cuts && !options.gx_check;
    }
    video_ = s;
    video_applied_ = true;
    if (cinema_) cinema_->forget();
    if (lighting_) lighting_->forget();
    log("video: %s renderer, %dx (%dx%d per screen)%s\n", renderer_name(s.renderer), s.scale,
        (256 + 2 * s.wide_extra) * s.scale, 192 * s.scale,
        s.display_rate  ? ", 3D interpolated to the display's refresh rate"
        : s.interpolate ? ", 3D interpolated to 60 fps"
                        : "");
}

// A GL renderer is kept: loading the console's state has reset it and marked all of VRAM, OAM and the palettes changed
// (melonDS's GPU::DoSavestate). A new one for each load cost some 7 MB that never came back, though it
// frees all it made (so the graphics driver's, it seems), and the time to compile the shaders again.
void RuntimeImpl::restart_video() {
    if (video_applied_ && dynamic_cast<melonDS::GLRenderer*>(&nds->GetRenderer())) {
        layer_jobs_.reset(true);
        if (cinema_) cinema_->forget();
        if (lighting_) lighting_->forget();
        return;
    }
    video_applied_ = false;
    apply_video(video_);
}

void RuntimeImpl::set_cinema(int bars, int depth_of_field) {
    if (!cinema_) {
        if (!bars && !depth_of_field) return;
        cinema_ = std::make_unique<GlCinema>();
        hook_post3d();
    }
    cinema_->bars_mode = bars;
    cinema_->dof_mode = depth_of_field;
}

void RuntimeImpl::set_lighting(bool on) {
    if (!lighting_) {
        if (!on) return;
        lighting_ = std::make_unique<GlLighting>();
        hook_post3d();
    }
    if (lighting_->set(on)) nds->GPU.GPU3D.RenderFrameIdentical = false;
}

void RuntimeImpl::set_lighting_indoors(bool indoors) {
    lighting_indoors_ = indoors;
    if (lighting_) lighting_->set_indoors(indoors);
}

void RuntimeImpl::set_contact_shadows(int mode) {
    if (!lighting_) {
        if (mode <= 0) return;
        lighting_ = std::make_unique<GlLighting>();
        hook_post3d();
    }
    if (lighting_->set_ao(mode)) nds->GPU.GPU3D.RenderFrameIdentical = false;
}

void RuntimeImpl::set_glow(int mode) {
    if (!lighting_) {
        if (mode <= 0) return;
        lighting_ = std::make_unique<GlLighting>();
        hook_post3d();
    }
    if (lighting_->set_glow(mode)) nds->GPU.GPU3D.RenderFrameIdentical = false;
}

void RuntimeImpl::set_color_grade(float exposure, float contrast, float highlights, float shadows, float saturation,
                                  float hue_shift_deg, float warmth) {
    ::remaster::ColorGradeParams next;
    next.exposure = exposure;
    next.contrast = contrast;
    next.highlights = highlights;
    next.shadows = shadows;
    next.saturation = saturation;
    next.hue_shift = hue_shift_deg;
    next.warmth = warmth;
    color_grade_params_ = ::remaster::clamp_grade(next);
    if (!cinema_ && !::remaster::is_neutral(color_grade_params_)) {
        cinema_ = std::make_unique<GlCinema>();
        hook_post3d();
    }
    if (cinema_) cinema_->set_color_grade(color_grade_params_);
    if (nds) nds->GPU.GPU3D.RenderFrameIdentical = false;
}

void RuntimeImpl::set_day_clock_mode(int mode) {
    switch (mode) {
    case 1: day_clock_.set_mode(::remaster::DayNightMode::DsClock); break;
    case 2: day_clock_.set_mode(::remaster::DayNightMode::Fast); break;
    default: day_clock_.set_mode(::remaster::DayNightMode::Off); break;
    }
    if (mode != 0 || day_clock_.debug_time_override().has_value()) {
        if (!cinema_) cinema_ = std::make_unique<GlCinema>();
        hook_post3d();
    }
}

void RuntimeImpl::set_day_time_override(float hours) {
    if (hours < 0.0f) {
        day_clock_.set_debug_time_override(std::nullopt);
    } else {
        day_clock_.set_debug_time_override(hours);
        if (!cinema_) cinema_ = std::make_unique<GlCinema>();
        hook_post3d();
    }
}

::remaster::DsRtcTime RuntimeImpl::get_emulated_rtc_time_readonly() const {
    ::remaster::DsRtcTime t;
    if (!nds) return t;
    // Read-only snapshot of melonDS emulated RTC (never writes RTC or touches ARM9 memory).
    int year = 0, month = 0, day = 0;
    nds->RTC.GetDateTime(year, month, day, t.hour, t.minute, t.second);
    return t;
}

void RuntimeImpl::hook_post3d() {
    melonDS::FfccPost3DContext = this;
    melonDS::FfccPost3DHook = [](void* self, unsigned color, unsigned depth, int w, int h, int scale) {
        auto* rt = static_cast<RuntimeImpl*>(self);
        const auto rtc = rt->get_emulated_rtc_time_readonly();
        const auto time_hours = rt->day_clock_.step_frame(rtc, false, 60.0);
        if (rt->lighting_) {
            rt->lighting_->set_cutscene(rt->in_cutscene_);
            rt->lighting_->set_day_time_hours(time_hours.has_value() ? *time_hours : -1.0f);
            // (the depth with the translucent polygons is the blur's: light falls on what is behind them)
            rt->lighting_->post(rt->nds->GPU, color, depth ? melonDS::FfccDofBackTex : 0, w, h);
        }
        // Exact 4-stage order inside GlCinema::post:
        // 1) User Studio Shader, 2) Built-in Colour Grade (day/night + look), 3) DoF, 4) Cinema Bars.
        if (rt->cinema_) {
            ::remaster::ColorGradeParams final_grade = rt->color_grade_params_;
            if (time_hours.has_value()) {
                const auto base_out = ::ntr::remaster::sun_style(0.0f);
                const ::remaster::NoonBaseline noon_base{
                    {base_out.to_sun.x, base_out.to_sun.y, base_out.to_sun.z},
                    base_out.strength,
                    base_out.softness,
                };
                const auto sample = ::remaster::evaluate_day_cycle(*time_hours, noon_base);
                rt->day_scene_blender_.update(rt->lighting_indoors_, rt->in_cutscene_, 1.0f / 60.0f);
                // Keep IndoorKind::Unknown until house-vs-dungeon classification is measured (0% tint indoors).
                const auto day_grade = rt->day_scene_blender_.effective_grade(sample.grade, ::remaster::IndoorKind::Unknown);
                final_grade = ::remaster::compose_grades(day_grade, rt->color_grade_params_, true);
            }
            rt->cinema_->set_color_grade(final_grade);
            const float emulated_time_sec = float(rt->frames_) / 60.0f;
            const float day_time_01 = (time_hours.has_value() ? *time_hours : rtc.to_hours()) / 24.0f;
            rt->cinema_->set_studio_clock(emulated_time_sec, day_time_01);
            rt->cinema_->post(color, depth, w, h, scale);
        }
    };
}

unsigned RuntimeImpl::render_between(double x) {
    if (!gx_ || !gx_->display_rate) return 0;
    auto* gl = dynamic_cast<melonDS::GLRenderer*>(&nds->GetRenderer());
    if (!gl) return 0;
    if (!between_) between_ = std::make_unique<GlBetween>();
    return gx_->render_between(x, [&] { return between_->render(*gl); });
}

unsigned RuntimeImpl::render_dual(double t) {
    if (!gx_ || !gx_->display_rate) return 0;
    auto* gl = dynamic_cast<melonDS::GLRenderer*>(&nds->GetRenderer());
    if (!gl) return 0;
    if (!between_) between_ = std::make_unique<GlBetween>();
    return gx_->render_dual(t, [&] { return between_->render(*gl); });
}

unsigned RuntimeImpl::render_shown() {
    if (!gx_) return 0;
    auto* gl = dynamic_cast<melonDS::GLRenderer*>(&nds->GetRenderer());
    if (!gl) return 0;
    if (!between_) between_ = std::make_unique<GlBetween>();
    if (const unsigned tex = gx_->render_shown([&] { return between_->render(*gl); })) return tex;
    return between_->last();  // (just after a state was loaded: what was shown until now, for this one frame)
}

const char* renderer_name(Renderer r) {
    switch (r) {
    case Renderer::Software: return "software";
    case Renderer::OpenGL: return "OpenGL";
    case Renderer::Compute: return "compute";
    }
    return "?";
}
void RuntimeImpl::touch(int x, int y) {
    touch_x_ = std::clamp(x, 0, 255);
    touch_y_ = std::clamp(y, 0, 191);
}
void RuntimeImpl::release_touch() { touch_x_ = touch_y_ = -1; }

// (POWCNT1 as the game wrote it - PowerControl9, which a save state brings back - not GPU.ScreenSwap: after a load
// that keeps the screens of the moment before until the game writes POWCNT1 again)
bool RuntimeImpl::screen_swap() const { return nds && (nds->PowerControl9 & 0x8000) != 0; }

uint16_t RuntimeImpl::video16(uint32_t a) const {
    const bool regs = (a & ~0x1000u) - 0x04000000u < 0x70u;
    if (!nds || !(regs || (a >= 0x05000000u && a < 0x08000000u))) return 0;
    if (const uint32_t r = a & 0xFFEu; regs && r >= 0x10 && r < 0x20) {  // (the layers' scroll: the DS cannot read it back)
        const auto& engine = (a & 0x1000u) ? nds->GPU.GPU2D_B : nds->GPU.GPU2D_A;
        return (r & 2) ? engine.BGYPos[(r - 0x10) / 4] : engine.BGXPos[(r - 0x10) / 4];
    }
    return nds->ARM9Read16(a & ~1u);
}

uint32_t RuntimeImpl::peek32(uint32_t a) const {
    const size_t page = a >> 12;
    if (page >= read_pages_.size() || !read_pages_[page]) return 0;
    u32 v;
    std::memcpy(&v, read_pages_[page] + (a & 0xFFCu), 4);
    return v;
}

bool RuntimeImpl::poke32(uint32_t a, uint32_t v) {
    if (a - 0x02000000u >= 0x400000u && a - 0x027E0000u >= 0x4000u) return false;  // (main RAM and DTCM)
    const size_t page = a >> 12;
    if (page >= write_pages_.size() || !write_pages_[page]) return false;
    std::memcpy(write_pages_[page] + (a & 0xFFCu), &v, 4);
    return true;
}

bool RuntimeImpl::engine_a_on_top() const { return nds && nds->GPU.ScreenSwap; }

// ---------------------------------------------------------------------------------------------------------------
// Coprocessor

u32 RuntimeImpl::mrc(u32 cp, u32 op1, u32 crn, u32 crm, u32 op2) {
    if (cp != 15) fatal("mrc p%u", cp);
    return nds->ARM9.CP15Read((crn << 8) | (crm << 4) | op2);
}

void RuntimeImpl::mcr(u32 cp, u32 op1, u32 crn, u32 crm, u32 op2, u32 v) {
    if (cp != 15) fatal("mcr p%u", cp);
    const u32 id = (crn << 8) | (crm << 4) | op2;
    if (id == 0x704 || id == 0x782) {  // wait for interrupt
        halt(true);
        return;
    }
    nds->ARM9.CP15Write(id, v);
    if (id == 0x100 || id == 0x910 || id == 0x911) map_pages();
}

}  // namespace ntr

// ---------------------------------------------------------------------------------------------------------------
// C services called by recompiled code (ntr/recomp.h)

using namespace ntr;

void RuntimeImpl::trace_enter(NtrCpu* c, uint32_t addr) {
    g_entries[g_entry_pos++ % 64] = {(current_token() - kFiberTokenBase) >> 2, addr, c->r[14], c->r[13]};
    note_entry(addr);
}

extern "C" {

void ntr_trace_enter(NtrCpu* c, uint32_t addr) { core(c).trace_enter(c, addr); }

uint32_t ntr_read32_slow(NtrCpu* c, uint32_t a) { return core(c).bus_read32(a); }
uint32_t ntr_read16_slow(NtrCpu* c, uint32_t a) { return core(c).bus_read16(a); }
uint32_t ntr_read8_slow(NtrCpu* c, uint32_t a) { return core(c).bus_read8(a); }
void ntr_write32_slow(NtrCpu* c, uint32_t a, uint32_t v) { core(c).bus_write32(a, v); }
void ntr_write16_slow(NtrCpu* c, uint32_t a, uint32_t v) { core(c).bus_write16(a, v); }
void ntr_write8_slow(NtrCpu* c, uint32_t a, uint32_t v) { core(c).bus_write8(a, v); }

void ntr_call(NtrCpu* c, uint32_t target) { core(c).call(target); }
void ntr_jump(NtrCpu* c, uint32_t target, uint32_t from, uint32_t entry_lr) { core(c).jump(target, from, entry_lr); }
void ntr_swi(NtrCpu* c, uint32_t number, uint32_t pc) { core(c).swi(number, pc); }
void ntr_poll(NtrCpu* c) { core(c).poll(); }
uint32_t ntr_get_spsr(NtrCpu* c) { return *core(c).spsr_slot(); }
void ntr_set_cpsr(NtrCpu* c, uint32_t value, uint32_t mask) { core(c).set_cpsr(value, mask); }
void ntr_set_spsr(NtrCpu* c, uint32_t value, uint32_t mask) {
    uint32_t* s = core(c).spsr_slot();
    *s = (*s & ~mask) | (value & mask);
}
void ntr_exception_return(NtrCpu* c, uint32_t target) { core(c).exception_return(target); }
uint32_t ntr_get_user_reg(NtrCpu* c, uint32_t r) { return core(c).user_reg(r); }
void ntr_set_user_reg(NtrCpu* c, uint32_t r, uint32_t v) { core(c).set_user_reg(r, v); }
uint32_t ntr_mrc(NtrCpu* c, uint32_t cp, uint32_t op1, uint32_t crn, uint32_t crm, uint32_t op2) {
    return core(c).mrc(cp, op1, crn, crm, op2);
}
void ntr_mcr(NtrCpu* c, uint32_t cp, uint32_t op1, uint32_t crn, uint32_t crm, uint32_t op2, uint32_t v) {
    core(c).mcr(cp, op1, crn, crm, op2, v);
}
void ntr_undefined(NtrCpu* c, uint32_t pc, uint32_t opcode) {
    core(c).stuck("undefined instruction", pc, opcode);
    fatal("undefined instruction %08x at %08x", opcode, pc);
}
void ntr_bad_jump(NtrCpu* c, uint32_t pc, uint32_t target) {
    core(c).stuck("unexpected jump table target", target | (pc & 1), pc);
    fatal("jump table at %08x: unexpected target %08x", pc, target);
}
void ntr_unimplemented(NtrCpu* c, uint32_t addr) {
    core(c).stuck("function not recompiled", addr, c->r[14]);
    fatal("function %08x is not recompiled (DS Protect or a missing hook), lr %08x", addr, c->r[14]);
}

void ntr_fill_host_api(NtrHostApi* api) {
    *api = NtrHostApi{};
    api->abi = NTR_ABI_VERSION;
    api->size = sizeof(NtrHostApi);
#define NTR_FILL_SERVICE(ret, name, args) api->name = ntr_##name;
    NTR_RUNTIME_SERVICES(NTR_FILL_SERVICE)
#undef NTR_FILL_SERVICE
}

}  // extern "C"
