// SPDX-License-Identifier: GPL-3.0-or-later
#include "spu_register_file.h"

namespace pt::remaster::audio {

void SpuRegisterFile::write(uint32_t addr, uint32_t value, uint32_t mask) {
    if (!contains(addr)) return;
    const uint32_t shift = (addr & 3) * 8, word = addr & ~3u;
    writeWord(word, (readMmio32(word) & ~(mask << shift)) | ((value & mask) << shift));
}

void SpuRegisterFile::writeWord(uint32_t addr, uint32_t value) {
    if (addr < 0x04000500) {
        const uint32_t ch = (addr >> 4) & 0xF;
        SpuChannelState& s = state_.channels[ch];
        switch (addr & 0xF) {
            case 0x0: {
                const bool was = s.isRunning();
                s.cnt = value & 0xFF7F837F;
                if (!was && s.isRunning()) {
                    // The console waits 3 samples (1 for a pulse or noise) before the first one.
                    s.position = s.startPosition = s.format() == SpuSampleFormat::PsgOrNoise ? -1 : -3;
                    s.startFraction = 0;
                    s.advanced = 0;
                    timerPending_[ch] = true;
                    generation_[ch]++;
                }
                s.keyed = s.isRunning();
                break;
            }
            case 0x4: s.sourceAddr = value & 0x07FFFFFC; break;
            case 0x8:
                s.timer = uint16_t(value);
                s.loopStart = uint16_t(value >> 16);
                break;
            case 0xC: s.length = value & 0x1FFFFF; break;
        }
        return;
    }
    switch (addr) {
        case 0x04000500: state_.soundCnt = uint16_t(value & 0xBF7F); break;
        case 0x04000504: state_.soundBias = uint16_t(value & 0x3FF); break;
        case 0x04000508:
            state_.capture[0].cnt = uint8_t(value & 0x8F);
            state_.capture[1].cnt = uint8_t((value >> 8) & 0x8F);
            break;
        case 0x04000510: state_.capture[0].destAddr = value & 0x07FFFFFC; break;
        case 0x04000514: state_.capture[0].length = uint16_t(value); break;
        case 0x04000518: state_.capture[1].destAddr = value & 0x07FFFFFC; break;
        case 0x0400051C: state_.capture[1].length = uint16_t(value); break;
    }
}

uint32_t SpuRegisterFile::readMmio32(uint32_t addr) const {
    if (!contains(addr)) return 0;
    addr &= ~3u;
    if (addr < 0x04000500) {
        const SpuChannelState& s = state_.channels[(addr >> 4) & 0xF];
        switch (addr & 0xF) {
            case 0x0: return s.cnt;
            case 0x4: return s.sourceAddr;
            case 0x8: return s.timer | (uint32_t(s.loopStart) << 16);
            default: return s.length;
        }
    }
    switch (addr) {
        case 0x04000500: return state_.soundCnt;
        case 0x04000504: return state_.soundBias;
        case 0x04000508: return state_.capture[0].cnt | (uint32_t(state_.capture[1].cnt) << 8);
        case 0x04000510: return state_.capture[0].destAddr;
        case 0x04000514: return state_.capture[0].length;
        case 0x04000518: return state_.capture[1].destAddr;
        case 0x0400051C: return state_.capture[1].length;
    }
    return 0;
}

void SpuRegisterFile::tick() {
    if (!state_.masterEnable()) return;
    for (uint32_t ch = 0; ch < kDsSpuChannelCount; ch++) {
        SpuChannelState& s = state_.channels[ch];
        if (!s.isRunning()) continue;
        const SpuSampleFormat format = s.format();
        const uint32_t words = s.loopStart + s.length;
        if (format != SpuSampleFormat::PsgOrNoise && words < 4) continue;  // (the console does not play these)

        if (timerPending_[ch]) s.timerCount = s.timer, timerPending_[ch] = false;  // (a note's timer starts with it)
        s.timerCount += kDsTimerPerTick;
        if (s.timerCount < 0x10000) continue;
        const uint32_t period = s.timerPeriod(), over = s.timerCount - 0x10000;
        int64_t position = int64_t(s.position) + 1 + over / period;
        s.timerCount = s.timer + over % period;
        s.advanced += 1 + over / period;

        if (format == SpuSampleFormat::PsgOrNoise) {
            s.position = int32_t(position & 7);
            continue;
        }
        const uint32_t perWord = format == SpuSampleFormat::Pcm8 ? 4 : format == SpuSampleFormat::Pcm16 ? 2 : 8;
        const int64_t end = int64_t(words) * perWord, loop = int64_t(s.loopStart) * perWord;
        if (position >= end) {
            const uint32_t repeat = uint32_t(s.loopMode());
            if (repeat & 1) position = end > loop ? loop + (position - end) % (end - loop) : loop;
            else if (repeat & 2) s.cnt &= 0x7FFFFFFF;  // the sample has ended: drivers wait for this bit
        }
        s.position = int32_t(position);
    }
}

void SpuRegisterFile::adopt(const SpuMasterState& from) {
    const float gain = state_.hostGain;
    const auto gains = state_.hostChannelGain;
    const uint32_t silenced = state_.silenced;
    state_ = from;
    state_.hostGain = gain, state_.hostChannelGain = gains, state_.silenced = silenced;
    for (uint32_t ch = 0; ch < kDsSpuChannelCount; ch++) {
        SpuChannelState& s = state_.channels[ch];
        s.keyed = s.isRunning();
        s.startPosition = s.position;
        s.advanced = 0;
        s.startFraction = s.timerCount > s.timer ? float(s.timerCount - s.timer) / float(s.timerPeriod()) : 0.0f;
        timerPending_[ch] = false;
        generation_[ch]++;
    }
}

}  // namespace pt::remaster::audio
