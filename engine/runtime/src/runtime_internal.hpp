// Internal runtime state shared by the service implementations (runtime.cpp, swi.cpp, nitro.cpp).
#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "NDS.h"
#include "audio_gain.hpp"
#include "fiber.hpp"
#include "gl_between.hpp"
#include "gl_cinema.hpp"
#include "gl_color_grade.hpp"
#include "gl_lighting.hpp"
#include "day_clock.hpp"
#include "input_latch.hpp"
#include "layer_jobs.hpp"
#include "vblank_count.hpp"
#include "gx_stream.hpp"
#include "interp_census.hpp"
#include "ntr/recomp.h"
#include "ntr/runtime.hpp"
#include "sound_groups.hpp"

namespace ntr {

class SchedShadow;
class SchedOwner;
class SpiShadow;
class SpiNative;

using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using u64 = uint64_t;

// Fake guest addresses. A suspended guest thread's saved PC is the token of the host fiber holding its
// recompiled call stack; the BIOS IRQ and HLE call returns are recognised by their entry LR.
constexpr u32 kFiberTokenBase = 0xEE000000u;
constexpr u32 kFiberTokenMask = 0xFF000000u;
constexpr u32 kBiosIrqReturn = 0xFFFF0290u;
constexpr u32 kHleCallReturn = 0xFFFF0300u;

// melonDS's NDS with the scheduler internals we drive ourselves exposed.
class RecompNDS final : public melonDS::NDS {
public:
    RecompNDS(melonDS::NDSArgs&& args, void* userdata) : NDS(std::move(args), userdata) {}
    void run_system(u64 ts) { RunSystem(ts); }
    u64 next_target() { return NextTarget(); }
    melonDS::DMA& dma(int i) { return DMAs[i]; }
    melonDS::SchedEvent* sched_list() { return SchedList; }
    uint32_t* sched_mask() { return &SchedListMask; }
    // One instruction of the ARM9 on the interpreter, whatever it costs. (melonDS counts every second one of Thumb code
    // as free and runs on until time has passed. Two in a step hid the call that a BL makes from interpret_resume: the
    // callee was interpreted too, and OS_DisableInterrupts, seeing the interpreter's mask and not the game's, said the
    // IRQs were off already; the game then put them back to off, for good: white screens in states saved between areas.)
    void step_arm9() {
        const u64 target = ARM9Target;
        ARM9Target = ARM9Timestamp + 1;
        ARM9.Cycles = 1;
        ARM9.Execute<melonDS::CPUExecuteMode::Interpreter>();
        ARM9Timestamp--;
        ARM9Target = target;
    }
    // One DS frame asleep, as melonDS's NDS::RunFrame runs it: the CPUs, timers and the LCD are stopped, only the RTC
    // runs (the other events wait). True when the whole frame went by asleep (the frame is blank), false when woken
    // during it.
    bool run_sleep_frame() {
        const u64 frame_end = SysTimestamp + 560190;  // (33.51 MHz cycles per DS frame)
        while (SysTimestamp < frame_end) {
            const u64 target = std::min(NextTargetSleep(), frame_end);
            ARM9Timestamp = target << ARM9ClockShift;
            ARM7Timestamp = target;
            TimerTimestamp[0] = TimerTimestamp[1] = target;
            GPU.GPU3D.Timestamp = target;
            RunSystemSleep(target);
            if (!(CPUStop & melonDS::CPUStop_Sleep)) return false;
        }
        GPU.BlankFrame();
        return true;
    }
};

// The lid pulse and the sleep status the frontend sees (melon_platform.cpp; ntr/runtime.hpp has the rest).
bool step_lid_pulse_frame();  // one frame of the pulse: whether it holds the lid closed
void set_sleeping(bool on);

struct GuestFiber {
    Fiber* fiber = nullptr;
    u32 start_pc = 0;     // entry for a fresh thread (bit 0 = Thumb)
    bool alive = false;
    bool saved = false;   // its context was saved since it last resumed (so it can be resumed again)
    // Saved by OS_SaveContext (not by an IRQ's thread switch): the OSContext at `ctx` describes it, its real PC being
    // `resume_lr`, the return address of that call (save states, savestate.cpp).
    bool voluntary = false;
    u32 ctx = 0, resume_lr = 0;
    int hle_depth = 0;  // calls_guest() under way: the BIOS emulation's own state is on this fiber's host stack
    // Interrupted by an IRQ taken as OS_Halt woke up (the idle thread): its PC was OS_Halt's return address, so it
    // can be described by guest data too (its OSContext, written by the IRQ's thread switch, with this PC).
    u32 irq_pc = 0;
    // ARM7: the interrupts open on this thread, outermost first: where each came (bit 0 = Thumb), and the word of its
    // frame on the IRQ stack that holds the thread's token.
    struct IrqFrame { u32 pc, slot; };
    std::vector<IrqFrame> irqs;
};

[[noreturn]] void fatal(const char* fmt, ...);
void log(const char* fmt, ...);

class RuntimeImpl;
class Arm7Core;

// Services common to the ARM9 runtime and the recompiled ARM7 core (ntr_* C entry points dispatch through here).
class GuestCore {
public:
    virtual ~GuestCore() = default;
    virtual u32 bus_read32(u32 a) = 0;
    virtual u32 bus_read16(u32 a) = 0;
    virtual u32 bus_read8(u32 a) = 0;
    virtual void bus_write32(u32 a, u32 v) = 0;
    virtual void bus_write16(u32 a, u32 v) = 0;
    virtual void bus_write8(u32 a, u32 v) = 0;
    virtual void call(u32 target) = 0;
    virtual void jump(u32 target, u32 from, u32 entry_lr) = 0;
    virtual void swi(u32 number, u32 pc) = 0;
    virtual void poll() = 0;
    virtual u32* spsr_slot() = 0;
    virtual void set_cpsr(u32 value, u32 mask) = 0;
    virtual void exception_return(u32 target) = 0;
    virtual u32 user_reg(u32 r) = 0;
    virtual void set_user_reg(u32 r, u32 v) = 0;
    virtual u32 mrc(u32 cp, u32 op1, u32 crn, u32 crm, u32 op2) = 0;
    virtual void mcr(u32 cp, u32 op1, u32 crn, u32 crm, u32 op2, u32 v) = 0;
    virtual void trace_enter(NtrCpu* c, u32 addr) = 0;
    // Recompiled code cannot go on at `pc`. Does not return if this core can go on in another way.
    virtual void stuck(const char* what, u32 pc, u32 detail) { (void)what, (void)pc, (void)detail; }
};

class RuntimeImpl final : public Runtime, public GuestCore {
public:
    RuntimeImpl(std::vector<uint8_t> rom, const GameCode& code, Host& host, RuntimeOptions options);
    ~RuntimeImpl() override;

