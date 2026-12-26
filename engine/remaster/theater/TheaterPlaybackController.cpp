#include "TheaterPlaybackController.h"

namespace ntr::remaster::theater {

void TheaterPlaybackController::notify_overlay_activity() {
    overlay_remaining_ms_ = kOverlayTimeoutMs;
}

bool TheaterPlaybackController::launch_entry_in_sandbox(
    const CutsceneEntry& entry,
    const sandbox::SandboxConfig& base_sandbox_config,
    sandbox::ISaveIsolationHost& save_host,
    hooks::IGameStateAdapter& adapter,
    ICinematicProfileHost* profile_host,
    std::string* error) {
    sandbox::SandboxConfig cfg = base_sandbox_config;
    cfg.session_label = "theater:" + entry.id;
    cfg.suppress_ra_hardcore = true;
    cfg.mode = (entry.playback_mode == PlaybackMode::SandboxSnapshot &&
                (!entry.snapshot_file.empty() || !cfg.snapshot_path.empty() || !cfg.template_sram.empty()))
                   ? sandbox::SandboxSramMode::CuratedSnapshot
                   : sandbox::SandboxSramMode::EphemeralRam;
    if (!entry.snapshot_file.empty() && cfg.snapshot_path.empty()) {
        cfg.snapshot_path = entry.snapshot_file;
    }

    if (sandbox_.active()) {
        sandbox_.ExitSandbox();
    }

    if (!sandbox_.EnterSandbox(cfg, save_host, error)) {
        return false;
    }

    if (profile_host && cinematic_profile_.enabled) {
        sandbox_.attach_settings_snapshot(profile_host->apply_profile(cinematic_profile_));
    }

    if (!sandbox_.ExecuteSetup(adapter, entry.warp_request, entry.required_flags, {}, error)) {
        sandbox_.ExitSandbox();
        return false;
    }

    active_entry_ = entry;
    has_active_entry_ = true;
    saw_active_cutscene_ = false;
    fade_elapsed_ms_ = 0;
    overlay_remaining_ms_ = kOverlayTimeoutMs;
    last_sandbox_config_ = base_sandbox_config;
    dialogue_driver_.reset(entry.dialogue_script);
    state_ = PlaybackState::Playing;
    return true;
}

bool TheaterPlaybackController::play_entry(const CutsceneEntry& entry,
                                           const sandbox::SandboxConfig& base_sandbox_config,
                                           sandbox::ISaveIsolationHost& save_host,
                                           hooks::IGameStateAdapter& adapter,
                                           ICinematicProfileHost* profile_host,
                                           std::string* error) {
    movie_mode_ = false;
    playlist_.clear();
    playlist_index_ = 0;
    return launch_entry_in_sandbox(entry, base_sandbox_config, save_host, adapter, profile_host, error);
}

bool TheaterPlaybackController::start_movie_mode(const CutsceneManifest& manifest,
                                                 const TheaterUnlockTracker& tracker,
                                                 const sandbox::SandboxConfig& base_sandbox_config,
                                                 sandbox::ISaveIsolationHost& save_host,
                                                 hooks::IGameStateAdapter& adapter,
                                                 ICinematicProfileHost* profile_host,
                                                 std::string* error) {
    playlist_.clear();
    for (const auto& entry : manifest.cutscenes) {
        if (tracker.is_unlocked(entry.id)) {
            playlist_.push_back(entry);
        }
    }
    if (playlist_.empty()) {
        if (error) *error = "no unlocked cutscenes available for Movie Mode";
        return false;
    }
    movie_mode_ = true;
    playlist_index_ = 0;
    return launch_entry_in_sandbox(playlist_[0], base_sandbox_config, save_host, adapter, profile_host, error);
}

void TheaterPlaybackController::toggle_pause() {
    if (state_ == PlaybackState::Playing) {
        state_ = PlaybackState::Paused;
        notify_overlay_activity();
    } else if (state_ == PlaybackState::Paused) {
        state_ = PlaybackState::Playing;
        notify_overlay_activity();
    }
}

void TheaterPlaybackController::skip_current() {
    if (state_ == PlaybackState::Playing || state_ == PlaybackState::Paused) {
        state_ = PlaybackState::FadingOut;
        fade_elapsed_ms_ = 0;
    }
}

void TheaterPlaybackController::exit_to_menu() {
    if (sandbox_.active()) {
        sandbox_.ExitSandbox();
    }
    state_ = PlaybackState::Menu;
    movie_mode_ = false;
    has_active_entry_ = false;
    playlist_.clear();
    playlist_index_ = 0;
    saw_active_cutscene_ = false;
    fade_elapsed_ms_ = 0;
    overlay_remaining_ms_ = 0;
}

bool TheaterPlaybackController::evaluate_end_condition(const CutsceneEntry& entry,
                                                       const hooks::CutsceneProbe& probe,
                                                       bool saw_active_cutscene) {
    switch (entry.end_condition.type) {
        case EndConditionType::CutsceneFlagClear:
            return saw_active_cutscene && !probe.end_flag_set;
        case EndConditionType::PlayerControl:
            return saw_active_cutscene && probe.player_has_control && !probe.in_cutscene;
        case EndConditionType::SceneTransition:
            return saw_active_cutscene && probe.course_id >= 0 &&
                   probe.course_id != entry.warp_request.course_id &&
                   probe.course_id == entry.end_condition.target_course_id;
    }
    return false;
}

TheaterTickResult TheaterPlaybackController::tick(uint32_t delta_ms,
                                                  hooks::IGameStateAdapter& adapter,
                                                  hooks::IInputPulseFallback* fallback,
                                                  sandbox::ISaveIsolationHost* save_host,
                                                  ICinematicProfileHost* profile_host) {
    TheaterTickResult result{};

    if (overlay_remaining_ms_ > 0 && state_ == PlaybackState::Playing) {
        overlay_remaining_ms_ = (delta_ms >= overlay_remaining_ms_) ? 0 : (overlay_remaining_ms_ - delta_ms);
    }

    if (state_ == PlaybackState::Playing && has_active_entry_) {
        const hooks::CutsceneProbe probe = adapter.ProbeCutscene();
        if (probe.in_cutscene || probe.end_flag_set || probe.course_id == active_entry_.warp_request.course_id) {
            saw_active_cutscene_ = true;
        }
        result.dialogue = dialogue_driver_.tick(delta_ms, adapter, fallback);
        if (evaluate_end_condition(active_entry_, probe, saw_active_cutscene_)) {
            state_ = PlaybackState::FadingOut;
            fade_elapsed_ms_ = 0;
        }
        return result;
    }

    if (state_ == PlaybackState::FadingOut) {
        fade_elapsed_ms_ += delta_ms;
        if (fade_elapsed_ms_ >= kFadeOutDurationMs) {
            if (movie_mode_ && playlist_index_ + 1 < playlist_.size() && save_host) {
                playlist_index_++;
                std::string ignored;
                if (launch_entry_in_sandbox(playlist_[playlist_index_], last_sandbox_config_,
                                            *save_host, adapter, profile_host, &ignored)) {
                    result.entered_next_cutscene = true;
                    return result;
                }
            }
            exit_to_menu();
            result.exited_to_menu = true;
        }
    }

    return result;
}

}  // namespace ntr::remaster::theater
