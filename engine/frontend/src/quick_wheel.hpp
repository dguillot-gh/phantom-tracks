// The quick wheel: a ring of the items Link has (the game's own pictures) and his potions, over the waiting game. The
// chosen one is framed and named in the middle. Pure logic, no SDL or GL (tested in engine/tests/test_quick_wheel.cpp).
// Each game's adventure menu drawing (draw_wheel()) draws it with the game's own pictures, and its main.cpp fills the
// slots and runs it.
//
// D-pad Right held a moment opens it (DpadHold, below), and it stays up: every direction chooses, A takes, B closes it.
// The keyboard's F has two ways:
// - held: choose, and letting go takes the chosen one;
// - tapped: it stays up, A (or a click or a tap on a picture) takes, B or the button again closes it.
#pragma once

#include <cstdint>
#include <vector>

namespace ntr {

struct QuickWheelSlot {
    int id = -1;              // Game item ID (or potion kind: 1 red, 2 purple, 3 yellow)
    bool is_potion = false;   // true for potion bottle slots
    int potion_slot = -1;     // 0 or 1 when is_potion is true
    int count = -1;           // optional ammo count (-1: hidden)
    bool equipped = false;    // currently equipped item
    const char* name = "";    // display label (UTF-8 ASCII)
};

enum class QuickWheelAction : uint8_t {
    None = 0,
    Equip,
    DrinkPotion,
};

struct QuickWheelOut {
    QuickWheelAction action = QuickWheelAction::None;
    int slot_index = -1;  // index in the slots vector passed to step()
    int item_id = -1;     // QuickWheelSlot::id
    int potion_slot = -1; // QuickWheelSlot::potion_slot (0 or 1)
};

// Where the ring and its pictures are in a (win_w x win_h) window: the drawing and the presses go by the same places.
struct QuickWheelLayout {
    float cx = 0, cy = 0, radius = 0;  // the ring
    float icon = 0;                    // a picture's square side
    float scale = 1;                   // of the 640 x 360 it is designed at

    static QuickWheelLayout at(int win_w, int win_h, int count);
    void slot_center(int i, int count, float& x, float& y) const;
    int slot_at(float x, float y, int count) const;  // the picture at a window pixel, -1 none
};

class QuickWheel {
public:
    static constexpr float kDeadzone = 0.4f;
    static constexpr uint32_t kTapMs = 250;  // held no longer than this with nothing chosen: a tap, and it stays up

    struct In {
        uint32_t ms = 0;           // since it opened
        bool hold = false;         // the button that opened it is down
        bool accept = false;       // A went down
        bool cancel = false;       // B / Escape / Android Back went down
        int turn = 0;              // D-pad or arrow keys Left, Up (-1) / Right, Down (+1) went down
        float aim_x = 0.0f;        // the right stick (-1..1, right+)
        float aim_y = 0.0f;        // (-1..1, down+)
        int point = -1;            // the picture the mouse moved onto (-1: none, or it did not move)
        bool press = false;        // a click or a finger went down...
        int press_slot = -1;       // ...on this picture (-1: beside them all)
    };

    // `slots`: only what Link has. The one in hand is framed first. Nothing opens with no slots. `tapped`: opened by a
    // finger or by the D-pad held, so it stays up at once.
    void open(const std::vector<QuickWheelSlot>& slots, bool tapped = false);
    void close() { open_ = false, selected_ = -1; }

    bool is_open() const { return open_; }
    bool staying() const { return staying_; }   // tapped open: it waits for A, a press or B
    int selected() const { return selected_; }  // always a slot while open

    // The sector the stick points into: 0 is straight up (12 o'clock), going clockwise; -1 inside the deadzone.
    static int pick_wedge(float dx, float dy, int count, float deadzone = kDeadzone);

    // One frame. Closes itself when something is taken or it is left.
    QuickWheelOut step(const In& in, const std::vector<QuickWheelSlot>& slots);