    int run() override;
    void set_buttons(uint32_t held, uint32_t pressed) override;
    void touch(int x, int y) override;
    void release_touch() override;
    void set_video(const VideoSettings& settings) override;
    VideoSettings video() const override { return video_; }
    void set_fast_cart(bool on) override;
    void set_cpu_speed(int multiplier) override { pending_cpu_speed_ = multiplier; }
    void set_clock(int hour) override { pending_clock_ = hour; }
    void set_cinema(int bars, int depth_of_field) override;
    void set_lighting(bool on) override;
    void set_lighting_indoors(bool indoors) override;
    void set_contact_shadows(int mode) override;
    void set_glow(int mode) override;
    void set_color_grade(float exposure, float contrast, float highlights, float shadows, float saturation,
                         float hue_shift_deg, float warmth) override;
    void set_day_clock_mode(int mode) override;
    void set_day_time_override(float hours) override;
    ::remaster::DsRtcTime get_emulated_rtc_time_readonly() const;
    void hook_post3d();  // the 3D picture goes through lighting_, then cinema_, then color_grade_
    void set_audio_gains(int master_percent, int music_percent, int sfx_percent, int beep_percent) override {
        audio_gain_.set_gains({master_percent, music_percent, sfx_percent, beep_percent});
    }
    void sound_starts(int channel);  // (a note, on one of the sound chip's channels)
    void sort_playing_sounds();      // after a state was loaded: those that play already
    unsigned render_between(double x) override;
    unsigned render_dual(double t) override;
    unsigned render_shown() override;
    bool owed_3d_ = false;  // the frame being emulated has no 3D of its own (Frame::no_3d)
    void set_layer_jobs(const LayerJob* jobs, int count) override {
        layer_jobs_.set(jobs, count, video_.renderer != Renderer::Software);
    }
    void request_save_state() override;
    void request_load_state(std::vector<uint8_t> state) override;
    void set_state_flags(uint32_t flags) override { state_flags_ = flags; }
    uint32_t peek32(uint32_t address) const override;
    uint16_t video16(uint32_t address) const override;
    bool poke32(uint32_t address, uint32_t value) override;
    bool engine_a_on_top() const override;
    bool screen_swap() const override;

