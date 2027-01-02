// SPDX-License-Identifier: GPL-3.0-or-later
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "audio_remaster_types.h"

namespace pt::remaster::audio {
namespace {

std::string trimmed(std::string_view s) {
    const size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string_view::npos) return {};
    return std::string(s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1));
}

void readFloat(const std::string& v, float lo, float hi, float& out) {
    char* end = nullptr;
    const float f = std::strtof(v.c_str(), &end);
    if (end != v.c_str() && std::isfinite(f)) out = std::clamp(f, lo, hi);
}

struct Name {
    const char* name;
    int value;
};
constexpr Name kLayouts[] = {{"classic", 0}, {"stereo", 1}, {"hrtf", 2}, {"5.1", 3}, {"7.1", 4}};
constexpr Name kInterps[] = {{"nearest", 0}, {"linear", 1}, {"hermite", 2}, {"sinc", 3}};

template <class E, size_t N>
void readName(const std::string& v, const Name (&names)[N], E& out) {
    for (const Name& n : names)
        if (v == n.name) out = E(n.value);
}

}  // namespace

bool readAudioSetting(AudioRemasterConfig& c, std::string_view key, std::string_view value) {
    const std::string v = trimmed(value);
    if (key == "audio_enhanced") c.enhanced = v == "1";
    else if (key == "audio_sample_rate") c.outputSampleRate = std::atoi(v.c_str()) >= 96000 ? 96000 : 48000;
    else if (key == "audio_layout") readName(v, kLayouts, c.layout);
    else if (key == "audio_interp") readName(v, kInterps, c.interpolation);
    else if (key == "audio_surround_reverb") readFloat(v, 0.0f, 1.0f, c.surroundReverbMix);
    else if (key == "audio_samples") c.betterSamples = v != "original";
    else if (key == "audio_pack_dir") c.packDirectory = v;
    else if (key == "audio_music") c.music = MusicChoice(std::clamp(std::atoi(v.c_str()), 0, kMusicChoices - 1));
    else if (key == "audio_music_dir") c.musicDirectory = v;
    else return false;
    return true;
}

std::string writeAudioSettings(const AudioRemasterConfig& c) {
    char reverb[32];
    std::snprintf(reverb, sizeof reverb, "%.2f", double(c.surroundReverbMix));
    std::string s;
    s += std::string("audio_enhanced=") + (c.enhanced ? "1" : "0") + "\n";
    s += "audio_sample_rate=" + std::to_string(c.outputSampleRate) + "\n";
    s += std::string("audio_layout=") + kLayouts[int(c.layout)].name + "\n";
    s += std::string("audio_interp=") + kInterps[int(c.interpolation)].name + "\n";
    s += std::string("audio_surround_reverb=") + reverb + "\n";
    s += std::string("audio_samples=") + (c.betterSamples ? "better" : "original") + "\n";
    s += "audio_pack_dir=" + c.packDirectory + "\n";
    s += "audio_music=" + std::to_string(int(c.music)) + "\n";
    s += "audio_music_dir=" + c.musicDirectory + "\n";
    return s;
}

}  // namespace pt::remaster::audio
