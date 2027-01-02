#include "pc_launcher_art.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <fstream>
namespace ntr::launcher {
namespace {
std::shared_ptr<const ArtPixels> pixels(const RomPicture& p) {
    return std::make_shared<const ArtPixels>(ArtPixels{p.w, p.h, p.argb});
}
}  // namespace
void RomArt::stop() {
    stop_ = true;
    if (thread_.joinable()) thread_.join();
    stop_ = false;
}
RomArtShown RomArt::shown(int game) const {
    std::lock_guard<std::mutex> g(lock_);
    return game >= 0 && game < 2 ? shown_[size_t(game)] : RomArtShown{};
}
void RomArt::ensure(const std::array<Want, 2>& want, int chosen) {
    std::array<std::string, 2> key;
    for (size_t i = 0; i < 2; i++)
        if (want[i].on)
            if (const std::string rom = launcher_art::cache_key(want[i].rom); !rom.empty()) key[i] = rom + "|" + std::to_string(want[i].turn);
    {
        std::lock_guard<std::mutex> g(lock_);
        if (key == key_ && (done_ || (thread_.joinable() && !stop_))) return;
    }
    stop();
    {
        std::lock_guard<std::mutex> g(lock_);
        for (size_t i = 0; i < 2; i++)
            if (key[i] != key_[i]) shown_[i] = {};
        key_ = key;
        done_ = false;
        if (key[0].empty() && key[1].empty()) { done_ = true; return; }
    }
    std::array<Want, 2> w = want;
    for (size_t i = 0; i < 2; i++) w[i].on = !key[i].empty();
    thread_ = std::thread([this, w, chosen] { run(w, chosen); });
}
void RomArt::run(std::array<Want, 2> want, int chosen) {
    launcher_art::Work work;
    const auto low = [] { SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_LOW); };
    low();
    work.threads = std::clamp(SDL_GetNumLogicalCPUCores() / 4, 1, 4);
    work.on_thread = low;
    work.cancelled = [this] { return stop_.load(); };
    for (int pass = 0; pass < 2; pass++)
        for (int k = 0; k < 2; k++) {
            const int i = (std::clamp(chosen, 0, 1) + k) % 2;
            const Want& w = want[size_t(i)];
            if (!w.on) continue;
            const auto paintings = launcher_art::paintings(w.game);
            if (w.turn < 0 || size_t(w.turn) >= paintings.size()) continue;
            const auto& place = paintings[size_t(w.turn)];
            const auto publish = [&](const launcher_art::Art& a, bool fine) {
                const auto painting = pixels(a.painting), logo = pixels(a.logo);
                std::lock_guard<std::mutex> g(lock_);
                RomArtShown& s = shown_[size_t(i)];
                (fine ? s.fine : s.plain) = painting;
                (fine ? s.fine_logo : s.plain_logo) = logo;
                s.focus_x = place.focus_x, s.focus_y = place.focus_y, s.zoom = place.zoom, s.logo_top = place.logo_top;
            };
            if (pass == 0) launcher_art::make(w.game, w.rom, w.dir, w.turn, 1, work, publish);
            else launcher_art::make(w.game, w.rom, w.dir, w.turn, int(paintings.size()), work, {});
            if (stop_) return;
        }
    std::lock_guard<std::mutex> g(lock_);
    done_ = true;
}
int art_turn(const std::string& game, const std::filesystem::path& rom, const std::filesystem::path& dir) {
    const auto file = dir / "launcher_art_turn";
    int last = -1;
    if (std::ifstream f(file); f && !(f >> last)) last = -1;
    const int turn = launcher_art::next_turn(game, last);
    if (!rom.empty()) std::ofstream(file) << turn << '\n';
    return turn;
}

}  // namespace ntr::launcher
