// Spirit Tracks' side of the direct Phantom control (engine/remaster/src/phantom_control.hpp): what the game says about
// Zelda and her Phantom, and how each order reaches her. It reuses the Phantom Zelda code that is there (st_zelda.hpp:
// her path record, the walk step's hooks, the camera) and draws nothing with a made-up stylus; only Link's hop off her
// shield is still the DS's double tap.
//
// Measured on the USA release (rev 0), the only one st::zelda::usable() lets through:
//   data_027e0ce0 +0x40 -> the land player record data_027e0478 while a field on foot runs; +0x3C a cutscene's
//   the record: +0x78 -> what Link stands on (a reference: 0x00010100 is Zelda, he rides her shield)
//               +0xE4 -> her path's targets, a list of references (+0x08 begin, +0x0C end, room 4), and beside it the
//               point of the path each is at (s16 from +0x24, +0x2C end): always as many of the one as of the other
//               +0x104 flags: 0x20 the view is on her, 0x10 she is in a Phantom
//               +0x328 her actor (+0 her place, +0x30 the way she faces, 0 to +z, +0x80 1 in a Phantom, +0x84 which:
//               0x70 plain, 0x80 Torch, 0x90 Warp, 0xA0 Wrecker; as herself see herself(), +0xE8 1: she follows Link, and the swirl under her
//               is green)
//   data_027e0d8c +0x04 -> her states: +0x20 the state, +0x24 the state to take when her update ends (0x60: none; she
//               takes it with her own setter, func_ov093_02171004), +0x30 -> the state's own data
// Her states come in groups (the table at ov093 02177d1c). The ones used here:
//   56 / 57 standing and walking as herself in the last battle
//   00-05 standing (00 and 01 where she follows Link, else 02-05), 06 / 07 walking her path (07: it ends on a target), 09 coming to Link ("Call")
//   0C not in a Phantom; 0D-11 swings (0E ends by itself after 42 frames); 12-1E hit, stunned, falling
//   1F behind her shield, for as long as its data's +0x50 counts down from (the game puts 30 there at every hit)
//   20-23 warping to a Phantom Eye: her standing state goes there when she has a path and the target is an eye
//   24, 25, 28 a Wrecker rolls up, rolls, unrolls: its standing state does that with any path; put in 06 first and given
//   the path a frame later, it walks; 2C-30 going into a Phantom; 3C-41 Link on her shield; 42-46 a two-ringed door
// A state asked for while her own update asks for one too is lost: a swing or a call is asked for until she takes it,
// and a thing to use waits until she stands.
#pragma once

#include <cstdint>
#include <vector>

#include "phantom_control.hpp"
#include "st_zelda.hpp"
#include "touch_seq.hpp"

namespace st::zelda {

class PhantomAdapter : public ntr::remaster::IPhantomControlAdapter {
public:
    using Vec3 = ntr::remaster::Vec3;
    using Context = ntr::remaster::PhantomContext;
    using Target = ntr::remaster::PhantomTarget;

    // What the frontend knows this frame.
    struct Frame {
        bool build_ok = false, on_foot = false, ui_free = false, cutscene = false, link_hurt = false;
        int scene = -1, room = -1;
        Camera cam;
        bool link_screen = false;
        float link_x = 128, link_y = 96;
    };
    void begin(const Mem& m, const Frame& f, ntr::TouchSeq& seq) { m_ = m, f_ = f, seq_ = &seq, steered_ = false; }
    void end();  // after the controller's step: carries out what has to wait or be kept up
    const char* toast() const { return toast_; }  // (something to tell the player, once)
    void reset() { *this = PhantomAdapter{}; }
    // The stay of Drawn path and Free move, which run without the controller: stop(), unless no order can reach her now.
    static void order_stay(const Mem& m);
    // Whether that would change anything: she follows Link, and an order can reach her (not in the last battle, where she
    // follows nobody).
    static bool can_stay(const Mem& m);
    // ...and their call where the game shows none. `first`: its first frame; true when there is nothing more to ask.
    static bool order_call(const Mem& m, bool first);

    Context context() override;
    void targets(const Context& c, std::vector<Target>& out) override;
    void ground_dir(float sx, float sy, float& dx, float& dz) override { stick_dir(f_.cam, sx, sy, dx, dz); }
    bool ground_at(float px, float py, Vec3& out) override;
    void steer(float dx, float dz, float tilt) override;
    void stop() override;
    void draw_path(const std::vector<Vec3>& points) override;
    void follow_pen(Vec3& pen, bool start) override;
    void walk_path(const std::vector<Vec3>& points) override;
    void act_on(const Target& t) override;
    void attack() override;
    void roll(bool on) override { rolling_ = on; }
    void shield(bool on) override;
    void call() override;
    void warp_to(const Target& eye) override { act_on(eye); }
    void hop_off(float sx, float sy) override;
    void focus(bool on_her) override;

    static constexpr int kPatience = 120;  // frames an order waits for her to stand
    static constexpr int kWant = 20;        // ...and a swing or a call is asked for

private:
    uint32_t states() const;                 // her state machine, 0 if there is none
    int state() const;                       // her state, -1 if there is none
    void ask(int state);                     // her next state
    void want(int state);                    // ...asked for until she takes it
    void clear_path();
    void follow(bool on);
    bool write_path(const std::vector<Vec3>& points, uint32_t target);

    Mem m_;
    Frame f_;
    ntr::TouchSeq* seq_ = nullptr;
    bool pen_ = false;       // (a path is drawn as herself: ground_at is at its pen's height)
    float pen_y_ = 0;
    bool steered_ = false, rolling_ = false, shield_ = false;
    bool was_rolling_ = false;  // (the player's roll, not the game's own)
    int want_ = 0, want_wait_ = 0;
    int hop_ = 0;  // frames left of a jump off asked for
    const char* toast_ = nullptr;
    struct Order {
        int wait = 0;  // frames left; 0: none
        std::vector<Vec3> path;
        uint32_t target = 0;
        bool eye = false;
    } order_;
};

}  // namespace st::zelda
