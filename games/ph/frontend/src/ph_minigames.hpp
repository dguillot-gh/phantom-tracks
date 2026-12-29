// Phantom Hourglass's fishing with a stick or the keys. The game takes it by stylus only: a stroke down sets the hook
// at "PULL!" (and answers each later one), circles reel the fish in, and the stylus lifted is "LET GO!". Here the
// stick (or the arrows) is the stroke, A held the circles, neither the let go. B taps the back arrow.
// Measured in the game (course sea_fishing): a stroke up, or a tap, never sets the hook.
// Fishing assist (a setting, off by default): with a fish on the line A held does all three by itself.
// And the ship's wheel, on the way to the Ghost Ship (below).
// Pure logic, no SDL/GL (games/ph/tests/test_minigames.cpp).
#pragma once

#include <vector>

#include "obj_rect.hpp"
#include "stroke.hpp"

namespace ph::minigames {

constexpr int kCourseFishing = 2;  // sea_fishing (ph_warp.cpp)
constexpr int kCourseSalvage = 3;  // sea_salvage: the arm under the sea
constexpr int kSeaHalf = 142;           // ...the sea it builds reaches this far from the middle (DS pixels)
constexpr uint32_t kDeepSea = 0xFF081233;  // ...and past it goes toward this, the deep's colour
// The dream a file's story opens with (a cutscene played over Mercay Island): past the DS's sides its tunnel ends and the
// sky shows, so it stays 4:3.
constexpr int kCourseDream = 11, kMapDream = 0, kSceneDream = 110;
constexpr uint32_t kDreamNewGame = 2, kDreamLoaded = 30;  // ...its scene's number, in the opening and as a file loads
                                                          // (29 is the beach after it, wide as any other)
constexpr int kCourseMolida = 12, kMapRange = 11;  // the Shooting Range's room

// The mini-games with 3D on both screens, and what fills the window. Joined: one view over the two screens, each drawn
// wider (fishing, the Shooting Range). Touch: the touch screen's view alone (the salvage dive: the top screen is the
// ship above, another view).
enum class WideView { None, Joined, Touch };
constexpr WideView wide_view(int course, int map) {
    if (course == kCourseFishing || (course == kCourseMolida && map == kMapRange)) return WideView::Joined;
    return course == kCourseSalvage ? WideView::Touch : WideView::None;
}

// The Shooting Range as one picture (the seam camera, single_screen.hpp): the hut's own walls in it, from the top down, in
// DS pixels (192 high, x from the middle; measured in the game, whose camera stands still there).
struct Outline { float x, y; };
constexpr Outline kHutLeft[] = {{-75.2f, 0}, {-89.6f, 71.6f}, {-75.7f, 71.6f}, {-75.7f, 77}, {-72.4f, 83.5f}, {-82.4f, 142},
                                {-81.0f, 145}, {-69.0f, 168}, {-61.5f, 192}};
constexpr Outline kHutRight[] = {{76.5f, 0}, {90.4f, 70.2f}, {65.2f, 70.6f}, {69.0f, 80}, {77.8f, 142.6f}, {83.1f, 146.6f},
                                 {76.0f, 159}, {63.2f, 192}};
// A touch on the hut above the touch screen (y below 0): the point on the touch screen the same way from Link, who shoots
// from its middle, so that a finger on a target aims at it as one near him does.
constexpr float kRangeLinkX = 127, kRangeLinkY = 96, kRangeTouchTop = 20;
inline void range_touch(float& x, float& y) {
    if (y >= kRangeTouchTop) return;
    x = kRangeLinkX + (x - kRangeLinkX) * (kRangeLinkY - kRangeTouchTop) / (kRangeLinkY - y), y = kRangeTouchTop;
}
constexpr float kHutHud = 112;  // the timer and the high score beside its roof (the phone's buttons are in the corners)
constexpr float kRangeSight = -110.0f;  // the aim's line drawn as far as the targets' back row

// A mini-game is on, and the game has no Menu button up: the quick wheel and the Adventure menu stay closed too. The
// Cannon Game, fishing, salvage, and the Shooting Range (Molida Island, room 11) once its bow is in Link's hands; the hut
// is a room like any other until then. Not the ship's wheel, where the game's own Menu is up.
constexpr bool menus_closed(int course, int map, bool range_bow) {
    return course == 1 || course == kCourseFishing || course == 3 || (course == 12 && map == 11 && range_bow);
}

// What the game shows of the fight, from its sprites (ph_text.hpp touch_objs): the tension gauge at the left edge
// (at the right in a left-handed save), its marker's height (27 at the top, safe; past 130 it is in the red and the line
// breaks), and the fish's distance, which goes while "LET GO!" (or "PULL!") is up. The game shows them every other frame.
struct FishingHud {
    bool gauge = false;
    int marker = 0;
    bool distance = false;
};
FishingHud read_fishing(const std::vector<ntr::ObjRect>& objs);

struct FishingIn {
    bool active = false;           // the fishing screen, with no message over it
    float x = 0.0f, y = 0.0f;      // the stick or the arrows, -1..1 (y down)
    bool reel = false;             // A held
    bool leave_pressed = false;    // B going down
    bool assist = false;           // the setting
    FishingHud hud;
};

class Fishing {
public:
    static constexpr float kCenterX = 128.0f, kCenterY = 115.0f;
    static constexpr float kPull = 55.0f;       // a stroke: from this far on one side of the centre to the other
    static constexpr float kReel = 40.0f;       // the circles' radius
    static constexpr float kReelTurn = 0.3f;    // radians a frame
    static constexpr float kPenStep = 12.0f;    // pixels a frame
    static constexpr float kPushed = 0.5f;      // the stick past this is a stroke
    static constexpr int kBackX = 15, kBackY = 178;
    // The assist: from here on it pulls until the marker is back up at kSafe; the fight is over once the gauge has
    // been gone kGaugeGone frames.
    static constexpr int kSafe = 50, kTense = 85, kRed = 115, kGaugeGone = 8;

