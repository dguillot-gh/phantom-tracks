// Main Launcher Boss Rush Mode controller implementation (boss_rush_launcher.hpp).
#include "boss_rush_launcher.hpp"

#include <algorithm>
#include <cstdio>

#include "boss_manifest.hpp"

#ifdef NTR_EMBEDDED_PH_BOSSES
namespace ntr::boss_rush_host {
std::string embedded_ph_bosses_json();  // (cmake/EmbedBossManifest.cmake)
}
#endif

namespace ntr::launcher {

void BossRushLauncherModel::load_slot_data(BossRushGameSlot& slot, const std::filesystem::path& data_dir,
                                           const std::filesystem::path& exe_dir, const char* manifest_filename) {
    const std::filesystem::path game_data = data_dir / slot.id;
    const std::filesystem::path candidates[] = {
        game_data / "boss_rush" / manifest_filename,
        data_dir / "boss_rush" / manifest_filename,
        exe_dir / "data" / "boss_rush" / manifest_filename,
        std::filesystem::current_path() / "data" / "boss_rush" / manifest_filename,
    };
    std::string err;
    for (const auto& p : candidates) {
        std::error_code ec;
        if (std::filesystem::exists(p, ec)) {
            if (remaster::boss_rush::load_boss_manifest_file(p, slot.manifest, err)) break;
        }
    }
#ifdef NTR_EMBEDDED_PH_BOSSES
    // The released program is one file, with no data folder beside it: its own list, as the game does.
    if (slot.manifest.bosses.empty() && slot.game == remaster::boss_rush::BossGame::PhantomHourglass)
        remaster::boss_rush::parse_boss_manifest_json(boss_rush_host::embedded_ph_bosses_json(), slot.manifest, err);
#endif
    slot.records.load_from_file(game_data / "boss_rush_records.json", err);
    slot.history.load_from_file(
        remaster::boss_rush::AttemptHistoryStore::history_path(game_data, slot.game), err);
    slot.last_attempt = boss_rush_host::load_last_attempt(game_data, slot.game);
}

void BossRushLauncherModel::refresh(const std::filesystem::path& data_dir, const std::filesystem::path& exe_dir,
                                    bool ph_installed, bool ph_playable, bool st_installed, bool st_playable) {
    slots_.clear();

    BossRushGameSlot ph;
    ph.id = "ph";
    ph.title = "Phantom Hourglass";
    ph.game = remaster::boss_rush::BossGame::PhantomHourglass;
    ph.installed = ph_installed;
    ph.playable = ph_playable;
    load_slot_data(ph, data_dir, exe_dir, "ph_bosses.json");
    slots_.push_back(std::move(ph));

    BossRushGameSlot st;
    st.id = "st";
    st.title = "Spirit Tracks";
    st.game = remaster::boss_rush::BossGame::SpiritTracks;
    st.installed = st_installed;
    st.coming_later = true;
    st.playable = false;
    (void)st_playable;
    load_slot_data(st, data_dir, exe_dir, "st_bosses.json");
    slots_.push_back(std::move(st));

    // Default to whichever installed game is playable if current selection isn't.
    if (!slots_[size_t(selected_game_)].playable) {
        for (int i = 0; i < int(slots_.size()); ++i) {
            if (slots_[size_t(i)].playable) {
                selected_game_ = i;
                break;
            }
        }
    }
    select_game(selected_game_);
}

void BossRushLauncherModel::select_game(int index) {
    if (slots_.empty()) return;
    selected_game_ = std::clamp(index, 0, int(slots_.size()) - 1);
    menu_.set_game_manifest(slots_[size_t(selected_game_)].manifest);
}

void BossRushLauncherModel::cycle_game(int dir) {
    if (slots_.empty()) return;
    const int n = int(slots_.size());
    int next = (selected_game_ + dir) % n;
    if (next < 0) next += n;
    select_game(next);
}

std::string BossRushLauncherModel::last_attempt_text() const {
    if (slots_.empty()) return "No previous Boss Rush attempt yet.";
    return slots_[size_t(selected_game_)].last_attempt.summary_line();
}

std::string BossRushLauncherModel::personal_best_text() const {
    if (slots_.empty()) return "No Personal Best yet.";
    const auto& slot = slots_[size_t(selected_game_)];
    const auto cfg = menu_.build_config();
    int furthest_total = 0;
    std::string furthest_name;
    const int furthest_idx = slot.history.furthest_boss_for(cfg, &furthest_total, &furthest_name);
    std::string furthest_part;
    if (furthest_idx > 0 && furthest_total > 0) {
        furthest_part = "  •  Furthest: " + furthest_name + " (" + std::to_string(furthest_idx) + " of " +
                        std::to_string(furthest_total) + ")";
    }

    if (cfg.preset == remaster::boss_rush::DifficultyPreset::Custom) {
        return "Custom runs are unranked" + furthest_part;
    }

    const std::string key = remaster::boss_rush::BossRushRecordStore::make_category_key(
        slot.game, cfg.mode, cfg.preset, cfg.practice_boss_id, cfg.order);
    const auto* rec = slot.records.find(key);
    if (!rec || !rec->has_pb) {
        return "No best time yet" + furthest_part;
    }
    char buf[128];
    std::snprintf(buf, sizeof buf, "Best: %s  •  Damage: %.2f hearts",
                  remaster::boss_rush::BossRushTimer::format_igt(rec->pb_total_frames).c_str(),
                  double(rec->pb_damage_quarter_hearts) / 4.0);
    return std::string(buf) + furthest_part;
}

std::vector<std::string> BossRushLauncherModel::recent_attempts_lines(size_t max_count) const {
    std::vector<std::string> out;
    if (slots_.empty()) return out;
    for (const auto& e : slots_[size_t(selected_game_)].history.recent(max_count)) {
        out.push_back(e.format_short_line());
    }
    return out;
}

BossRushLaunchRequest BossRushLauncherModel::build_launch_request() const {
    BossRushLaunchRequest req;
    if (slots_.empty()) {
        req.error = "No games configured.";
        return req;
    }
    const auto& slot = slots_[size_t(selected_game_)];
    if (slot.coming_later) {
        req.error = slot.title + " Boss Rush is coming soon.";
        return req;
    }
    if (!slot.installed || !slot.playable) {
        req.error = slot.title + " is not installed or built yet.";
        return req;
    }
    req.game_id = slot.id;
    req.cli_args = boss_rush_host::serialize_cli_args(menu_.build_config());
    req.ok = true;
    return req;
}

}  // namespace ntr::launcher
