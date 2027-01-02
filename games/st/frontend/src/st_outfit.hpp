// Spirit Tracks: Link's outfit override (As in the story / Green clothes / Engineer's uniform).
// Hooks Inventory::HasRecruitUniform() as an `after` hook (games/st/frontend/config/<release>/hooks.txt)
// and changes the return value ONLY for verified visual/model/driver callers without ever writing to
// Inventory::mFlags or Inventory::mUnk_12, leaving the save data untouched.
#pragma once

#include <cstdint>
#include <string>

struct NtrCpu;

namespace st::outfit {

// Menu / settings choice for Link's outfit. Default is Story (0), which always returns the game's own answer.
// Note on Spirit Tracks naming:
//   HasRecruitUniform() == true  -> Hyrule Recruit's Uniform (green clothes: green.bin/nsbtx, Train/driver/green.nsbtx)
//   HasRecruitUniform() == false -> Royal Engineer's Uniform (blue uniform: loco.bin/nsbtx, Train/driver/deep_blue.nsbtx)
enum class Mode : int {
    Story = 0,
    Green = 1,
    Uniform = 2,
};

// Classification of Inventory::HasRecruitUniform() callers by return address (LR).
// Only visual/model/driver callers may be overridden; dialogue, inventory UI, storyboard/event,
// and unknown callers always keep the game's true answer.
enum class Caller : int {
    Unknown = 0,
    FileChoice,       // ov000 func_ov000_0208e858: which of the two files a scene loads (none is there yet)
    PlayerModel,      // ov000 model/texture/render-state loaders (green.bin/nsbtx vs loco.bin/nsbtx)
    PlayerLandIcon,   // ov031 PlayerLinkActor::func_ov031_020dccbc (Link's on-foot sprite/icon)
    TrainDriver,      // ov001 UnkStruct_027e0d00::func_ov001_020bf768 & ov026 UnkStruct_027e0ce0_38 ctor
    InventoryUi,      // ov002 002_Collect (Collection / inventory screen)
    DialogueOrEvent,  // ov062 ActorUnkNICO, ov088 ActorUnkDMCH, ov006 006_Paint, ov011 011_WorldMap
};

// Pure decision rule: given the setting, the game's own answer (owns and wears the recruit uniform) and which caller
// asked, returns the answer for HasRecruitUniform(). "Story" always returns the game's own. A chosen outfit stays on in
// the scene where the story has him change (Zelda's room): the scene runs the same either way.
inline bool resolve(Mode setting, bool game_answer, Caller caller) {
    if (setting == Mode::Story) return game_answer;
    switch (caller) {
        case Caller::FileChoice:
        case Caller::PlayerModel:
        case Caller::PlayerLandIcon:
        case Caller::TrainDriver:
            return setting == Mode::Green;
        case Caller::InventoryUi:
        case Caller::DialogueOrEvent:
        case Caller::Unknown:
            return game_answer;
    }
    return game_answer;
}

// Of the two files only the loaded one can be worn: in a scene with one of them (a dungeon), a setting changed there waits
// for the next scene, and whatever asks for Link's model or icon meanwhile gets the one that is there.
inline bool there(bool answer, bool green_loaded, bool uniform_loaded) {
    return green_loaded == uniform_loaded ? answer : green_loaded;
}

// Parse settings.ini value for link_outfit. Missing, empty, or unknown words default to Mode::Story.
inline Mode parse_setting(const std::string& v) {
    if (v == "green" || v == "1") return Mode::Green;
    if (v == "uniform" || v == "2") return Mode::Uniform;
    return Mode::Story;
}

// Canonical settings.ini word for a Mode.
inline const char* setting_name(Mode m) {
    switch (m) {
        case Mode::Green: return "green";
        case Mode::Uniform: return "uniform";
        case Mode::Story:
        default: return "story";
    }
}

inline Mode from_index(int index) {
    if (index == 1) return Mode::Green;
    if (index == 2) return Mode::Uniform;
    return Mode::Story;
}

inline int to_index(Mode m) { return static_cast<int>(m); }

// True when this Spirit Tracks ROM release has verified HasRecruitUniform() and caller addresses.
// Releases without known addresses return false so the menu row is greyed out.
bool usable(const std::string& game_code, int revision = 0);

// Select the active ROM release's caller return-address table (clears to unsupported on unknown releases).
bool set_release(const std::string& game_code, int revision = 0);

// Set / read the active outfit mode (lock-free atomic; safe across UI and game threads).
void set_mode(Mode m);
Mode mode();

// The release set (st_outfit_hook.cpp's addresses go by it).
enum class Release : int { None = 0, Usa, Eur, Eur1 };
Release release();

// Whether Link should change where he stands: set when the setting changes, taken by update().
void want_change(bool on);
bool change_wanted();
// Link changes, if it is wanted; every frame that the player controls him on foot (st_pad_field), so never in a
// cutscene. (st_outfit_hook.cpp)
void update(NtrCpu* c);

// The scenes (the game's numbers) whose pictures fill the DS's texture memory: the Tower (19 to 23), the temples and the
// bosses (to 39). The second outfit's picture took the room of what was loaded after it there: Zelda's Phantom was black
// on the Demon Train's roof (36), and some of the others had less than 1 KB left. Only the worn one is loaded there, as
// the game does; a new setting shows with the next area.
inline constexpr uint32_t kFirstFullScene = 19, kLastFullScene = 39;
inline bool full_scene(uint32_t scene) { return scene >= kFirstFullScene && scene <= kLastFullScene; }

// Whether a scene loads the outfit it would leave out as well, so that he can change into it at once: the main player's
// (player 0, flags as on foot, not a battle's bit 2) files 3 and 4, on the first pass, not in a full scene, and with
// plenty of room. The scenes looked at had 800 to 930 KB free then, and 108 KB or more in play.
inline constexpr uint32_t kRoomForBoth = 600 * 1024;
inline bool load_both(uint32_t scene, uint32_t player, uint32_t file, uint32_t first_pass, uint32_t flags,
                      uint32_t bytes_free) {
    return !full_scene(scene) && player == 0 && (file == 3 || file == 4) && first_pass != 0 && flags != 0 &&
           !(flags & 4) && bytes_free >= kRoomForBoth;
}

// Classify a guest return address (LR, with or without Thumb bit 0) against the active release's table.
Caller classify_lr(uint32_t lr);

}  // namespace st::outfit
