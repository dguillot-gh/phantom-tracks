// The launcher's command line (frontend/src/launcher_cli.hpp): what each option means, and what is refused.
#include "launcher_cli.hpp"

#include <cstdio>
#include <string>
#include <vector>

using namespace ntr::launcher_cli;

static int failures = 0;
#define CHECK(c)                                                    \
    do {                                                            \
        if (!(c)) {                                                 \
            std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #c); \
            failures++;                                             \
        }                                                           \
    } while (0)

static Options p(std::vector<std::string> a) { return parse(a, {"ph", "st"}); }

int main() {
    {  // no options: the launcher window, as before
        const Options o = p({});
        CHECK(o.error.empty() && o.mode == Mode::Window && o.game.empty());
    }
    {  // the options the launcher already took keep working
        const Options o = p({"--data-dir", "/x/y", "--game", "st", "--continue"});
        CHECK(o.error.empty() && o.mode == Mode::Continue && o.game == "st" && o.data_dir == "/x/y");
    }
    {  // the launcher's own picture-taking run (dummy video), as main has it
        const Options o = p({"--screenshots", "/tmp/shots"});
        CHECK(o.error.empty() && o.mode == Mode::Window && o.screenshots == "/tmp/shots");
        CHECK(!p({"--screenshots"}).error.empty());
    }
    {
        const Options o = p({"--game", "ph"});
        CHECK(o.error.empty() && o.mode == Mode::Window && o.game == "ph");
    }
    {
        const Options o = p({"--start", "--game", "ph"});
        CHECK(o.error.empty() && o.mode == Mode::Start && o.game == "ph");
    }
    {  // an unknown game is an error now, not quietly the first game
        const Options o = p({"--game", "zz", "--continue"});
        CHECK(!o.error.empty() && o.error.find("ph, st") != std::string::npos);
    }
    {  // --continue / --start / --rebuild need a game
        CHECK(!p({"--continue"}).error.empty());
        CHECK(!p({"--start"}).error.empty());
        CHECK(!p({"--rebuild"}).error.empty());
        CHECK(p({"--rebuild", "--game", "st"}).error.empty());
    }
    {  // one mode at a time
        CHECK(!p({"--game", "st", "--continue", "--start"}).error.empty());
        CHECK(!p({"--list", "--install", "a.nds"}).error.empty());
    }
    {  // --install takes a file and finds the game itself
        const Options o = p({"--install", "C:\\roms\\st.nds"});
        CHECK(o.error.empty() && o.mode == Mode::Install && o.rom == "C:\\roms\\st.nds");
        CHECK(!p({"--install"}).error.empty());
        CHECK(!p({"--install", "a.nds", "--game", "st"}).error.empty());
    }
    {  // a missing value is not taken from the next option
        const Options o = p({"--game", "--continue"});
        CHECK(!o.error.empty());
        CHECK(!p({"--data-dir"}).error.empty());
    }
    {  // after --, everything goes to the game, even what looks like the launcher's options
        const Options o = p({"--game", "st", "--continue", "--", "--fullscreen", "--game", "x"});
        CHECK(o.error.empty() && o.game == "st");
        CHECK(o.game_args == (std::vector<std::string>{"--fullscreen", "--game", "x"}));
        CHECK(!p({"--game", "st", "--", "--fullscreen"}).error.empty());  // (no game is started to take them)
    }
    {  // help and version answer whatever else was typed
        CHECK(p({"--game", "zz", "--help"}).mode == Mode::Help);
        CHECK(p({"-h"}).mode == Mode::Help && p({"-h"}).error.empty());
        CHECK(p({"--version", "--list"}).mode == Mode::Version);
    }
    {  // a typo is caught, and so is it among help
        CHECK(!p({"--contiune"}).error.empty());
        CHECK(!p({"--hepl", "--help"}).error.empty());
    }
    {  // macOS's -psn_ argument from Finder is ignored
        CHECK(p({"-psn_0_12345"}).error.empty());
    }
    if (failures == 0) std::printf("launcher_cli: all passed\n");
    return failures == 0 ? 0 : 1;
}
