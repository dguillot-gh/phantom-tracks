// Release-safe tests for BossRushHost, SaveSinkSandboxSession, and real SaveSink save isolation.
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
        last_scene_ = warps_[size_t(index)].scene;
        last_room_ = room;
        return true;
    }
    void cancel_warp() override { armed_ = false; }
    bool warp_armed() const override { return armed_; }

    ntr::dev::Where at_{-1, -1};
    bool armed_ = false;
    int last_scene_ = -1;
    int last_room_ = -1;
    std::vector<ntr::dev::WarpEntry> warps_;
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

void test_savesink_isolation_and_host_lifecycle() {
    const fs::path tmp = fs::temp_directory_path() / "pt_boss_rush_host_test";
    std::error_code ec;
    fs::remove_all(tmp, ec);
    fs::create_directories(tmp, ec);

    const fs::path real_save = tmp / "player.sav";
    const fs::path sandbox_save = tmp / "dev" / "sandbox.sav";
    const std::vector<uint8_t> original = {'S', 'A', 'V', 'E', 1, 2, 3, 4, 5};
    CHECK(write_bytes(real_save, original));

    ntr::SaveSink sink(real_save, sandbox_save, false, write_bytes);
    MockDevAdapter dev;
    bool ra_suppressed = false;
    ntr::boss_rush_host::BossRushHost host(br::BossGame::PhantomHourglass, sink, dev, tmp,
                                            [&](bool s) { ra_suppressed = s; });

    // OFF by default: zero work per frame, empty overlay.
    CHECK(!host.is_active());
    CHECK(!host.tick_frame());
    CHECK(host.overlay_lines().empty());

    std::string err;
    CHECK(host.load_manifest_from(find_repo_root() / "data/boss_rush/ph_bosses.json", err));
    CHECK(host.manifest_loaded());

    // Start PH Gauntlet: enters SaveSink sandbox, suppresses RA Hardcore, warps to Blaaz (course 43).
    CHECK(host.dispatch(br::BossRushAction::StartRun, err));
    CHECK(host.is_active());
    CHECK(sink.sandboxed());
    CHECK(ra_suppressed);
    CHECK(dev.last_scene_ == 43);  // boss_flame (Blaaz)

    // Any save write while Boss Rush is active goes to sandbox.sav, never player.sav.
    const std::vector<uint8_t> mutated = {'B', 'O', 'S', 'S', 9, 9, 9};
    CHECK(sink.write(mutated, false));
    CHECK(sink.real_unchanged());
    CHECK(read_bytes(real_save) == original);
    CHECK(read_bytes(sandbox_save) == mutated);

    // Arrival in Blaaz arena transitions LoadingBoss -> ActiveCombat and counts frames.
    dev.at_ = {43, 0};
    CHECK(host.tick_frame());  // LoadingBoss -> ActiveCombat
    CHECK(host.coordinator().session().state() == br::BossRushState::ActiveCombat);
    CHECK(host.tick_frame());  // counts 1 active combat frame
    CHECK(host.coordinator().timer().total_frames() == 1);
    CHECK(!host.overlay_lines().empty());

    // Abort exits sandbox, restores RA Hardcore, and verifies real save is untouched.
    host.abort();
    CHECK(!host.is_active());
    CHECK(!sink.sandboxed());
    CHECK(!ra_suppressed);
    CHECK(host.sandbox().last_real_unchanged());
    CHECK(read_bytes(real_save) == original);

    fs::remove_all(tmp, ec);
    std::printf("[PASS] test_savesink_isolation_and_host_lifecycle\n");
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
    test_savesink_isolation_and_host_lifecycle();
    test_all_ph_manifest_scenes_resolve();
    std::printf("All Boss Rush host tests passed!\n");
    return 0;
}
