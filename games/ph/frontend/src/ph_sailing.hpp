// Free sailing (the "Free sailing" setting): the ship goes where the stick points, with no route drawn
// on the sea chart first.
//
// The game's ship only ever follows a route, and it stays that way: the route is rewritten a little ahead of the ship
// each frame, toward where the player steers. So the ship's own code still turns it, stops it at land and rocks,
// meets enemies and cyclones, docks and changes sea.
//
// Measured 2026-12-23 on the USA release (AZEE) with the PC build:
// - The route is an object at the pointer 0x0218EE9C (Europe 0x0218EF1C, Korea 0x02190390): +4 its first point and +8 the end of its room (257 points of x, y,
//   z, Q12, y 0); +0xC the last point's index (low half) and the next point's (high half; -1: not sailing).
// - Points rewritten while the ship sails are followed at once. The farther they are off its bow the
//   faster it turns and the slower it goes: at 55 degrees 24 a second and two thirds of its speed, from about 75 it
//   stops and turns on the spot (34 a second). At the last point it stops and the
//   lever goes, so the route must never run out.
// - Without a route (the deck with no lever, or the chart up) points written do nothing: the game wants a line begun
//   with the stylus at the ship, then its GO! button. Launch does that.
// - The world: a pixel of the chart (256 x 192, each sea its own) is one unit (4096) of the sea.
// - The view's angle is the active camera's (ph_freecam.hpp) +0x226 and +0x22A, 0x10000 a turn, 0 looking north.
//
// - The ship itself: 0x027E0F94 its place and 0x027E0FAC its heading (0x10000 a turn, 0 south), both in DTCM. The game
//   starts each step from them, so a standing ship written elsewhere is there. It takes no speed below 0.
// Plain work, no SDL or OpenGL: tests/test_sailing.cpp.
#pragma once

#include "ph_release.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "ph_boat.hpp"
#include "touch_seq.hpp"

namespace ph::sailing {

using Peek = std::function<uint32_t(uint32_t)>;
using Poke = std::function<bool(uint32_t, uint32_t)>;

constexpr float kPi = 3.14159265358979323846f;

// A place on the sea, in chart pixels (x right, y down: south).
struct Point {
    float x = 0, y = 0;
};
constexpr float kChartX = 128.7f, kChartY = 96.5f;  // the sea's (0, 0) on the chart
Point to_chart(int32_t world_x, int32_t world_z);
int32_t world_x(float chart_x);
int32_t world_z(float chart_y);

// Headings are radians: 0 south (down the chart), pi/2 east (right).
float wrap_angle(float rad);  // into -pi..pi

struct Addresses {
    uint32_t player_pos = 0;  // the ship's place (Q12 x, y, z)
    uint32_t route = 0;       // -> the route
    uint32_t player_angle = 0;  // the ship's heading (16 bits)
    bool known() const { return player_pos && route; }
};
Addresses addresses_for(Release release);  // (known for "AZEE", "AZEP" and "AZEK")
void set_release(Release release);
const Addresses& release_addresses();

struct Route {
    bool ok = false;      // the object is there and looks as it should: nothing is written otherwise
    uint32_t object = 0, points = 0;
    int last = -1, next = -1;
};
constexpr int kRoutePoints = 250;  // most points written (the game has room for 257)
Route read_route(const Addresses& a, const Peek& peek);
// The Go / Stop lever as read back, without the one a cyclone leaves behind: it carries a moving ship off with no route,
// and the lever's sprite stays in the game's buffer, on Go, though it is no longer drawn. (No route: no lever.)
ph::boat::Readback lever_with_route(ph::boat::Readback rb, const Route& route);
// The whole route: `n` points, the ship going to the second.
bool write_route(const Route& r, const Point* p, int n, const Poke& poke);

constexpr uint32_t kCameraAngle = 0x226, kCameraAngleTo = 0x22A;  // the camera's angle and the one it goes to
// The heading the camera at `cam` looks along, and turning it there.
float camera_heading(uint32_t cam, const Peek& peek);
void turn_camera(uint32_t cam, float heading, const Peek& peek, const Poke& poke);

// The wheel: the stick -> the route just ahead of the ship, and the view brought round behind it.
class Helm {
public:
    static constexpr float kMaxLead = 55 * kPi / 180;  // the route's most off the bow: more and the ship stops to turn
    static constexpr float kAhead = 2.0f;              // units from point to point
    static constexpr int kPoints = 4;
    static constexpr float kDead = 0.2f;
    static constexpr int kViewWait = 60;               // frames after the player moved the view before it follows again

