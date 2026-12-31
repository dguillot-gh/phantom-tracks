// SPDX-License-Identifier: GPL-3.0-or-later
// Keeps a folder of the songs song_maker makes from the player's ROM, and makes the missing ones in the background while
// the game runs: the song that plays now first.
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "music_pack.h"

namespace pt::remaster::audio {

class MadeMusic {
public:
    // `rom` has to stay until this is gone. The songs are in a folder of the game's code inside `folder`.
    MadeMusic(std::span<const uint8_t> rom, std::filesystem::path folder);
    ~MadeMusic();  // (stops the work; what is half made is thrown away)

    // Ask all active background music builds to stop cleanly (e.g. Android onStop/onDestroy).
    static void cancelAll();
    static void clearCancelAll();

    // The game plays this song (songHash) and has the original for it.
    void want(uint64_t song);
    // Everything there is by now, when that is more than at the last call; else null.
    std::shared_ptr<const MusicPack> take();

    struct Progress {
        uint32_t made = 0, all = 0;  // songs; all: 0 until it is known
        bool working = false;
        std::string problem;  // why it stopped early
    };
    Progress progress() const;

private:
    struct Job {
        uint32_t number;
        uint64_t song;
        int64_t seconds;
        bool begun = false;
    };
    void run();
    void make();
    void openAll();
    void show(uint32_t number);

    const std::span<const uint8_t> rom_;
    std::filesystem::path folder_;
    std::atomic<bool> stop_{false};
    mutable std::mutex lock_;
    std::condition_variable room_;
    std::vector<Job> jobs_;
    uint64_t wanted_ = 0;
    int64_t under_way_ = 0;  // seconds of music being made now (each takes 1.1 MB of memory)
    Progress progress_;
    std::unordered_map<uint64_t, std::shared_ptr<const PackSong>> open_;  // the songs that can play, by songHash
    bool more_ = false;                                                    // ...and more of them than at the last take()
    std::thread first_;
};

}  // namespace pt::remaster::audio
