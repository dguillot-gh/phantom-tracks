#include "CutsceneDialogueDriver.h"

#include <algorithm>

namespace ntr::remaster::theater {

const char* auto_dialogue_speed_name(AutoDialogueSpeed speed) {
    switch (speed) {
        case AutoDialogueSpeed::Manual: return "Manual";
        case AutoDialogueSpeed::Slow: return "Slow";
        case AutoDialogueSpeed::Normal: return "Normal";
        case AutoDialogueSpeed::Fast: return "Fast";
        case AutoDialogueSpeed::Instant: return "Instant";
    }
    return "Normal";
}

DialogueTiming timing_for_speed(AutoDialogueSpeed speed) {
    switch (speed) {
        case AutoDialogueSpeed::Manual: return {0, 0, 0};
        case AutoDialogueSpeed::Slow: return {1400, 65, 900};
        case AutoDialogueSpeed::Normal: return {900, 40, 550};
        case AutoDialogueSpeed::Fast: return {450, 18, 250};
        case AutoDialogueSpeed::Instant: return {0, 0, 0};
    }
    return {900, 40, 550};
}

void CutsceneDialogueDriver::set_speed(AutoDialogueSpeed speed) {
    speed_ = speed;
    if (speed_ == AutoDialogueSpeed::Manual) {
        state_ = DriverState::Idle;
        elapsed_ms_ = 0;
        target_delay_ms_ = 0;
    } else if (state_ == DriverState::ManualOverride) {
        resume_auto();
    }
}

void CutsceneDialogueDriver::reset(const DialogueScript& script) {
    script_ = script;
    state_ = DriverState::Idle;
    choice_cursor_ = 0;
    elapsed_ms_ = 0;
    target_delay_ms_ = 0;
    last_box_state_ = hooks::DialogueBoxState::Inactive;
}

void CutsceneDialogueDriver::notify_user_input(bool take_manual_control) {
    if (take_manual_control) {
        state_ = DriverState::ManualOverride;
    } else {
        state_ = DriverState::Idle;
    }
    elapsed_ms_ = 0;
    target_delay_ms_ = 0;
}

void CutsceneDialogueDriver::resume_auto() {
    if (state_ == DriverState::ManualOverride) {
        state_ = DriverState::Idle;
        elapsed_ms_ = 0;
        target_delay_ms_ = 0;
    }
}

uint32_t CutsceneDialogueDriver::compute_read_delay_ms(uint32_t char_count) const {
    const DialogueTiming t = timing_for_speed(speed_);
    return t.base_delay_ms + char_count * t.ms_per_char;
}

int32_t CutsceneDialogueDriver::next_canonical_choice(uint32_t choice_count) {
    int32_t chosen = 0;
    if (choice_cursor_ < script_.choices.size()) {
        chosen = script_.choices[choice_cursor_++];
    }
    if (choice_count > 0) {
        chosen = std::clamp<int32_t>(chosen, 0, static_cast<int32_t>(choice_count) - 1);
    } else {
        chosen = std::max<int32_t>(chosen, 0);
    }
    return chosen;
}

DriverStepResult CutsceneDialogueDriver::tick(uint32_t delta_ms,
                                              hooks::IGameStateAdapter& adapter,
                                              hooks::IInputPulseFallback* fallback) {
    DriverStepResult out{};
    if (speed_ == AutoDialogueSpeed::Manual || state_ == DriverState::ManualOverride) {
        return out;
    }

    const hooks::DialogueSnapshot snap = adapter.ReadDialogue();
    const bool box_changed = (snap.state != last_box_state_);
    last_box_state_ = snap.state;

    switch (snap.state) {
        case hooks::DialogueBoxState::Inactive:
            state_ = DriverState::Idle;
            elapsed_ms_ = 0;
            target_delay_ms_ = 0;
            return out;

        case hooks::DialogueBoxState::Printing:
            state_ = DriverState::WaitingForTextFinish;
            elapsed_ms_ = 0;
            target_delay_ms_ = 0;
            return out;

        case hooks::DialogueBoxState::WaitingForAdvance: {
            if (state_ != DriverState::ReadingDelay || box_changed) {
                state_ = DriverState::ReadingDelay;
                elapsed_ms_ = 0;
                target_delay_ms_ = compute_read_delay_ms(snap.char_count);
            } else {
                elapsed_ms_ += delta_ms;
            }

            if (elapsed_ms_ >= target_delay_ms_) {
                if (adapter.AdvanceDialogue()) {
                    out.advanced_dialogue = true;
                } else if (fallback) {
                    fallback->pulse_confirm();
                    out.advanced_dialogue = true;
                    out.used_fallback_pulse = true;
                }
                state_ = DriverState::Idle;
                elapsed_ms_ = 0;
                target_delay_ms_ = 0;
            }
            return out;
        }

        case hooks::DialogueBoxState::ChoiceMenuActive: {
            const DialogueTiming t = timing_for_speed(speed_);
            if (state_ != DriverState::ChoiceDelay || box_changed) {
                state_ = DriverState::ChoiceDelay;
                elapsed_ms_ = 0;
                target_delay_ms_ = t.choice_delay_ms;
            } else {
                elapsed_ms_ += delta_ms;
            }

            if (elapsed_ms_ >= target_delay_ms_) {
                const int32_t chosen = next_canonical_choice(snap.choice_count);
                out.choice_index = chosen;
                if (adapter.SelectDialogueChoice(chosen)) {
                    adapter.AdvanceDialogue();
                    out.selected_choice = true;
                    out.advanced_dialogue = true;
                } else if (fallback) {
                    fallback->pulse_choice_index(chosen, static_cast<int32_t>(snap.choice_count));
                    fallback->pulse_confirm();
                    out.selected_choice = true;
                    out.advanced_dialogue = true;
                    out.used_fallback_pulse = true;
                }
                state_ = DriverState::Idle;
                elapsed_ms_ = 0;
                target_delay_ms_ = 0;
            }
            return out;
        }
    }

    return out;
}

}  // namespace ntr::remaster::theater
