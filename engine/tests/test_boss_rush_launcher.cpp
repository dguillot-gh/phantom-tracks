// The launcher's Boss Rush page (boss_rush_launcher.hpp) as released: one program file, no data folder beside it.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

#include "boss_rush_launcher.hpp"

#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::printf("[FAIL] %s:%d %s\n", __FILE__, __LINE__, #c);         \
            std::exit(1);                                                     \
        }                                                                     \
    } while (0)

static std::string row(const ntr::launcher::BossRushLauncherModel& m, const char* key) {
    for (const auto& r : m.menu().rows())
        if (r.key == key) return r.value_text;
    return "";
}

static bool has_arg(const ntr::launcher::BossRushLaunchRequest& r, const std::string& arg) {
    for (const auto& a : r.cli_args)
        if (a == arg) return true;
    return false;
}

int main() {
    const std::filesystem::path nowhere = std::filesystem::path("boss_rush_launcher_test") / "nothing_here";
    ntr::launcher::BossRushLauncherModel m;
    m.refresh(nowhere, nowhere, true, true, true, true);

    // Practice mode offers every boss, and starts the one that is picked.
    m.menu().cycle_mode(1);
    CHECK(row(m, "boss_rush.practice_boss") == "Blaaz");
    m.menu().cycle_practice_boss(1);
    CHECK(row(m, "boss_rush.practice_boss") == "Cyclok");
    const auto req = m.build_launch_request();
    CHECK(req.ok);
    CHECK(req.game_id == "ph");
    CHECK(has_arg(req, "--boss-rush-mode=practice"));
    CHECK(has_arg(req, "--boss-rush-boss=ph_cyclok"));
    m.menu().cycle_practice_boss(-2);
    CHECK(row(m, "boss_rush.practice_boss") == "Bellumbeck");

    // Spirit Tracks is shown, but starts nothing.
    m.select_game(1);
    CHECK(m.selected_slot().coming_later);
    CHECK(!m.build_launch_request().ok);
    std::printf("All launcher Boss Rush tests passed.\n");
    return 0;
}