    // D-pad Left (-1) / Right (+1) tapped, without the wheel: the item before or after the one in hand (never a potion), or -1
    // if there is no other.
    static int quick_cycle(const std::vector<QuickWheelSlot>& slots, int current_item_id, int dir);

    // Direct item key: returns requested_item_id if owned (non-potion) and not already in hand, else -1.
    static int item_key_equip(const std::vector<QuickWheelSlot>& slots, int current_item_id, int requested_item_id);

private:
    QuickWheelOut take(const std::vector<QuickWheelSlot>& slots);

    bool open_ = false, staying_ = false, chose_ = false, was_held_ = false;
    int selected_ = -1;
};

// What the player does, as it comes (buttons held, sticks, the mouse's place), made into the wheel's steps: a button is
// taken as it goes down, a stick only once it has rested (it may be walking Link as the wheel opens).
class QuickWheelInput {
public:
    struct Raw {
        uint32_t ms = 0;
        bool button = false;                // F: it opens, chooses and takes
        uint32_t held = 0, pressed = 0;     // DS buttons (Key bits): the arrow keys, A, B
        uint32_t dpad = 0;                  // a controller's own D-pad
        float left_x = 0, left_y = 0, right_x = 0, right_y = 0;
        bool back = false;                  // the phone's Back
        bool moved = false, press = false;  // the mouse moved to / a click or a finger went down at...
        float x = 0, y = 0;                 // ...this window pixel
    };
    // `held`: what is down as it opens, or may be (no press of it counts until let go).
    void begin(uint32_t held) { last_ = held, left_rested_ = right_rested_ = false; }
    QuickWheel::In step(const Raw& raw, const QuickWheelLayout& layout, int count);

private:
    uint32_t last_ = 0;
    bool left_rested_ = false, right_rested_ = false;
};

// A controller's own D-pad on foot. Left and Right have two jobs: tapped, the item before or after (as they are let go,
// so a hold never changes the item first); held a moment, the menu or the quick wheel. Up opens the map and Down the
// travel page as they go down, but only alone: a thumb that slips off Left or Right opens nothing.
class DpadHold {
public:
    static constexpr int kFrames = 15;  // a quarter of a second
    struct Out {
        int cycle = 0;  // -1 the item before, 1 the one after
        bool menu = false, wheel = false, map = false, travel = false;
    };
    // One game frame. `may`: these jobs are the D-pad's now; if not, a hold under way is dropped.
    Out step(uint32_t dpad, bool may);
    // What is down now has had its job: nothing more until it is let go.
    void seen(uint32_t dpad) { last_ = dpad, side_ = 0; }
    bool pending() const { return side_ != 0; }
    uint32_t side() const { return side_; }  // KeyLeft or KeyRight while it is held, else 0
    float fill() const { return side_ ? float(frames_) / float(kFrames) : 0.0f; }  // (for the ring on the screen's button)

private:
    uint32_t last_ = 0, side_ = 0;
    int frames_ = 0;
};

// A finger (or the mouse) on the game's own Items button: held it opens the wheel, let go sooner it is the game's tap,
// passed on then. `at_once`: it opens as the finger comes down (Phantom Hourglass, with the Adventure menu on).
class QuickWheelHold {
public:
    static constexpr int kFrames = 18;
    enum class Out : uint8_t { None, Eat, Open, Tap };  // Eat: the game does not see this touch
    // `may`: the wheel can open, and the touch is on that button.
    Out step(bool touching, bool may, bool at_once = false);
    void reset() { frames_ = 0; }

private:
    int frames_ = 0;
    bool last_ = false;
};

// Mouse wheel item cycling ("Mouse wheel picks items": 0 Off, 1 On, 2 Reversed).
// Adds fractional touchpad deltas to whole notches, respects SDL_MOUSEWHEEL_FLIPPED,
// and keeps no queue: a fast spin returns at most one step (-1 or +1) and drops excess whole notches.
class WheelCycle {
public:
    int step(float y, bool flipped, int mode, bool menu_open, bool over_minimap);
    void reset() { accum_ = 0.0f; }

private:
    float accum_ = 0.0f;
};

}  // namespace ntr
