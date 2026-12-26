// Automated cutscene dialogue and canonical choice driver for Theater Mode.
// Detects text-printing vs waiting-for-advance vs choice-menu-active states,
// paces advances by reading speed (base_delay_ms + chars * ms_per_char),
// injects canonical choices via native hook or deterministic input-pulse fallback,
// prevents multi-frame double-skips via AwaitingBoxDismiss, and yields cleanly on user input.
#pragma once

#include <cstdint>

#include "CutsceneManifest.h"

namespace ntr::remaster::theater {

enum class AutoDialogueSpeed : uint8_t {
    Manual = 0,   // OFF: player advances manually
    Slow = 1,
    Normal = 2,
    Fast = 3,
    Instant = 4,
};

const char* auto_dialogue_speed_name(AutoDialogueSpeed speed);

struct DialogueTiming {
    uint32_t base_delay_ms = 0;
    uint32_t ms_per_char = 0;
    uint32_t choice_delay_ms = 0;
};

DialogueTiming timing_for_speed(AutoDialogueSpeed speed);

enum class DriverState : uint8_t {
    Idle = 0,
    WaitingForTextFinish = 1,
    ReadingDelay = 2,
    ChoiceDelay = 3,
    AwaitingBoxDismiss = 4,
    ManualOverride = 5,
};

struct DriverStepResult {
    bool advanced_dialogue = false;
    bool selected_choice = false;
    bool used_fallback_pulse = false;
    int32_t choice_index = -1;
};

class CutsceneDialogueDriver {
public:
    CutsceneDialogueDriver() = default;

    AutoDialogueSpeed speed() const { return speed_; }
    void set_speed(AutoDialogueSpeed speed);

    DriverState state() const { return state_; }
    bool manual_override() const { return state_ == DriverState::ManualOverride; }
    size_t choice_cursor() const { return choice_cursor_; }
    uint32_t elapsed_delay_ms() const { return elapsed_ms_; }
    uint32_t target_delay_ms() const { return target_delay_ms_; }

    // Reset state machine for a new cutscene playback.
    void reset(const DialogueScript& script);

    // Call when the user manually taps or presses confirm during playback.
    // - take_manual_control == true: releases automation so player controls dialogue until resumed.
    // - take_manual_control == false: advances the current waiting box immediately and stays in auto mode.
    bool notify_user_input(bool take_manual_control = true,
                           hooks::IGameStateAdapter* adapter = nullptr,
                           hooks::IInputPulseFallback* fallback = nullptr);

    // Clear manual override (e.g., player toggles Auto-Dialogue back ON in the overlay).
    void resume_auto();

    // Advance the driver by delta_ms using the current dialogue snapshot.
    DriverStepResult tick(uint32_t delta_ms,
                          hooks::IGameStateAdapter& adapter,
                          hooks::IInputPulseFallback* fallback = nullptr);

private:
    uint32_t compute_read_delay_ms(uint32_t char_count) const;
    int32_t peek_canonical_choice(uint32_t choice_count) const;

    AutoDialogueSpeed speed_ = AutoDialogueSpeed::Normal;
    DialogueScript script_{};
    DriverState state_ = DriverState::Idle;
    size_t choice_cursor_ = 0;
    uint32_t elapsed_ms_ = 0;
    uint32_t target_delay_ms_ = 0;
    hooks::DialogueBoxState last_box_state_ = hooks::DialogueBoxState::Inactive;
    hooks::DialogueBoxState dismissed_state_ = hooks::DialogueBoxState::Inactive;
    uint32_t dismissed_char_count_ = 0;
};

}  // namespace ntr::remaster::theater
