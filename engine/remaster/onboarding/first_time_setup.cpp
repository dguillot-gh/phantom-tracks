#include "first_time_setup.h"

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <fstream>
#include <string_view>
#include <system_error>

namespace ntr::setup {

// (the same tables, in the same order, are in OnboardingModel.java)
const std::vector<Setting>& setting_table() {
    static const std::vector<Setting> t = {
        {"pad_mode", "0", "0", "Input mode", "0|1|2", "Auto|Controller|Touch", "", ""},
        {"pad_play", "1", "1", "Button actions", "0|1", "Off|On", "", ""},
        {"stick", "0", "0", "Analog stick movement", "0|1", "Off|On", "", ""},
        {"layout", "bottom", "bottom", "Screen layout", "bottom|top|both|single|auto", "Touch|Top|Both|Single|Auto", "", ""},
        {"renderer", "opengl", "opengl", "Renderer", "software|opengl", "Software|OpenGL", "", ""},
        {"scale", "4", "2", "Resolution", "2|4|6|8", "2x|4x|6x|8x", "", ""},
        {"wide", "0", "0", "Widescreen", "0|1", "Off|On", "", ""},
        {"wide_mode", "1", "1", "Widescreen shape", "1|2|3", "16:9|21:9|16:10", "", ""},
        {"tex_filter", "0", "0", "Texture filter", "0|1|2|3|4|5|6|7", "Off|Smooth|xBR 2x|xBR 3x|xBR 4x|HQ2x|HQ3x|HQ4x", "", ""},
        {"hd_text", "0", "0", "HD text", "0|1", "Off|On", "", ""},
        {"fixes", "0", "0", "3D fixes", "0|1|2|3", "Off|Fewer seams|Stable textures|Both", "", ""},
        {"frame_rate", "0", "0", "3D frame rate", "0|1|2|3|4|5", "Off|60|120|144|165|240", "", ""},
        {"smooth_cuts", "0", "0", "Smooth camera cuts", "0|1", "Off|On", "", ""},
        {"auto_puzzles", "0", "0", "Auto Puzzle Solve", "0|1", "Off|On", "boat", "Drawing and rubbing puzzles solve themselves."},
        {"fishing_assist", "0", "0", "Fishing assist", "0|1", "Off|On", "boat", "Hold A to play a hooked fish."},
        {"auto_hourglass", "0", "0", "Auto hourglass", "0|1", "Off|On", "boat", "Draws the hourglass sign for you."},
        {"auto_duet", "0", "0", "Spirit Flute Auto Duet", "0|1", "Off|On", "train", "Plays your part of the duets."},
        {"subtitles", "0", "0", "Subtitles", "0|1", "Off|On", "", "Shows the top screen's dialogue on the touch screen too."},
        {"button_text", "0", "0", "Button names in text", "0|1", "Off|On", "", "The game's texts name your keys and buttons."},
    };
    return t;
}

// The controls stay on Auto whatever is picked: it follows the keyboard, a controller and a finger by itself.
const std::vector<Pick>& pick_table() {
    static const std::vector<Pick> t = {
        {"keyboard", "pad_mode", "0", ""},
        {"keyboard", "pad_play", "1", ""},
        {"controller", "pad_mode", "0", ""},
        {"controller", "pad_play", "1", ""},
        {"controller", "stick", "1", ""},
        {"touch", "pad_mode", "0", ""},
        {"classic", "layout", "bottom", ""},
        {"classic", "wide", "0", ""},
        {"classic", "tex_filter", "0", ""},
        {"classic", "hd_text", "0", ""},
        {"classic", "fixes", "0", ""},
        {"classic", "frame_rate", "0", ""},
        {"classic", "smooth_cuts", "0", ""},
        {"enhanced-pc", "layout", "single", ""},
        {"enhanced-pc", "renderer", "opengl", ""},
        {"enhanced-pc", "scale", "4", "min"},
        {"enhanced-pc", "wide", "1", ""},
        {"enhanced-pc", "wide_mode", "1", ""},
        {"enhanced-pc", "tex_filter", "2", "min"},
        {"enhanced-pc", "hd_text", "1", ""},
        {"enhanced-pc", "fixes", "3", ""},
        {"enhanced-pc", "frame_rate", "1", "min"},
        {"enhanced-pc", "smooth_cuts", "1", ""},
        {"enhanced-phone", "layout", "single", ""},
        {"enhanced-phone", "wide", "1", ""},
        {"enhanced-phone", "wide_mode", "1", ""},
        {"enhanced-phone", "tex_filter", "1", "min"},
        {"enhanced-phone", "hd_text", "1", ""},
    };
    return t;
}

namespace {

std::vector<std::string> split(std::string_view s) {
    std::vector<std::string> out;
    for (size_t at = 0;;) {
        const size_t bar = s.find('|', at);
        out.emplace_back(s.substr(at, bar == std::string_view::npos ? bar : bar - at));
        if (bar == std::string_view::npos) return out;
        at = bar + 1;
    }
}

std::string word_for(const Setting& s, const std::string& value) {
    const auto values = split(s.values), names = split(s.names);
    for (size_t i = 0; i < values.size() && i < names.size(); i++)
        if (values[i] == value) return names[i];
    return value;
}

const char* controls_set(int c) {
    return c == kKeyboard ? "keyboard" : c == kController ? "controller" : c == kTouch ? "touch" : "";
}
const char* look_set(int l, Device d) {
    return l == kClassic ? "classic" : l != kEnhanced ? "" : d == Device::Pc ? "enhanced-pc" : "enhanced-phone";
}

}  // namespace

const char* step_title(Step s) {
    switch (s) {
        case Step::Controls: return "How do you play?";
        case Step::Look: return "How should it look?";
        case Step::Help: return "Want any help?";
        default: return "Ready to play";
    }
}
const char* step_line(Step s) {
    switch (s) {
        case Step::Controls: return "You can switch at any time while you play.";
        case Step::Look: return "You can change every part of it later in Settings.";
        case Step::Help: return "Turn on only what you want.";
        default: return "Nothing is saved before you press Start.";
    }
}
const char* step_tab(Step s) {
    switch (s) {
        case Step::Controls: return "1. Controls";
        case Step::Look: return "2. Look";
        case Step::Help: return "3. Help";
        default: return "4. Overview";
    }
}

void Wizard::begin(Now now, Device device, bool again) {
    now_ = std::move(now);
    device_ = device;
    active_ = true;
    again_ = again;
    step_ = 0;
    controls_ = again ? kKeep : device == Device::Phone ? kTouch : kKeyboard;
    look_ = again ? kKeep : kClassic;
    touched_.clear();
}

void Wizard::go(int step) { step_ = std::clamp(step, 0, kSteps - 1); }
bool Wizard::next() {
    if (step_ >= kSteps - 1) return false;
    step_++;
    return true;
}
bool Wizard::back() {
    if (step_ <= 0) return false;
    step_--;
    return true;
}

std::vector<Card> Wizard::controls_cards() const {
    std::vector<Card> c;
    if (again_) c.push_back({kKeep, "Keep my settings", "Your controls stay as they are.", {}});
    c.push_back({kKeyboard, "Keyboard & mouse", "Keys to walk, the mouse to point.", {"The mouse is the stylus", "A controller works too when you plug one in"}});
    c.push_back({kController, "Controller", "Walk with the left stick.", {"The further the stick, the faster you go", "A pointer comes up where one is needed"}});
    c.push_back({kTouch, "Touch", "Tap and draw, as on the DS.", {"For a phone, a tablet or a touch screen", "A controller works too when you connect one"}});
    return c;
}

std::vector<Card> Wizard::look_cards() const {
    std::vector<Card> c;
    if (again_) c.push_back({kKeep, "Keep my settings", "Your picture stays as it is.", {}});
    c.push_back({kClassic, "Classic", "As on the DS.", {"The original 4:3 picture", "No filters"}});
    if (device_ == Device::Pc)
        c.push_back({kEnhanced, "Enhanced", "One wide screen, sharp and smooth.", {"Widescreen 16:9", "Smooth 60 pictures a second", "HD text and sharper textures"}});
    else
        c.push_back({kEnhanced, "Enhanced", "One wide screen, light on the phone.", {"Widescreen 16:9", "HD text and smoother textures"}});
    return c;
}

std::vector<std::string> Wizard::values_now(const Setting& s) const {
    const std::string def = device_ == Device::Pc ? s.pc : s.phone;
    const auto of = [&](const Ini& ini, const std::string& other) {
        const auto it = ini.find(s.key);
        return it != ini.end() && !it->second.empty() ? it->second : other;
    };
    const std::string shared = of(now_.shared, def);
    std::vector<std::string> out;
    for (const auto& g : now_.games)
        if (!*s.kind || g.kind == s.kind) out.push_back(of(g.ini, shared));
    if (out.empty()) out.push_back(shared);
    return out;
}

bool Wizard::on_now(const Setting& s) const {
    const auto v = values_now(s);
    return std::all_of(v.begin(), v.end(), [](const std::string& x) { return x == "1"; });
}

bool Wizard::stored(const Setting& s) const {
    if (now_.shared.count(s.key)) return true;
    return !now_.games.empty() && std::all_of(now_.games.begin(), now_.games.end(), [&](const Game& g) {
        return (*s.kind && g.kind != s.kind) || g.ini.count(s.key);
    });
}

std::vector<Helper> Wizard::helpers() const {
    std::vector<Helper> out;
    for (const auto& s : setting_table()) {
        if (!*s.help) continue;
        std::string label = s.label;
        if (*s.kind)
            for (const auto& g : now_.games)
                if (g.kind == s.kind && !g.name.empty()) { label += " (" + g.name + ")"; break; }
        const auto it = touched_.find(s.key);
        std::string line = s.help;
        if (it == touched_.end()) {
            const auto v = values_now(s);
            if (std::adjacent_find(v.begin(), v.end(), std::not_equal_to<>()) != v.end()) line += " Now on in one game only.";
        }
        out.push_back({s.key, label, line, it != touched_.end() ? it->second : on_now(s)});
    }
    return out;
}

void Wizard::toggle(const std::string& key) {
    for (const auto& s : setting_table()) {
        if (key != s.key || !*s.help) continue;
        const auto it = touched_.find(key);
        touched_[key] = !(it != touched_.end() ? it->second : on_now(s));
        const auto v = values_now(s);  // back to what it was: not touched
        const std::string want = touched_[key] ? "1" : "0";
        if (std::all_of(v.begin(), v.end(), [&](const std::string& x) { return x == want; })) touched_.erase(key);
    }
}

void Wizard::helpers_off() {
    for (const auto& s : setting_table()) {
        if (!*s.help) continue;
        const auto v = values_now(s);
        if (std::all_of(v.begin(), v.end(), [](const std::string& x) { return x == "0"; })) touched_.erase(s.key);
        else touched_[s.key] = false;
    }
}

std::string Wizard::wanted(const std::string& key) const {
    if (const auto it = touched_.find(key); it != touched_.end()) return it->second ? "1" : "0";
    for (const std::string_view set : {std::string_view(controls_set(controls_)), std::string_view(look_set(look_, device_))})
        for (const auto& p : pick_table()) {
            if (set != p.set || key != p.key) continue;
            if (std::string_view(p.rule) != "min") return p.value;
            for (const auto& s : setting_table()) {
                if (key != s.key) continue;
                const auto v = values_now(s);  // (every game has at least that much: leave them all alone)
                if (std::all_of(v.begin(), v.end(), [&](const std::string& x) { return std::atoi(x.c_str()) >= std::atoi(p.value); }))
                    return "";
            }
            return p.value;
        }
    return "";
}

std::vector<Write> Wizard::picks() const {
    std::vector<Write> out;
    for (const auto& s : setting_table()) {
        const std::string want = wanted(s.key);
        if (want.empty()) continue;
        const auto v = values_now(s);
        const bool same = std::all_of(v.begin(), v.end(), [&](const std::string& x) { return x == want; });
        // Enhanced also writes a value that is the usual one but stored nowhere: the launcher passes on only what is
        // stored (wide without a wide_mode would be no widescreen).
        if (!same || (look_ == kEnhanced && !stored(s) && !*s.help)) out.push_back({s.key, want, std::any_of(pick_table().begin(), pick_table().end(), [&](const Pick& p) {
                               return look_set(look_, device_) == std::string_view(p.set) && std::string_view(s.key) == p.key &&
                                      std::string_view(p.rule) == "min";
                           })});
    }
    return out;
}

std::vector<Change> Wizard::changes() const {
    std::vector<Change> out;
    for (const auto& [key, want, at_least] : picks())
        for (const auto& s : setting_table()) {
            if (key != s.key) continue;
            const auto v = values_now(s);
            if (std::all_of(v.begin(), v.end(), [&](const std::string& x) { return x == want; })) continue;
            const bool mixed = std::adjacent_find(v.begin(), v.end(), std::not_equal_to<>()) != v.end();
            out.push_back({s.label, mixed ? "different in each game" : word_for(s, v[0]), word_for(s, want)});
        }
    return out;
}

namespace {

bool own_note(std::string_view key) {
    return key == "update_last_check" || key == "update_last" || key == "update_code" || key == "update_tag" ||
           key == "update_url";
}

bool ini_has_settings(const std::filesystem::path& p) {
    std::error_code ec;
    if (!std::filesystem::exists(p, ec)) return bool(ec);
    std::ifstream f(p);
    if (!f) return true;  // it is there and cannot be read: somebody's
    for (std::string line; std::getline(f, line);) {
        const size_t eq = line.find('=');
        if (eq == std::string::npos || eq == 0 || line[0] == '#' || line[0] == ';') continue;
        if (!own_note(std::string_view(line).substr(0, eq))) return true;
    }
    return false;
}

bool folder_has_files(const std::filesystem::path& p) {
    std::error_code ec;
    if (!std::filesystem::is_directory(p, ec)) return false;
    std::filesystem::directory_iterator it(p, ec);
    return bool(ec) || it != std::filesystem::directory_iterator();
}

}  // namespace

bool has_player_data(const std::filesystem::path& data_root, const std::vector<std::filesystem::path>& game_dirs) {
    if (ini_has_settings(data_root / "shared.ini")) return true;
    for (const auto& dir : game_dirs) {
        if (dir.empty()) continue;
        if (ini_has_settings(dir / "settings.ini")) return true;
        for (const char* sub : {"saves", "states", "rom", "game"})
            if (folder_has_files(dir / sub)) return true;
    }
    return false;
}

}  // namespace ntr::setup
