// PhantomTracks' command line (GitHub issue #134): start one game or the other from a terminal or a shortcut, and
// install, rebuild or list the games without opening the launcher window. Parsing only; pc_suite_main.cpp acts on it.
#pragma once

#include <string>
#include <vector>

namespace ntr::launcher_cli {

// Exit codes, so scripts can tell "you typed it wrong" from "the game could not start". Anything else is the game's own.
enum ExitCode : int { kOk = 0, kUsage = 2, kCannotStart = 3 };

enum class Mode {
    Window,   // the launcher, as from a double click (--game picks which game it opens on)
    Continue, // --game <id> --continue: straight into the game from its resume state
    Start,    // --game <id> --start: straight to the game's title screen
    Install,  // --install <rom.nds>: identify the ROM, keep a copy and build it, in the terminal
    Rebuild,  // --game <id> --rebuild: build the kept ROM again, in the terminal
    List,     // --list: the games and whether each is installed and built
    Help,
    Version,
};

struct Options {
    Mode mode = Mode::Window;
    std::string game;                    // a registry id ("ph", "st"); empty: none given
    std::string data_dir;                // --data-dir; empty: the usual folder
    std::string rom;                     // --install's file
    std::string screenshots;             // --screenshots <dir>: the launcher's screens drawn into PNGs, then exit
    std::vector<std::string> game_args;  // everything after "--", passed to the game as is (Continue / Start)
    std::string error;                   // non-empty: a usage error to print (with the help) before exiting kUsage
};

inline const char* usage_text() {
    return "Usage: PhantomTracks [options] [-- game options]\n"
           "\n"
           "  --game <id>        Open the launcher on this game (ph or st)\n"
           "  --continue         With --game: continue the game from where you left off\n"
           "  --start            With --game: start the game at its title screen\n"
           "  --install <rom>    Install a Phantom Hourglass or Spirit Tracks ROM and build it\n"
           "  --rebuild          With --game: build the installed game again\n"
           "  --list             Show the games, whether each is installed, and the data folder\n"
           "  --data-dir <dir>   Use this folder for games, saves and settings\n"
           "  --screenshots <dir> Save pictures of the launcher's screens there, then exit (for development)\n"
           "  --version          Show the version\n"
           "  -h, --help         Show this help\n"
           "\n"
           "Anything after -- goes to the game itself, for example:\n"
           "  PhantomTracks --game st --continue -- --fullscreen\n"
           "\n"
           "Exit code: 0 done, 2 bad options, 3 the game could not be installed, built or started,\n"
           "otherwise the game's own exit code.\n";
}

inline Options parse(const std::vector<std::string>& args, const std::vector<std::string>& game_ids) {
    Options o;
    int modes = 0;  // how many of the mode options were given (only one may be)
    bool help = false, version = false;
    auto set_mode = [&](Mode m) {
        o.mode = m;
        modes++;
    };
    auto fail = [&](std::string msg) {
        if (o.error.empty()) o.error = std::move(msg);
    };
    for (size_t i = 0; i < args.size(); i++) {
        const std::string& a = args[i];
        auto value = [&](const char* name) -> std::string {
            if (i + 1 >= args.size() || args[i + 1].rfind("--", 0) == 0) {
                fail(std::string(name) + " needs a value");
                return "";
            }
            return args[++i];
        };
        if (a == "--") {
            o.game_args.assign(args.begin() + std::ptrdiff_t(i) + 1, args.end());
            break;
        } else if (a == "--game") {
            o.game = value("--game");
        } else if (a == "--data-dir") {
            o.data_dir = value("--data-dir");
        } else if (a == "--continue") {
            set_mode(Mode::Continue);
        } else if (a == "--start") {
            set_mode(Mode::Start);
        } else if (a == "--install") {
            set_mode(Mode::Install);
            o.rom = value("--install");
        } else if (a == "--rebuild") {
            set_mode(Mode::Rebuild);
        } else if (a == "--list") {
            set_mode(Mode::List);
        } else if (a == "--screenshots") {
            o.screenshots = value("--screenshots");
        } else if (a == "--version") {
            version = true;
        } else if (a == "-h" || a == "--help" || a == "/?") {
            help = true;
        } else if (a.rfind("-psn_", 0) == 0) {
            // (macOS Finder adds a process serial number when it opens an app bundle: not the player's option)
        } else {
            fail("Unknown option: " + a);
        }
    }
    if (!o.error.empty()) return o;
    if (help || version) {  // (answered whatever else was typed; help first)
        o.mode = help ? Mode::Help : Mode::Version;
        return o;
    }
    if (modes > 1) {
        fail("Choose one of --continue, --start, --install, --rebuild and --list");
        return o;
    }
    if (!o.game.empty()) {
        bool known = false;
        for (const std::string& id : game_ids) known = known || id == o.game;
        if (!known) {
            std::string ids;
            for (const std::string& id : game_ids) ids += (ids.empty() ? "" : ", ") + id;
            fail("Unknown game: " + o.game + " (the games are " + ids + ")");
            return o;
        }
    }
    const bool needs_game = o.mode == Mode::Continue || o.mode == Mode::Start || o.mode == Mode::Rebuild;
    if (needs_game && o.game.empty()) fail("This option needs --game <id>");
    if (o.mode == Mode::Install && !o.game.empty())
        fail("--install finds the game from the ROM itself; leave out --game");
    if (!o.game_args.empty() && o.mode != Mode::Continue && o.mode != Mode::Start)
        fail("Options after -- go to the game, so they need --continue or --start");
    return o;
}

}  // namespace ntr::launcher_cli
