// SPDX-License-Identifier: GPL-3.0-or-later
// audio_samples <rom> <folder> [better]: writes the ROM's samples as WAV files, named as a sample pack names them
// (<archive>/<number>.wav), so a pack can be made from them. With `better`: as enhanced audio improves them. The files
// come from the player's own ROM: for them only, never for sharing.
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>

#include "samples/sample_library.h"

using namespace pt::remaster::audio;

int main(int argc, char** argv) {
    if (argc < 3) return std::fprintf(stderr, "audio_samples <rom> <folder> [better]\n"), 2;
    std::ifstream f(argv[1], std::ios::binary);
    const std::vector<char> chars{std::istreambuf_iterator<char>(f), {}};
    const std::vector<uint8_t> rom(chars.begin(), chars.end());
    const bool better = argc > 3 && !std::strcmp(argv[3], "better");
    size_t count = 0;
    for (const RomSample& s : romSamples(rom)) {
        BetterSample b;
        if (better) b = addOvertones(s);
        if (b.pcm.empty()) {
            for (float v : s.decode()) b.pcm.push_back(int16_t(v * 32767));
            b.ratio = 1, b.looped = s.looped, b.loopStart = s.loopSample(), b.loopEnd = uint32_t(b.pcm.size());
        }
        std::vector<uint8_t> out;
        const auto put = [&](uint32_t v, int n) { while (n--) out.push_back(uint8_t(v)), v >>= 8; };
        const auto name = [&](const char* four) { out.insert(out.end(), four, four + 4); };
        const uint32_t rate = uint32_t(s.rate * b.ratio), size = uint32_t(b.pcm.size() * 2);
        name("RIFF"), put(36 + size + (b.looped ? 68 : 0), 4), name("WAVE");
        name("fmt "), put(16, 4), put(1, 2), put(1, 2), put(rate, 4), put(rate * 2, 4), put(2, 2), put(16, 2);
        if (b.looped) {
            name("smpl"), put(60, 4);
            for (int i = 0; i < 7; i++) put(i == 3 ? 60 : 0, 4);
            put(1, 4), put(0, 4), put(0, 4), put(0, 4), put(b.loopStart, 4), put(b.loopEnd - 1, 4), put(0, 4), put(0, 4);
        }
        name("data"), put(size, 4);
        for (int16_t v : b.pcm) put(uint16_t(v), 2);
        char file[48];
        std::snprintf(file, sizeof file, "%u/%04u.wav", s.archive, s.number);
        const auto path = std::filesystem::path(argv[2]) / file;
        std::filesystem::create_directories(path.parent_path());
        std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(out.data()), std::streamsize(out.size()));
        count++;
    }
    std::printf("%zu samples\n", count);
    return count ? 0 : 1;
}
