// Minimal runtime-hook contract shared by SandboxSession, Theater Mode, and future modes (Boss Rush).
// Pure C++20: zero melonDS, SDL, or OpenGL includes.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace ntr::remaster::hooks {

enum class GameId : uint8_t {
    PhantomHourglass = 0,
    SpiritTracks = 1,
};

inline const char* game_id_code(GameId id) {
    return id == GameId::PhantomHourglass ? "ph" : "st";
}

struct WarpRequest {
    int32_t course_id = -1;
    int32_t map_id = 0;
    int32_t entrance_id = 0;
    uint32_t fade_mode = 0;  // 0 = default game fade, 1 = cut, 2 = smooth black fade
};

struct FlagPatch {
    uint32_t flag_id = 0;
    bool value = true;
};

struct InventoryPatch {
    uint32_t item_id = 0;
    int32_t quantity = 1;
    bool equipped = false;
};

using FlagPatchList = std::vector<FlagPatch>;
using InventoryPatchList = std::vector<InventoryPatch>;

enum class DialogueBoxState : uint8_t {
    Inactive = 0,
    Printing = 1,
    WaitingForAdvance = 2,
    ChoiceMenuActive = 3,
};

struct DialogueSnapshot {
    DialogueBoxState state = DialogueBoxState::Inactive;
    uint32_t char_count = 0;
    uint32_t choice_count = 0;
    int32_t selected_choice = 0;
};

struct CutsceneProbe {
    bool in_cutscene = false;
    int32_t course_id = -1;
    int32_t map_id = -1;
    uint32_t cutscene_id = 0;
    uint32_t end_flag_id = 0;
    bool end_flag_set = false;
    bool player_has_control = false;
};

// Abstract adapter implemented per game (PH / ST) over the runtime memory bridge.
class IGameStateAdapter {
public:
    virtual ~IGameStateAdapter() = default;

    virtual GameId game_id() const = 0;

    virtual bool RequestSceneWarp(const WarpRequest& request) = 0;
    virtual bool SetFlag(uint32_t flag_id, bool value) = 0;
    virtual bool ReadFlag(uint32_t flag_id) const = 0;
    virtual bool SetInventory(const InventoryPatch& patch) = 0;

    virtual DialogueSnapshot ReadDialogue() const = 0;
    virtual bool SelectDialogueChoice(int32_t choice_index) = 0;
    virtual bool AdvanceDialogue() = 0;

    virtual CutsceneProbe ProbeCutscene() const = 0;
};

// Optional host callback for deterministic button/touch advance when native dialogue hooks are unavailable.
class IInputPulseFallback {
public:
    virtual ~IInputPulseFallback() = default;
    virtual void pulse_confirm() = 0;
    virtual void pulse_choice_index(int32_t choice_index, int32_t choice_count) = 0;
};

}  // namespace ntr::remaster::hooks
