// Local offline Achievements system for Phantom Hourglass Recomp.
// Tracks all 67 achievements from RetroAchievements set #14323 directly from DS RAM (AZEE / USA),
// persists unlocks locally in <data-dir>/saves/achievements.txt, and renders unlock toasts.
#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "achievement_view.hpp"
#include "layout.hpp"

namespace ntr {
class Runtime;
class GlPresenter;
}

namespace ph {

using ntr::GlPresenter;

enum class AchievementCategory : uint8_t {
    Story,
    Items,
    Bosses,
    Collectibles,
    Minigames,
    Endgame,
};

struct AchievementDef {
    int number = 0;               // 1..67
    const char* id = "";          // stable slug stored in achievements.txt
    const char* title = "";
    const char* description = "";
    int points = 0;
    AchievementCategory category = AchievementCategory::Story;
    int progress_max = 0;         // > 0 if achievement has countable progress (e.g. 20 Power Gems)
};

using ntr::AchievementView;
using ntr::AchievementsSnapshot;

struct AchievementToast {
    int number = 0;  // 1..67, so the banner can show the player's icon for it
    std::string title;
    std::string description;
    int points = 0;
    uint64_t shown_ms = 0;
    uint64_t duration_ms = 4500;
};

class Achievements {
public:
    static constexpr int kCount = 67;

    Achievements();

    // Load persisted unlocks from `path` (e.g. <data-dir>/saves/achievements.txt).
    void load(const std::filesystem::path& path, bool read_only = false);

    // Save current unlocks atomically to disk (no-op if read_only or path is empty).
    bool save() const;

    // Reset all unlocked achievements and update the file on disk.
    void reset_all();

    // Suppress achievement unlocks while inside a Boss Rush sandbox session.
    void set_suppressed(bool suppressed) { suppressed_.store(suppressed, std::memory_order_relaxed); }
    bool is_suppressed() const { return suppressed_.load(std::memory_order_relaxed); }

    // Called once per emulated DS frame (~60 Hz) from Host::on_frame().
    // Evaluates DS RAM safely and unlocks newly completed achievements.
    void tick(const ntr::Runtime& rt, uint64_t now_ms);

    // Notify when a save state is loaded so in-flight boss/minigame trackers reset cleanly.
    void on_state_loaded();

    // Thread-safe snapshot for PC menu & Android UI.
    AchievementsSnapshot snapshot() const;

    // What the player has, as last read in Adventure (valid false before any).
    struct Progress {
        bool valid = false;
        bool in_totok = false;     // inside the Temple of the Ocean King (kStageTotOK)
        uint32_t item_flags[4]{};  // ItemManager::mItemFlags (word 0 bit 2 boomerang, 3 shovel, 4 bombs, 5 bow, ...)
        uint8_t adv15 = 0;         // AdventureFlags byte 15: 0x40 Crimsonine, 0x20 Azurine, 0x80 Aquanine
        uint32_t sand_frames = 0;  // the Phantom Hourglass's sand (90000 = 25:00)
        uint32_t sand_left = 0;    // what is left of it (in the temple; else all of it)
        int8_t treasure[8]{};      // each treasure type's count
        uint16_t rupees = 0;
        uint8_t gems[3]{};         // courage, power and wisdom gems, of 20 each
    };
    Progress progress() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return progress_;
    }

    // The banner as one is unlocked, on or off (it is unlocked and listed all the same).
    void set_popups(bool on) { popups_.store(on, std::memory_order_relaxed); }
    // Active toast banner (returns false if none is currently displayed).
    bool active_toast(uint64_t now_ms, AchievementToast& out) const;

    // Draw the active golden trophy toast banner at the top of the window (OpenGL / GLES). `icon`, if given, draws the
    // player's own icon for trophy `number` in the square at (x, y) and returns false when it has none, so the banner
    // falls back to its drawn trophy. `timer`: where the temple's time is on the window, if it is up: the banner is below
    // it rather than over it. None in a Boss Rush, whose own bar is there.
    using ToastIcon = std::function<bool(int number, float x, float y, float size)>;
    void draw_toast(GlPresenter& gl, int win_w, int win_h, float ui, uint64_t now_ms, const ntr::Rect& timer,
                    const ToastIcon& icon = {}) const;
    // The banner's top: where `banner` has it, or `gap` below `timer` if it would touch that (empty: no timer).
    static float toast_top(const ntr::Rect& banner, const ntr::Rect& timer, float gap) {
        const bool touch = timer.w > 0 && timer.h > 0 && banner.x < timer.x + timer.w && timer.x < banner.x + banner.w &&
                           banner.y < timer.y + timer.h + gap && timer.y < banner.y + banner.h + gap;
        return touch ? timer.y + timer.h + gap : banner.y;
    }

