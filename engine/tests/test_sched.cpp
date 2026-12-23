// Unit tests for ntr::Sched: every behavioral requirement (a)-(h) of the melonDS scheduler
// contract, sleep (i), reset preservation of registered bodies, and custom max_iteration_cycles.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "sched.hpp"

namespace {

int g_fails = 0;

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                   \
            g_fails++;                                                                             \
        }                                                                                          \
    } while (0)

#define CHECK_EQ(a, b)                                                                             \
    do {                                                                                           \
        const auto _a = (a);                                                                       \
        const auto _b = (b);                                                                       \
        if (!(_a == _b)) {                                                                         \
            std::fprintf(stderr, "FAIL %s:%d: %s (%llu) != %s (%llu)\n", __FILE__, __LINE__, #a,   \
                         (unsigned long long)_a, #b, (unsigned long long)_b);                      \
            g_fails++;                                                                             \
        }                                                                                          \
    } while (0)

struct Record {
    int id;
    uint32_t param;
};

struct Harness {
    std::vector<Record> log;
    ntr::Sched* s = nullptr;
    uint64_t next_rearm_at = 0;
    int rearm_delay = 0;
    bool rearm_periodic = false;
    uint32_t cancel_target = UINT32_MAX;
    bool reregister_self = false;
};

void body_record0(void* that, uint32_t param) {
    static_cast<Harness*>(that)->log.push_back({0, param});
}
void body_record1(void* that, uint32_t param) {
    static_cast<Harness*>(that)->log.push_back({1, param});
}
void body_rearm(void* that, uint32_t param) {
    auto* h = static_cast<Harness*>(that);
    h->log.push_back({2, param});
    h->s->schedule(param, h->rearm_periodic, h->rearm_delay, 0, param + 100, 1, 0, 0);
}
void body_arm_extra(void* that, uint32_t param) {
    auto* h = static_cast<Harness*>(that);
    h->log.push_back({3, param});
    if (h->cancel_target < ntr::Sched::kMaxEvents) h->s->cancel(h->cancel_target);
    // Arm a higher slot due immediately (<= timestamp): must NOT fire in this pass (snapshot taken at begin_pass).
    h->s->schedule(6, false, 50, 0, 666, 1, 0, 0);
}

void test_clock_basis_a() {
    ntr::Sched s;
    const auto a9 = s.schedule(1, false, 100, 0, 1, /*cur_cpu=*/0, /*arm9ts=*/500, /*arm7ts=*/400);
    CHECK(a9.armed);
    CHECK_EQ(a9.deadline, 600ull);
    CHECK_EQ(a9.pull_cpu, 0u);

    const auto a7 = s.schedule(2, false, 100, 0, 2, /*cur_cpu=*/1, /*arm9ts=*/500, /*arm7ts=*/400);
    CHECK(a7.armed);
    CHECK_EQ(a7.deadline, 500ull);
    CHECK_EQ(a7.pull_cpu, 1u);

    // Negative s32 delay wraps via u64(s64(delay)).
    const auto neg = s.schedule(3, false, -10, 0, 3, /*cur_cpu=*/1, /*arm9ts=*/0, /*arm7ts=*/100);
    CHECK(neg.armed);
    CHECK_EQ(neg.deadline, 90ull);
}

void test_periodic_phase_bc() {
    ntr::Sched s;
    // First periodic arm starts from 0 (deadlines zero-initialized).
    const auto p0 = s.schedule(1, true, 512, 0, 0, 0, 1000, 1000);
    CHECK(p0.armed);
    CHECK_EQ(p0.deadline, 512ull);

    s.cancel(1);
    CHECK_EQ(s.mask(), 0u);
    CHECK_EQ(s.deadline(1), 512ull);  // (c) deadline preserved across cancel

    // Re-arm periodic continues on phase (512 + 512 = 1024), even if clocks moved.
    const auto p1 = s.schedule(1, true, 512, 0, 0, 0, 9999, 9999);
    CHECK(p1.armed);
    CHECK_EQ(p1.deadline, 1024ull);
}

void test_drop_while_armed_d() {
    ntr::Sched s;
    const auto first = s.schedule(4, false, 200, 1, 0xAA, 1, 100, 100);
    CHECK(first.armed);
    CHECK_EQ(first.deadline, 300ull);

    const auto second = s.schedule(4, false, 50, 2, 0xBB, 1, 100, 100);
    CHECK(!second.armed);
    CHECK_EQ(s.deadline(4), 300ull);
    CHECK_EQ(s.funcid(4), 1u);
    CHECK_EQ(s.param(4), 0xAAu);
}

void test_dispatch_order_and_snapshot_ef() {
    ntr::Sched s;
    Harness h;
    h.s = &s;
    h.rearm_periodic = false;
    h.rearm_delay = 0;  // re-arms slot 0 at arm7ts=0 -> deadline 0 (<= timestamp 1000), MUST NOT run in same pass!

    const ntr::Sched::EventFn f0[] = {&body_rearm, &body_record0};
    const ntr::Sched::EventFn f1[] = {&body_arm_extra, &body_record1};
    s.register_funcs(0, &h, f0, 2);
    s.register_funcs(2, &h, f1, 2);
    s.register_funcs(5, &h, f0, 2);
    s.register_funcs(6, &h, f0, 2);

    // Arm slot 0 (body_rearm), slot 2 (body_arm_extra -> cancels slot 5 & arms slot 6 due now), slot 5 (due now).
    // Per melonDS RunSystem contract (e):
    // - slot 0 re-arms itself into <= timestamp, ignored because its bit already passed in snapshot.
    // - slot 2 arms slot 6 (higher id, due now), ignored because snapshot was taken at begin_pass.
    // - slot 5 was in snapshot and CancelEvent clears SchedListMask only, NOT snapshot, so slot 5 still runs!
    s.schedule(0, false, 100, 0, 0, 1, 0, 0);
    s.schedule(2, false, 100, 0, 2, 1, 0, 0);
    s.schedule(5, false, 100, 1, 55, 1, 0, 0);
    h.cancel_target = 5;

    auto pass = s.begin_pass(200);
    ntr::Sched::Dispatch d;
    int ran = 0;
    while (pass.next(d)) {
        ran++;
        CHECK(s.invoke(d));
    }
    CHECK_EQ(ran, 3);
    CHECK_EQ(h.log.size(), size_t(3));
    CHECK_EQ(h.log[0].id, 2);
    CHECK_EQ(h.log[1].id, 3);
    CHECK_EQ(h.log[2].id, 0);
    CHECK_EQ(h.log[2].param, 55u);
    CHECK((s.mask() & (1u << 0)) != 0);
    CHECK((s.mask() & (1u << 6)) != 0);
    CHECK((s.mask() & (1u << 5)) == 0);
}

void test_next_target_margin_g() {
    ntr::Sched s;
    // SysTimestamp = 1000, cap = 64 -> max = 1064, margin = 8 -> threshold < 1072.
    s.schedule(1, false, 1071, 0, 0, 1, 0, 0);
    CHECK_EQ(s.next_target(1000), 1071ull);

    s.cancel(1);
    s.schedule(1, false, 1072, 0, 0, 1, 0, 0);
    CHECK_EQ(s.next_target(1000), 1064ull);

    // Custom FfccMaxIterationCycles = 256 -> max = 1256, threshold < 1264.
    CHECK_EQ(s.next_target(1000, 256), 1072ull);
    s.cancel(1);
    s.schedule(1, false, 1264, 0, 0, 1, 0, 0);
    CHECK_EQ(s.next_target(1000, 256), 1256ull);
}

void test_save_load_and_reset_h() {
    ntr::Sched s;
    Harness h;
    const ntr::Sched::EventFn f[] = {&body_record0};
    s.register_funcs(3, &h, f, 1);
    s.schedule(3, false, 500, 0, 42, 1, 100, 100);

    uint64_t deadlines[ntr::Sched::kMaxEvents] {};
    uint32_t funcids[ntr::Sched::kMaxEvents] {};
    uint32_t params[ntr::Sched::kMaxEvents] {};
    uint32_t mask = 0;
    s.save(deadlines, funcids, params, mask);
    CHECK((mask & (1u << 3)) != 0);
    CHECK_EQ(deadlines[3], 600ull);

    s.reset();  // (h) clears mask and deadlines, preserves registered bodies
    CHECK_EQ(s.mask(), 0u);
    CHECK_EQ(s.deadline(3), 0ull);
    CHECK(s.has_body(3, 0));

    s.load(deadlines, funcids, params, mask);
    auto pass = s.begin_pass(600);
    ntr::Sched::Dispatch d;
    CHECK(pass.next(d));
    CHECK_EQ(d.id, 3u);
    CHECK_EQ(d.param, 42u);
    CHECK(s.invoke(d));
    CHECK_EQ(h.log.size(), size_t(1));
    CHECK_EQ(h.log[0].param, 42u);
    CHECK(!pass.next(d));
}

// The RTC's body: it schedules its next tick, on phase, from inside the pass.
struct Clock {
    ntr::Sched* s;
    int ticks = 0;
};
void body_tick(void* that, uint32_t) {
    auto* c = static_cast<Clock*>(that);
    c->ticks++;
    CHECK(c->s->schedule(ntr::Sched::kEventRtc, true, 1000, 0, 0, 0, 0, 0).armed);
}

int run_asleep(ntr::Sched& s, uint64_t from, uint64_t to) {
    int ran = 0;
    ntr::Sched::Dispatch d;
    auto pass = s.begin_sleep_pass(from, to);
    while (pass.next(d)) {
        ran++;
        CHECK_EQ(d.id, ntr::Sched::kEventRtc);
        CHECK(s.invoke(d));
    }
    return ran;
}

void test_sleep_i() {
    constexpr uint32_t kSpu = ntr::Sched::kEventSpu, kRtc = ntr::Sched::kEventRtc;
    ntr::Sched s;
    CHECK_EQ(s.next_target_sleep(), uint64_t(UINT64_MAX));

    Clock c{&s};
    Harness h;  // the other events' bodies: none may run
    const ntr::Sched::EventFn tick[] = {&body_tick};
    const ntr::Sched::EventFn other[] = {&body_record0};
    s.register_funcs(kRtc, &c, tick, 1);
    for (uint32_t id : {0u, kSpu, 6u}) s.register_funcs(id, &h, other, 1);

    s.schedule(0, false, 300, 0, 0, 1, 0, 0);
    CHECK_EQ(s.next_target_sleep(), uint64_t(UINT64_MAX));  // the LCD does not wake the scheduler
    s.schedule(kRtc, false, 1000, 0, 0, 1, 0, 0);
    CHECK_EQ(s.next_target_sleep(), 1000ull);
    s.schedule(kSpu, false, 700, 0, 0, 1, 0, 0);
    s.schedule(6, false, 5000, 0, 0, 1, 0, 0);
    CHECK_EQ(s.next_target_sleep(), 700ull);  // not clamped to the iteration cap

    // 200 -> 700: the LCD (300) and the SPU (700) are due. They move on by the 500 slept, still armed.
    const uint32_t mask = s.mask();
    CHECK_EQ(run_asleep(s, 200, 700), 0);
    CHECK_EQ(s.deadline(0), 800ull);
    CHECK_EQ(s.deadline(kSpu), 1200ull);
    CHECK_EQ(s.deadline(6), 5000ull);  // not due: left alone
    CHECK_EQ(s.mask(), mask);

    // The RTC ticks and re-arms itself, and is not run twice in the pass.
    CHECK_EQ(s.next_target_sleep(), 1000ull);
    CHECK_EQ(run_asleep(s, 700, 1000), 1);
    CHECK_EQ(s.deadline(kRtc), 2000ull);
    CHECK_EQ(s.mask(), mask);

    // It keeps ticking through a long sleep, and after waking.
    uint64_t now = 1000;
    while (now < 100000) {
        const uint64_t target = s.next_target_sleep();
        CHECK(target > now);
        if (target <= now) return;
        run_asleep(s, now, target);
        now = target;
    }
    CHECK_EQ(c.ticks, 100);
    CHECK_EQ(s.mask(), mask);
    CHECK(h.log.empty());

    auto pass = s.begin_pass(101000);
    ntr::Sched::Dispatch d;
    while (pass.next(d)) CHECK(s.invoke(d));
    CHECK_EQ(c.ticks, 101);
    CHECK(!h.log.empty());  // awake, the events that waited run again
}

// A state saved without the RTC's event (its clock stopped): loading arms the next tick, and only then.
void test_restart_rtc() {
    constexpr uint32_t kRtc = ntr::Sched::kEventRtc;
    uint64_t deadlines[ntr::Sched::kMaxEvents]{};
    uint32_t funcids[ntr::Sched::kMaxEvents]{}, params[ntr::Sched::kMaxEvents]{};
    uint32_t mask = 1u;  // the LCD alone
    deadlines[0] = 5300, deadlines[kRtc] = 40, funcids[kRtc] = 2, params[kRtc] = 7;  // (what an old tick left)
    CHECK(ntr::Sched::restart_rtc(5000, deadlines[kRtc], funcids[kRtc], params[kRtc], mask));
    CHECK_EQ(deadlines[kRtc], 6022ull);
    CHECK_EQ(funcids[kRtc], 0u);
    CHECK_EQ(params[kRtc], 0u);
    CHECK_EQ(mask, 1u | (1u << kRtc));

    deadlines[kRtc] = 5100, params[kRtc] = 32;  // there: left alone
    CHECK(!ntr::Sched::restart_rtc(5000, deadlines[kRtc], funcids[kRtc], params[kRtc], mask));
    CHECK_EQ(deadlines[kRtc], 5100ull);
    CHECK_EQ(params[kRtc], 32u);

    ntr::Sched s;
    Clock c{&s};
    const ntr::Sched::EventFn tick[] = {&body_tick};
    s.register_funcs(kRtc, &c, tick, 1);
    params[kRtc] = 0;
    s.load(deadlines, funcids, params, 1u << kRtc);
    CHECK_EQ(run_asleep(s, 5000, 5100), 1);
    CHECK(s.is_armed(kRtc));  // and it goes on by itself
}

}  // namespace

int main() {
    test_clock_basis_a();
    test_periodic_phase_bc();
    test_drop_while_armed_d();
    test_dispatch_order_and_snapshot_ef();
    test_next_target_margin_g();
    test_save_load_and_reset_h();
    test_sleep_i();
    test_restart_rtc();
    if (g_fails) {
        std::fprintf(stderr, "test_sched: %d FAILURES\n", g_fails);
        return 1;
    }
    std::fprintf(stderr, "test_sched: all tests passed\n");
    return 0;
}
