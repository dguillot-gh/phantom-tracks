// Spirit Tracks's free camera (frontend/src/st_freecam.*): its hooks on fake memory. What the game relies on: with the
// setting off nothing is written; on, only the camera Link's movement goes by is turned, its own position comes back
// before its next update (a blend would add the turn to itself), and its angle has the turn in it.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <unordered_map>

#include "ntr/recomp.h"
#include "st_freecam.hpp"
#include "st_low_camera.hpp"

extern "C" void st_freecam_restore(NtrCpu* c);
extern "C" int st_freecam_place(NtrCpu* c);
extern "C" void st_freecam_angle(NtrCpu* c, const uint32_t* args);

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

static std::unordered_map<uint32_t, uint32_t> memory;  // (words)
static int writes = 0;
extern "C" {
uint32_t ntr_read32_slow(NtrCpu*, uint32_t a) { return memory[a]; }
uint32_t ntr_read16_slow(NtrCpu*, uint32_t a) { return memory[a & ~3u] >> (8 * (a & 2)) & 0xFFFF; }
uint32_t ntr_read8_slow(NtrCpu*, uint32_t a) { return memory[a & ~3u] >> (8 * (a & 3)) & 0xFF; }
void ntr_write32_slow(NtrCpu*, uint32_t a, uint32_t v) { memory[a] = v, writes++; }
void ntr_write16_slow(NtrCpu*, uint32_t, uint32_t) { writes += 1000; }
void ntr_write8_slow(NtrCpu*, uint32_t, uint32_t) { writes += 1000; }
}

namespace fc = st::freecam;
constexpr uint32_t kCam = 0x02302000, kOther = 0x02303000;

static void put(uint32_t cam, double x, double y, double z) {
    const double v[3] = {x, y, z};
    for (int i = 0; i < 3; i++) memory[cam + fc::kPos + 4u * uint32_t(i)] = uint32_t(int32_t(std::lround(v[i] * 4096)));
}
static double at(uint32_t cam, int i) { return int32_t(memory[cam + fc::kPos + 4u * uint32_t(i)]) / 4096.0; }
static bool is(uint32_t cam, double x, double y, double z) {
    return std::fabs(at(cam, 0) - x) < 0.01 && std::fabs(at(cam, 1) - y) < 0.01 && std::fabs(at(cam, 2) - z) < 0.01;
}
static void restore(NtrCpu& c, uint32_t cam) { c.r[0] = cam, st_freecam_restore(&c); }
static void place(NtrCpu& c, uint32_t cam) {
    c.r[10] = cam;
    CHECK(st_freecam_place(&c) == 0);  // (the instruction it sits on still runs)
}
static uint32_t angle(NtrCpu& c, uint32_t cam, uint32_t game) {
    const uint32_t args[4] = {cam, 0, 0, 0};
    c.r[0] = game;
    st_freecam_angle(&c, args);
    return c.r[0];
}

