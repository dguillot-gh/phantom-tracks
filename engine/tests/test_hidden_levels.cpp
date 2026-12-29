// Hidden levels (hidden_levels.hpp):
//  - state machine step ordering going in and coming out: enter, leave (menu), Game Over, quit, crash + next start,
//    and state write failure (must stay Idle without enabling sandbox or warping);
//  - while inside: cartridge save goes to sandbox, autosave / resume state / slot saves are all blocked, and the real
//    save file's bytes are identical before and after;
//  - level catalog & availability gating: PH vs ST, on foot vs on train, title screen, dev sandbox, and a release that
//    lacks the scene.
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "autosave.hpp"
#include "hidden_levels.hpp"
#include "save_sink.hpp"

namespace fs = std::filesystem;
using namespace ntr;
using namespace ntr::hidden_levels;

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

namespace {

bool write_bytes(const fs::path& p, const std::vector<uint8_t>& data) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
    return f.good();
}

std::vector<uint8_t> read_bytes(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return {};
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), {});
}

struct Harness {
    fs::path dir;
    fs::path real_save;
    fs::path sandbox_save;
    SaveSink sink;
    std::vector<std::string> log;
    bool fail_write = false;
    bool quit_ready = false;
    std::vector<uint8_t> last_loaded_state;
    int last_warp_scene = -1;
    std::string last_msg;

    explicit Harness(const char* tag)
        : dir(fs::temp_directory_path() / (std::string("ntr_test_hidden_") + tag)),
          real_save(dir / "player.sav"),
          sandbox_save(dir / "dev" / "sandbox.sav"),
          sink(real_save, sandbox_save, false, write_bytes) {
        std::error_code ec;
        fs::remove_all(dir, ec);
        fs::create_directories(dir / "states", ec);
    }

    ~Harness() {
        std::error_code ec;
        fs::remove_all(dir, ec);
    }

    Session make_session() {
        Session::Callbacks cb;
        cb.flush_real_save = [this] { log.push_back(sink.sandboxed() ? "flush_real_SANDBOXED" : "flush_real"); };
        cb.request_save_state = [this] { log.push_back("request_save_state"); };
        cb.request_load_state = [this](const std::vector<uint8_t>& bytes) {
            last_loaded_state = bytes;
            log.push_back(sink.sandboxed() ? "request_load_state_sandboxed" : "request_load_state_UNSAFE");
        };
        cb.discard_dirty_save = [this] { log.push_back(sink.sandboxed() ? "discard_dirty_sandboxed" : "discard_dirty_UNSAFE"); };
        cb.write_file = [this](const fs::path& p, const std::vector<uint8_t>& d) {
            log.push_back("write_return_file");
            if (fail_write) return false;
            return write_bytes(p, d);
        };
        cb.read_file = [this](const fs::path& p) {
            log.push_back("read_return_file");
            return read_bytes(p);
        };
        cb.remove_file = [this](const fs::path& p) {
            std::error_code ec;
            fs::remove(p, ec);
        };
        cb.arm_warp = [this](int scene, int, int) {
            last_warp_scene = scene;
            log.push_back(sink.sandboxed() ? "arm_warp_sandboxed" : "arm_warp_UNSAFE");
        };
        cb.go_warp = [this](int scene, int, int) {
            last_warp_scene = scene;
            log.push_back(sink.sandboxed() ? "go_warp_sandboxed" : "go_warp_UNSAFE");
        };
        cb.disarm_warp = [this] { log.push_back("disarm_warp"); };
        cb.on_sandbox_changed = [this](bool on) { log.push_back(on ? "sandbox_on" : "sandbox_off"); };
        cb.on_message = [this](const std::string& m) { last_msg = m; };
        cb.on_quit_ready = [this] {
            quit_ready = true;
            log.push_back("quit_ready");
        };
        return Session(dir / "states", &sink, std::move(cb));
    }
};

