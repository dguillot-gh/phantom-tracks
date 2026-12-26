// Runtime randomizer controller: intercepts vanilla checks, grants randomized rewards, manages HUD toasts,
// persists checked locations in a seed-scoped sidecar file (never modifying vanilla SRAM), and provides
// anti-softlock guards. Introduces zero overhead when disabled (Classic mode).
#pragma once

#include <cstdint>
#include <deque>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "game_state_adapter.hpp"
#include "rando_types.hpp"

namespace ntr::remaster::rando {

struct HudToast {
    std::string title;     // e.g. "Found: Grappling Hook"
    std::string detail;    // e.g. "Mercay: Oshus's Sword Chest"
    int frames_remaining = 0;
    int total_frames = 180;
};

class RandoRuntimeController {
public:
    static constexpr int kDefaultToastFrames = 180;  // 3 seconds at 60 fps

    explicit RandoRuntimeController(hooks::IGameStateAdapter& adapter);
    ~RandoRuntimeController();

    RandoRuntimeController(const RandoRuntimeController&) = delete;
    RandoRuntimeController& operator=(const RandoRuntimeController&) = delete;

    // Starts a randomizer session from `world` + `cfg`. If `!cfg.enabled`, stops any active session (0 overhead).
    // `state_dir` is the app data directory where the seed-scoped sidecar file is stored.
    bool start_session(const WorldDefinition& world, const RandoConfig& cfg, const std::string& state_dir = "",
                       const std::vector<const IRandoMutator*>& mutators = {});

    // Starts a session using an already-generated seed (useful for tests or pre-validated seeds).
    bool start_with_seed(const WorldDefinition& world, const GeneratedSeed& seed, const std::string& state_dir = "");

    // Stops the active randomizer session and unregisters all check interceptors.
    void stop_session();

    // Per-frame tick. Returns immediately on a single branch when inactive (Classic mode = 0.0 ms overhead).
    void tick();

    // Anti-softlock QoL: requests a safe native warp back to the current map's entrance.
    bool request_safe_return_to_entrance();

    // Manually injects a check event (used by game hooks or unit tests).
    void handle_check_event(hooks::CheckEvent& ev);

    // Exports spoiler logs for the active seed into `dir` (or default app data dir).
    bool export_spoiler_log(const std::string& dir, std::string* out_txt = nullptr,
                            std::string* out_json = nullptr) const;

    bool is_active() const { return active_; }
    bool disables_ra_hardcore() const { return active_; }
    const GeneratedSeed& active_seed() const { return seed_; }
    const RandoConfig& config() const { return seed_.config; }
    size_t checked_count() const { return checked_locations_.size(); }
    size_t total_locations() const { return seed_.placements.size(); }
    bool is_location_checked(const std::string& location_id) const {
        return checked_locations_.find(location_id) != checked_locations_.end();
    }

    // Active HUD toast (nullptr when none is showing).
    const HudToast* current_toast() const { return toasts_.empty() ? nullptr : &toasts_.front(); }
    void push_toast(std::string title, std::string detail = "", int duration_frames = kDefaultToastFrames);

    // Sidecar state file path for the current seed.
    std::string sidecar_path() const { return sidecar_path_; }

private:
    static uint32_t pack_flag_key(uint16_t bank, uint16_t bit) {
        return (uint32_t(bank) << 16u) | uint32_t(bit);
    }

    std::string resolve_location_id(const hooks::CheckEvent& ev) const;
    void load_sidecar();
    void save_sidecar() const;
    void apply_fast_intro_if_needed();

    hooks::IGameStateAdapter& adapter_;
    bool active_ = false;
    bool fast_intro_applied_ = false;
    uint32_t intercept_token_ = 0;

    WorldDefinition world_;
    GeneratedSeed seed_;
    std::string sidecar_path_;

    std::unordered_map<uint32_t, std::string> flag_to_location_;
    std::unordered_map<std::string, const WorldLocation*> id_to_location_;
    std::unordered_set<std::string> checked_locations_;
    std::deque<HudToast> toasts_;
};

}  // namespace ntr::remaster::rando
