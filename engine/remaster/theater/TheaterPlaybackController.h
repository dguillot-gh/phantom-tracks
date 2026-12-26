// Hybrid Theater Mode playback controller.
// Coordinates SandboxSession isolation, live CinematicProfile visual/audio remaster overrides,
// CutsceneDialogueDriver automation, end-condition auto-exit detection, Movie Mode playlists
// (keeping one continuous sandbox without flapping SRAM or RA Hardcore), and overlay state.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "../sandbox/SandboxSession.h"
#include "CutsceneDialogueDriver.h"
#include "CutsceneManifest.h"
#include "TheaterUnlockTracker.h"

namespace ntr::remaster::theater {

struct CinematicProfile {
    bool enabled = true;
    bool single_screen = true;
    bool widescreen = true;
    bool texture_upscale = true;
    bool post_fx = true;
    bool audio_remaster = true;
    uint32_t audio_sample_rate_hz = 48000;  // 48000 or 96000
    bool hide_gameplay_hud = true;
};

// Host hook to apply/restore live visual, audio, and HUD overrides during Theater playback.
class ICinematicProfileHost {
public:
    virtual ~ICinematicProfileHost() = default;
    // Apply the cinematic profile and return a restore callback that reverts exact user settings.
    virtual sandbox::SettingsSnapshot apply_profile(const CinematicProfile& profile) = 0;
};

enum class PlaybackState : uint8_t {
    Menu = 0,
    Playing = 1,
    Paused = 2,
    FadingOut = 3,
};

struct TheaterTickResult {
    bool entered_next_cutscene = false;
    bool exited_to_menu = false;
    DriverStepResult dialogue{};
};

class TheaterPlaybackController {
public:
    static constexpr uint32_t kFadeOutDurationMs = 500;
    static constexpr uint32_t kOverlayTimeoutMs = 3000;

    TheaterPlaybackController() = default;

    PlaybackState state() const { return state_; }
    bool movie_mode() const { return movie_mode_; }
    bool is_playing_or_paused() const {
        return state_ == PlaybackState::Playing || state_ == PlaybackState::Paused;
    }
    // Host loop checks this to pause guest frame stepping while paused in Theater Mode.
    bool is_emulation_paused() const { return state_ == PlaybackState::Paused; }
    const CutsceneEntry* active_entry() const {
        return has_active_entry_ ? &active_entry_ : nullptr;
    }
    size_t playlist_index() const { return playlist_index_; }
    size_t playlist_size() const { return playlist_.size(); }

    const CinematicProfile& cinematic_profile() const { return cinematic_profile_; }
    void set_cinematic_profile(const CinematicProfile& profile) { cinematic_profile_ = profile; }

    CutsceneDialogueDriver& dialogue_driver() { return dialogue_driver_; }
    const CutsceneDialogueDriver& dialogue_driver() const { return dialogue_driver_; }

    const sandbox::SandboxSession& sandbox() const { return sandbox_; }

    bool overlay_visible() const { return overlay_remaining_ms_ > 0 || state_ == PlaybackState::Paused; }
    void notify_overlay_activity();

    // Play a single cutscene entry inside a fresh crash-safe sandbox session.
    bool play_entry(const CutsceneEntry& entry,
                    const sandbox::SandboxConfig& base_sandbox_config,
                    sandbox::ISaveIsolationHost& save_host,
                    hooks::IGameStateAdapter& adapter,
                    ICinematicProfileHost* profile_host = nullptr,
                    std::string* error = nullptr);

    // Start "Play All / Movie Mode" over unlocked entries in manifest order.
    bool start_movie_mode(const CutsceneManifest& manifest,
                          const TheaterUnlockTracker& tracker,
                          const sandbox::SandboxConfig& base_sandbox_config,
                          sandbox::ISaveIsolationHost& save_host,
                          hooks::IGameStateAdapter& adapter,
                          ICinematicProfileHost* profile_host = nullptr,
                          std::string* error = nullptr);

    void toggle_pause();
    void skip_current();
    void exit_to_menu();

    // Frame tick while in Theater Mode. Uses the save_host/profile_host registered at start
    // (optional overrides may still be supplied for backwards compatibility).
    TheaterTickResult tick(uint32_t delta_ms,
                           hooks::IGameStateAdapter& adapter,
                           hooks::IInputPulseFallback* fallback = nullptr,
                           sandbox::ISaveIsolationHost* save_host = nullptr,
                           ICinematicProfileHost* profile_host = nullptr);

    static bool evaluate_end_condition(const CutsceneEntry& entry,
                                       const hooks::CutsceneProbe& probe,
                                       const hooks::IGameStateAdapter& adapter,
                                       bool saw_active_cutscene);

private:
    bool launch_entry_in_sandbox(const CutsceneEntry& entry,
                                 const sandbox::SandboxConfig& base_sandbox_config,
                                 sandbox::ISaveIsolationHost& save_host,
                                 hooks::IGameStateAdapter& adapter,
                                 ICinematicProfileHost* profile_host,
                                 bool keep_existing_sandbox,
                                 std::string* error);

    PlaybackState state_ = PlaybackState::Menu;
    bool movie_mode_ = false;
    bool has_active_entry_ = false;
    CutsceneEntry active_entry_{};
    std::vector<CutsceneEntry> playlist_;
    size_t playlist_index_ = 0;

    bool saw_active_cutscene_ = false;
    uint32_t fade_elapsed_ms_ = 0;
    uint32_t overlay_remaining_ms_ = 0;

    CinematicProfile cinematic_profile_{};
    CutsceneDialogueDriver dialogue_driver_{};
    sandbox::SandboxSession sandbox_{};
    sandbox::SandboxConfig last_sandbox_config_{};
    sandbox::ISaveIsolationHost* active_save_host_ = nullptr;
    ICinematicProfileHost* active_profile_host_ = nullptr;
};

}  // namespace ntr::remaster::theater
