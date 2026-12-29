// Hidden levels: catalog, availability rules, and SaveSink-backed safety state machine (hidden_levels.hpp).
#include "hidden_levels.hpp"

#include <cstdio>
#include <cstring>
#include <system_error>
#include <utility>

#include "tr.hpp"

namespace ntr::hidden_levels {

namespace {

constexpr LevelSpec kSpecs[kLevelCount] = {
    {
        LevelId::StE3Dungeon,
        false,
        "hidden.e3_dungeon",
        82,
        "e3_dungeon",
        0,
        0,
        EntryMode::Foot,
        "E3 demo: dungeon",
        "Demo del E3: mazmorra",
        "The E3 demo's three-room dungeon with Phantoms.",
        "La mazmorra de tres salas de la demo del E3, con Espectros.",
    },
    {
        LevelId::StE3Boss,
        false,
        "hidden.e3_boss",
        83,
        "e3_boss",
        0,
        0,
        EntryMode::Foot,
        "E3 demo: boss",
        "Demo del E3: jefe",
        "The E3 demo's boss fight over both screens.",
        "El combate contra el jefe de la demo del E3 en ambas pantallas.",
    },
    {
        LevelId::StE3Train,
        false,
        "hidden.e3_train",
        81,
        "e3_train",
        0,
        0,
        EntryMode::Train,
        "E3 demo: train ride",
        "Demo del E3: viaje en tren",
        "The E3 demo's train ride with driving instructions.",
        "El viaje en tren de la demo del E3 con instrucciones.",
    },
    {
        LevelId::StE3Tunnel,
        false,
        "hidden.e3_tunnel",
        85,
        "e3_smount",
        0,
        0,
        EntryMode::Train,
        "E3 demo: tunnel",
        "Demo del E3: túnel",
        "The E3 demo's train ride through the tunnel with the big eye.",
        "El viaje en tren por el túnel del ojo gigante de la demo del E3.",
    },
    {
        LevelId::PhTestDngn,
        true,
        "hidden.test_dungeon",
        58,
        "player_dngn",
        0,
        0,
        EntryMode::Door,
        "Test dungeon",
        "Mazmorra de pruebas",
        "An unused four-room test dungeon. Go through any door to enter.",
        "Una mazmorra de pruebas sin usar de cuatro salas. Cruza cualquier puerta para entrar.",
    },
};

}  // namespace

const LevelSpec& level_spec(LevelId id) {
    const int i = int(id);
    if (i < 0 || i >= kLevelCount) return kSpecs[0];
    return kSpecs[i];
}

const LevelSpec* find_by_key(const char* key) {
    if (!key) return nullptr;
    for (const LevelSpec& s : kSpecs)
        if (std::strcmp(s.key, key) == 0) return &s;
    return nullptr;
}

std::vector<LevelId> levels_for_game(bool is_ph) {
    std::vector<LevelId> out;
    for (const LevelSpec& s : kSpecs)
        if (s.is_ph == is_ph) out.push_back(s.id);
    return out;
}

std::string confirm_question() {
    return tr("Your game is paused and kept safe. Nothing you do in there is saved.",
              "Tu partida queda en pausa y a salvo. Nada de lo que hagas allí se guarda.");
}

std::string confirm_verb() { return tr("Enter", "Entrar"); }

std::string go_through_door_message() { return tr("Go through any door", "Cruza cualquier puerta"); }

uint8_t available_mask(bool is_ph, bool release_verified, const std::function<bool(const char*)>& scene_exists) {
    if (!release_verified || !scene_exists) return 0;
    uint8_t mask = 0;
    for (const LevelSpec& s : kSpecs) {
        if (s.is_ph == is_ph && scene_exists(s.scene_name)) mask |= uint8_t(1u << int(s.id));
    }
    return mask;
}

std::string unavailable_reason(LevelId id, const AvailabilityContext& ctx) {
    const int idx = int(id);
    if (idx < 0 || idx >= kLevelCount) return tr("Unknown level.", "Nivel desconocido.");
    const LevelSpec& spec = kSpecs[idx];
    if (spec.is_ph != ctx.is_ph) return tr("Not in this game.", "No pertenece a este juego.");
    if ((ctx.avail_mask & uint8_t(1u << idx)) == 0)
        return tr("Not available on this release.", "No disponible en esta versión.");
    if (ctx.dev_sandbox)
        return tr("Leave the dev sandbox first.", "Sal primero del entorno de pruebas.");
    if (!ctx.in_scene)
        return tr("Load a save first.", "Carga una partida primero.");
    if (!ctx.is_ph) {
        if (spec.mode == EntryMode::Foot && ctx.on_train)
            return tr("Get off the train first.", "Baja del tren primero.");
        if (spec.mode == EntryMode::Train && !ctx.on_train)
            return tr("Board the train first.", "Sube al tren primero.");
    }
    return {};
}

Session::Session(std::filesystem::path state_dir, SaveSink* sink, Callbacks cb)
    : state_file_(state_dir / "hidden_return.state"),
      hdtext_file_(state_dir / "hidden_return.hdtext"),
      sink_(sink),
      cb_(std::move(cb)) {}

bool Session::has_crash_recovery() const {
    std::error_code ec;
    return std::filesystem::exists(state_file_, ec);
}

bool Session::begin_enter(LevelId id) {
    if (phase_ != Phase::Idle) return false;
    if (int(id) < 0 || int(id) >= kLevelCount) return false;
    if (!sink_ || sink_->sandboxed()) return false;
    level_ = id;
    leave_reason_ = LeaveReason::None;
    return_state_.clear();
    phase_ = Phase::SavingReturn;
    if (cb_.request_save_state) cb_.request_save_state();
    return true;
}

bool Session::on_return_state_saved(std::vector<uint8_t> state, const std::vector<uint8_t>& hdtext) {
    if (phase_ != Phase::SavingReturn) return false;
    if (state.empty() || !cb_.write_file || !cb_.write_file(state_file_, state)) {
        cleanup_return_files();
        return_state_.clear();
        level_ = LevelId::Count;
        phase_ = Phase::Idle;
        if (cb_.on_message)
            cb_.on_message(tr("Could not save your game before entering; stayed here.",
                              "No se pudo guardar tu partida antes de entrar; sigues aquí."));
        return false;
    }
    if (!hdtext.empty()) cb_.write_file(hdtext_file_, hdtext);
    return_state_ = std::move(state);

    // Flush any pending real cartridge save while still outside the sandbox, then turn SaveSink's sandbox ON.
    if (cb_.flush_real_save) cb_.flush_real_save();
    sink_->enter_sandbox();
    if (cb_.on_sandbox_changed) cb_.on_sandbox_changed(true);

    const LevelSpec& spec = level_spec(level_);
    if (spec.mode == EntryMode::Door) {
        phase_ = Phase::Armed;
        if (cb_.arm_warp) cb_.arm_warp(spec.scene_id, spec.room, spec.spawn);
        if (cb_.on_message) cb_.on_message(go_through_door_message());
    } else {
        phase_ = Phase::Inside;
        if (cb_.go_warp) cb_.go_warp(spec.scene_id, spec.room, spec.spawn);
    }
    return true;
}

void Session::on_scene_changed(int scene_id) {
    if (phase_ == Phase::Armed && scene_id == level_spec(level_).scene_id) {
        phase_ = Phase::Inside;
    }
}

bool Session::begin_leave(LeaveReason reason) {
    if (phase_ != Phase::Armed && phase_ != Phase::Inside) return false;
    leave_reason_ = reason;
    phase_ = Phase::Restoring;
    if (cb_.disarm_warp) cb_.disarm_warp();

    std::vector<uint8_t> bytes = return_state_;
    if (bytes.empty() && cb_.read_file) bytes = cb_.read_file(state_file_);
    if (bytes.empty()) {
        // Defensive fallback: still discard dirty saves and exit sandbox so real save is never touched.
        if (cb_.discard_dirty_save) cb_.discard_dirty_save();
        sink_->exit_sandbox();
        if (cb_.on_sandbox_changed) cb_.on_sandbox_changed(false);
        cleanup_return_files();
        return_state_.clear();
        level_ = LevelId::Count;
        const LeaveReason r = leave_reason_;
        leave_reason_ = LeaveReason::None;
        phase_ = Phase::Idle;
        if (r == LeaveReason::Quit && cb_.on_quit_ready) cb_.on_quit_ready();
        return false;
    }
    if (cb_.request_load_state) cb_.request_load_state(bytes);
    return true;
}

bool Session::begin_crash_recovery() {
    if (phase_ != Phase::Idle || !sink_ || !has_crash_recovery()) return false;
    sink_->enter_sandbox();
    if (cb_.on_sandbox_changed) cb_.on_sandbox_changed(true);
    leave_reason_ = LeaveReason::CrashRecovery;
    phase_ = Phase::Restoring;

    std::vector<uint8_t> bytes = cb_.read_file ? cb_.read_file(state_file_) : std::vector<uint8_t>{};
    if (bytes.empty()) {
        if (cb_.discard_dirty_save) cb_.discard_dirty_save();
        sink_->exit_sandbox();
        if (cb_.on_sandbox_changed) cb_.on_sandbox_changed(false);
        cleanup_return_files();
        leave_reason_ = LeaveReason::None;
        phase_ = Phase::Idle;
        return false;
    }
    if (cb_.request_load_state) cb_.request_load_state(bytes);
    return true;
}

bool Session::on_return_state_loaded(bool ok, std::string* detail_out) {
    if (phase_ != Phase::Restoring) return false;
    // Clear any dirty cartridge save captured inside the hidden level BEFORE turning off the sandbox.
    if (cb_.discard_dirty_save) cb_.discard_dirty_save();

    std::string detail;
    const bool same = sink_ ? sink_->exit_sandbox(&detail) : true;
    if (detail_out) *detail_out = detail;
    if (!same)
        std::fprintf(stderr, "hidden_levels: WARNING: %s\n", detail.c_str());
    if (cb_.on_sandbox_changed) cb_.on_sandbox_changed(false);

    cleanup_return_files();
    return_state_.clear();
    level_ = LevelId::Count;
    const LeaveReason reason = leave_reason_;
    leave_reason_ = LeaveReason::None;
    phase_ = Phase::Idle;

    if (cb_.on_message) {
        if (!ok) {
            cb_.on_message(tr("Could not restore your game state.", "No se pudo restaurar tu partida."));
        } else if (reason == LeaveReason::CrashRecovery) {
            cb_.on_message(tr("Restored your game from before the hidden level.",
                              "Se restauró tu partida anterior al nivel oculto."));
        } else if (reason != LeaveReason::Quit) {
            cb_.on_message(tr("Back to your game.", "De vuelta a tu partida."));
        }
    }
    if (reason == LeaveReason::Quit && cb_.on_quit_ready) cb_.on_quit_ready();
    return ok && same;
}

void Session::cleanup_return_files() {
    if (cb_.remove_file) {
        cb_.remove_file(state_file_);
        cb_.remove_file(hdtext_file_);
    } else {
        std::error_code ec;
        std::filesystem::remove(state_file_, ec);
        std::filesystem::remove(hdtext_file_, ec);
    }
}

}  // namespace ntr::hidden_levels
