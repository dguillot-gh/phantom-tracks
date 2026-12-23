// SPDX-License-Identifier: GPL-3.0-or-later
#include "melon_spu_adapter.h"

namespace pt::remaster::audio {

void MelonSpuAudioAdapter::followRunning(uint32_t runningMask) {
    for (uint32_t ch = 0; ch < kDsSpuChannelCount; ch++)
        if (!(runningMask >> ch & 1)) state_.channels[ch].cnt &= 0x7FFFFFFF;
}

}  // namespace pt::remaster::audio
