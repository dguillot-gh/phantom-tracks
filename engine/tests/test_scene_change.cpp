// Going through a door (frontend/src/scene_change.hpp): when the controller's pointer stays away.
#include <cstdio>

#include "scene_change.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

using ntr::SceneChange;

int main() {
    {  // a door: asked for every few frames as he walks in, held, black, held as he walks out, free
        SceneChange s;
        CHECK(!s.step(false, true, false) && !s.step(false, false, false));
        CHECK(s.step(true, true, false) && s.step(false, true, false));
        for (int i = 0; i < 200; i++) CHECK(s.step(i % 4 == 0 && i < 20, false, false));
        CHECK(!s.step(false, true, false));
        CHECK(!s.step(false, false, false));  // (held again later, by a menu: nothing to do with it)
    }
    {  // asked for, and he turns round
        SceneChange s;
        s.step(true, true, false);
        for (int i = 0; i < SceneChange::kFree - 1; i++) CHECK(s.step(false, true, false));
        s.step(false, true, false);
        CHECK(!s.step(false, true, false));
    }
    {  // onto the ship or the train, where he is not free; a screen of the game's own
        SceneChange s;
        s.step(true, false, false);
        CHECK(s.step(false, false, false) && !s.step(false, false, true) && !s.step(false, false, false));
    }
    {  // never longer than kLong
        SceneChange s;
        s.step(true, false, false);
        int n = 0;
        while (s.step(false, false, false) && n < 5000) n++;
        CHECK(n > 600 && n <= SceneChange::kLong);
    }
    std::printf("scene change: %s\n", failures ? "FAILED" : "ok");
    return failures != 0;
}
