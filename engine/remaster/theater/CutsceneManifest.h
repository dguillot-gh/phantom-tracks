// Cutscene manifest schema, zero-dependency JSON loader, and validator for Theater Mode.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "../hooks/GameStateAdapter.h"

namespace ntr::remaster::theater {

enum class PlaybackMode : uint8_t {
    NativeWarpFlag = 0,   // NATIVE_WARP_FLAG
    SandboxSnapshot = 1,  // SANDBOX_SNAPSHOT
};

enum class EndConditionType : uint8_t {
    CutsceneFlagClear = 0,  // CUTSCENE_FLAG_CLEAR
    PlayerControl = 1,      // PLAYER_CONTROL
    SceneTransition = 2,    // SCENE_TRANSITION
};

struct EndCondition {
    EndConditionType type = EndConditionType::PlayerControl;
    uint32_t flag_id = 0;
    int32_t target_course_id = -1;
};

struct DialogueScript {
    // Ordered list of canonical choice indices injected when choice menus appear.
    std::vector<int32_t> choices;
};

struct CutsceneEntry {
    std::string id;
    hooks::GameId game = hooks::GameId::PhantomHourglass;
    std::string title;
    std::string chapter;  // e.g. Intro, Temples, Story Beats, Boss Intros, Ending/Credits
    int spoiler_tier = 0;  // 0 = safe, 1 = early, 2 = mid, 3 = endgame
    uint32_t unlock_flag = 0;
    PlaybackMode playback_mode = PlaybackMode::NativeWarpFlag;
    hooks::WarpRequest warp_request{};
    hooks::FlagPatchList required_flags;
    EndCondition end_condition{};
    DialogueScript dialogue_script{};
    std::string snapshot_file;  // Optional relative .ptsnap path for SANDBOX_SNAPSHOT
};

struct CutsceneManifest {
    int schema_version = 1;
    hooks::GameId game = hooks::GameId::PhantomHourglass;
    std::vector<CutsceneEntry> cutscenes;

    const CutsceneEntry* find_by_id(const std::string& id) const;
    std::vector<std::string> chapters() const;
    std::vector<const CutsceneEntry*> entries_in_chapter(const std::string& chapter) const;
};

const char* playback_mode_name(PlaybackMode mode);
const char* end_condition_type_name(EndConditionType type);

bool load_cutscene_manifest_json(const std::string& json_text,
                                 CutsceneManifest& out,
                                 std::string* error = nullptr);

bool load_cutscene_manifest_file(const std::filesystem::path& path,
                                 CutsceneManifest& out,
                                 std::string* error = nullptr);

bool validate_cutscene_manifest(const CutsceneManifest& manifest,
                                std::vector<std::string>& errors);

}  // namespace ntr::remaster::theater
