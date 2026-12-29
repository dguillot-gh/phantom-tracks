// Spirit Tracks: Link's outfit override (As in the story / Green clothes / Engineer's uniform).
// Hooks Inventory::HasRecruitUniform() as an `after` hook (games/st/frontend/config/<release>/hooks.txt)
// and changes the return value ONLY for verified visual/model/driver callers without ever writing to
// Inventory::mFlags or Inventory::mUnk_12, leaving the save data untouched.
#pragma once

#include <cstdint>
#include <string>

namespace st::outfit {

// Menu / settings choice for Link's outfit. Default is Story (0), which always returns the game's own answer.
// Note on Spirit Tracks naming:
//   HasRecruitUniform() == true  -> Hyrule Recruit's Uniform (green clothes: green.bin/nsbtx, Train/driver/green.nsbtx)
//   HasRecruitUniform() == false -> Royal Engineer's Uniform (blue uniform: loco.bin/nsbtx, Train/driver/deep_blue.nsbtx)
enum class Mode : int {
    Story = 0,
    Green = 1,
    Uniform = 2,
};

// Classification of Inventory::HasRecruitUniform() callers by return address (LR).
// Only visual/model/driver callers may be overridden; dialogue, inventory UI, storyboard/event,
// and unknown callers always keep the game's true answer.
enum class Caller : int {
    Unknown = 0,
    PlayerModel,      // ov000 model/texture/render-state loaders (green.bin/nsbtx vs loco.bin/nsbtx)
    PlayerLandIcon,   // ov031 PlayerLinkActor::func_ov031_020dccbc (Link's on-foot sprite/icon)
    TrainDriver,      // ov001 UnkStruct_027e0d00::func_ov001_020bf768 & ov026 UnkStruct_027e0ce0_38 ctor
    InventoryUi,      // ov002 002_Collect (Collection / inventory screen)
    DialogueOrEvent,  // ov062 ActorUnkNICO, ov088 ActorUnkDMCH, ov006 006_Paint, ov011 011_WorldMap
};

// Pure decision rule: given the setting, whether the save owns and wears the recruit uniform,
// which caller asked, and whether a story outfit-change cutscene is active, returns the boolean
// answer for HasRecruitUniform(). "Story" always returns the game's own answer (owns && wears).
inline bool resolve(Mode setting, bool owns, bool wears, Caller caller, bool in_change_cutscene = false) {
    const bool game_answer = owns && wears;
    if (setting == Mode::Story || in_change_cutscene) return game_answer;
    switch (caller) {
        case Caller::PlayerModel:
        case Caller::PlayerLandIcon:
        case Caller::TrainDriver:
            return setting == Mode::Green;
        case Caller::InventoryUi:
        case Caller::DialogueOrEvent:
        case Caller::Unknown:
            return game_answer;
    }
    return game_answer;
}

// Parse settings.ini value for link_outfit. Missing, empty, or unknown words default to Mode::Story.
inline Mode parse_setting(const std::string& v) {
    if (v == "green" || v == "1") return Mode::Green;
    if (v == "uniform" || v == "2") return Mode::Uniform;
    return Mode::Story;
}

// Canonical settings.ini word for a Mode.
inline const char* setting_name(Mode m) {
    switch (m) {
        case Mode::Green: return "green";
        case Mode::Uniform: return "uniform";
        case Mode::Story:
        default: return "story";
    }
}

inline Mode from_index(int index) {
    if (index == 1) return Mode::Green;
    if (index == 2) return Mode::Uniform;
    return Mode::Story;
}

inline int to_index(Mode m) { return static_cast<int>(m); }

// True when this Spirit Tracks ROM release has verified HasRecruitUniform() and caller addresses.
// Releases without known addresses return false so the menu row is greyed out.
bool usable(const std::string& game_code, int revision = 0);

// Select the active ROM release's caller return-address table (clears to unsupported on unknown releases).
bool set_release(const std::string& game_code, int revision = 0);

// Set / read the active outfit mode (lock-free atomic; safe across UI and game threads).
void set_mode(Mode m);
Mode mode();

// Classify a guest return address (LR, with or without Thumb bit 0) against the active release's table.
Caller classify_lr(uint32_t lr);

}  // namespace st::outfit
