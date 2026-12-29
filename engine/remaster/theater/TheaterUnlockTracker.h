// Passive cutscene unlock tracker with spoiler-safe titles, unlock-all toggle (default OFF),
// and strict JSON persistence (theater_unlocks.json).
#pragma once

#include <cstdint>
#include <filesystem>
#include <set>
#include <string>

#include "CutsceneManifest.h"

namespace ntr::remaster::theater {

class TheaterUnlockTracker {
public:
    TheaterUnlockTracker() = default;

    // Default OFF: players unlock cutscenes naturally unless explicitly enabled.
    bool unlock_all() const { return unlock_all_; }
    void set_unlock_all(bool enabled) { unlock_all_ = enabled; }

    bool is_unlocked(const std::string& cutscene_id) const;
    bool unlock(const std::string& cutscene_id);
    size_t unlocked_count() const { return unlocked_ids_.size(); }

    // Returns the real title if unlocked (or unlock_all is ON), or a spoiler-safe placeholder.
    std::string display_title(const CutsceneEntry& entry) const;

    // Negligible-overhead passive listener called once per frame during normal play.
    // Re-evaluates when (course_id, cutscene_id, in_cutscene) changes.
    bool observe(const hooks::CutsceneProbe& probe,
                 const CutsceneManifest& manifest,
                 const hooks::IGameStateAdapter& adapter);

    void reset_observer_cache();

    bool load_file(const std::filesystem::path& path, std::string* error = nullptr);
    bool save_file(const std::filesystem::path& path, std::string* error = nullptr) const;

    std::string to_json() const;
    bool from_json(const std::string& json_text, std::string* error = nullptr);

private:
    bool unlock_all_ = false;
    std::set<std::string> unlocked_ids_;
    int32_t last_course_id_ = -9999;
    uint32_t last_cutscene_id_ = 0xFFFFFFFFu;
    bool last_in_cutscene_ = false;
};

}  // namespace ntr::remaster::theater
