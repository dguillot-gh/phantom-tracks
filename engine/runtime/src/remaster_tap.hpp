// Enhanced audio (engine/remaster/audio) on this runtime. While it is on, it listens to the sound registers and to
// each output sample of melonDS's SPU, and mixes the same channels itself. The SPU runs on exactly as before (the game
// reads it and records from it); only its finished sound is not played. While it is off, nothing here runs.
#pragma once

#include <array>
#include <atomic>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "adapters/melon_spu_adapter.h"
#include "adapters/native_arm7_spu_adapter.h"
#include "ntr/runtime.hpp"
#include "remaster_audio_engine.h"
#include "samples/sample_library.h"

namespace melonDS {
class NDS;
class SPUChannel;
}  // namespace melonDS

namespace ntr {

class RemasterTap {
public:
    explicit RemasterTap(melonDS::NDS& nds);
    ~RemasterTap();

    // From any thread; used from the next frame on.
    void request(const pt::remaster::audio::AudioRemasterConfig& config);
    // The recompiled ARM7 runs the sound driver (or no longer does: melonDS took over).
    void set_native(bool on);
    // Another moment of the console: the channels are taken over anew.
    void state_loaded() { resync_ = true; }

    // The recompiled ARM7 is about to write a sound register. Then the write itself goes on to melonDS, and
    // written() follows.
    void write(uint32_t addr, uint32_t value, uint32_t bytes);
    void written() { direct_ = false; }

    // Tests: compare every channel with melonDS's at every sample (NTR_AUDIO_CHECK=1), and what came of it.
    void set_check(bool on) { check_ = on; }
    struct Counts {
        uint64_t samples = 0, differences = 0, data = 0, data_differences = 0, direct_writes = 0, tapped_writes = 0;
    };
    const Counts& counts() const { return counts_; }
    pt::remaster::audio::RemasterAudioMixer::Recorded recorded() { return engine_.mixer().recorded(); }

    // Once a frame, on the game's thread. True: enhanced sound is on, and went to the host.
    bool end_frame(Host& host, class MusicSwap* music = nullptr, uint32_t music_gain_q16 = 65536u);

private:
    using Adapter = pt::remaster::audio::SpuRegisterFile;
    Adapter& adapter() { return native_ ? static_cast<Adapter&>(native_adapter_) : melon_adapter_; }
    void store(uint32_t addr, uint32_t value, uint32_t bytes);
    void on_sample(const melonDS::SPUChannel* channels, uint16_t cnt, bool mute);
    void resync(const melonDS::SPUChannel* channels, uint16_t cnt);
    void compare(const melonDS::SPUChannel* channels);
    void hook(bool on);
    void make_samples(const pt::remaster::audio::AudioRemasterConfig& config);  // on a thread of its own
    void stop_making();

    melonDS::NDS& nds_;
    pt::remaster::audio::MelonSpuAudioAdapter melon_adapter_;
    pt::remaster::audio::NativeArm7SpuAdapter native_adapter_;
    pt::remaster::audio::RemasterAudioEngine engine_;
    bool native_ = false, direct_ = false, resync_ = true, hooked_ = false;

    std::mutex lock_;
    pt::remaster::audio::AudioRemasterConfig wanted_;
    bool changed_ = false;

    std::array<uint16_t, 2> capture_length_{};  // as written while listening (0: not seen)

    std::thread maker_;
    std::atomic<bool> stop_making_{false};
    std::shared_ptr<const pt::remaster::audio::SampleLibrary> made_;  // (under lock_) ready for the mixer
    bool samples_made_ = false, samples_better_ = false;               // what the library there is was made with
    std::string samples_pack_;

    std::vector<float> with_music_;
    bool check_ = false;
    Counts counts_;
    pt::remaster::audio::RemasterAudioMixer::Recorded recorded_{};
};

}  // namespace ntr