void test_enter_and_leave_order_st() {
    Harness h("st_enter_leave");
    const std::vector<uint8_t> real_bytes = {0x5A, 0x45, 0x4C, 0x44, 0x41, 0x01};
    CHECK(write_bytes(h.real_save, real_bytes));

    Session s = h.make_session();
    CHECK(s.phase() == Phase::Idle);
    CHECK(!s.active() && !s.is_protected());

    // Step 1: begin_enter requests save state BEFORE turning on sandbox or warping.
    CHECK(s.begin_enter(LevelId::StE3Dungeon));
    CHECK(s.phase() == Phase::SavingReturn);
    CHECK(!h.sink.sandboxed());
    CHECK(h.log == std::vector<std::string>({"request_save_state"}));

    // Step 2: return state captured -> write file -> flush real -> sandbox ON -> go_warp.
    const std::vector<uint8_t> saved_state = {1, 2, 3, 4, 5, 6, 7, 8};
    CHECK(s.on_return_state_saved(saved_state));
    CHECK(s.phase() == Phase::Inside);
    CHECK(h.sink.sandboxed());
    CHECK(h.last_warp_scene == 82);
    CHECK(fs::exists(s.return_state_path()));
    CHECK(s.blocks_slot_save() && s.blocks_autosave() && s.blocks_resume_save() && s.blocks_achievements_and_clock());

    const std::vector<std::string> expected_enter = {
        "request_save_state", "write_return_file", "flush_real", "sandbox_on", "go_warp_sandboxed",
    };
    CHECK(h.log == expected_enter);

    // While inside: cartridge save goes to sandbox, autosave/resume/slots are blocked, real file untouched.
    const std::vector<uint8_t> bogus_save = {0xDE, 0xAD, 0xBE, 0xEF};
    CHECK(h.sink.write(bogus_save, false));
    CHECK(read_bytes(h.real_save) == real_bytes);
    CHECK(read_bytes(h.sandbox_save) == bogus_save);
    CHECK(h.sink.real_unchanged());

    // Autosave timer must not fire when playing is gated by !s.blocks_autosave().
    AutoSave autosave;
    bool autosave_fired = false;
    for (int i = 0; i < 60 * 600; i++) {
        if (autosave.frame(1.0 / 60.0, true, !s.blocks_autosave(), true, 300.0)) autosave_fired = true;
    }
    CHECK(!autosave_fired);

    // Step 4: Leave -> disarm -> load return state WHILE sandbox is still ON -> discard dirty -> sandbox OFF.
    h.log.clear();
    CHECK(s.begin_leave(LeaveReason::Menu));
    CHECK(s.phase() == Phase::Restoring);
    CHECK(h.sink.sandboxed());
    CHECK(h.last_loaded_state == saved_state);

    std::string detail;
    CHECK(s.on_return_state_loaded(true, &detail));
    CHECK(s.phase() == Phase::Idle);
    CHECK(!h.sink.sandboxed());
    CHECK(!fs::exists(s.return_state_path()));
    CHECK(read_bytes(h.real_save) == real_bytes);

    const std::vector<std::string> expected_leave = {
        "disarm_warp", "request_load_state_sandboxed", "discard_dirty_sandboxed", "sandbox_off",
    };
    CHECK(h.log == expected_leave);
}

void test_ph_door_arm_and_game_over() {
    Harness h("ph_gameover");
    const std::vector<uint8_t> real_bytes = {0x11, 0x22, 0x33, 0x44};
    CHECK(write_bytes(h.real_save, real_bytes));

    Session s = h.make_session();
    CHECK(s.begin_enter(LevelId::PhTestDngn));
    CHECK(s.on_return_state_saved({9, 8, 7}));
    CHECK(s.phase() == Phase::Armed);
    CHECK(h.last_warp_scene == 58);
    CHECK(h.last_msg == go_through_door_message());
    CHECK(h.sink.sandboxed());

    // Link crosses a door and enters course 58.
    s.on_scene_changed(58);
    CHECK(s.phase() == Phase::Inside);

    // Game Over triggers automatic restore and sandbox exit.
    h.log.clear();
    CHECK(s.begin_leave(LeaveReason::GameOver));
    CHECK(s.phase() == Phase::Restoring);
    CHECK(h.sink.sandboxed());
    CHECK(s.on_return_state_loaded(true));
    CHECK(s.phase() == Phase::Idle);
    CHECK(!h.sink.sandboxed());
    CHECK(read_bytes(h.real_save) == real_bytes);
}

