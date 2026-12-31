#include "boss_detectors.hpp"

namespace ntr::remaster::boss_rush {

void VictoryDetector::reset() {
    saw_boss_present_ = false;
    triggered_ = false;
}

bool VictoryDetector::update(const BossManifestEntry& boss, const BossFrameTelemetry& telemetry) {
    if (triggered_) return true;
    if (!telemetry.in_boss_arena || telemetry.is_loading_or_fading) return false;

    if (telemetry.boss_entity_present) {
        saw_boss_present_ = true;
    }

    switch (boss.victory_condition.kind) {
        case VictoryKind::BossHpZero:
            if (saw_boss_present_ && telemetry.boss_hp <= 0) {
                triggered_ = true;
                return true;
            }
            break;
        case VictoryKind::DeathFlag:
            if (telemetry.death_flag_set) {
                triggered_ = true;
                return true;
            }
            break;
        case VictoryKind::HeartContainerSpawn:
            if (telemetry.heart_container_spawned) {
                triggered_ = true;
                return true;
            }
            break;
        case VictoryKind::PhaseTransition:
            if (telemetry.phase_transition_triggered &&
                telemetry.boss_phase >= boss.victory_condition.target_phase) {
                triggered_ = true;
                return true;
            }
            break;
    }
    return false;
}

void DeathDetector::reset() {
    triggered_ = false;
}

bool DeathDetector::update(const BossFrameTelemetry& telemetry) {
    if (triggered_) return true;
    if (!telemetry.in_boss_arena || telemetry.is_loading_or_fading) return false;

    if (telemetry.player_quarter_hearts <= 0) {
        triggered_ = true;
        return true;
    }
    if (telemetry.is_vehicle_battle && telemetry.vehicle_hp <= 0) {
        triggered_ = true;
        return true;
    }
    return false;
}

}  // namespace ntr::remaster::boss_rush