    // ---- save states (savestate.cpp) ----
    bool save_requested() const { return save_requested_; }
    void note_saved_context(u32 ctx, u32 lr);  // OS_SaveContext
    void try_save_state(u32 next_ctx);         // OS_LoadContext, while a save is requested
    bool loading_state = false;                // melonDS's writes of the save memory are not the game's

    // ---- services for recompiled code ----
    u32 bus_read32(u32 a) override;
    u32 bus_read16(u32 a) override;
    u32 bus_read8(u32 a) override;
    void bus_write32(u32 a, u32 v) override;
    void bus_write16(u32 a, u32 v) override;
    void bus_write8(u32 a, u32 v) override;
    void call(u32 target) override;
    void jump(u32 target, u32 from, u32 entry_lr) override;
    // Runs guest code without a recompiled function on the melonDS interpreter until it reaches `stop`.
    bool can_interpret(u32 target) const;
    void interpret(u32 target, u32 stop);
    void dump_state();
    // Function-entry profile (FFCC_TRACE_ENTRY builds).
    void note_entry(u32 addr) {
        if (options.profile_path.empty()) return;
        FuncProfile& p = profile_[addr];
        if (!p.count++) p.first = frames_;
        p.last = frames_;
        // Cycles since the last function entry go to the function entered then (returns are not seen, so a caller's
        // work after a call is counted to its callee: a rough guide to where the time goes).
        if (profile_last_) profile_last_->cycles += u64(cpu.cycles - profile_last_cycles_);
        profile_last_ = &p;
        profile_last_cycles_ = cpu.cycles;
    }
    void trace_enter(NtrCpu* c, u32 addr) override;
    void poll() override;
    // CP15 wait for interrupt (OS_Halt) or the BIOS's Halt; `from_os_halt`: the mcr in OS_Halt, after which the IRQ
    // that wakes the CPU is taken at once, at a PC known to be OS_Halt's return.
    void halt(bool from_os_halt = false);
    u32 os_halt_return_pc();
    void swi(u32 number, u32 pc) override;
    u32 mrc(u32 cp, u32 op1, u32 crn, u32 crm, u32 op2) override;
    void mcr(u32 cp, u32 op1, u32 crn, u32 crm, u32 op2, u32 v) override;

    // CPU modes and banked registers.
    u32 cpsr() const { return ntr_get_cpsr(const_cast<NtrCpu*>(&cpu)); }
    void set_cpsr(u32 value, u32 mask) override;
    u32* spsr_slot() override;
    u32 user_reg(u32 r) override;
    void set_user_reg(u32 r, u32 v) override;
    void exception_return(u32 target) override;

    static void cleanup_dead_fibers(std::vector<GuestFiber>& fibers);

    // Calls guest code at `target` and returns when it returns (LR = kHleCallReturn).
    void call_guest(u32 target);

    // Guest thread (fiber) management, used by the NitroSDK context hooks.
    u32 current_token() const { return kFiberTokenBase + current_fiber_ * 4; }
    void mark_saved() { fibers_[current_fiber_].saved = true; }
    // Continues guest execution at `pc` (bit 0 = Thumb) with the registers already in `cpu`.
    // Returns immediately if `pc` is the current fiber's own token.
    void resume_at(u32 pc);
    // Forgets the fiber whose token is `pc` (its guest thread context was reinitialised).
    void discard_token(u32 pc);