void test_quit_inside_level() {
    Harness h("quit");
    const std::vector<uint8_t> real_bytes = {0xAA, 0xBB, 0xCC};
    CHECK(write_bytes(h.real_save, real_bytes));

    Session s = h.make_session();
    CHECK(s.begin_enter(LevelId::StE3Boss));
    CHECK(s.on_return_state_saved({10, 20, 30}));
    CHECK(s.phase() == Phase::Inside);

    h.log.clear();
    CHECK(s.begin_leave(LeaveReason::Quit));
    CHECK(!h.quit_ready);
    CHECK(h.sink.sandboxed());
    CHECK(s.on_return_state_loaded(true));
    CHECK(h.quit_ready);
    CHECK(s.phase() == Phase::Idle);
    CHECK(!h.sink.sandboxed());
    CHECK(read_bytes(h.real_save) == real_bytes);
}

void test_crash_and_next_start_recovery() {
    Harness h("crash");
    const std::vector<uint8_t> real_bytes = {0x77, 0x88, 0x99};
    CHECK(write_bytes(h.real_save, real_bytes));

    // Session 1 enters and writes hidden_return.state, then crashes (destroyed without leaving).
    const std::vector<uint8_t> saved_state = {42, 43, 44, 45};
    {
        Session s1 = h.make_session();
        CHECK(s1.begin_enter(LevelId::StE3Train));
        CHECK(s1.on_return_state_saved(saved_state));
        CHECK(h.sink.write({0xFF, 0xEE}, false));  // wrote to sandbox before crash
        CHECK(fs::exists(s1.return_state_path()));
    }
    // Simulate fresh process restart: new SaveSink (starts on Real), new Session sees hidden_return.state.
    SaveSink fresh_sink(h.real_save, h.sandbox_save, false, write_bytes);
    Harness h2("crash_cb");
    h2.log.clear();
    Session::Callbacks cb;
    cb.request_load_state = [&](const std::vector<uint8_t>& b) {
        h2.last_loaded_state = b;
        h2.log.push_back(fresh_sink.sandboxed() ? "load_sandboxed" : "load_UNSAFE");
    };
    cb.discard_dirty_save = [&] { h2.log.push_back("discard_dirty"); };
    cb.read_file = read_bytes;
    cb.remove_file = [](const fs::path& p) {
        std::error_code ec;
        fs::remove(p, ec);
    };
    cb.on_sandbox_changed = [&](bool on) { h2.log.push_back(on ? "sandbox_on" : "sandbox_off"); };

    Session s2(h.dir / "states", &fresh_sink, std::move(cb));
    CHECK(s2.has_crash_recovery());
    CHECK(s2.begin_crash_recovery());
    CHECK(fresh_sink.sandboxed());
    CHECK(s2.phase() == Phase::Restoring);
    CHECK(h2.last_loaded_state == saved_state);
    CHECK(s2.on_return_state_loaded(true));
    CHECK(!fresh_sink.sandboxed());
    CHECK(s2.phase() == Phase::Idle);
    CHECK(!s2.has_crash_recovery());
    CHECK(read_bytes(h.real_save) == real_bytes);
    CHECK(h2.log == std::vector<std::string>({"sandbox_on", "load_sandboxed", "discard_dirty", "sandbox_off"}));
}

void test_state_write_failure_aborts_enter() {
    Harness h("write_fail");
    const std::vector<uint8_t> real_bytes = {0x01, 0x02, 0x03};
    CHECK(write_bytes(h.real_save, real_bytes));

    // Case A: disk write fails.
    h.fail_write = true;
    Session s = h.make_session();
    CHECK(s.begin_enter(LevelId::StE3Tunnel));
    CHECK(!s.on_return_state_saved({1, 2, 3, 4}));
    CHECK(s.phase() == Phase::Idle);
    CHECK(!h.sink.sandboxed());
    CHECK(h.last_warp_scene == -1);
    CHECK(!fs::exists(s.return_state_path()));

    // Case B: runtime returns empty state.
    h.fail_write = false;
    CHECK(s.begin_enter(LevelId::PhTestDngn));
    CHECK(!s.on_return_state_saved({}));
    CHECK(s.phase() == Phase::Idle);
    CHECK(!h.sink.sandboxed());
    CHECK(h.last_warp_scene == -1);
    CHECK(read_bytes(h.real_save) == real_bytes);
}

