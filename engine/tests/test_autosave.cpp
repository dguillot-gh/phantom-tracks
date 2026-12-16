#include "autosave.hpp"

#include <cstdio>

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
    return fails ? 1 : 0;
}
