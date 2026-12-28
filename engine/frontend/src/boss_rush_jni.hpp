#pragma once

namespace ntr::boss_rush_host {
class BossRushHost;
}

namespace ntr::boss_rush_jni {
void register_host(ntr::boss_rush_host::BossRushHost* host);
}
