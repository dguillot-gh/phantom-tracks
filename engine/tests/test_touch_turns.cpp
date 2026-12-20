#include "touch_turns.hpp"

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
    ntr::TouchTurns t;
    const ntr::Touch stick{true, 128, 120};
    const ntr::Touch player{true, 20, 180};

    check(t.frame({}, stick) == stick, "stick passes when player idle");
    // Player presses while stick was active: waits kGap frames before pressing.
    for (int i = 0; i < ntr::TouchTurns::kGap; i++)
        check(!t.frame(player, stick).down, "gap frame lifts stick before player");
    check(t.frame(player, stick) == player, "player touch starts after gap");

    // Hold player past kTap so owed_ reaches 0, then release and wait kGap frames before stick resumes.
    for (int i = 0; i < ntr::TouchTurns::kTap; i++) check(t.frame(player, {}).down, "player touch finishes tap");
    for (int i = 0; i < ntr::TouchTurns::kGap; i++)
        check(!t.frame({}, stick).down, "gap frame lifts player before stick");
    check(t.frame({}, stick) == stick, "stick resumes after gap");

    // Stale held player touch yields when stick presses after kStale frames (after kGap lift).
    ntr::TouchTurns t2;
    for (int i = 0; i <= ntr::TouchTurns::kStale; i++) t2.frame(player, {});
    for (int i = 0; i < ntr::TouchTurns::kGap; i++) check(!t2.frame(player, stick).down, "stale player lifts for gap");
    check(t2.frame(player, stick) == stick, "stale player touch yields to stick");
    return fails ? 1 : 0;
}
