// Hidden levels (Game tab, off until entered): the E3 demo scenes in Spirit Tracks and the unused test dungeon in
// Phantom Hourglass. Entering saves a return state (memory + hidden_return.state, outside the player's 12 slots),
// turns SaveSink's sandbox on, then warps. Leaving (menu, Game Over, quit, or next start after a crash) loads the
// return state first, discards any pending dirty save, then turns the sandbox off so no write can reach the real save.
//
// No SDL, OpenGL or runtime needed: engine/tests/test_hidden_levels.cpp exercises the full state machine and SaveSink.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "save_sink.hpp"

namespace ntr {

enum class MenuGame;  // menu_model.hpp

namespace hidden_levels {

enum class LevelId : int {
    StE3Dungeon = 0,  // ST scene 82 "e3_dungeon", room 0, spawn 0 (on foot)
    StE3Boss    = 1,  // ST scene 83 "e3_boss",    room 0, spawn 0 (on foot)
    StE3Train   = 2,  // ST scene 81 "e3_train",   room 0, spawn 0 (on the train)
    StE3Tunnel  = 3,  // ST scene 85 "e3_smount",  room 0, spawn 0 (on the train)
    PhTestDngn  = 4,  // PH course 58 "player_dngn", map 0, entrance 0 (through a door)
    Count       = 5
};

enum class EntryMode { Foot, Train, Door };

struct LevelSpec {
    LevelId id;
    bool is_ph;          // true: Phantom Hourglass; false: Spirit Tracks
    const char* key;     // menu_model / menu_manifest / MenuRows key
    int scene_id;        // course/scene index
    const char* scene_name;
    int room;
    int spawn;
    EntryMode mode;
    const char* label_en;
    const char* label_es;
    const char* help_en;
    const char* help_es;
};

constexpr int kLevelCount = int(LevelId::Count);

// The static table of supported hidden levels (5 total: 4 ST, 1 PH). Multiplayer arenas are excluded.
const LevelSpec& level_spec(LevelId id);
const LevelSpec* find_by_key(const char* key);
std::vector<LevelId> levels_for_game(bool is_ph);

// Confirmation question shown before entering any hidden level.
std::string confirm_question();
std::string confirm_verb();
std::string go_through_door_message();

// Builds the bitmask of available levels for the active ROM release.
// Untried releases (release_verified == false) get 0 so every level is greyed out.
uint8_t available_mask(bool is_ph, bool release_verified, const std::function<bool(const char*)>& scene_exists);

struct AvailabilityContext {
    bool is_ph = true;
    bool in_scene = false;        // false on title screen / file select
    bool on_train = false;        // ST only: true when driving the train
    bool dev_sandbox = false;     // true when the developer sandbox is already active
    uint8_t avail_mask = 0;       // bit (1u << int(LevelId)) set when the active ROM's scene list has the scene
};

// Empty string if the level can be entered right now; otherwise the translated reason it is greyed out.
std::string unavailable_reason(LevelId id, const AvailabilityContext& ctx);

enum class Phase {
    Idle,          // Normal play.
    SavingReturn,  // Step 1: waiting for pre-entry save state before turning sandbox on or warping.
    Armed,         // PH only: return state saved, sandbox ON, warp armed ("Go through any door").
    Inside,        // Playing inside the hidden level. Sandbox ON.
    Restoring,     // Leaving: loading return state while sandbox stays ON; sandbox exits after load completes.
};

enum class LeaveReason { None, Menu, GameOver, Quit, CrashRecovery };

// Plain state machine for entering and leaving hidden levels safely on top of main's SaveSink.
class Session {
public:
    struct Callbacks {
        std::function<void()> flush_real_save;
        std::function<void()> request_save_state;
        std::function<void(const std::vector<uint8_t>&)> request_load_state;
        std::function<void()> discard_dirty_save;
        std::function<bool(const std::filesystem::path&, const std::vector<uint8_t>&)> write_file;
        std::function<std::vector<uint8_t>(const std::filesystem::path&)> read_file;
        std::function<void(const std::filesystem::path&)> remove_file;
        std::function<void(int scene, int room, int spawn)> arm_warp;
        std::function<void(int scene, int room, int spawn)> go_warp;
        std::function<void()> disarm_warp;
        std::function<void(bool sandbox_on)> on_sandbox_changed;
        std::function<void(const std::string& msg)> on_message;
        std::function<void()> on_quit_ready;
    };

    Session(std::filesystem::path state_dir, SaveSink* sink, Callbacks cb);

    Phase phase() const { return phase_; }
    LevelId current_level() const { return level_; }
    LeaveReason leave_reason() const { return leave_reason_; }

    // True while entering, armed, inside, or restoring (anything other than Idle).
    bool active() const { return phase_ != Phase::Idle; }
    // True once the sandbox is on (Armed, Inside, or Restoring).
    bool is_protected() const { return phase_ == Phase::Armed || phase_ == Phase::Inside || phase_ == Phase::Restoring; }
    // Menu shows "Leave the hidden level" whenever the player can leave (Armed or Inside).
    bool can_leave() const { return phase_ == Phase::Armed || phase_ == Phase::Inside; }

    // Safety gates while in a hidden level:
    // - Player save state slots (1-12), autosaves, and resume.state must never be written.
    // - Trophies/achievements and the play clock must not advance.
    bool blocks_slot_save() const { return active(); }
    bool blocks_autosave() const { return active(); }
    bool blocks_resume_save() const { return active(); }
    bool blocks_achievements_and_clock() const { return is_protected(); }

    const std::filesystem::path& return_state_path() const { return state_file_; }
    const std::filesystem::path& return_hdtext_path() const { return hdtext_file_; }
    bool has_crash_recovery() const;

    // Step 1 -> SavingReturn: requests a pre-entry save state. Does NOT turn on sandbox or warp yet.
    bool begin_enter(LevelId id);

    // Step 2 -> Armed (PH) or Inside (ST): receives the captured save state.
    // If `state` is empty or writing `hidden_return.state` fails, stays Idle without enabling sandbox or warping.
    bool on_return_state_saved(std::vector<uint8_t> state, const std::vector<uint8_t>& hdtext = {});

    // PH: called when the current course changes; transitions Armed -> Inside once Link enters the target course.
    void on_scene_changed(int scene_id);

    // Step 4 -> Restoring: disarms any warp and requests loading the return state while keeping sandbox ON.
    bool begin_leave(LeaveReason reason);

    // Startup crash recovery: if hidden_return.state is present from a crash inside a hidden level,
    // turns sandbox ON immediately and loads the saved return state.
    bool begin_crash_recovery();

    // Completes leaving: discards any dirty save, turns sandbox OFF, removes hidden_return.state, returns to Idle.
    // Returns true if the load succeeded and SaveSink confirmed the real save file is unchanged.
    bool on_return_state_loaded(bool ok, std::string* detail_out = nullptr);

private:
    void cleanup_return_files();

    std::filesystem::path state_file_;
    std::filesystem::path hdtext_file_;
    SaveSink* sink_ = nullptr;
    Callbacks cb_;
    Phase phase_ = Phase::Idle;
    LevelId level_ = LevelId::Count;
    LeaveReason leave_reason_ = LeaveReason::None;
    std::vector<uint8_t> return_state_;
};

}  // namespace hidden_levels
}  // namespace ntr
