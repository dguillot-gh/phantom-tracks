#include "TheaterUiModel.h"

namespace ntr::remaster::theater {

TheaterBrowserState build_theater_browser_state(const CutsceneManifest& manifest,
                                                const TheaterUnlockTracker& tracker,
                                                size_t selected_chapter_index,
                                                bool cinematic_preset_enabled,
                                                AutoDialogueSpeed dialogue_speed,
                                                bool ra_hardcore_enabled) {
    TheaterBrowserState state;
    state.chapters = manifest.chapters();
    if (!state.chapters.empty()) {
        state.selected_chapter_index = selected_chapter_index % state.chapters.size();
        const std::string& active_chapter = state.chapters[state.selected_chapter_index];
        for (const auto* entry : manifest.entries_in_chapter(active_chapter)) {
            const bool unlocked = tracker.is_unlocked(entry->id);
            state.visible_items.push_back(TheaterListItem{
                entry->id,
                tracker.display_title(*entry),
                entry->chapter,
                unlocked,
                unlocked,
                entry->spoiler_tier,
            });
        }
    }

    size_t unlocked_count = 0;
    for (const auto& entry : manifest.cutscenes) {
        if (tracker.is_unlocked(entry.id)) unlocked_count++;
    }

    state.unlock_all = tracker.unlock_all();
    state.cinematic_preset_enabled = cinematic_preset_enabled;
    state.dialogue_speed = dialogue_speed;
    state.movie_mode_available = unlocked_count > 0;
    state.ra_hardcore_active_warning = ra_hardcore_enabled;
    state.unlocked_total = unlocked_count;
    state.cutscene_total = manifest.cutscenes.size();
    return state;
}

TheaterOverlayState build_theater_overlay_state(const TheaterPlaybackController& controller,
                                                bool ra_hardcore_suppressed) {
    TheaterOverlayState overlay;
    overlay.visible = controller.overlay_visible();
    overlay.paused = (controller.state() == PlaybackState::Paused);
    overlay.dialogue_speed = controller.dialogue_driver().speed();
    overlay.auto_dialogue_enabled = (overlay.dialogue_speed != AutoDialogueSpeed::Manual &&
                                     !controller.dialogue_driver().manual_override());
    overlay.cinematic_preset_enabled = controller.cinematic_profile().enabled;
    overlay.ra_hardcore_suppressed = ra_hardcore_suppressed;
    if (const auto* entry = controller.active_entry()) {
        overlay.active_title = entry->title;
    }
    if (controller.movie_mode() && controller.playlist_size() > 0) {
        overlay.playlist_badge = std::to_string(controller.playlist_index() + 1) + " / " +
                                 std::to_string(controller.playlist_size());
    }
    return overlay;
}

}  // namespace ntr::remaster::theater
