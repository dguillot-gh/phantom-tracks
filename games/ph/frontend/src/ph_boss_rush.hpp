// Phantom Hourglass (USA / AZEE) Boss Rush guest-memory adapter.
// All DTCM singleton pointers and struct offsets match games/ph/frontend/src/achievements.cpp
// (zeldaret/ph config/usa/arm9/dtcm/symbols.txt). Europe (AZEP) fails gracefully until verified.
#pragma once

#include <cstdint>
#include <functional>
#include <span>
#include <string>

#include "boss_rush_types.hpp"

namespace ph::boss_rush {

using Peek32 = std::function<uint32_t(uint32_t)>;
using Poke32 = std::function<bool(uint32_t, uint32_t)>;

// Verified PH USA/AZEE DTCM symbols (matches achievements.cpp & ph_assist.hpp).
constexpr uint32_t kGameModeId       = 0x027E0618u;
constexpr uint32_t kPtrMapManager    = 0x027E0E60u;
constexpr uint32_t kPtrAdvFlags      = 0x027E0F74u;
constexpr int      kFlagCannon       = 48;  // AdventureFlag_Cannon (zeldaret/ph): without it the ship is built with none
constexpr uint32_t kPtrItemManager   = 0x027E0FB4u;
constexpr uint32_t kPtrPlayerManager = 0x027E0FBCu;
constexpr uint32_t kPtrPlayerLink    = 0x027E0F90u;

// What the game keeps of every course while another is loaded (and saves): CourseProgress[course] (zeldaret/ph Map/Course.hpp),
// 8 bytes each, the first word its flags (Course::mFlags1). A boss room's say that he was beaten: Gleeok's ice bridge, the
// chest, the blue light. The course takes them when it is loaded, and gives them back when it is left.
constexpr uint32_t kCourseProgress = 0x020E9EB0u;
constexpr uint32_t kCourseProgressSize = 8u;
// ...and of every map, 12 bytes each (MapData's flags): all 0 before Link was ever there. After a win 0, 0, 0x80000001, with a 2
// first for Gleeok's and Dongorongo's, and the chest stands there open. The boss rooms, one map each, are one after the other
// from Cyclok's (course 42) to the Cubus Sisters' (48).
constexpr uint32_t kBossMapProgress = 0x020EA8FCu;
constexpr uint32_t kMapProgressSize = 12u;
constexpr int kFirstBossCourse = 42, kLastBossCourse = 48;

// PlayerManager offsets.
constexpr uint32_t kPmMaxHealth  = 0x00u;  // u16 quarter-hearts
constexpr uint32_t kPmHealth     = 0x02u;  // u16 quarter-hearts
constexpr uint32_t kPmShipMaxHealth = 0x04u;  // u16 (PlayerManager::UpdateShipMaxHealth writes it)
constexpr uint32_t kPmShipHealth = 0x06u;  // s16

// Link actor offsets (gPlayerLink).
constexpr uint32_t kLinkHealth   = 0x0Au;  // u16 quarter-hearts

// ItemManager offsets (matches achievements.cpp & ph_adventure.hpp / zeldaret/ph ItemManager.hpp).
constexpr uint32_t kImEquipped        = 0x000u;  // s32 item in Link's hand (-1 none)
constexpr uint32_t kImEquipTimer      = 0x020u;  // u16 frames until its model is loaded
constexpr uint32_t kImHourglassFrames = 0x00Cu;  // u32 (90000 = 25:00)
constexpr uint32_t kImFittedCannon   = 0x034u;  // s32 the kind of cannon on the ship (-1 none)
constexpr uint32_t kImShipCannons    = 0x063u;  // s8[9]: of the ship's cannons, how many of each kind (-1: never had)
constexpr uint32_t kImAmmoPtr         = 0x0B0u;  // u16 (*)[11]
constexpr uint32_t kImQuiverSize      = 0x0B4u;  // u16 (0..2 -> max 20, 30, 50)
constexpr uint32_t kImBombBagSize     = 0x0B6u;  // u16 (0..2 -> max 10, 20, 30)
constexpr uint32_t kImBombchuBagSize  = 0x0B8u;  // u16 (0..2 -> max 10, 20, 30)
constexpr uint32_t kImPotions         = 0x0BCu;  // u8[2] (0=none, 1=Red)
constexpr uint32_t kImItemFlags       = 0x128u;  // u32[4]

// Ammo array indices (matches ph_adventure.hpp Item enum).
constexpr uint32_t kAmmoBombs    = 4u;
constexpr uint32_t kAmmoBow      = 5u;
constexpr uint32_t kAmmoBombchus = 7u;

constexpr uint16_t kFullBagSize     = 2u;
constexpr uint16_t kFullBombs       = 30u;
constexpr uint16_t kFullArrows      = 50u;
constexpr uint16_t kFullBombchus    = 30u;

// Stage IDs (matches ph_warp.cpp).
constexpr int kStageCyclok     = 42;
constexpr int kStageBlaaz      = 43;
constexpr int kStageCrayk      = 44;
constexpr int kStageGleeok     = 45;
constexpr int kStageDongorongo = 46;
constexpr int kStageEox        = 47;
constexpr int kStageCubus      = 48;
constexpr int kStageBellum1    = 49;
constexpr int kStageBellum2    = 50;
constexpr int kStageBellum3    = 51;
constexpr int kStageCredits    = 54;

constexpr uint32_t kMaxHourglassFrames = 1500u * 60u;
constexpr int kMinStableInGameFrames = 60;

struct BossDefeatSpec {
    const char* boss_id;
    const char* label;
    int course;
    int adv_byte;       // AdventureFlags byte index (-1 if none)
    uint8_t adv_mask;   // AdventureFlags bit mask (0 if none)
    int item_word;      // ItemFlags word index (-1 if none)
    int item_bit;       // ItemFlags bit index (-1 if none)
};

// Single source of truth for the 7 foot bosses and the full 10-boss table (including Bellum 1/2/3).
std::span<const BossDefeatSpec> foot_bosses();
std::span<const BossDefeatSpec> all_ph_bosses();
const BossDefeatSpec* find_boss_defeat_spec(const std::string& boss_id);
// The other AdventureFlags that come with the win and that his room or his own code asks for. Left set in a finished save:
// Blaaz, Cyclok, Crayk (195..197: the spirit is free) have the words after the win at once, which say that he is beaten;
// the Cubus Sisters (53) and Gleeok (125) are not there; Dongorongo's fight (126, 235..237, 286, 287) is past its start.
std::span<const int> after_win_flags(const std::string& boss_id);

class PhBossStateAdapter final : public ntr::remaster::boss_rush::IGameStateAdapter {
public:
    PhBossStateAdapter() = default;