    NtrCpu cpu{};
    std::unique_ptr<RecompNDS> nds;
    Host& host;
    RuntimeOptions options;

private:
    void build_function_index(const GameCode& code);
    const NtrFuncEntry* lookup(u32 target);
    bool overlay_resident(const NtrOverlayInfo& ov);
    bool overlay_part_resident(const NtrOverlayInfo& ov, u32 target);
    void map_pages();
    void sync_after_io(u32 addr);
    void advance();
    void end_frame();
    void mic_fast_frame();  // (mic_fast: once per frame from end_frame)
    void sleep_frame();     // advance() while the DS is asleep (CPUStop_Sleep): one blank frame, or the wake
    u64 mic_fast_acc_ = 0, mic_fast_samples_ = 0, mic_fast_frames_ = 0;
    int mic_fast_state_ = -1;  // -1 unknown, 0 real IRQ, 1 native
    const char* mic_fast_why_ = nullptr;
    void apply_video(VideoSettings settings);
    void restart_video();  // after a save state is loaded: nothing left of the pictures before it
    void report_perf();
    void trace_cart_write(u32 addr, u32 value, u32 size);
    bool irq_pending() const;
    void take_irq();
    // Holds a VBlank IRQ until the ARM7 has counted that VBlank (vblank_count.hpp).
    void await_vblank_count();
    u32 vblank_count() const;
    VBlankCountGate vblank_gate_;
    bool vblank_gate_logged_ = false;
    void swap_banks(u32 old_mode, u32 new_mode);
    void cleanup_dead_fibers();
    static void fiber_main(void* arg);
    static void boot_main(void* arg);
    u32 cart_id() const;
    u32 find_token_context(u32 token);
    void age_save_request();
    bool load_state_now(std::string& error);
    void interpret_resume(u32 pc);

    u32 halt_pc_ = 0;         // OS_Halt's return address while its waking IRQ is taken (take_irq)
    int halt_known_ = 0;      // OS_Halt recognised (1) or not (-1), logged once
    bool save_requested_ = false;
    int save_wait_frames_ = 0;
    u32 state_flags_ = 0;           // the marks of the states taken (set_state_flags)
    bool load_requested_ = false;   // at the end of this frame
    bool load_pending_ = false;     // on the root fiber (run())
    std::vector<uint8_t> load_data_;
    u32 boot_ctx_ = 0;              // the OSContext a loaded state's OS_LoadContext loads
    std::unordered_set<u32> resume_pcs_;  // where loaded states' threads resume (on the interpreter)

    std::vector<uint8_t*> read_pages_, write_pages_;
    std::unordered_map<u32, std::vector<const NtrFuncEntry*>> functions_;
    std::unordered_map<u32, std::vector<const NtrFuncEntry*>> functions7_;
    std::unique_ptr<Arm7Core> arm7_;
    bool arm7_recomp_ = false;
    std::vector<const NtrOverlayInfo*> overlays_by_id_;
    std::vector<const NtrOverlayInfo*> interpreted_;
    std::unordered_map<u32, const NtrFuncEntry*> call_cache_;

    // Banked registers for modes other than the current one (melonDS layout: r13, r14, spsr).
    u32 bank_usr_[2] = {};
    u32 bank_fiq_[8] = {};  // r8-r14, spsr
    u32 bank_svc_[3] = {}, bank_abt_[3] = {}, bank_irq_[3] = {}, bank_und_[3] = {};
    u32 fiq_usr_[5] = {};   // user r8-r12 while in FIQ mode

    std::vector<GuestFiber> fibers_;
    u32 current_fiber_ = 0;
    Fiber* root_fiber_ = nullptr;
    bool quit_ = false;
    bool asleep_ = false;   // the DS was asleep at the last frame (logged on change)
    int exit_code_ = 0;

    VideoSettings video_;            // in use
    VideoSettings pending_video_;    // requested by set_video()
    bool video_dirty_ = false;
    bool video_applied_ = false;
    int pending_cpu_speed_ = 0;  // requested by set_cpu_speed() (0 = no change)
    void apply_cpu_speed(int multiplier);
    static constexpr int kNoClock = -3;
    std::atomic<int> pending_clock_{kNoClock};
    int clock_ = kClockLeft;
    void apply_clock(int hour);

