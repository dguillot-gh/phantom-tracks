// RandoRuntimeController implementation: check interception, sidecar persistence, and HUD toast queue.
#include "rando_runtime_controller.hpp"

#include <filesystem>
#include <fstream>
#include <sstream>

#include "rando_seed_generator.hpp"
#include "rando_spoiler.hpp"

namespace ntr::remaster::rando {
namespace {

const char* game_tag(hooks::GameId g) {
    if (g == hooks::GameId::PhantomHourglass) return "ph";
    if (g == hooks::GameId::SpiritTracks) return "st";
    return "nds";
}

}  // namespace

RandoRuntimeController::RandoRuntimeController(hooks::IGameStateAdapter& adapter) : adapter_(adapter) {}

RandoRuntimeController::~RandoRuntimeController() { stop_session(); }

bool RandoRuntimeController::start_session(const WorldDefinition& world, const RandoConfig& cfg,
                                           const std::string& state_dir,
                                           const std::vector<const IRandoMutator*>& mutators) {
    stop_session();
    if (!cfg.enabled) return true;

    const GeneratedSeed generated = RandoSeedGenerator::generate(world, cfg, mutators);
    if (!generated.solvable) {
        seed_ = generated;
        return false;
    }
    return start_with_seed(world, generated, state_dir);
}

bool RandoRuntimeController::start_with_seed(const WorldDefinition& world, const GeneratedSeed& seed,
                                             const std::string& state_dir) {
    stop_session();
    if (!seed.config.enabled || !seed.solvable) return false;

    world_ = world;
    seed_ = seed;
    flag_to_location_.clear();
    id_to_location_.clear();
    checked_locations_.clear();
    toasts_.clear();
    fast_intro_applied_ = false;

    for (const WorldLocation& loc : world_.locations) {
        id_to_location_[loc.id] = &loc;
        flag_to_location_[pack_flag_key(loc.flag_bank, loc.flag_bit)] = loc.id;
    }

    if (!state_dir.empty()) {
        std::filesystem::path dir = std::filesystem::path(state_dir) / "randomizer";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        sidecar_path_ = (dir / (std::string("state_") + game_tag(seed_.game) + "_" + seed_.seed_hash + ".txt")).string();
        load_sidecar();
    } else {
        sidecar_path_.clear();
    }

    intercept_token_ = adapter_.RegisterCheckIntercept([this](hooks::CheckEvent& ev) { handle_check_event(ev); });
    active_ = true;
    push_toast("Randomizer Active [" + seed_.seed_hash + "]",
               std::string(preset_name(seed_.config.preset)) + " | Seed: " + seed_.seed_string,
               kDefaultToastFrames);
    return true;
}

void RandoRuntimeController::stop_session() {
    if (intercept_token_ != 0) {
        adapter_.UnregisterCheckIntercept(intercept_token_);
        intercept_token_ = 0;
    }
    active_ = false;
    fast_intro_applied_ = false;
    toasts_.clear();
}

void RandoRuntimeController::tick() {
    if (!active_) return;

    if (!toasts_.empty()) {
        if (--toasts_.front().frames_remaining <= 0) {
            toasts_.pop_front();
        }
    }

    apply_fast_intro_if_needed();
    adapter_.Tick();
}

void RandoRuntimeController::apply_fast_intro_if_needed() {
    if (fast_intro_applied_ || !seed_.config.fast_intro || !adapter_.is_supported_rom()) return;
    const hooks::SceneInfo scene = adapter_.GetCurrentScene();
    if (!scene.in_gameplay || !scene.valid) return;

    // Fast Intro QoL: ensure Link starts with basic mobility/progression readiness without skipping required checks.
    if (seed_.game == hooks::GameId::PhantomHourglass) {
        adapter_.GrantItem(hooks::ItemId::PhantomHourglass, 1);
    } else if (seed_.game == hooks::GameId::SpiritTracks) {
        adapter_.GrantItem(hooks::ItemId::SpiritFlute, 1);
    }
    fast_intro_applied_ = true;
}

bool RandoRuntimeController::request_safe_return_to_entrance() {
    if (!active_ || !seed_.config.anti_softlock || !adapter_.is_supported_rom()) return false;
    const hooks::SceneInfo scene = adapter_.GetCurrentScene();
    if (!scene.valid || !scene.in_gameplay || scene.map_id < 0) return false;

    hooks::WarpRequest req;
    req.map_id = scene.map_id;
    req.room_id = 0;
    req.entrance_id = 0;
    req.layer_id = 0;
    req.immediate = true;
    req.skip_cutscene = true;
    const bool ok = adapter_.RequestSceneWarp(req);
    if (ok) {
        push_toast("Anti-Softlock Warp", "Returned to entrance", 120);
    }
    return ok;
}

std::string RandoRuntimeController::resolve_location_id(const hooks::CheckEvent& ev) const {
    if (!ev.location_id.empty() && seed_.location_to_item.find(ev.location_id) != seed_.location_to_item.end()) {
        return ev.location_id;
    }

    const uint32_t fkey = pack_flag_key(ev.trigger_flag.bank, ev.trigger_flag.bit);
    if (const auto it = flag_to_location_.find(fkey); it != flag_to_location_.end()) {
        return it->second;
    }

    for (const WorldLocation& loc : world_.locations) {
        if (loc.map_id == ev.map_id && loc.room_id == ev.room_id && loc.vanilla_item == ev.vanilla_item &&
            ev.vanilla_item != hooks::ItemId::None) {
            return loc.id;
        }
    }
    return {};
}

void RandoRuntimeController::handle_check_event(hooks::CheckEvent& ev) {
    if (!active_) return;

    const std::string loc_id = resolve_location_id(ev);
    if (loc_id.empty()) return;
    if (checked_locations_.find(loc_id) != checked_locations_.end()) return;

    const auto item_it = seed_.location_to_item.find(loc_id);
    if (item_it == seed_.location_to_item.end()) return;

    const hooks::ItemId reward = item_it->second;
    const auto name_it = seed_.location_to_item_name.find(loc_id);
    const std::string reward_name =
        (name_it != seed_.location_to_item_name.end()) ? name_it->second : hooks::item_id_name(reward);

    checked_locations_.insert(loc_id);
    save_sidecar();

    // Suppress the vanilla item if the randomized item differs, then grant the randomized reward.
    if (ev.vanilla_item != hooks::ItemId::None && ev.vanilla_item != reward) {
        ev.suppress_vanilla = true;
    }
    adapter_.GrantItem(reward, 1);

    std::string loc_name = loc_id;
    if (const auto lit = id_to_location_.find(loc_id); lit != id_to_location_.end() && lit->second) {
        loc_name = lit->second->name;
    }
    push_toast("Found: " + reward_name, loc_name, kDefaultToastFrames);
}

void RandoRuntimeController::push_toast(std::string title, std::string detail, int duration_frames) {
    constexpr size_t kMaxQueuedToasts = 8;
    if (toasts_.size() >= kMaxQueuedToasts) toasts_.pop_front();
    toasts_.push_back(HudToast{std::move(title), std::move(detail), duration_frames, duration_frames});
}

bool RandoRuntimeController::export_spoiler_log(const std::string& dir, std::string* out_txt,
                                                std::string* out_json) const {
    if (!active_ || !seed_.solvable) return false;
    return write_spoiler_logs(seed_, dir, out_txt, out_json);
}

void RandoRuntimeController::load_sidecar() {
    if (sidecar_path_.empty()) return;
    std::ifstream in(sidecar_path_, std::ios::in);
    if (!in) return;
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.empty() && line[0] != '#') {
            checked_locations_.insert(line);
        }
    }
}

void RandoRuntimeController::save_sidecar() const {
    if (sidecar_path_.empty()) return;
    std::ofstream out(sidecar_path_, std::ios::out | std::ios::trunc);
    if (!out) return;
    out << "# Phantom Tracks Randomizer sidecar state (seed=" << seed_.seed_string << " hash=" << seed_.seed_hash
        << ")\n";
    for (const std::string& id : checked_locations_) {
        out << id << "\n";
    }
}

}  // namespace ntr::remaster::rando