    // Static catalog of all 67 achievements.
    static const std::vector<AchievementDef>& catalog();
    static int total_points();
    static const char* category_name(AchievementCategory cat);
    // As shown: in the menu's language (tr.hpp).
    static std::string title_of(const AchievementDef& def);
    static std::string description_of(const AchievementDef& def);

private:
    struct RuntimeTrackers {
        bool in_adventure = false;
        uint32_t prev_stage = 0xFFFFFFFFu;
        uint8_t prev_room = 0xFFu;
        uint32_t prev_scene = 0xFFFFFFFFu;

        // Previous frame flags/counters for edge-triggered checks
        bool have_prev = false;
        uint32_t prev_item_flags[4]{};
        uint8_t prev_adv_flags[52]{};
        uint32_t prev_salvage_flags = 0;
        uint16_t prev_health = 0;
        uint16_t prev_max_health = 0;
        int16_t prev_ship_health = 0;
        uint16_t prev_arrows = 0;
        bool prev_sword_in_use = false;
        uint32_t prev_hourglass_cur = 0;
        int32_t prev_char_id = 0;

        // Story helpers
        bool visited_astrid_basement = false;
        bool sword_tuto_armed = false;
        uint8_t sword_tuto_base_adv0 = 0;

        // Blaaz (0x2B00): defeat without healing
        bool blaaz_active = false;
        bool blaaz_healed = false;

        // Cyclok (0x2A00): defeat within 45s (2700 frames)
        bool cyclok_active = false;
        uint32_t cyclok_frames = 0;

        // Crayk (0x2C00): defeat using at most 1 arrow
        bool crayk_active = false;
        int crayk_arrows_used = 0;

        // Cubus Sisters (0x3000): <= 36 sword swings
        bool cubus_active = false;
        int cubus_swings = 0;

        // Dongorongo (0x2E00): phase 1 <= 8 switches; phase 2 no sword
        bool dongo_active = false;
        int dongo_phase = 0;  // 1 or 2
        int dongo_switches = 0;
        bool dongo_p2_sword_used = false;
        bool dongo_p1_awarded = false;

        // Gleeok (0x2D00): defeat & take Sand of Hours without taking damage
        bool gleeok_active = false;
        bool gleeok_damaged = false;

        // Eox (0x2F00): defeat within 2:30 (9000 frames)
        bool eox_active = false;
        uint32_t eox_frames = 0;

        // Salvage (stage 3): salvage treasure without damaging Salvage Arm
        bool salvage_active = false;
        bool salvage_damaged = false;

        // Temple of the Ocean King (stage 37 / 0x25xx):
        // Eroding Will: B1 -> bottom within 5:30 (330*60 = 19800 frames) without replenishing sand
        bool totok_run_active = false;
        bool totok_sand_replenished = false;
        uint32_t totok_frames = 0;

        // Bellum 1 (0x3100): health never dips 3 hearts (12 quarters) below max
        bool bellum1_active = false;
        bool bellum1_failed = false;

        // Bellum 2 (0x3200): ship damaged <= 6 times
        bool bellum2_active = false;
        int bellum2_ship_hits = 0;

        // Bellum 3 / Bellumbeck (0x3300): < 3 hearts damage (<12 quarters) AND no spirit equipped
        bool bellum3_active = false;
        int bellum3_damage_taken = 0;
        bool bellum3_spirit_used = false;

        // Minigames
        // Goron Game (0x1B00): <= 30s (1800 frames)
        bool goron_active = false;
        uint32_t goron_frames = 0;

        // Prince of Red Lions Sword Training (0x0700): 90 streak no-hit & >200 hits
        bool train_active = false;
        int train_streak = 0;
        int train_max_streak = 0;
        int train_total_hits = 0;

        // Cannon Game (stage 1): score >= 2640
        bool cannon_active = false;
        uint32_t cannon_frames = 0;

        // Shooting Range (0x0C0B): combo >= 25
        bool shoot_active = false;
        int shoot_combo = 0;
    };

    void unlock_locked(int idx, uint64_t now_ms);
    void set_progress_locked(int idx, int cur);
    void reset_trackers_locked();

    mutable std::mutex mutex_;
    std::filesystem::path save_path_;
    std::atomic<bool> suppressed_{false};
    bool read_only_ = false;
    std::vector<bool> unlocked_;
    std::vector<int64_t> unlocked_at_;
    std::vector<int> progress_cur_;
    std::atomic<bool> popups_{true};
    mutable std::vector<AchievementToast> toast_queue_;
    RuntimeTrackers tr_;
    Progress progress_;
};

// The running game's achievements (nullptr when none): the Android app's achievements page reads them.
extern std::atomic<Achievements*> live_achievements;

}  // namespace ph
