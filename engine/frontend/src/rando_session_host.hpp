// Shared frontend host glue for the standalone offline Randomizer (used by both PH and ST frontends).
// Bridges Settings <-> MenuState <-> Android pad atomics <-> MelonGameMemoryBridge <-> RandoRuntimeController.
// Guarantees 0.0 ms overhead when Randomizer is OFF (Classic mode).
#pragma once

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>

#include "melon_game_memory_bridge.hpp"
#include "menu_model.hpp"
#include "pad_input.hpp"
#include "ph_game_state_adapter.hpp"
#include "rando_runtime_controller.hpp"
#include "rando_seed_generator.hpp"
#include "rando_spoiler.hpp"
#include "rando_world.hpp"
#include "setting_defaults.hpp"
#include "st_game_state_adapter.hpp"

namespace ntr {

struct RandoHostSettings {
    bool enabled = kRandomizerDefault;
    std::string seed;
    int preset = 0;
    bool keysanity = false;
    bool fast_intro = false;
    bool anti_softlock = true;

    remaster::rando::RandoConfig to_config() const {
        remaster::rando::RandoConfig cfg;
        cfg.enabled = enabled;
        cfg.seed = seed;
        cfg.preset = static_cast<remaster::rando::RandoPreset>(preset < 0 ? 0 : (preset > 2 ? 2 : preset));
        cfg.keysanity = keysanity;
        cfg.fast_intro = fast_intro;
        cfg.anti_softlock = anti_softlock;
        return cfg;
    }

    bool operator==(const RandoHostSettings&) const = default;
};

class RandoSessionHost {
public:
    RandoSessionHost(remaster::hooks::GameId game, const std::string& game_code, uint8_t revision,
                     const std::string& sha1, bool patched, const std::string& data_dir)
        : game_(game),
          data_dir_(data_dir),
          bridge_(nullptr, backend::melonds::identify_rom(game_code, revision, sha1, patched)) {
        if (game == remaster::hooks::GameId::PhantomHourglass) {
            adapter_ = std::make_unique<remaster::hooks::PHGameStateAdapter>(bridge_);
        } else {
            adapter_ = std::make_unique<remaster::hooks::STGameStateAdapter>(bridge_);
        }
        controller_ = std::make_unique<remaster::rando::RandoRuntimeController>(*adapter_);

        // Try loading external data/rando/<game>_world.json if present; otherwise use built-in world.
        const std::string rel = (game == remaster::hooks::GameId::SpiritTracks) ? "data/rando/st_world.json"
                                                                                : "data/rando/ph_world.json";
        if (!remaster::rando::load_world_from_file(rel, world_)) {
            world_ = remaster::rando::load_builtin_world(game);
        }
    }

    void attach_runtime(Runtime* runtime) { bridge_.attach_runtime(runtime); }

    void set_native_warp_handler(remaster::hooks::NativeWarpHandler handler) {
        if (adapter_) adapter_->SetNativeWarpHandler(std::move(handler));
    }

    // Applies updated settings; generates a deterministic seed if enabled and starts/stops the controller.
    void apply(const RandoHostSettings& s) {
        if (applied_ && s == current_) return;
        current_ = s;
        applied_ = true;

        remaster::rando::RandoConfig cfg = s.to_config();
        if (cfg.seed.empty()) {
            cfg.seed = remaster::rando::generate_random_seed_string(entropy_now());
            current_.seed = cfg.seed;
        }
        const uint64_t h = remaster::rando::compute_seed_hash64(cfg.seed, game_, cfg);
        active_hash_ = remaster::rando::format_seed_hash_badge(h);
        publish_hash();

        if (!cfg.enabled) {
            controller_->stop_session();
            return;
        }
        controller_->start_session(world_, cfg, data_dir_);
    }

    std::string roll_new_seed(RandoHostSettings& s) {
        s.seed = remaster::rando::generate_random_seed_string(entropy_now() ^ ++roll_counter_);
        apply(s);
        return s.seed;
    }

