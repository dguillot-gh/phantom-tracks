// Victory and player-death detectors for Boss Rush Mode.
#pragma once

#include "boss_rush_types.hpp"

namespace ntr::remaster::boss_rush {

class VictoryDetector {
public:
    void reset();
    bool update(const BossManifestEntry& boss, const BossFrameTelemetry& telemetry);

private:
    bool saw_boss_present_ = false;
    bool triggered_ = false;
};

class DeathDetector {
public:
    void reset();
    bool update(const BossFrameTelemetry& telemetry);

private:
    bool triggered_ = false;
};

}  // namespace ntr::remaster::boss_rush
