// Spirit Tracks Boss Rush guest-memory adapter (USA BKIE & Europe BKIP).
// Uses verified DTCM addresses from games/st/frontend/src/st_hooks.hpp & st_showcase.hpp.
#pragma once

#include <cstdint>
#include <functional>
#include <span>
#include <string>

#include "boss_rush_types.hpp"

namespace st::boss_rush {

using Peek32 = std::function<uint32_t(uint32_t)>;
using Poke32 = std::function<bool(uint32_t, uint32_t)>;

// Verified ST DTCM addresses (identical across USA BKIE and Europe BKIP; see st_hooks.hpp).
constexpr uint32_t kSceneState  = 0x027E09A4u;  // EntranceInfo* -> +0 scene, +0x0A room
constexpr uint32_t kAdventure   = 0x027E09B8u;  // +0x14 story flags u32[32]
constexpr uint32_t kPlayerState = 0x027E0CE0u;  // +0x00 health (u8), +0x01 max (u8), +0x28 ItemManager*, +0x34 TrackState*
constexpr uint32_t kPlayerLink  = 0x027E0D34u;  // +0x00 PlayerLinkActor*

// PlayerState offsets (st_showcase.hpp)
constexpr uint32_t kPsHealth      = 0x00u;  // u8 quarter-hearts
constexpr uint32_t kPsHealthMax   = 0x01u;  // u8 quarter-hearts
constexpr uint32_t kPsItemManager = 0x28u;  // ItemManager* (course twin)
constexpr uint32_t kPsItemMgrAdv  = 0x2Cu;  // ItemManager* (adventure twin)
constexpr uint32_t kPsTracks      = 0x34u;  // TrackState* (train hearts)

// ItemManager offsets (st_showcase.hpp)
constexpr uint32_t kImFlags0  = 0x08u;  // u32 (bits 0..5 = Whirlwind..Sand Wand, bit 23 = Flute)
constexpr uint32_t kImFlags1  = 0x0Cu;  // u32
constexpr uint32_t kImArrows  = 0x1Au;  // u8
constexpr uint32_t kImBombs   = 0x1Bu;  // u8
constexpr uint32_t kImPotion1 = 0x1Cu;  // u8 (1 = Red Potion)
constexpr uint32_t kImPotion2 = 0x1Du;  // u8

// TrackState offsets (*(kPlayerState + 0x34))
constexpr uint32_t kTrainHeartsMax = 0x24u;  // u32 (4..8)
constexpr uint32_t kTrainHearts    = 0x28u;  // u32

constexpr int kMinStableInGameFrames = 60;

struct StBossDefeatSpec {
    const char* boss_id;
    const char* label;
    const char* scene_name;
    int story_word;   // index into kAdventure + 0x14 (u32[32]), -1 if stage-transition or unverified
    int story_bit;    // bit 0..31, -1 if stage-transition or unverified
    bool verified;    // false until confirmed with ST Dev Flag Diff in-game
};

std::span<const StBossDefeatSpec> all_bosses();
const StBossDefeatSpec* find_boss_defeat_spec(const std::string& boss_id);

class StBossStateAdapter final : public ntr::remaster::boss_rush::IGameStateAdapter {
public:
    StBossStateAdapter() = default;

    void set_memory_callbacks(Peek32 peek32, Poke32 poke32) {
        peek32_ = std::move(peek32);
        poke32_ = std::move(poke32);
    }

    void set_scene_resolver(std::function<int(const std::string&)> resolver) {
        resolve_scene_ = std::move(resolver);
    }

    void set_in_game_callback(std::function<bool()> cb) { is_adventure_mode_ = std::move(cb); }
    void set_host_paused(bool paused) { host_paused_ = paused; }
    void set_log_callback(std::function<void(const std::string&)> cb) { log_cb_ = std::move(cb); }

    void reset_trackers();
    void reset_in_game_tracker();

    bool is_in_game_for_course(int current_course);
    bool clear_boss_defeated_flag(const std::string& boss_id);
    void reapply_health() const;
    void apply_extra_damage(int extra_quarter_hearts) const;

    ntr::remaster::boss_rush::BossGame game() const override {
        return ntr::remaster::boss_rush::BossGame::SpiritTracks;
    }
    ntr::remaster::boss_rush::BossLoadoutState read_loadout() const override;
    void write_loadout(const ntr::remaster::boss_rush::BossLoadoutState& loadout) override;
    void set_flag(const std::string& flag_key, bool value) override;
    bool get_flag(const std::string& flag_key) const override;
    ntr::remaster::boss_rush::BossFrameTelemetry sample_telemetry(
        const ntr::remaster::boss_rush::BossManifestEntry& boss) const override;
    void apply_arena_reset(const ntr::remaster::boss_rush::ArenaResetState& reset) override;

private:
    bool can_access_ram() const { return static_cast<bool>(peek32_); }
    uint8_t read8(uint32_t addr) const;
    bool write8(uint32_t addr, uint8_t val) const;
    int read_scene() const;

    bool host_paused_ = false;
    Peek32 peek32_;
    Poke32 poke32_;
    std::function<int(const std::string&)> resolve_scene_;
    std::function<bool()> is_adventure_mode_;
    std::function<void(const std::string&)> log_cb_;
    mutable ntr::remaster::boss_rush::BossLoadoutState mirror_;
    mutable int prev_scene_ = -1;
    mutable bool have_prev_ = false;
    mutable uint32_t prev_story_[32]{};
    int stable_course_ = -1;
    int stable_course_frames_ = 0;
};

}  // namespace st::boss_rush