    uint32_t buttons_ = 0, presses_ = 0;  // held, and gone down since the last frame (from set_buttons)
    InputLatch latch_;                     // so that the game's 30 Hz reads see every press and release
    bool keys_read_ = false;               // the game read KEYINPUT since the last frame
    int frames_unread_ = 0;
    int touch_x_ = -1, touch_y_ = -1;
    std::vector<int16_t> audio_buf_;
    AudioGainController audio_gain_;
    std::unique_ptr<SoundGroups> sound_groups_;
    bool sound_trace_ = false;  // NTR_SOUND_TRACE=1
    std::array<SoundGroups::Sound, 16> sound_traced_{};
    uint64_t frames_ = 0;
    uint64_t interp_calls_ = 0, interp_steps_ = 0;
    struct InterpStat { u64 calls = 0, steps = 0; };
    std::unordered_map<u32, InterpStat> interp_stats_;
    struct FuncProfile { u64 first = 0, last = 0, count = 0, cycles = 0; };
    std::unordered_map<u32, FuncProfile> profile_;  // (node-based: profile_last_ stays valid)
    FuncProfile* profile_last_ = nullptr;
    int64_t profile_last_cycles_ = 0;
    // --trace-files: ROM layout (offset, end, name) and the cartridge command being written.
    struct RomSpan { u32 begin, end; std::string name; };
    std::vector<RomSpan> rom_spans_;
    u8 cart_cmd_[8] = {};
    std::string last_traced_file_;  // per entry address (coverage report)
    // --perf: host time spent emulating (excluding the frontend's frame pacing) since the last report.
    std::chrono::steady_clock::time_point perf_mark_{};
    u64 frame_steps_mark_ = 0;  // interp_steps_ at the last frame (Frame::interp_steps)

    // --fps-probe: per frame, whether a new 3D scene was swapped in, display capture ran, and the 3D engine (engine A)
    // was on the top screen; summarised every 60 frames.
    void probe_frame();
    bool probe_capture_ = false;
    std::string probe_pattern_, probe_busy_, probe_wide_;
    u64 halted_cycles_ = 0, probe_cycles_mark_ = 0, probe_halted_mark_ = 0;  // ARM9 cycles spent halted (all time)
    int probe_new3d_ = 0, probe_capture_frames_ = 0, probe_top_ = 0, probe_swaps_ = 0;
    bool probe_last_top_ = false;

    // GX command streams: frame interpolation, --gx-probe, --gx-check.
    std::unique_ptr<gx::Streams> gx_;
    std::unique_ptr<GlBetween> between_;
    std::unique_ptr<GlCinema> cinema_;    // 4-stage post-3D: studio, colour grade, DoF, bars
    std::unique_ptr<GlLighting> lighting_;  // set_lighting
    ::remaster::ColorGradeParams color_grade_params_{};
    ::remaster::DayClock day_clock_;
    ::remaster::DaySceneBlender day_scene_blender_{};
    bool lighting_indoors_ = false;
    bool in_cutscene_ = false;
    LayerJobs layer_jobs_;  // the Single layout's layer renders (layer_jobs.hpp)  // frames between emulated frames (display_rate)
    double perf_host_s_ = 0, perf_max_s_ = 0;
    u64 perf_steps_mark_ = 0, perf_calls_mark_ = 0;
    std::unique_ptr<InterpCensus> interp_census_;
    std::string interp_census_path_;

    // Track 2 opt-in native subsystems (destroyed before `nds`).
    std::string sched_mode_ = "melonds";
    std::string spi_mode_ = "melonds";
    std::unique_ptr<SchedShadow> sched_shadow_;
    std::unique_ptr<SchedOwner> sched_owner_;
    std::unique_ptr<SpiShadow> spi_shadow_;
    std::unique_ptr<SpiNative> spi_native_;
};

inline GuestCore& core(NtrCpu* c) { return *static_cast<GuestCore*>(c->runtime); }
inline RuntimeImpl& rt(NtrCpu* c) { return static_cast<RuntimeImpl&>(core(c)); }

}  // namespace ntr