    // Enables USA/AZEE guest memory access; false disables live memory ops on unsupported regions (AZEP).
    void set_region_supported(bool usa_azee) { usa_supported_ = usa_azee; }
    bool region_supported() const { return usa_supported_; }

    void set_memory_callbacks(Peek32 peek32, Poke32 poke32) {
        peek32_ = std::move(peek32);
        poke32_ = std::move(poke32);
    }

    void set_activity_callbacks(std::function<bool()> in_cutscene, std::function<bool()> can_move) {
        in_cutscene_cb_ = std::move(in_cutscene);
        can_move_cb_ = std::move(can_move);
    }

    void set_host_paused(bool paused) { host_paused_ = paused; }
    void reset_trackers();
    void reset_in_game_tracker();

    // True when in Adventure gameplay (kGameModeId == 2), valid PlayerManager pointer,
    // course in [0, 70] excluding demo courses [52, 55], and same course for 60 frames in a row.
    bool is_in_game_for_course(int current_course);
    bool is_in_game() { return is_in_game_for_course(read_stage()); }
    // Clears the defeat flag(s) of the chosen boss only, with what the game keeps of his room, and resets defeat trackers.
    // To be called before the jump to his room, away from it.
    bool clear_boss_defeated_flag(const std::string& boss_id);
    // Clears Blaaz's defeated flag (AdventureFlags byte 3, bit 0x20) and resets defeat trackers.
    bool clear_blaaz_defeated_flag() { return clear_boss_defeated_flag("ph_blaaz"); }

    ntr::remaster::boss_rush::BossGame game() const override {
        return ntr::remaster::boss_rush::BossGame::PhantomHourglass;
    }
    ntr::remaster::boss_rush::BossLoadoutState read_loadout() const override;
    void write_loadout(const ntr::remaster::boss_rush::BossLoadoutState& loadout) override;
    // Re-applies mirrored max/current health to both PlayerManager and Link's actor (gPlayerLink + 0x0A).
    void reapply_health() const;
    void set_flag(const std::string& flag_key, bool value) override;
    bool get_flag(const std::string& flag_key) const override;
    ntr::remaster::boss_rush::BossFrameTelemetry sample_telemetry(
        const ntr::remaster::boss_rush::BossManifestEntry& boss) const override;
    void apply_arena_reset(const ntr::remaster::boss_rush::ArenaResetState& reset) override;

private:
    bool can_access_ram() const { return usa_supported_ && static_cast<bool>(peek32_); }
    uint8_t read8(uint32_t addr) const;
    bool write8(uint32_t addr, uint8_t val) const;
    uint16_t read16(uint32_t addr) const;
    bool write16(uint32_t addr, uint16_t val) const;
    int read_stage() const;
    bool read_adv_bit(uint32_t adv_ptr, uint32_t byte_idx, uint8_t mask) const;
    bool write_adv_bit(uint32_t adv_ptr, uint32_t byte_idx, uint8_t mask, bool value) const;
    bool read_item_bit(uint32_t im_ptr, int word, int bit) const;
    void set_item_bit(uint32_t im_ptr, int word, int bit) const;
    void give_tool(uint32_t im_ptr, int item) const;
    bool clear_item_bit(uint32_t im_ptr, int word, int bit) const;

    bool usa_supported_ = false;
    bool host_paused_ = false;
    Peek32 peek32_;
    Poke32 poke32_;
    std::function<bool()> in_cutscene_cb_;
    std::function<bool()> can_move_cb_;
    mutable ntr::remaster::boss_rush::BossLoadoutState mirror_;
    mutable int prev_stage_ = -1;
    mutable bool have_prev_ = false;
    mutable bool ship_seen_ = false;  // the ship of Bellum's sea fight has had hearts since the last reset
    mutable uint8_t prev_adv_[52]{};
    mutable uint32_t prev_item_flags_[4]{};
    int stable_course_ = -1;
    int stable_course_frames_ = 0;
};

}  // namespace ph::boss_rush