int main() {
    static uint8_t* pages[1u << (32 - NTR_PAGE_SHIFT)] = {};  // (every page missing: each access comes here)
    static NtrCpu c{};
    c.read_pages = c.write_pages = pages;
    put(kCam, 0, 10, 10), put(kOther, 0, 10, 10);
    fc::note_play_camera(kCam);
    memory[kCam + fc::kMode] = kCam + fc::kPlayMode;

    // Off: nothing written, the angle as it was.
    fc::state().set_view(1.5707963f, 0);
    restore(c, kCam), place(c, kCam);
    CHECK(writes == 0 && angle(c, kCam, 0x1234) == 0x1234);

    // On, a quarter turn, eased all the way in.
    fc::set_enabled(true);
    for (int i = 0; i < 80; i++) fc::state().frame(true, true, false, 0, 0, 0);
    restore(c, kCam), place(c, kCam);
    CHECK(is(kCam, 10, 10, 0));
    CHECK(std::abs(int(angle(c, kCam, 0)) - 0x4000) <= 1);
    CHECK(int32_t(angle(c, kCam, 0x7000)) < 0);  // (16 bits signed, as the game's own)
    // Another camera (a cutscene's, the other screen's) is the game's.
    place(c, kOther);
    CHECK(is(kOther, 0, 10, 10) && angle(c, kOther, 0x1234) == 0x1234);

    // The next update starts from the game's own place, and a blend goes on from there.
    restore(c, kCam);
    CHECK(is(kCam, 0, 10, 10) && angle(c, kCam, 0x1234) == 0x1234);
    put(kCam, 0, 10, 9);
    place(c, kCam);
    CHECK(is(kCam, 9, 10, 0));
    for (int i = 0; i < 200; i++) restore(c, kCam), place(c, kCam);  // (no turn adds up, nor rounding)
    restore(c, kCam);
    CHECK(is(kCam, 0, 10, 9));

    // Moved by someone else since (a loaded state): that place is kept.
    place(c, kCam);
    put(kCam, 3, 12, 12);
    restore(c, kCam);
    CHECK(is(kCam, 3, 12, 12));

    // A scene's own view after a cut: the game's from its first frame; and all of the turn again when it cuts back.
    put(kCam, 0, 10, 10);
    place(c, kCam);
    CHECK(fc::following() && is(kCam, 10, 10, 0));
    restore(c, kCam);
    memory[kCam + fc::kMode] = kCam + fc::kPlayMode + 0x38, put(kCam, 40, 10, 30);
    place(c, kCam);
    CHECK(!fc::following() && is(kCam, 40, 10, 30) && fc::state().weight() == 0);
    restore(c, kCam);
    memory[kCam + fc::kMode] = kCam + fc::kPlayMode, put(kCam, 0, 10, 10);
    place(c, kCam);
    CHECK(fc::following() && is(kCam, 10, 10, 0));
    // A conversation's, with no cut: eased, not dropped.
    restore(c, kCam);
    memory[kCam + fc::kMode] = kCam + fc::kPlayMode + 0x38, put(kCam, 0, 10, 9.5);
    place(c, kCam);
    CHECK(!fc::following() && fc::state().weight() > 0.9f);
    restore(c, kCam);
    memory[kCam + fc::kMode] = kCam + fc::kPlayMode, put(kCam, 0, 10, 10);
    place(c, kCam);
    restore(c, kCam);

    // Turned off: the game's place is back, and nothing more is written.
    put(kCam, 0, 10, 10);
    place(c, kCam);
    fc::set_enabled(false);
    fc::state().frame(false, false, false, 0, 0, 0);
    restore(c, kCam);
    CHECK(is(kCam, 0, 10, 10));
    writes = 0;
    for (int i = 0; i < 3; i++) restore(c, kCam), place(c, kCam);
    CHECK(writes == 0);

    // Where it may turn: all the way in the open, 45 degrees in rooms built for the DS's angle.
    const auto open = [](const char* scene, int room) {
        const auto l = fc::limits_for(scene, room);
        CHECK((l.yaw > 3.1f) == (l.h_lo == -1));
        return l.yaw > 3.1f;
    };
    CHECK(open("f_htown", 0) && open("f_flame", 2) && open("f_flame", 3));
    CHECK(!open("f_htown", 10) && !open("f_hyral", 1) && !open("f_htown", -1) && !open("f_passenger", 0));
    CHECK(open("f_htown", 255) && open("f_snow", 255) && open("f_flame", 255));  // (reached by train)
    CHECK(!open("f_kakushi4", 255) && !open("f_passenger", 255) && !open("d_main", 255));
    CHECK(!open("d_main", 0) && !open(nullptr, 0) && !open("", 0));

    // The low camera: Link's place and the map from the game's own records; look-at and lens come back before the next
    // update, and the projection is made anew once more when it ends.
    {
        namespace lc = st::lowcam;
        const auto fx = [](double v) { return uint32_t(int32_t(std::lround(v * 4096))); };
        const auto look = [&](int i) { return int32_t(memory[kCam + fc::kTarget + 4u * uint32_t(i)]) / 4096.0; };
        const auto lens = [&] { return memory[kCam + lc::kHalfLens - 2] >> 16; };
        constexpr uint32_t kM = 0x02310000, kL = 0x027E0478, kP = 0x02312000, kTri = 0x02313000, kCls = 0x02314000, kVtx = 0x02315000;
        memory[lc::kPlayers] = kM, memory[kM + 0x3C] = 0, memory[kM + 0x40] = kL, memory[kL + 0x32C] = kP;
        memory[kP] = fx(1), memory[kP + 4] = 0, memory[kP + 8] = fx(2);
        // one tall triangle behind him (+z), of a class to be seen, and the same one as the map's edge
        const double v[3][3] = {{-50, -50, 5}, {50, -50, 5}, {0, 100, 5}};
        for (uint32_t i = 0; i < 9; i++) memory[kVtx + 4 * i] = fx(v[i / 3][i % 3]);
        memory[kTri] = 0x00010000, memory[kTri + 4] = 0x00000002;
        memory[kCls] = 0x0D80F002;
        memory[lc::kCollision + 0x18] = kTri, memory[lc::kCollision + 0x20] = 1, memory[lc::kCollision + 0x24] = kCls;
        memory[lc::kCollision + 0x2C] = 1, memory[lc::kCollision + 0x30] = kVtx, memory[lc::kCollision + 0x38] = 3;
        const auto set = [&] {
            put(kCam, 0, 20, 21);
            for (uint32_t i = 0; i < 3; i++) memory[kCam + fc::kTarget + 4 * i] = 0;
        };
        set(), memory[kCam + lc::kHalfLens - 2] = 0x04441234, memory[kCam + lc::kWish] = memory[kCam + lc::kDone] = 7;
        memory[kCam + fc::kMode] = kCam + fc::kPlayMode;
        fc::set_enabled(true), fc::note_play_camera(kCam), fc::state().reset(), fc::set_low(true, true);
        for (int i = 0; i < 200; i++) {
            fc::state().frame(true, true, true, 0, 0, 0);
            restore(c, kCam);
            CHECK(is(kCam, 0, 20, 21) && look(0) == 0 && look(1) == 0 && look(2) == 0 && memory[kCam + lc::kHalfLens - 2] == 0x04441234);
            place(c, kCam);
        }
        CHECK(std::fabs(look(0) - 1) < 0.01 && std::fabs(look(1) - 1.1) < 0.01 && std::fabs(look(2) - 2) < 0.01);
        CHECK(lens() > 0x0E00 && lens() < 0x0F80 && (memory[kCam + lc::kHalfLens - 2] & 0xFFFF) == 0x1234);
        CHECK(at(kCam, 2) > 7 && at(kCam, 1) < 6);  // (the edge is no wall)
        memory[kCls] = 0x7007, memory[kTri + 8] = 1;
        memory[lc::kCollision + 0x18] = kTri + 0x100, memory[kTri + 0x100] = 0x00010000, memory[kTri + 0x104] = 0x00000002;  // (another map)
        for (int i = 0; i < 200; i++) fc::state().frame(true, true, true, 0, 0, 0), restore(c, kCam), place(c, kCam);
        CHECK(at(kCam, 2) < 5);  // (before the wall)
        fc::set_low(false, true);
        restore(c, kCam), memory[kCam + lc::kDone] = 7, place(c, kCam);
        CHECK(memory[kCam + lc::kDone] != 7 && lens() == 0x0444 && is(kCam, 0, 20, 21));
        restore(c, kCam), memory[kCam + lc::kDone] = 7, place(c, kCam);
        CHECK(memory[kCam + lc::kDone] == 7);
        fc::set_enabled(false), fc::state().reset(), restore(c, kCam);
    }

    if (failures) return std::fprintf(stderr, "%d failed\n", failures), 1;
    std::puts("st freecam: ok");
    return 0;
}
