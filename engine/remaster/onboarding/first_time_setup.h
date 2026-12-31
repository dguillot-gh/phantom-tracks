// First-time setup: three short questions and an overview, for a player who starts the program for the very first time.
//
// It holds only what the player picks. Nothing is copied, rounded or rewritten: a page left on "Keep my settings", or
// skipped, writes nothing, and picks() is the whole list of what will be written. No SDL, no files but the look for
// a player's own data. The phone's copy is OnboardingModel.java; test_onboarding.cpp compares the two tables.
#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace ntr::setup {

using Ini = std::map<std::string, std::string>;

// What a game has now. `kind`: "boat" or "train" (which of the helpers are its own).
struct Game {
    std::string kind;
    std::string name;
    Ini ini;
};
// The settings as they are, spelled the way setting_table() spells them (the caller translates old spellings).
struct Now {
    Ini shared;
    std::vector<Game> games;
};

enum class Device { Pc, Phone };
enum class Step { Controls, Look, Help, Overview };
inline constexpr int kSteps = 4;
inline constexpr int kKeep = -1;  // "Keep my settings", offered when the setup is run again
enum { kKeyboard = 0, kController = 1, kTouch = 2 };
enum { kClassic = 0, kEnhanced = 1 };

inline constexpr const char* kDoneKey = "setup_wizard_completed";

struct Setting {
    const char* key;
    const char* pc;      // the value when nothing is stored
    const char* phone;
    const char* label;
    const char* values;  // "0|1", and the words for them
    const char* names;
    const char* kind;    // the game that has it; "" = both
    const char* help;    // the line under a helper's switch; "" = not a helper
};
const std::vector<Setting>& setting_table();

struct Pick {
    const char* set;     // "keyboard", "controller", "touch", "classic", "enhanced-pc", "enhanced-phone"
    const char* key;
    const char* value;
    const char* rule;    // "min": a higher value the player has already is kept
};
const std::vector<Pick>& pick_table();

struct Card {
    int choice;
    std::string title, line;
    std::vector<std::string> points;
};
struct Helper {
    std::string key, label, line;
    bool on;
};
struct Write {
    std::string key, value;
    bool at_least;  // leave a game alone that has more already
};
struct Change {
    std::string label, from, to;
};

const char* step_title(Step s);
const char* step_line(Step s);
const char* step_tab(Step s);

class Wizard {
public:
    void begin(Now now, Device device, bool again);
    bool active() const { return active_; }
    bool again() const { return again_; }
    Step step() const { return Step(step_); }
    void go(int step);
    bool next();  // false on the last page
    bool back();  // false on the first page
    void close() { active_ = false; }

    int controls() const { return controls_; }
    int look() const { return look_; }
    void pick_controls(int c) { controls_ = c; }
    void pick_look(int l) { look_ = l; }
    std::vector<Card> controls_cards() const;
    std::vector<Card> look_cards() const;
    std::vector<Helper> helpers() const;
    void toggle(const std::string& key);
    void helpers_off();

    // Exactly what Start writes, and the same for the player to read.
    std::vector<Write> picks() const;
    std::vector<Change> changes() const;

private:
    std::vector<std::string> values_now(const Setting& s) const;  // one for each game that has it
    bool on_now(const Setting& s) const;
    std::string wanted(const std::string& key) const;  // "" = not touched
    bool stored(const Setting& s) const;

    Now now_;
    Device device_ = Device::Pc;
    bool active_ = false, again_ = false;
    int step_ = 0, controls_ = kKeyboard, look_ = kClassic;
    std::map<std::string, bool> touched_;
};

// Has somebody used this program before? Any setting, save, state, ROM or built game counts, and so does a file that
// cannot be read. Only what the launcher notes for itself (its update check) does not.
bool has_player_data(const std::filesystem::path& data_root, const std::vector<std::filesystem::path>& game_dirs);

// By itself the setup opens on a true first start only, once. There is no version number on purpose: an update must
// never bring it back.
inline bool opens_by_itself(const Ini& shared, bool player_data) { return !player_data && !shared.count(kDoneKey); }

}  // namespace ntr::setup
