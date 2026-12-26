#include "autosave.hpp"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

namespace {

int fails = 0;
void check(bool ok, const char* what) {
    if (ok) return;
    std::fprintf(stderr, "FAIL: %s\n", what);
    fails++;
}

}  // namespace

int main() {
    {
        ntr::AutoSave a;
        for (int i = 0; i < 600; i++) check(!a.frame(1.0, true, true, true, 0), "off never triggers");
    }
    {
        ntr::AutoSave a;
        // Paused/menu frames do not advance played time.
        for (int i = 0; i < 400; i++) check(!a.frame(1.0, true, false, true, 300), "paused does not count");
        // Idle >= 60s stops counting until input resumes.
        for (int i = 0; i < 200; i++) check(!a.frame(1.0, false, true, true, 300), "idle stops counting");
        // Active play without HUD waits until HUD returns.
        for (int i = 0; i < 250; i++) check(!a.frame(1.0, true, true, false, 300), "waits for good moment");
        check(a.frame(1.0, true, true, true, 300), "triggers once good moment arrives");
        check(!a.frame(1.0, true, true, true, 300), "resets after trigger");
    }
    {
        ntr::AutoSave a;
        for (int i = 0; i < 200; i++) a.frame(1.0, true, true, true, 300);
        a.restart();
        for (int i = 0; i < 299; i++) check(!a.frame(1.0, true, true, true, 300), "restart resets timer");
        check(a.frame(1.0, true, true, true, 300), "triggers after full interval post-restart");
        a.failed(300);
        for (int i = 0; i < 29; i++) check(!a.frame(1.0, true, true, true, 300), "failed waits kRetry");
        check(a.frame(1.0, true, true, true, 300), "retries after 30s");
    }
    {
        // Their files are their own: no slot number gives a name of the player's slots or the resume state.
        for (int s = 0; s < 100; s++) check(ntr::is_autosave(s) == (s >= 90 && s <= 92), "only 90-92 are autosaves");
        check(ntr::autosave_file(90, "state") == "autosave-1.state" && ntr::autosave_file(92, "png") == "autosave-3.png",
              "names");
        check(ntr::autosave_choice(0) == 0 && ntr::autosave_choice(5) == 1 && ntr::autosave_choice(30) == 4 &&
                  ntr::autosave_choice(7) == 1 && ntr::autosave_choice(-3) == 0 && ntr::autosave_choice(999) == 4, "choices");
        // The one written next: the ones missing first, then the oldest, also after the program was closed.
        namespace fs = std::filesystem;
        const fs::path dir = fs::temp_directory_path() /
                             ("ntr-autosave-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
        fs::create_directories(dir);
        const auto now = fs::file_time_type::clock::now();
        const auto write = [&](int slot, int age) {
            const fs::path f = dir / ntr::autosave_file(slot, "state");
            std::ofstream(f) << "x";
            fs::last_write_time(f, now - std::chrono::seconds(age));
        };
        check(ntr::next_autosave(dir) == 90, "none yet: the first");
        write(90, 300);
        check(ntr::next_autosave(dir) == 91, "then the second");
        write(91, 200), write(92, 100);
        check(ntr::next_autosave(dir) == 90, "full: the oldest");
        write(90, 0);
        check(ntr::next_autosave(dir) == 91, "then the next oldest");
        fs::remove_all(dir);
    }
    return fails ? 1 : 0;
}
