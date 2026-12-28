// Release-safe tests for BossRushHost, SaveSinkSandboxSession, staged start/leave lifecycle,
// timeouts, refusal, win, death, stop, consecutive runs, Europe gating, and save isolation.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "boss_manifest.hpp"
#include "boss_rush_host.hpp"

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            std::fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            std::exit(1);                                                                          \
        }                                                                                          \
    } while (0)

namespace fs = std::filesystem;
namespace br = ntr::remaster::boss_rush;
namespace brh = ntr::boss_rush_host;

namespace {

class MockDevAdapter final : public ntr::dev::Adapter {
public:
    MockDevAdapter() {
        warps_ = {
            {42, "boss_wind", "Cyclok"},
            {43, "boss_flame", "Blaaz"},
            {44, "boss_pluck", "Crayk"},
            {45, "boss_water", "Gleeok"},
            {46, "boss_power", "Dongorongo"},
            {47, "boss_wisdom", "Eox"},
            {48, "boss_ghost", "Diabolical Cubus Sisters"},
            {49, "boss_last1", "Bellum"},
            {50, "boss_last2", "Bellum's Ghost Ship"},
            {51, "boss_last3", "Bellumbeck"},
        };
    }
    void frame(const std::function<uint32_t(uint32_t)>&) override {}
    ntr::dev::Where where() const override { return at_; }
    void overlay_lines(std::vector<std::string>&) const override {}
    std::span<const ntr::dev::WarpEntry> warps() const override { return warps_; }
    int find_warp(const std::string& text) const override {
        for (size_t i = 0; i < warps_.size(); ++i) {
            if (text == warps_[i].name) return int(i);
        }
        return -1;
    }
    bool warp(int index, int room, int, ntr::dev::WarpMode, std::string&) override {
        if (index < 0 || index >= int(warps_.size())) return false;
        armed_ = true;
        warp_calls_++;
        last_scene_ = warps_[size_t(index)].scene;
        last_room_ = room;
        return true;
    }
    void cancel_warp() override {
        armed_ = false;
        cancel_calls_++;
    }
    bool warp_armed() const override { return armed_; }

    ntr::dev::Where at_{-1, -1};
    bool armed_ = false;
    int warp_calls_ = 0;
    int cancel_calls_ = 0;
    int last_scene_ = -1;
    int last_room_ = -1;
    std::vector<ntr::dev::WarpEntry> warps_;
};

class FakeGameAdapter final : public br::IGameStateAdapter {
public:
    br::BossGame game() const override { return br::BossGame::PhantomHourglass; }
    br::BossLoadoutState read_loadout() const override { return loadout; }
    void write_loadout(const br::BossLoadoutState& l) override {
        loadout = l;
        write_calls++;
    }
    void set_flag(const std::string& k, bool v) override {
        if (v) loadout.flags.insert(k);
        else loadout.flags.erase(k);
    }
    bool get_flag(const std::string& k) const override { return loadout.flags.count(k) > 0; }
    br::BossFrameTelemetry sample_telemetry(const br::BossManifestEntry&) const override {
        br::BossFrameTelemetry t;
        t.in_boss_arena = in_stage_43;
        t.boss_entity_present = in_stage_43;
        t.is_loading_or_fading = loading;
        t.is_paused = paused;
        t.player_quarter_hearts = health;
        t.boss_hp = defeated ? 0 : 100;
        t.death_flag_set = defeated;
        return t;
    }
    void apply_arena_reset(const br::ArenaResetState&) override {}

