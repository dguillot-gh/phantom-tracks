#include "TheaterPlaybackController.h"

namespace ntr::remaster::theater {

namespace {

sandbox::SandboxSramMode resolve_sram_mode(const CutsceneEntry& entry,
                                           const sandbox::SandboxConfig& cfg) {
    const bool has_snapshot_source =
        !entry.snapshot_file.empty() || !cfg.snapshot_path.empty() || !cfg.template_sram.empty();
    return (entry.playback_mode == PlaybackMode::SandboxSnapshot && has_snapshot_source)
               ? sandbox::SandboxSramMode::CuratedSnapshot
               : sandbox::SandboxSramMode::EphemeralRam;
}

}  // namespace

void TheaterPlaybackController::notify_overlay_activity() {
    overlay_remaining_ms_ = kOverlayTimeoutMs;
}

bool TheaterPlaybackController::launch_entry_in_sandbox(
    const CutsceneEntry& entry,
    const sandbox::SandboxConfig& base_sandbox_config,
    sandbox::ISaveIsolationHost& save_host,
    hooks::IGameStateAdapter& adapter,
    ICinematicProfileHost* profile_host,
    bool keep_existing_sandbox,
    std::string* error) {
    sandbox::SandboxConfig cfg = base_sandbox_config;
    cfg.session_label = "theater:" + entry.id;
    cfg.suppress_ra_hardcore = true;
    if (!entry.snapshot_file.empty() && cfg.snapshot_path.empty()) {
        cfg.snapshot_path = entry.snapshot_file;
    }
    cfg.mode = resolve_sram_mode(entry, cfg);

    if (keep_existing_sandbox && sandbox_.active()) {
        // Stay inside the active sandbox so real SRAM, settings, and RA Hardcore never flap
        // between consecutive cutscenes in Movie Mode.
        if (!sandbox_.RemountEphemeral(cfg.mode, cfg.snapshot_path, cfg.template_sram, error)) {
            return false;
        }
    } else {
        if (sandbox_.active()) {
            sandbox_.ExitSandbox();
        }
        if (!sandbox_.EnterSandbox(cfg, save_host, error)) {
            return false;
        }
        if (profile_host && cinematic_profile_.enabled) {
            sandbox_.attach_settings_snapshot(profile_host->apply_profile(cinematic_profile_));
        }
    }

    if (!sandbox_.ExecuteSetup(adapter, entry.warp_request, entry.required_flags, {}, error)) {
        if (!keep_existing_sandbox) {
            sandbox_.ExitSandbox();
        }
        return false;
    }

    active_entry_ = entry;
    has_active_entry_ = true;
    saw_active_cutscene_ = false;
    fade_elapsed_ms_ = 0;
    overlay_remaining_ms_ = kOverlayTimeoutMs;
    last_sandbox_config_ = base_sandbox_config;
    active_save_host_ = &save_host;
    active_profile_host_ = profile_host;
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
    return launch_entry_in_sandbox(entry, base_sandbox_config, save_host, adapter, profile_host,
                                   /*keep_existing_sandbox=*/false, error);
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
    return launch_entry_in_sandbox(playlist_[0], base_sandbox_config, save_host, adapter, profile_host,
                                   /*keep_existing_sandbox=*/false, error);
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
    active_save_host_ = nullptr;
    active_profile_host_ = nullptr;
}

bool TheaterPlaybackController::evaluate_end_condition(const CutsceneEntry& entry,
                                                       const hooks::CutsceneProbe& probe,
                                                       const hooks::IGameStateAdapter& adapter,
                                                       bool saw_active_cutscene) {
    switch (entry.end_condition.type) {
        case EndConditionType::CutsceneFlagClear: {
            if (!saw_active_cutscene) return false;
            const bool flag_active =
                (probe.end_flag_id == entry.end_condition.flag_id && probe.end_flag_id != 0)
                    ? probe.end_flag_set
                    : adapter.ReadFlag(entry.end_condition.flag_id);
            return !flag_active;
        }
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
        const bool end_flag_now =
            active_entry_.end_condition.type == EndConditionType::CutsceneFlagClear &&
            ((probe.end_flag_id == active_entry_.end_condition.flag_id && probe.end_flag_set) ||
             (active_entry_.end_condition.flag_id != 0 &&
              adapter.ReadFlag(active_entry_.end_condition.flag_id)));
        if (probe.in_cutscene || end_flag_now ||
            probe.course_id == active_entry_.warp_request.course_id) {
            saw_active_cutscene_ = true;
        }
        result.dialogue = dialogue_driver_.tick(delta_ms, adapter, fallback);
        if (evaluate_end_condition(active_entry_, probe, adapter, saw_active_cutscene_)) {
            state_ = PlaybackState::FadingOut;
            fade_elapsed_ms_ = 0;
        }
        return result;
    }

    if (state_ == PlaybackState::FadingOut) {
        fade_elapsed_ms_ += delta_ms;
        if (fade_elapsed_ms_ >= kFadeOutDurationMs) {
            sandbox::ISaveIsolationHost* host = save_host ? save_host : active_save_host_;
            ICinematicProfileHost* prof = profile_host ? profile_host : active_profile_host_;
            if (movie_mode_ && playlist_index_ + 1 < playlist_.size() && host) {
                playlist_index_++;
                std::string ignored;
                if (launch_entry_in_sandbox(playlist_[playlist_index_], last_sandbox_config_,
                                            *host, adapter, prof,
                                            /*keep_existing_sandbox=*/true, &ignored)) {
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