    bool export_spoiler(std::string* out_txt = nullptr, std::string* out_json = nullptr) const {
        if (!controller_ || !controller_->is_active()) return false;
        const std::string dir = remaster::rando::resolve_spoiler_dir(data_dir_);
        return controller_->export_spoiler_log(dir, out_txt, out_json);
    }

    // Per-frame tick called from Host::on_frame().
    // Classic mode fast-path: single boolean branch -> 0.0 ms overhead when disabled.
    void on_frame() {
        if (!current_.enabled || !controller_ || !controller_->is_active()) return;
        bridge_.on_frame_tick();
        controller_->tick();
    }

    bool is_active() const { return current_.enabled && controller_ && controller_->is_active(); }
    bool ra_hardcore_allowed() const { return ntr::ra_hardcore_allowed(current_.enabled); }
    const std::string& active_hash() const { return active_hash_; }
    const remaster::rando::HudToast* current_toast() const {
        return (is_active() && controller_) ? controller_->current_toast() : nullptr;
    }

    static void sync_to_menu(const RandoHostSettings& s, const std::string& hash, MenuState& ms) {
        ms.rando_enabled = s.enabled;
        ms.rando_seed = s.seed;
        ms.rando_hash = hash;
        ms.rando_preset = s.preset;
        ms.rando_keysanity = s.keysanity;
        ms.rando_fast_intro = s.fast_intro;
        ms.rando_anti_softlock = s.anti_softlock;
    }

    static void sync_from_menu(const MenuState& ms, RandoHostSettings& s) {
        s.enabled = ms.rando_enabled;
        s.preset = ms.rando_preset;
        s.keysanity = ms.rando_keysanity;
        s.fast_intro = ms.rando_fast_intro;
        s.anti_softlock = ms.rando_anti_softlock;
    }

    // Consumes any pending Android JNI changes into `s`. Returns true if settings changed.
    static bool poll_android_bridge(RandoHostSettings& s, bool& export_requested) {
        bool changed = false;
        if (const int v = pad::rando_enabled.exchange(-1); v >= 0 && (v != 0) != s.enabled) {
            s.enabled = (v != 0);
            changed = true;
        }
        if (const int v = pad::rando_preset.exchange(-1); v >= 0 && v != s.preset) {
            s.preset = v;
            changed = true;
        }
        if (const int v = pad::rando_keysanity.exchange(-1); v >= 0 && (v != 0) != s.keysanity) {
            s.keysanity = (v != 0);
            changed = true;
        }
        if (const int v = pad::rando_fast_intro.exchange(-1); v >= 0 && (v != 0) != s.fast_intro) {
            s.fast_intro = (v != 0);
            changed = true;
        }
        if (const int v = pad::rando_anti_softlock.exchange(-1); v >= 0 && (v != 0) != s.anti_softlock) {
            s.anti_softlock = (v != 0);
            changed = true;
        }
        if (pad::rando_seed_new.exchange(false)) {
            std::lock_guard<std::mutex> lock(pad::rando_mutex);
            if (pad::rando_seed_text != s.seed) {
                s.seed = pad::rando_seed_text;
                changed = true;
            }
        }
        if (pad::rando_export_spoiler_req.exchange(false)) {
            export_requested = true;
        }
        return changed;
    }

private:
    static uint64_t entropy_now() {
        return static_cast<uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());
    }

    void publish_hash() const {
        std::lock_guard<std::mutex> lock(pad::rando_mutex);
        pad::rando_hash_text = active_hash_;
    }

    remaster::hooks::GameId game_;
    std::string data_dir_;
    backend::melonds::MelonGameMemoryBridge bridge_;
    std::unique_ptr<remaster::hooks::IGameStateAdapter> adapter_;
    std::unique_ptr<remaster::rando::RandoRuntimeController> controller_;
    remaster::rando::WorldDefinition world_;

    RandoHostSettings current_;
    bool applied_ = false;
    std::string active_hash_;
    uint64_t roll_counter_ = 0;
};

}  // namespace ntr
