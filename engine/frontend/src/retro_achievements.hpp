// RetroAchievements (retroachievements.org) in the game: the player signs in once, the set for their ROM is read from
// the DS's memory as the game runs, and what they earn goes to their account. Softcore only (save states, the dev menu
// and the other extras stay usable). rcheevos (third_party/rcheevos) does the rules; this is what goes around it.
//
// Threads. rc_client belongs to the game's thread: tick() once per DS frame from Host::on_frame, idle() while a menu
// holds the game. The network never runs there: each request goes to a worker thread, and its answer is handed to
// rc_client at the next tick() or idle(). The rest (sign_in, sign_out, status, snapshot, toast) can be called from any
// thread.
//
// Kept in <data>/retroachievements: the user name and the token the site gave (never the password), the last answers
// needed to start with no network, and the achievements earned that the site has not confirmed yet.
//
// Part of both games' programs on PC and Android (cmake/Rcheevos.cmake); the network under it is retro_http.cpp.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "achievement_view.hpp"

namespace ntr {

struct RetroRequest {
    std::string url, post, content_type, user_agent;  // (post empty: a GET)
};
struct RetroResponse {
    long status = -1;  // HTTP's, or below 0: it never got there
    std::string body;
};

// Does a request, waiting for it. `cancel` turns true when the program is closing: give up soon.
using RetroHttp = std::function<RetroResponse(const RetroRequest&, const std::function<bool()>& cancel)>;

struct RetroOptions {
    std::filesystem::path dir;    // where its files go
    std::string rom_hash;         // retro_rom_hash()
    std::string version;          // the program's, for the site ("0.1.0")
    RetroHttp http;
    std::function<bool(const std::filesystem::path&, const std::vector<uint8_t>&)> write;  // an atomic file write
    std::function<void(const std::string&)> say;  // a short note for the player (from the game's thread)
    std::function<int64_t()> now;  // unix time in seconds; empty: the system clock
    int retry_ms = 60000;          // how long after a failure it tries the site again
};

struct RetroToast {
    std::string title, description;
    int points = 0;
    float shown = 0;  // 0 to 1: how far through its time on the screen it is
};

// The DS address behind an address of the RetroAchievements DS map (main RAM, then the ARM9's data TCM, where both games
// keep it); 0: nothing there.
constexpr uint32_t retro_ds_address(uint32_t a) {
    if (a < 0x400000u) return 0x02000000u + a;
    if (a >= 0x1000000u && a < 0x1004000u) return 0x027E0000u + (a - 0x1000000u);
    return 0;
}

// This system's network (retro_http.cpp).
RetroHttp retro_http();

// The site's hash of a DS ROM ("" : not one).
std::string retro_rom_hash(const std::vector<uint8_t>& rom);

class RetroAchievements {
public:
    RetroAchievements();
    ~RetroAchievements();
    RetroAchievements(const RetroAchievements&) = delete;
    RetroAchievements& operator=(const RetroAchievements&) = delete;

    // Before the game's thread starts: signs in with the token kept, if there is one.
    void start(RetroOptions options);
    // After the game's thread ended. What the site has not confirmed is kept for the next start.
    void stop();

    void sign_in(const std::string& user, const std::string& password);
    void sign_out();

    // One DS frame (`rt`: the ntr::Runtime; `counts` false: a save that is not the player's, nothing can be earned).
    template <class R>
    void tick(const R& rt, bool counts) {
        frame(&peek<R>, &rt, counts);
    }
    // The game is held (its menu is open): answers are still taken.
    template <class R>
    void idle(const R& rt) {
        frame(&peek<R>, &rt, false);
    }
    // A state was loaded, or the game started again: what was half done starts over.
    void restarted();

    RetroView status() const;
    // The site's set is loaded: the Trophies tab and the toasts are its own.
    bool active() const;
    AchievementsSnapshot snapshot() const;
    // The toast on the screen now, if any.
    bool toast(uint64_t now_ms, RetroToast& out);

private:
    using Peek = uint32_t (*)(const void*, uint32_t);
    template <class R>
    static uint32_t peek(const void* rt, uint32_t address) {
        return static_cast<const R*>(rt)->peek32(address);
    }
    void frame(Peek peek, const void* rt, bool counts);

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// The running game's, for the phone's menu (android_bridge.cpp); null while there is none.
inline std::atomic<RetroAchievements*> live_retro{nullptr};

}  // namespace ntr