    struct In {
        bool sailing = false;       // the lever is on the screen: there is a route to rewrite
        float steer_x = 0, steer_y = 0;  // -1..1, y down, as seen on the screen
        Point ship;
        float view = 0;             // the heading the view looks along
        bool looking = false;       // the player is turning the view
        bool autopilot = false;     // on the way to an island: the view follows then too
    };
    struct Out {
        bool steer = false;         // write `route`
        Point route[kPoints];
        bool turn_view = false;     // the view to `view`
        float view = 0;
    };
    Out step(const In& in);
    // On at the first push of the stick (a route the player drew, or an island's, is kept until then).
    void engage() { engaged_ = true, hold_ = course_; }
    void release() { engaged_ = false; }
    bool engaged() const { return engaged_; }
    float course() const { return course_; }  // where the ship is going
    void set_course(float heading) { course_ = hold_ = wrap_angle(heading), have_ = false; }

private:
    bool engaged_ = false, have_ = false, steering_ = false;
    Point last_;
    float course_ = kPi, hold_ = kPi;
    int view_wait_ = 0;
};

// The ship's heading, and turning it there.
float ship_heading(const Addresses& a, const Peek& peek);
void turn_ship(const Addresses& a, float heading, const Peek& peek, const Poke& poke);

// Backing up: Stop held while the ship stands. The game's ship has no reverse, so it is moved from here, slowly. The
// stick swings the stern to its side.
class Reverse {
public:
    static constexpr int kHold = 15;             // frames Stop is held, the ship standing, before it backs up
    static constexpr float kSpeed = 0.022f;      // units a frame at most (sailing: 0.033)
    static constexpr float kRamp = kSpeed / 40;  // more a frame; it slows down twice as fast
    static constexpr float kTurn = 0.45f * kPi / 180;  // a frame at full speed

    struct In {
        bool ready = false;  // on the deck, the lever not on Go
        bool hold = false;   // Stop is held
        float steer_x = 0;   // -1..1
        Point ship;
        float heading = 0;
        std::function<bool(Point, Point)> clear;  // whether it may go from one to the other (none: always)
    };
    struct Out {
        bool move = false;
        Point ship;
        float heading = 0;
    };
    Out step(const In& in);
    bool on() const { return speed_ > 0; }
    void reset() { speed_ = 0, held_ = 0, have_ = false; }

private:
    bool have_ = false;
    Point last_;
    int held_ = 0;
    float speed_ = 0;
};

// Setting off without a drawn route: the chart opened (Route), a short line drawn from the ship with the stylus, and
// GO!. From the chart it starts at the line.
class Launch {
public:
    static constexpr int kChartWait = 40, kDraw = 8, kGoWait = 24, kTap = 5, kGiveUp = 420, kLeave = 90;
    // (kLeave: frames the chart may take to go after GO!; measured 45)
    static constexpr int kGoX = 91, kGoY = 128;  // GO! (DS pixels)
    static constexpr float kLine = 14.0f;        // the line's length

    struct In {
        bool deck = false, chart = false, lever = false;  // which of them the touch screen shows
        Point ship;
        float heading = 0;       // which way to set off
        bool player = false;     // the player touches the screen: theirs, and this ends
        std::function<bool(int, int)> water;  // whether a chart pixel is open sea (none: not known)
    };
    void ask() { if (!busy()) stage_ = Stage::Open, t_ = 0; }
    bool busy() const { return stage_ != Stage::Idle; }
    void cancel() { stage_ = Stage::Idle; }
    ntr::TouchPoint step(const In& in);
    bool started();  // true once, when the ship has set off

private:
    enum class Stage : uint8_t { Idle, Open, Chart, Draw, Go, Lever };
    void to(Stage s) { stage_ = s, t_ = 0; }
    Stage stage_ = Stage::Idle;
    int t_ = 0;
    Point from_, dir_;
    bool started_ = false;
};
// The way nearest `heading` with open sea for `len` pixels from `from` (a unit step on the chart).
Point clear_way(Point from, float heading, float len, const std::function<bool(int, int)>& water);

}  // namespace ph::sailing
