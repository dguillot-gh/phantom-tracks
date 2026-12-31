// Release-safe test verifying every Spirit Tracks Boss Rush manifest scene exists in st_scenes.cpp.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

#include "boss_manifest.hpp"
#include "st_scenes.hpp"

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            std::fprintf(stderr, "CHECK failed at %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            std::exit(1);                                                                          \
        }                                                                                          \
    } while (0)

namespace {

int find_scene_id(const std::string& name) {
    for (int i = 0; i < st::kSceneCount; ++i) {
        if (name == st::scene_name(i)) return i;
    }
    return -1;
}

std::filesystem::path find_repo_root() {
    auto p = std::filesystem::current_path();
    for (int i = 0; i < 6; ++i) {
        if (std::filesystem::exists(p / "data/boss_rush/st_bosses.json")) return p;
        if (!p.has_parent_path()) break;
        p = p.parent_path();
    }
    return std::filesystem::current_path();
}

}  // namespace

int main() {
    ntr::remaster::boss_rush::BossManifest st_manifest;
    std::string err;
    CHECK(ntr::remaster::boss_rush::load_boss_manifest_file(
        find_repo_root() / "data/boss_rush/st_bosses.json", st_manifest, err));
    CHECK(st_manifest.bosses.size() == 7);
    for (const auto& b : st_manifest.bosses) {
        const int id = find_scene_id(b.warp_request.scene);
        CHECK(id >= 0);
    }
    // Audit verification: confirm the 4 extra ST boss/finale scenes exist in the game table.
    CHECK(find_scene_id("b_deago") == 35);
    CHECK(find_scene_id("b_last1") == 36);
    CHECK(find_scene_id("b_last22") == 38);
    CHECK(find_scene_id("b_last23") == 39);
    std::printf("[PASS] test_real_st_scene_table\n");
    return 0;
}