    Fishing() { pen_.set_max_step(kPenStep); }
    ntr::TouchPoint step(const FishingIn& given);
    bool pulling() const { return pull_ != Pull::None; }
    bool reeling() const { return reeling_; }

private:
    enum class Pull { None, Start, Stroke };
    ntr::StrokeEmitter pen_;
    Pull pull_ = Pull::None;
    bool reeling_ = false;
    void assist(FishingIn& in);
    FishingHud hud_;       // as last shown
    int hud_age_ = 1000;   // frames since
    bool tense_ = false;
    float angle_ = 0.0f;
    float nx_ = 0.0f, ny_ = 0.0f;  // the stroke's direction
};

// The ship's wheel: only in the fog before the Ghost Ship is the ship steered by hand. The game takes a touch held to one
// side of the middle, at any height: the farther out, the harder the turn, and lifted the wheel straightens itself.
// Measured in the game (USA): the sea's camera is worked by its controller 7 there and by 8 everywhere else at sea, and
// the Jump and Route buttons are gone. Both are asked for, so nothing here is on in ordinary sailing.
constexpr uint32_t kWheelCamera = 7;
bool at_wheel(uint32_t camera_controller, const std::vector<ntr::ObjRect>& touch_objs);

struct WheelIn {
    bool active = false;
    float x = 0.0f;                 // the stick or the keys, -1 left..1 right
    bool mouse = false;             // the mouse's button held on the view...
    float mouse_x = 128.0f;         // ...here (DS pixels, a widescreen margin's past 0..255)
};
struct Wheel {
    static constexpr float kCenterX = 128.0f;
    static constexpr float kReach = 82.0f;     // from the middle, a full turn: short of the lever (x 216 on)
    static constexpr float kLeast = 12.0f;     // ...and the lightest
    static constexpr float kDeadZone = 0.20f;  // of the stick
    static constexpr int kY = 150;             // above Menu, below the lever
    static ntr::TouchPoint step(const WheelIn& in);
};

}  // namespace ph::minigames
