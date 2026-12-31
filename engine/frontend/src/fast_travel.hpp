// Fast travel, the part both games share: the adventure menu's Fast Travel tab lists the places the player has already
// opened in the game (Phantom Hourglass's Golden Frogs, Spirit Tracks's Warp Gates), and the one chosen is reached by
// the game's own warp. Here: what a game must answer (IFastTravelAdapter), and the tab's rows, cursor and taps. A
// game's side: ph_fast_travel.hpp, st_fast_travel.hpp. Plain logic, no SDL or OpenGL (tests/test_fast_travel.cpp).
#pragma once

#include <string>
#include <vector>

namespace ntr {

// A place to go. `region` groups the rows: the sea's quarter, the realm.
struct FastTravelDestination {
    int id = 0;
    const char* name = "";
    const char* region = "";
    bool unlocked = false;  // opened in the game by the player: only then can it be chosen
    const char* label = nullptr;  // its row's text, where that says more than the name
    std::string note = {};        // at the end of its row, and after its name on the line below: a temple floor's time
    const char* row() const { return !unlocked ? "???" : label ? label : name; }
};

// One game's fast travel. Every call is made on the game thread.
class IFastTravelAdapter {
public:
    virtual ~IFastTravelAdapter() = default;
    // Now: on the ship or the train, with the game taking the player's input (no scene, fade, message, battle).
    virtual bool CanFastTravelNow() const = 0;
    // Why not, in a few words for the menu ("" when it can).
    virtual const char* WhyNot() const = 0;
    // What opens a place that is not unlocked, for the menu.
    virtual const char* LockedHint() const = 0;
    // Every place, unlocked or not, as the game has it now; the same order each time, a region's together. The first
    // region is the tab's top left panel, then top right, bottom left and bottom right.
    virtual std::vector<FastTravelDestination> GetDestinations() const = 0;
    // Starts the game's own warp to it. False, and nothing done, if it is not unlocked or it cannot be now.
    virtual bool StartWarp(int dest_id) = 0;
    // Once a frame of the game, before it runs.
    virtual void TickFrame() = 0;
    // From StartWarp until the player has the controls back: the player's touches and buttons are not the game's.
    virtual bool IsWarpInProgress() const = 0;
};

namespace travel {

// What the tab shows: taken once, as the menu opens (the game waits while it is open).
struct View {
    std::vector<FastTravelDestination> places;
    bool can = false;
    std::string why, locked_hint;
    int marked = -1;                 // the place already chosen (its id), where one stays chosen: a temple's floor
    const char* mark = "";           // ...and the word at the end of its row
    const char* go = "Travel to ";   // the line under the panels, before the place's name
    const char* verb = "Travel";     // the A button's hint
    const char* locked = "Not opened yet";  // at the end of a locked place's row
};
View view(const IFastTravelAdapter& game);

struct Box {
    int x = 0, y = 0, w = 0, h = 0;
    bool contains(int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};
// The tab on the menu's canvas (640 x 360, both games): four panels, a region each, and a row for each place.
// A list of one region has one box instead, with a second column when its rows do not fit in one.
constexpr int kPanels = 4, kRowsInPanel = 5;
constexpr int kTitleY = 14;  // (the middle of a panel's title, from its top)
constexpr int kLineY = 307;  // the middle of the line under the panels
Box panel_box(const View& v, int panel);     // (a list of one region: one box in the middle, the others have no size)
int panel_of(const View& v, int row);          // the panel a place is in, or -1
const char* panel_title(const View& v, int panel);
Box row_box(const View& v, int row);
int row_at(const View& v, int x, int y);       // -1: none
// Where the cursor goes from `row`: dir 1 up, 2 down (round the column), 3 left, 4 right (the row beside it).
int move(const View& v, int row, int dir);
// The row the cursor starts on: the one marked, else the first unlocked, or 0.
int first_row(const View& v);
// Can the row be chosen now?
bool usable(const View& v, int row);
// The line under the panels for the row the cursor is on: why not, or what choosing it does.
std::string line(const View& v, int row);

}  // namespace travel
}  // namespace ntr
