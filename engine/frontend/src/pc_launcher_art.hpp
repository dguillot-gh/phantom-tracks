#pragma once
#include <array>
#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include "launcher_art.hpp"
#include "pc_launcher.hpp"
namespace ntr::launcher {
// The PC launcher's pictures from the player's ROMs (launcher_art.hpp), made in one background thread of low priority:
// for both games the one on show first, then those of the next openings. Nothing waits for it: until a picture is there
// the launcher draws its own scene.
class RomArt {
public:
    struct Want {
        std::string game;               // "ph", "st"
        std::filesystem::path rom, dir; // (no ROM: no art)
        int turn = 0;                   // which painting is on show
        bool on = false;                // the layout shows it
    };
    ~RomArt() { stop(); }
    // What to have for the games (the chosen one first). The same again is a no-op once it is made.
    void ensure(const std::array<Want, 2>& want, int chosen);
    // Gives up what is being made, within milliseconds (a game starts, the launcher closes). What is there stays.
    void stop();
    RomArtShown shown(int game) const;
private:
    void run(std::array<Want, 2> want, int chosen);
    std::thread thread_;
    std::atomic<bool> stop_{false};
    bool done_ = false;  // (under the lock)
    std::array<std::string, 2> key_;
    mutable std::mutex lock_;
    std::array<RomArtShown, 2> shown_;
};
}  // namespace ntr::launcher
