// SPDX-License-Identifier: GPL-3.0-or-later
#include "wav_adpcm.h"

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace pt::remaster::audio {
namespace {

void put(std::vector<uint8_t>& b, uint32_t v, int bytes = 4) {
    for (int i = 0; i < bytes; i++) b.push_back(uint8_t(v >> (8 * i)));
}
void name(std::vector<uint8_t>& b, const char* id, uint32_t size) {
    b.insert(b.end(), id, id + 4), put(b, size);
}
constexpr uint32_t kFrames = adpcmFrames(kAdpcmBlock, 2);

uint32_t code(const AdpcmState& s, int wanted) {
    const int step = kAdpcmSteps[s.index];
    int off = wanted - s.value;
    uint32_t c = off < 0 ? 8 : 0;
    off = std::abs(off);
    if (off >= step) c |= 4, off -= step;
    if (off >= step >> 1) c |= 2, off -= step >> 1;
    if (off >= step >> 2) c |= 1;
    return c;
}

}  // namespace

std::FILE* openFile(const std::filesystem::path& p, bool write) {
#ifdef _WIN32
    return _wfopen(p.c_str(), write ? L"wb" : L"rb");
#else
    return std::fopen(p.c_str(), write ? "wb" : "rb");
#endif
}

bool writeAdpcm(const std::filesystem::path& file, const float* left, const float* right, int64_t frames, uint32_t rate,
                const WavMark& mark) {
    std::FILE* f = openFile(file, true);
    if (!f) return false;
    const uint32_t blocks = uint32_t((frames + kFrames - 1) / kFrames), size = blocks * kAdpcmBlock;
    std::vector<uint8_t> b;
    name(b, "RIFF", 0), b.insert(b.end(), {'W', 'A', 'V', 'E'});
    name(b, "fmt ", 20), put(b, 0x11, 2), put(b, 2, 2), put(b, rate), put(b, uint32_t(uint64_t(rate) * kAdpcmBlock / kFrames));
    put(b, kAdpcmBlock, 2), put(b, 4, 2), put(b, 2, 2), put(b, kFrames, 2);
    name(b, "fact", 4), put(b, uint32_t(frames));
    name(b, "ptmk", 12), put(b, mark.version), put(b, mark.loops), put(b, uint32_t(std::lround(mark.wider * 1000)));
    if (mark.loops) {
        name(b, "smpl", 60);
        for (int i = 0; i < 15; i++) put(b, i == 7 ? 1 : i == 11 ? uint32_t(mark.from) : i == 12 ? uint32_t(mark.to - 1) : 0);
    }
    name(b, "data", size);
    const uint32_t all = uint32_t(b.size()) - 8 + size;
    for (int i = 0; i < 4; i++) b[size_t(4 + i)] = uint8_t(all >> (8 * i));
    bool good = std::fwrite(b.data(), 1, b.size(), f) == b.size();

    const float* in[2] = {left, right};
    AdpcmState state[2];
    for (uint32_t k = 0; k < blocks && good; k++) {
        b.assign(kAdpcmBlock, 0);
        for (uint32_t s = 0; s < 2; s++) {
            const auto at = [&](uint32_t i) {
                const int64_t n = int64_t(k) * kFrames + i;
                return n < frames ? int(std::lround(std::clamp(in[s][n], -1.0f, 1.0f) * 32767)) : 0;
            };
            AdpcmState& a = state[s];
            if (!k) {  // (the first step from how fast it moves at the start; later blocks go on with the last one's)
                int most = 0;
                for (uint32_t i = 0; i < 16; i++) most = std::max(most, std::abs(at(i + 1) - at(i)));
                while (a.index < 88 && kAdpcmSteps[a.index] < most) a.index++;
            }
            a.value = at(0);
            b[s * 4] = uint8_t(a.value), b[s * 4 + 1] = uint8_t(a.value >> 8), b[s * 4 + 2] = uint8_t(a.index);
            for (uint32_t i = 0; i + 1 < kFrames; i++) {
                const uint32_t c = code(a, at(i + 1));
                a.step(c, -32768);
                b[8 + i / 8 * 8 + s * 4 + i % 8 / 2] |= uint8_t(c << (i & 1 ? 4 : 0));
            }
        }
        good = std::fwrite(b.data(), 1, b.size(), f) == b.size();
    }
    return (std::fclose(f) == 0) && good;
}

uint32_t adpcmVersion(const std::filesystem::path& file) {
    uint8_t b[64] = {};
    if (std::FILE* f = openFile(file)) {
        if (std::fread(b, 1, sizeof b, f) != sizeof b) b[52] = 0;
        std::fclose(f);
    }
    // (12 of RIFF, 28 of "fmt ", 12 of "fact")
    return std::memcmp(b + 52, "ptmk", 4) ? 0 : uint32_t(b[60] | b[61] << 8 | b[62] << 16) | uint32_t(b[63]) << 24;
}

}  // namespace pt::remaster::audio
