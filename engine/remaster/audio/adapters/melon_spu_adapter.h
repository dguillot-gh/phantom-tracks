// SPDX-License-Identifier: GPL-3.0-or-later
// The sound source while melonDS runs the ARM7: fed with every write melonDS's SPU gets (the tap in its patched
// SPU.cpp) and each of its output samples. It never changes melonDS. No melonDS headers here: the runtime translates.
#pragma once

#include "../spu_register_file.h"

namespace pt::remaster::audio {

class MelonSpuAudioAdapter final : public SpuRegisterFile {
public:
    using SpuRegisterFile::SpuRegisterFile;
    // After each output sample: the channels melonDS still plays (bit n = channel n). Its word is final.
    void followRunning(uint32_t runningMask);
};

}  // namespace pt::remaster::audio
