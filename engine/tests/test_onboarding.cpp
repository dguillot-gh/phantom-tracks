// First-time setup (remaster/onboarding/first_time_setup.h). What matters most: a player who has used the program before
// never sees it by surprise, and it writes nothing the player did not pick.
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <regex>
#include <string>
#include <vector>

#include "onboarding/first_time_setup.h"

using namespace ntr::setup;
namespace fs = std::filesystem;

namespace {

int failures = 0;
void check(bool ok, const std::string& what) {
    if (!ok) std::fprintf(stderr, "FAIL: %s\n", what.c_str()), ++failures;
}

Now games(Ini shared, Ini boat, Ini train) {
    return {std::move(shared), {{"boat", "PH", std::move(boat)}, {"train", "ST", std::move(train)}}};
}
std::string value(const std::vector<Write>& w, const std::string& key) {
    for (const auto& x : w) if (x.key == key) return x.value;
    return "";
}

void first_start_only() {
    const fs::path root = fs::temp_directory_path() / "pt_first_time_setup_test";
    const std::vector<fs::path> dirs = {root / "games/ph", root / "games/st", fs::path()};
    std::error_code ec;
    const auto clean = [&] { fs::remove_all(root, ec); fs::create_directories(root, ec); };
    const auto put = [&](const char* file, const char* text) {
        fs::create_directories((root / file).parent_path(), ec);
        std::ofstream(root / file) << text;
    };
    clean();
    check(!has_player_data(root, dirs), "an empty folder is a first start");
    put("shared.ini", "# note\nupdate_last_check=1700000000\n");
    check(!has_player_data(root, dirs), "the launcher's own update check is no player's setting: closed halfway, it comes back");
    fs::create_directories(root / "games/ph/saves", ec);
    check(!has_player_data(root, dirs), "an empty saves folder is no save");
    // every trace of an earlier version, one at a time
    for (const auto& [file, text] : std::vector<std::pair<const char*, const char*>>{
             {"shared.ini", "layout=bottom\n"}, {"shared.ini", "last_played=ph\n"}, {"shared.ini", "a_setting_of_tomorrow=1\n"},
             {"games/ph/settings.ini", "scale=4\n"}, {"games/st/settings.ini", "scale=4\n"}, {"games/ph/saves/game.sav", "x"},
             {"games/st/states/resume.state", "x"}, {"games/ph/rom/game.nds", "x"}, {"games/st/game/game.dll", "x"}}) {
        clean();
        put(file, text);
        check(has_player_data(root, dirs), std::string("counts as used before: ") + file + " " + text);
    }
    fs::remove_all(root, ec);

    check(opens_by_itself({}, false), "opens on a first start");
    check(!opens_by_itself({}, true), "never for a player with data");
    check(!opens_by_itself({{kDoneKey, "1"}}, false), "never again once done, skipped or marked, whatever was deleted since");
    check(!opens_by_itself({{kDoneKey, "0"}, {"setup_wizard_version", "1"}}, false), "a version number does not bring it back");
}

void untouched_writes_nothing() {
    // settings of every kind, also ones and values this version does not know
    const Now now = games({{"scale", "8"}, {"tex_filter", "7"}, {"frame_rate", "5"}, {"layout", "both"}, {"strange", "9"}},
                          {{"scale", "6"}, {"pad_mode", "1"}, {"auto_puzzles", "2"}, {"subtitles", "1"}}, {{"layout", "diagonal"}});
    Wizard w;
    w.begin(now, Device::Pc, true);
    check(w.controls() == kKeep && w.look() == kKeep, "run again starts on Keep my settings");
    while (w.next()) {}
    check(w.step() == Step::Overview && w.picks().empty() && w.changes().empty(), "run again, clicked through: nothing is written");
    w.toggle("auto_duet");
    w.toggle("auto_duet");
    check(w.picks().empty(), "a switch turned on and off again is not touched");
    w.toggle("auto_duet");
    check(w.picks().size() == 1 && value(w.picks(), "auto_duet") == "1", "only the switch that was turned is written");

    for (const Device d : {Device::Pc, Device::Phone}) {
        w.begin(games({}, {}, {}), d, false);
        check(w.picks().empty(), "first start, clicked through: the usual settings, nothing written");
        check(w.look() == kClassic && w.controls() == (d == Device::Pc ? kKeyboard : kTouch), "first start's picks");
    }
}

void looks() {
    Wizard w;
    w.begin(games({}, {}, {}), Device::Pc, false);
    w.pick_look(kEnhanced);
    check(value(w.picks(), "layout") == "single" && value(w.picks(), "wide") == "1" && value(w.picks(), "wide_mode") == "1", "Enhanced: one wide screen");
    check(value(w.picks(), "hd_text") == "1" && value(w.picks(), "frame_rate") == "1", "Enhanced: HD text, 60");
    w.begin(games({}, {}, {}), Device::Phone, false);
    w.pick_look(kEnhanced);
    check(value(w.picks(), "layout") == "single" && value(w.picks(), "frame_rate").empty() && value(w.picks(), "scale").empty(),
          "Enhanced on a phone: no higher resolution, no added pictures");

    w.begin(games({{"scale", "8"}, {"frame_rate", "3"}, {"tex_filter", "4"}}, {}, {}), Device::Pc, true);
    w.pick_look(kEnhanced);
    for (const char* k : {"scale", "frame_rate", "tex_filter"}) check(value(w.picks(), k).empty(), std::string("Enhanced lowers nothing: ") + k);
    w.pick_look(kClassic);
    check(value(w.picks(), "scale").empty() && value(w.picks(), "frame_rate") == "0", "Classic: the look only, and only what differs");

    // one game higher, one lower: the write says so, and the writer leaves the higher one
    w.begin(games({}, {{"scale", "8"}}, {{"scale", "2"}}), Device::Pc, true);
    w.pick_look(kEnhanced);
    const auto p = w.picks();
    check(std::any_of(p.begin(), p.end(), [](const Write& x) { return x.key == "scale" && x.value == "4" && x.at_least; }), "scale: at least 4x");

    // never by a set: gameplay, sound, light, renderer on a phone
    for (const auto& x : pick_table())
        for (const char* never : {"hero_mode", "auto_puzzles", "sail_speed", "rt_light", "contact_shadows", "glow", "cinema_dof", "audio_mode"})
            check(std::string(x.key) != never, std::string("not in a set: ") + never);
}

void controls_and_help() {
    Wizard w;
    w.begin(games({{"pad_mode", "2"}}, {}, {}), Device::Pc, true);
    w.pick_controls(kController);
    check(value(w.picks(), "stick") == "1" && value(w.picks(), "pad_mode") == "0", "Controller: the stick walks, the mode stays Auto");
    w.pick_controls(kKeep);
    check(w.picks().empty(), "back to Keep: nothing");

    w.begin(games({}, {{"subtitles", "1"}, {"fishing_assist", "1"}}, {}), Device::Pc, true);
    for (const auto& h : w.helpers()) {
        if (h.key == "fishing_assist") check(h.on && h.label == "Fishing assist (PH)", "shows what is set now, also set inside a game");
        if (h.key == "subtitles") check(!h.on && h.line.find("one game only") != std::string::npos, "says when only one game has it");
    }
    w.helpers_off();
    check(value(w.picks(), "fishing_assist") == "0" && value(w.picks(), "subtitles") == "0" && w.picks().size() == 2, "all off: only those that are on");
    check(w.changes().size() == 2, "the overview lists them");
}

std::vector<std::string> quoted(const std::string& s) {
    std::vector<std::string> out;
    static const std::regex q("\"([^\"]*)\"");
    for (auto it = std::sregex_iterator(s.begin(), s.end(), q); it != std::sregex_iterator(); ++it) out.push_back((*it)[1].str());
    return out;
}
std::string read(const char* p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}

void tables() {
    const std::string java = read(NTR_ONBOARDING_JAVA_PATH);
    const auto part = [&](const char* a, const char* b) {
        const size_t i = java.find(a), j = java.find(b);
        return i == std::string::npos || j == std::string::npos ? std::string() : java.substr(i, j - i);
    };
    std::vector<std::string> s, p;
    for (const auto& x : setting_table())
        for (const char* v : {x.key, x.pc, x.phone, x.label, x.values, x.names, x.kind, x.help}) s.emplace_back(v);
    for (const auto& x : pick_table())
        for (const char* v : {x.set, x.key, x.value, x.rule}) p.emplace_back(v);
    check(quoted(part("BEGIN_SETTINGS", "END_SETTINGS")) == s, "the phone's settings table is the same");
    check(quoted(part("BEGIN_PICKS", "END_PICKS")) == p, "the phone's picks are the same");
    // the usual values are the launcher's own
    const std::string launcher = read(NTR_ONBOARDING_LAUNCHER_PATH);
    for (const auto& x : setting_table())
        if (std::string(x.key) != "smooth_cuts" && std::string(x.key) != "auto_puzzles")  // (not a launcher row; a constant)
            check(launcher.find(std::string("{\"") + x.key + "\", \"" + x.pc + "\"}") != std::string::npos, std::string("the launcher's default: ") + x.key);
}

}  // namespace

int main() {
    first_start_only();
    untouched_writes_nothing();
    looks();
    controls_and_help();
    tables();
    std::printf("first-time setup: %s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}
