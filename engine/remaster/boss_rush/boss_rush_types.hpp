// Shared data types and game/sandbox adapter interfaces for Boss Rush Mode.
// Pure C++20: no emulator or frontend headers.
#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace ntr::remaster::boss_rush {

enum class BossGame : uint8_t {
    PhantomHourglass,
    SpiritTracks,
};

enum class VictoryKind : uint8_t {
    BossHpZero,
    DeathFlag,
    HeartContainerSpawn,
    PhaseTransition,
};

enum class DifficultyPreset : uint8_t {
    Standard,
    ThreeHeartHero,
    GlassCannon,
    CurrentSaveLoadout,
    Custom,
};

enum class BossRushMode : uint8_t {
    FullPhGauntlet,
    FullStGauntlet,
    Practice,
};

enum class HealPolicy : uint8_t {
    Full,
    Half,
    None,
};

enum class BossOrder : uint8_t {
    Canonical,
    Shuffled,
};

enum class BossRushState : uint8_t {
    Idle,
    LoadingBoss,
    ActiveCombat,
    Paused,
    BossCleared,
    PlayerDead,
    GauntletComplete,
    Aborted,
};

struct WarpRequest {
    std::string scene;
    int room = 0;
    int entrance = 0;
    std::string sandbox_snapshot;
};

struct VictoryCondition {
    VictoryKind kind = VictoryKind::BossHpZero;
    std::string flag_key;
    int target_phase = 1;
};

struct ArenaResetState {
    bool reset_entities = true;
    bool refill_arena_ammo = true;
    std::string companion_state = "none";
    std::string vehicle_mode = "foot";
    std::string notes;
};

struct BossManifestEntry {
    std::string boss_id;
    std::string name;
    std::string dungeon;
    BossGame game = BossGame::PhantomHourglass;
    int order = 0;
    WarpRequest warp_request;
    std::vector<std::string> required_items;
    std::vector<std::string> optional_items;
    int recommended_hearts = 4;
    std::vector<std::string> intro_cutscene_skip_flags;
    VictoryCondition victory_condition;
    ArenaResetState arena_reset_state;
};

struct BossManifest {
    int schema_version = 1;
    BossGame game = BossGame::PhantomHourglass;
    std::string title;
    std::vector<BossManifestEntry> bosses;
};

struct BossRushConfig {
    BossRushMode mode = BossRushMode::FullPhGauntlet;
    DifficultyPreset preset = DifficultyPreset::Standard;
    std::string practice_boss_id;

    // Effective / Custom parameters
    int starting_hearts = 4;           // 3..16 (ignored when Standard uses recommended_hearts)
    float incoming_damage_mult = 1.0f; // 1x / 2x / 4x
    float sword_damage_mult = 1.0f;    // optional 1.5x toggle for Glass Cannon
    HealPolicy heal_between = HealPolicy::Full;
    int potion_count = 1;              // 0..2
    bool skip_intro_cutscenes = true;
    BossOrder order = BossOrder::Canonical;
    bool auto_supplement_required = true; // for CurrentSaveLoadout preset
    bool show_hud_overlay = true;
    uint32_t shuffle_seed = 0;

    // Builds a canonical config for a preset while preserving mode/game.
    static BossRushConfig for_preset(BossRushMode mode, DifficultyPreset preset);
};

// Player loadout snapshot applied before entering a boss arena.
struct BossLoadoutState {
    std::unordered_set<std::string> items;
    std::unordered_map<std::string, int> ammo;
    std::unordered_set<std::string> companions;
    std::unordered_set<std::string> flags;
    int max_quarter_hearts = 16;     // 4 hearts = 16 quarter-hearts
    int current_quarter_hearts = 16;
    int red_potions = 1;
    int ship_hp = 100;
    int max_ship_hp = 100;
    int train_hp = 100;
    int max_train_hp = 100;
    float sword_damage_mult = 1.0f;
    float incoming_damage_mult = 1.0f;
};

// Runtime telemetry sampled each native game tick by the victory/death detectors.
struct BossFrameTelemetry {
    bool in_boss_arena = false;
    bool boss_entity_present = false;
    int boss_hp = 100;
    int boss_max_hp = 100;
    int boss_phase = 1;
    bool death_flag_set = false;
    bool heart_container_spawned = false;
    bool phase_transition_triggered = false;
    int player_quarter_hearts = 16;
    int vehicle_hp = 100;
    bool is_vehicle_battle = false;
    bool is_loading_or_fading = false;
    bool is_cutscene_active = false;
    bool is_paused = false;
};

// Minimal game-state adapter interface (decoupled from any emulator core).
class IGameStateAdapter {
public:
    virtual ~IGameStateAdapter() = default;
    virtual BossGame game() const = 0;
    virtual BossLoadoutState read_loadout() const = 0;
    virtual void write_loadout(const BossLoadoutState& loadout) = 0;
    virtual void set_flag(const std::string& flag_key, bool value) = 0;
    virtual bool get_flag(const std::string& flag_key) const = 0;
    virtual BossFrameTelemetry sample_telemetry(const BossManifestEntry& boss) const = 0;
    virtual void apply_arena_reset(const ArenaResetState& reset) = 0;
};

// Minimal sandbox session interface ensuring real SRAM is never modified.
class ISandboxSession {
public:
    virtual ~ISandboxSession() = default;
    virtual bool enter_sandbox(BossGame game) = 0;
    virtual void exit_sandbox() = 0;
    virtual bool is_active() const = 0;
    virtual void set_ra_hardcore_suppressed(bool suppressed) = 0;
    virtual bool is_ra_hardcore_suppressed() const = 0;
    virtual bool warp_to(const WarpRequest& request) = 0;
    virtual bool is_warp_complete() const = 0;
};

const char* boss_game_code(BossGame game);
const char* victory_kind_name(VictoryKind kind);
const char* difficulty_preset_name(DifficultyPreset preset);
const char* boss_rush_mode_name(BossRushMode mode);
const char* heal_policy_name(HealPolicy policy);
const char* boss_order_name(BossOrder order);

bool parse_boss_game(const std::string& text, BossGame& out);
bool parse_victory_kind(const std::string& text, VictoryKind& out);

}  // namespace ntr::remaster::boss_rush
