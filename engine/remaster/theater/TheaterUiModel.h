// Platform-independent UI view model for the Theater Mode browser and playback overlay.
// Shared across Windows, Linux, and Android arm64 frontends.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "CutsceneManifest.h"
#include "TheaterPlaybackController.h"
#include "TheaterUnlockTracker.h"

namespace ntr::remaster::theater {

struct TheaterListItem {
    std::string id;
    std::string title;       // Spoiler-safe until unlocked (or unlock_all ON)
    std::string chapter;
    bool unlocked = false;
    bool playable = false;
    int spoiler_tier = 0;
};

struct TheaterOverlayState {
    bool visible = false;
    bool paused = false;
    bool auto_dialogue_enabled = true;
    AutoDialogueSpeed dialogue_speed = AutoDialogueSpeed::Normal;
    bool cinematic_preset_enabled = true;
    bool ra_hardcore_suppressed = false;
    std::string active_title;
    std::string playlist_badge;  // e.g. "2 / 9" in Movie Mode
};

struct TheaterBrowserState {
    std::vector<std::string> chapters;
    size_t selected_chapter_index = 0;
    std::vector<TheaterListItem> visible_items;
    bool unlock_all = false;
    bool cinematic_preset_enabled = true;
    AutoDialogueSpeed dialogue_speed = AutoDialogueSpeed::Normal;
    bool movie_mode_available = false;
    bool ra_hardcore_active_warning = false;
    size_t unlocked_total = 0;
    size_t cutscene_total = 0;
};

TheaterBrowserState build_theater_browser_state(const CutsceneManifest& manifest,
                                                const TheaterUnlockTracker& tracker,
                                                size_t selected_chapter_index,
                                                bool cinematic_preset_enabled,
                                                AutoDialogueSpeed dialogue_speed,
                                                bool ra_hardcore_enabled);

TheaterOverlayState build_theater_overlay_state(const TheaterPlaybackController& controller,
                                                bool ra_hardcore_suppressed);

}  // namespace ntr::remaster::theater