    br::BossLoadoutState loadout;
    int write_calls = 0;
    bool in_stage_43 = false;
    bool loading = false;
    bool paused = false;
    int health = 16;
    bool defeated = false;
};

std::vector<uint8_t> read_bytes(const fs::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

bool write_bytes(const fs::path& p, const std::vector<uint8_t>& data) {
    if (p.has_parent_path()) {
        std::error_code ec;
        fs::create_directories(p.parent_path(), ec);
    }
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
    return f.good();
}

fs::path find_repo_root() {
    fs::path p = fs::current_path();
    for (int i = 0; i < 6; ++i) {
        if (fs::exists(p / "data/boss_rush/ph_bosses.json")) return p;
        if (!p.has_parent_path()) break;
        p = p.parent_path();
    }
    return fs::current_path();
}

bool has_log_prefix(const std::vector<std::string>& logs, const std::string& prefix) {
    for (const auto& l : logs) {
        if (l.rfind(prefix, 0) == 0) return true;
    }
    return false;
}

int log_index(const std::vector<std::string>& logs, const std::string& prefix) {
    for (size_t i = 0; i < logs.size(); ++i) {
        if (logs[i].rfind(prefix, 0) == 0) return int(i);
    }
    return -1;
}

struct Harness {
    fs::path tmp;
    fs::path real_save;
    fs::path sandbox_save;
    fs::path copied_save;
    std::vector<uint8_t> original{'S', 'A', 'V', 'E', 1, 2, 3, 4, 5};

    ntr::SaveSink sink;
    MockDevAdapter dev;
    FakeGameAdapter fake_game;

    bool ra_suppressed = false;
    bool can_restart = true;
    int restart = 0;
    int sandbox_req = 0;
    bool in_game = false;
    bool flag_cleared = false;
    int clear_calls = 0;
    int64_t now_ms = 1000;
    std::vector<std::string> logs;
    std::vector<std::string> notes;

    brh::BossRushHost host;

    explicit Harness(const std::string& name, bool region_supported = true)
        : tmp(fs::temp_directory_path() / ("pt_br_" + name)),
          real_save(tmp / "player.sav"),
          sandbox_save(tmp / "dev" / "sandbox.sav"),
          copied_save(tmp / "dev" / "boss_rush_save.sav"),
          sink(real_save, sandbox_save, false, write_bytes),
          host(br::BossGame::PhantomHourglass, sink, dev, tmp,
               [this](bool s) { ra_suppressed = s; },
               [this](bool enter) {
                   if (!can_restart || restart != 0) return false;
                   sandbox_req = enter ? 1 : 2;
                   return true;
               },
               &fake_game) {
        std::error_code ec;
        fs::remove_all(tmp, ec);
        fs::create_directories(tmp, ec);
        CHECK(write_bytes(real_save, original));

        std::string err;
        CHECK(host.load_manifest_from(find_repo_root() / "data/boss_rush/ph_bosses.json", err));

        brh::HostHooks h;
        h.region_supported = region_supported;
        h.region_refusal = "USA ROM only";
        h.prepare_sandbox_save = [this](fs::path& out, std::string& err_out) {
            std::error_code ec2;
            fs::create_directories(copied_save.parent_path(), ec2);
            fs::copy_file(real_save, copied_save, fs::copy_options::overwrite_existing, ec2);
            if (ec2) {
                err_out = ec2.message();
                return false;
            }
            out = copied_save;
            return true;
        };
        h.can_request_restart = [this] { return can_restart && restart == 0; };
        h.restart_state = [this] { return restart; };
        h.sandbox_req_state = [this] { return sandbox_req; };
        h.is_in_game = [this] { return in_game; };
        h.clear_defeated_flag = [this](const std::string&) {
            clear_calls++;
            flag_cleared = true;
            fake_game.defeated = false;
            return true;
        };
        h.notify = [this](const std::string& m, int) { notes.push_back(m); };
        h.log = [this](const std::string& l) {
            CHECK(l.rfind("boss_rush:", 0) == 0);
            logs.push_back(l);
        };
        h.now_ms = [this] { return now_ms; };
        host.set_hooks(std::move(h));
    }

    ~Harness() {
        std::error_code ec;
        fs::remove_all(tmp, ec);
    }

    void complete_enter_sandbox() {
        CHECK(sandbox_req == 1);
        sandbox_req = 0;
        restart = 2;
        sink.enter_sandbox();
        restart = 0;
    }

    void complete_exit_sandbox() {
        CHECK(sandbox_req == 2);
        sandbox_req = 0;
        restart = 2;
        std::string d;
        CHECK(sink.exit_sandbox(&d));
        restart = 0;
    }
};

void test_order_and_win() {
    Harness h("order_win");
    std::string err;
    // Off by default: zero activity.
    CHECK(!h.host.is_active());
    CHECK(!h.host.tick_frame());
    CHECK(h.host.overlay_lines().empty());

    // Start (a): save copied, sandbox_req = 1, RA suppressed, NOTHING written to game yet.
    CHECK(h.host.start_boss("ph_blaaz", err));
    CHECK(h.host.phase() == brh::RunPhase::WaitingSandboxOn);
    CHECK(h.sandbox_req == 1);
    CHECK(h.ra_suppressed);
    CHECK(fs::exists(h.copied_save));
    CHECK(h.fake_game.write_calls == 0);
    CHECK(h.clear_calls == 0);
    CHECK(h.dev.warp_calls_ == 0);

    // Still restarting: nothing written.
    h.restart = 1;
    CHECK(h.host.tick_frame());
    CHECK(h.host.phase() == brh::RunPhase::WaitingSandboxOn);
    CHECK(h.fake_game.write_calls == 0);

    // (b) Sandbox is on and restart == 0 -> (c) waiting for file.
    h.complete_enter_sandbox();
    CHECK(h.host.tick_frame());
    CHECK(h.host.phase() == brh::RunPhase::WaitingForFile);
    CHECK(h.host.overlay_lines().size() == 1);
    CHECK(h.host.overlay_lines()[0] == "Boss Rush: choose your file");
    CHECK(h.fake_game.write_calls == 0);
    CHECK(h.clear_calls == 0);
    CHECK(h.dev.warp_calls_ == 0);

    // Writes go to sandbox, never real save.
    CHECK(h.sink.write({'B', 'R'}, false));
    CHECK(read_bytes(h.real_save) == h.original);

    // (c) -> (d) Player enters game: items written, flag cleared, warped to boss_flame.
    h.in_game = true;
    CHECK(h.host.tick_frame());
    CHECK(h.host.phase() == brh::RunPhase::ActiveFight);
    CHECK(h.fake_game.write_calls == 1);
    CHECK(h.clear_calls == 1);
    CHECK(h.dev.warp_calls_ == 1);
    CHECK(h.dev.last_scene_ == 43);
    CHECK(!h.host.fight_started());
    CHECK(h.host.fight_frames() == 0);

    // (e) Timer does NOT start until Link is in stage 43.
    CHECK(h.host.overlay_lines().size() == 1);
    CHECK(h.host.overlay_lines()[0] == "Boss Rush: walk through any door or exit");
    CHECK(h.host.tick_frame());
    CHECK(!h.host.fight_started());
    CHECK(h.host.fight_frames() == 0);
    CHECK(h.host.overlay_lines().size() == 1);
    CHECK(h.host.overlay_lines()[0] == "Boss Rush: walk through any door or exit");
    // In course 43 while still loading/fading: prompt switches to walk-up message before timer starts.
    h.fake_game.in_stage_43 = true;
    h.fake_game.loading = true;
    CHECK(h.host.tick_frame());
    CHECK(!h.host.fight_started());
    CHECK(h.host.overlay_lines().size() == 1);
    CHECK(h.host.overlay_lines()[0] == "Boss Rush: walk up to Blaaz");
    h.fake_game.loading = false;
    CHECK(h.host.tick_frame());
    CHECK(h.host.fight_started());
    CHECK(h.host.fight_frames() == 0);
    // First 5 seconds after arrival show "Boss Rush: walk up to <boss>" beside the time.
    CHECK(h.host.overlay_lines().size() == 1);
    CHECK(h.host.overlay_lines()[0].find("Boss Rush: walk up to Blaaz  ") == 0);
    CHECK(h.host.tick_frame());
    CHECK(h.host.fight_frames() == 1);
    CHECK(h.host.overlay_lines()[0].find("Boss Rush: walk up to Blaaz  ") == 0);
    for (int i = 0; i < 299; ++i) CHECK(h.host.tick_frame());
    CHECK(h.host.fight_frames() == 300);
    CHECK(h.host.overlay_lines()[0].find("Boss Rush: Blaaz  ") == 0);
    CHECK(h.host.overlay_lines()[0].find("walk up to") == std::string::npos);

    // Win: defeated flag rises -> LeavingSandbox, RA STILL suppressed until back on player save!
    h.fake_game.defeated = true;
    CHECK(h.host.tick_frame());
    CHECK(h.host.phase() == brh::RunPhase::LeavingSandbox);
    CHECK(h.sandbox_req == 2);
    CHECK(h.ra_suppressed);
    CHECK(h.host.last_result().find("VICTORY") != std::string::npos);

    // Complete exit restart -> back on player's save, RA restored.
    h.complete_exit_sandbox();
    h.notes.clear();
    CHECK(!h.host.tick_frame());
    // The result is shown again on the player's own save, where it stays readable.
    CHECK(h.notes.size() == 1 && h.notes[0].find("Boss Rush: VICTORY - ") == 0);
    CHECK(h.host.phase() == brh::RunPhase::Idle);
    CHECK(!h.ra_suppressed);
    CHECK(read_bytes(h.real_save) == h.original);

    // Verify exact order of log lines.
    const int i_start = log_index(h.logs, "boss_rush: started");
    const int i_copy = log_index(h.logs, "boss_rush: save copied");
    const int i_sb = log_index(h.logs, "boss_rush: sandbox on");
    const int i_wait = log_index(h.logs, "boss_rush: waiting for file");
    const int i_game = log_index(h.logs, "boss_rush: in the game");
    const int i_items = log_index(h.logs, "boss_rush: items written");
    const int i_flag = log_index(h.logs, "boss_rush: flag cleared");
    const int i_warp = log_index(h.logs, "boss_rush: warp");
    const int i_fight = log_index(h.logs, "boss_rush: fight started");
    const int i_win = log_index(h.logs, "boss_rush: win");
    const int i_leave = log_index(h.logs, "boss_rush: leaving");
    const int i_back = log_index(h.logs, "boss_rush: back on the player's save");
    CHECK(i_start >= 0 && i_start < i_copy && i_copy < i_sb && i_sb < i_wait &&
          i_wait < i_game && i_game < i_items && i_items < i_flag && i_flag < i_warp &&
          i_warp < i_fight && i_fight < i_win && i_win < i_leave && i_leave < i_back);
    std::printf("[PASS] test_order_and_win\n");
}

void test_sandbox_refused() {
    Harness h("refused");
    std::string err;
    CHECK(h.host.start_boss("ph_blaaz", err));
    // Host refuses: sandbox_req goes back to 0 while sandboxed is still false.
    h.sandbox_req = 0;
    h.restart = 0;
    CHECK(!h.host.tick_frame());
    CHECK(h.host.phase() == brh::RunPhase::Idle);
    CHECK(!h.ra_suppressed);
    CHECK(h.fake_game.write_calls == 0);
    CHECK(h.dev.warp_calls_ == 0);
    CHECK(has_log_prefix(h.logs, "boss_rush: refused:"));
    std::printf("[PASS] test_sandbox_refused\n");
}

void test_both_timeouts() {
    // Limit (a): EnteringSandbox times out after 20s if host never becomes ready.
    {
        Harness h("timeout_a");
        h.can_restart = false;
        std::string err;
        CHECK(h.host.start_boss("ph_blaaz", err));
        CHECK(h.host.phase() == brh::RunPhase::EnteringSandbox);
        h.now_ms += 19999;
        CHECK(h.host.tick_frame());
        h.now_ms += 1;
        CHECK(!h.host.tick_frame());
        CHECK(h.host.phase() == brh::RunPhase::Idle);
        CHECK(!h.ra_suppressed);
        CHECK(h.fake_game.write_calls == 0);
        CHECK(has_log_prefix(h.logs, "boss_rush: refused: timed out"));
    }
    // Limit (b): WaitingSandboxOn times out after 20s if restart never finishes.
    {
        Harness h("timeout_b");
        std::string err;
        CHECK(h.host.start_boss("ph_blaaz", err));
        CHECK(h.host.phase() == brh::RunPhase::WaitingSandboxOn);
        h.now_ms += 19999;
        CHECK(h.host.tick_frame());
        h.now_ms += 1;
        CHECK(!h.host.tick_frame());
        CHECK(h.host.phase() == brh::RunPhase::Idle);
        CHECK(!h.ra_suppressed);
        CHECK(h.fake_game.write_calls == 0);
        CHECK(has_log_prefix(h.logs, "boss_rush: refused: timed out"));
    }
    std::printf("[PASS] test_both_timeouts\n");
}

void test_death_and_stop() {
    // Death
    {
        Harness h("death");
        std::string err;
        CHECK(h.host.start_boss("ph_blaaz", err));
        h.complete_enter_sandbox();
        CHECK(h.host.tick_frame());
        h.in_game = true;
        CHECK(h.host.tick_frame());
        h.fake_game.in_stage_43 = true;
        CHECK(h.host.tick_frame());
        CHECK(h.host.tick_frame());
        h.fake_game.health = 0;
        CHECK(h.host.tick_frame());
        CHECK(h.host.phase() == brh::RunPhase::LeavingSandbox);
        CHECK(h.host.last_result().find("DEFEAT") != std::string::npos);
        CHECK(has_log_prefix(h.logs, "boss_rush: death"));
        h.complete_exit_sandbox();
        CHECK(!h.host.tick_frame());
        CHECK(!h.ra_suppressed);
    }
    // Stop
    {
        Harness h("stop");
        std::string err;
        CHECK(h.host.start_boss("ph_blaaz", err));
        h.complete_enter_sandbox();
        CHECK(h.host.tick_frame());
        h.in_game = true;
        CHECK(h.host.tick_frame());
        h.host.stop_run("player");
        CHECK(h.host.phase() == brh::RunPhase::LeavingSandbox);
        CHECK(h.host.last_result().find("STOPPED") != std::string::npos);
        CHECK(has_log_prefix(h.logs, "boss_rush: stopped"));
        h.complete_exit_sandbox();
        CHECK(!h.host.tick_frame());
        CHECK(!h.ra_suppressed);
    }
    std::printf("[PASS] test_death_and_stop\n");
}

void test_two_runs_in_a_row() {
    Harness h("two_runs");
    std::string err;
    for (int run = 0; run < 2; ++run) {
        h.in_game = false;
        h.fake_game.in_stage_43 = false;
        h.fake_game.defeated = true;  // simulate already-beaten save flag before run starts
        CHECK(h.host.start_boss("ph_blaaz", err));
        h.complete_enter_sandbox();
        CHECK(h.host.tick_frame());
        h.in_game = true;
        CHECK(h.host.tick_frame());
        CHECK(!h.fake_game.defeated);  // flag was cleared
        h.fake_game.in_stage_43 = true;
        CHECK(h.host.tick_frame());
        CHECK(h.host.tick_frame());
        h.fake_game.defeated = true;
        CHECK(h.host.tick_frame());
        CHECK(h.host.phase() == brh::RunPhase::LeavingSandbox);
        h.complete_exit_sandbox();
        CHECK(!h.host.tick_frame());
        CHECK(h.host.phase() == brh::RunPhase::Idle);
        CHECK(!h.ra_suppressed);
    }
    CHECK(h.clear_calls == 2);
    CHECK(h.dev.warp_calls_ == 2);
    CHECK(read_bytes(h.real_save) == h.original);
    std::printf("[PASS] test_two_runs_in_a_row\n");
}

void test_europe_refused() {
    Harness h("europe", /*region_supported=*/false);
    std::string err;
    CHECK(!h.host.start_boss("ph_blaaz", err));
    CHECK(err == "USA ROM only");
    CHECK(h.host.phase() == brh::RunPhase::Idle);
    CHECK(!h.ra_suppressed);
    CHECK(h.sandbox_req == 0);
    CHECK(h.fake_game.write_calls == 0);
    CHECK(has_log_prefix(h.logs, "boss_rush: refused: USA ROM only"));
    std::printf("[PASS] test_europe_refused\n");
}

void test_cancel_warp_on_every_exit() {
    // 1. Win
    {
        Harness h("cw_win");
        std::string err;
        CHECK(h.host.start_boss("ph_blaaz", err));
        h.complete_enter_sandbox();
        CHECK(h.host.tick_frame());
        h.in_game = true;
        CHECK(h.host.tick_frame());
        CHECK(h.dev.warp_armed());
        h.fake_game.in_stage_43 = true;
        CHECK(h.host.tick_frame());
        h.fake_game.defeated = true;
        const int before = h.dev.cancel_calls_;
        CHECK(h.host.tick_frame());
        CHECK(!h.dev.warp_armed());
        CHECK(h.dev.cancel_calls_ > before);
    }
    // 2. Death
    {
        Harness h("cw_death");
        std::string err;
        CHECK(h.host.start_boss("ph_blaaz", err));
        h.complete_enter_sandbox();
        CHECK(h.host.tick_frame());
        h.in_game = true;
        CHECK(h.host.tick_frame());
        h.fake_game.in_stage_43 = true;
        CHECK(h.host.tick_frame());
        h.fake_game.health = 0;
        const int before = h.dev.cancel_calls_;
        CHECK(h.host.tick_frame());
        CHECK(!h.dev.warp_armed());
        CHECK(h.dev.cancel_calls_ > before);
    }
    // 3. Stop
    {
        Harness h("cw_stop");
        std::string err;
        CHECK(h.host.start_boss("ph_blaaz", err));
        h.complete_enter_sandbox();
        CHECK(h.host.tick_frame());
        h.in_game = true;
        CHECK(h.host.tick_frame());
        CHECK(h.dev.warp_armed());
        const int before = h.dev.cancel_calls_;
        h.host.stop_run("player");
        CHECK(!h.dev.warp_armed());
        CHECK(h.dev.cancel_calls_ > before);
    }
    // 4. Refusal
    {
        Harness h("cw_refused");
        std::string err;
        CHECK(h.host.start_boss("ph_blaaz", err));
        h.dev.armed_ = true;
        h.sandbox_req = 0;
        h.restart = 0;
        const int before = h.dev.cancel_calls_;
        CHECK(!h.host.tick_frame());
        CHECK(!h.dev.warp_armed());
        CHECK(h.dev.cancel_calls_ > before);
    }
    // 5. Timeout (WaitingSandboxOn)
    {
        Harness h("cw_timeout");
        std::string err;
        CHECK(h.host.start_boss("ph_blaaz", err));
        h.dev.armed_ = true;
        h.now_ms += brh::BossRushHost::kSandboxTimeoutMs;
        const int before = h.dev.cancel_calls_;
        CHECK(!h.host.tick_frame());
        CHECK(!h.dev.warp_armed());
        CHECK(h.dev.cancel_calls_ > before);
    }
    // 6. Abort
    {
        Harness h("cw_abort");
        std::string err;
        CHECK(h.host.start_boss("ph_blaaz", err));
        h.complete_enter_sandbox();
        CHECK(h.host.tick_frame());
        h.in_game = true;
        CHECK(h.host.tick_frame());
        CHECK(h.dev.warp_armed());
        const int before = h.dev.cancel_calls_;
        h.host.abort();
        CHECK(!h.dev.warp_armed());
        CHECK(h.dev.cancel_calls_ > before);
    }
    std::printf("[PASS] test_cancel_warp_on_every_exit\n");
}

void test_leave_arena_stops_run() {
    // 1. Leaving course 43 after fight starts stops the run (unless loading/fading).
    {
        Harness h("leave_arena");
        std::string err;
        CHECK(h.host.start_boss("ph_blaaz", err));
        h.complete_enter_sandbox();
        CHECK(h.host.tick_frame());
        h.in_game = true;
        CHECK(h.host.tick_frame());
        h.fake_game.in_stage_43 = true;
        CHECK(h.host.tick_frame());
        CHECK(h.host.fight_started());
        // Leaving while loading/fading does not stop the run.
        h.fake_game.in_stage_43 = false;
        h.fake_game.loading = true;
        CHECK(h.host.tick_frame());
        CHECK(h.host.phase() == brh::RunPhase::ActiveFight);
        // Once not loading, leaving course 43 stops the run.
        h.fake_game.loading = false;
        CHECK(h.host.tick_frame());
        CHECK(h.host.phase() == brh::RunPhase::LeavingSandbox);
        CHECK(h.host.last_result().find("STOPPED") != std::string::npos);
        CHECK(has_log_prefix(h.logs, "boss_rush: stopped (left arena"));
        CHECK(!h.dev.warp_armed());
        h.complete_exit_sandbox();
        CHECK(!h.host.tick_frame());
        CHECK(h.host.phase() == brh::RunPhase::Idle);
    }
    // 2. Death takes precedence over leaving course 43.
    {
        Harness h("leave_death");
        std::string err;
        CHECK(h.host.start_boss("ph_blaaz", err));
        h.complete_enter_sandbox();
        CHECK(h.host.tick_frame());
        h.in_game = true;
        CHECK(h.host.tick_frame());
        h.fake_game.in_stage_43 = true;
        CHECK(h.host.tick_frame());
        h.fake_game.in_stage_43 = false;
        h.fake_game.health = 0;
        CHECK(h.host.tick_frame());
        CHECK(h.host.phase() == brh::RunPhase::LeavingSandbox);
        CHECK(h.host.last_result().find("DEFEAT") != std::string::npos);
        CHECK(!has_log_prefix(h.logs, "boss_rush: stopped (left arena"));
    }
    // 3. Win takes precedence over leaving course 43.
    {
        Harness h("leave_win");
        std::string err;
        CHECK(h.host.start_boss("ph_blaaz", err));
        h.complete_enter_sandbox();
        CHECK(h.host.tick_frame());
        h.in_game = true;
        CHECK(h.host.tick_frame());
        h.fake_game.in_stage_43 = true;
        CHECK(h.host.tick_frame());
        h.fake_game.in_stage_43 = false;
        h.fake_game.defeated = true;
        CHECK(h.host.tick_frame());
        CHECK(h.host.phase() == brh::RunPhase::LeavingSandbox);
        CHECK(h.host.last_result().find("VICTORY") != std::string::npos);
        CHECK(!has_log_prefix(h.logs, "boss_rush: stopped (left arena"));
    }
    std::printf("[PASS] test_leave_arena_stops_run\n");
}

void test_all_ph_manifest_scenes_resolve() {
    MockDevAdapter dev;
    br::BossManifest ph;
    std::string err;
    CHECK(br::load_boss_manifest_file(find_repo_root() / "data/boss_rush/ph_bosses.json", ph, err));
    CHECK(ph.bosses.size() == 10);
    for (const auto& b : ph.bosses) {
        CHECK(dev.find_warp(b.warp_request.scene) >= 0);
    }
    std::printf("[PASS] test_all_ph_manifest_scenes_resolve\n");
}

}  // namespace

int main() {
    test_order_and_win();
    test_sandbox_refused();
    test_both_timeouts();
    test_death_and_stop();
    test_two_runs_in_a_row();
    test_europe_refused();
    test_cancel_warp_on_every_exit();
    test_leave_arena_stops_run();
    test_all_ph_manifest_scenes_resolve();
    std::printf("All Boss Rush host tests passed!\n");
    return 0;
}