void test_availability_and_greying() {
    // Catalog membership: ST has 4 levels, PH has 1 level; no multiplayer battle arenas.
    const auto st_levels = levels_for_game(false);
    const auto ph_levels = levels_for_game(true);
    CHECK(st_levels.size() == 4);
    CHECK(ph_levels.size() == 1);
    CHECK(ph_levels[0] == LevelId::PhTestDngn);
    for (int i = 0; i < kLevelCount; i++) {
        const auto& sp = level_spec(LevelId(i));
        CHECK(std::string(sp.scene_name).rfind("battle", 0) != 0);
    }

    auto all_exist = [](const char*) { return true; };
    const uint8_t st_usa_mask = available_mask(false, true, all_exist);
    const uint8_t ph_usa_mask = available_mask(true, true, all_exist);
    const uint8_t eur_mask = available_mask(false, false, all_exist);
    CHECK(eur_mask == 0);

    // ST on foot: dungeon & boss enabled; train ride & tunnel greyed out.
    AvailabilityContext st_foot{false, true, false, false, st_usa_mask};
    CHECK(unavailable_reason(LevelId::StE3Dungeon, st_foot).empty());
    CHECK(unavailable_reason(LevelId::StE3Boss, st_foot).empty());
    CHECK(!unavailable_reason(LevelId::StE3Train, st_foot).empty());
    CHECK(!unavailable_reason(LevelId::StE3Tunnel, st_foot).empty());

    // ST on the train: train ride & tunnel enabled; dungeon & boss greyed out.
    AvailabilityContext st_train{false, true, true, false, st_usa_mask};
    CHECK(!unavailable_reason(LevelId::StE3Dungeon, st_train).empty());
    CHECK(!unavailable_reason(LevelId::StE3Boss, st_train).empty());
    CHECK(unavailable_reason(LevelId::StE3Train, st_train).empty());
    CHECK(unavailable_reason(LevelId::StE3Tunnel, st_train).empty());

    // ST on untried / Europe release: all greyed out.
    AvailabilityContext st_eur{false, true, false, false, eur_mask};
    for (LevelId id : st_levels) CHECK(!unavailable_reason(id, st_eur).empty());

    // ST with a scene table missing e3_boss: only e3_boss greyed out on foot.
    const uint8_t partial_mask = available_mask(false, true, [](const char* name) {
        return std::string(name) != "e3_boss";
    });
    AvailabilityContext st_partial{false, true, false, false, partial_mask};
    CHECK(unavailable_reason(LevelId::StE3Dungeon, st_partial).empty());
    CHECK(!unavailable_reason(LevelId::StE3Boss, st_partial).empty());

    // PH in-game vs title screen vs Europe release.
    AvailabilityContext ph_ok{true, true, false, false, ph_usa_mask};
    CHECK(unavailable_reason(LevelId::PhTestDngn, ph_ok).empty());
    AvailabilityContext ph_title{true, false, false, false, ph_usa_mask};
    CHECK(!unavailable_reason(LevelId::PhTestDngn, ph_title).empty());
    AvailabilityContext ph_eur{true, true, false, false, available_mask(true, false, all_exist)};
    CHECK(!unavailable_reason(LevelId::PhTestDngn, ph_eur).empty());

    // Dev sandbox active: greyed out so we never collide with dev sandbox's SaveSink.
    AvailabilityContext ph_dev{true, true, false, true, ph_usa_mask};
    CHECK(!unavailable_reason(LevelId::PhTestDngn, ph_dev).empty());
}

}  // namespace

int main() {
    test_enter_and_leave_order_st();
    test_ph_door_arm_and_game_over();
    test_quit_inside_level();
    test_crash_and_next_start_recovery();
    test_state_write_failure_aborts_enter();
    test_availability_and_greying();
    if (failures) {
        std::fprintf(stderr, "test_hidden_levels: %d failure(s)\n", failures);
        return 1;
    }
    std::fprintf(stderr, "test_hidden_levels: all checks passed\n");
    return 0;
}
