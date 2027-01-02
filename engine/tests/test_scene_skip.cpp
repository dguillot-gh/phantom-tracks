// scene_skip.hpp: finding the game's "Skip" among the sprites, and Start's tap on it.
#include <cstdio>

#include "scene_skip.hpp"

using namespace ntr;

namespace {
int failures = 0;
#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                      \
        }                                                                    \
    } while (0)

ObjRect obj(uint16_t a0, uint16_t a1, uint16_t a2) {
    ObjRect o;
    CHECK(obj_rect(a0, a1, a2, o));
    return o;
}
// As the games draw it (the sprites' raw attributes, from the pad log).
std::vector<ObjRect> phantom() { return {obj(0x0002, 0x40ed, 0xb0e8), obj(0x4002, 0x80b4, 0xb0ec), obj(0x4002, 0x80d4, 0xb0f4)}; }
std::vector<ObjRect> spirit() {
    return {obj(0x0000, 0x40db, 0xc250), obj(0x4000, 0x80bb, 0xc248), obj(0x4000, 0x809b, 0xc240),
            obj(0x5001, 0x80a5, 0xc000), obj(0x9001, 0x00f5, 0xc008), obj(0x9001, 0x00ed, 0xc008), obj(0x5001, 0x80de, 0xc00a)};
}
// ...and at the bottom edge: a scene over both screens, or a speech bubble at the top (Spirit Tracks' tower splitting).
std::vector<ObjRect> spirit_low() {
    return {obj(0x50ad, 0x80a6, 0xc000), obj(0x50ad, 0x80de, 0xc00a), obj(0x90ad, 0x00ed, 0xc008), obj(0x90ad, 0x00f5, 0xc008),
            obj(0x50ad, 0x80be, 0xc000), obj(0x50ad, 0x80a5, 0xc000), obj(0x40ac, 0x809b, 0xc254), obj(0x40ac, 0x80bb, 0xc25c),
            obj(0x00ac, 0x40db, 0xc264)};
}

void find() {
    int x = 0, y = 0;
    CHECK(find_skip(phantom(), x, y) && x >= 230 && x < 253 && y >= 2 && y < 18);
    CHECK(find_skip(spirit(), x, y) && x >= 219 && x < 253 && y >= 0 && y < 16);
    CHECK(find_skip(spirit_low(), x, y) && x >= 219 && x < 253 && y >= 172 && y < 188);
    CHECK(!find_skip({}, x, y));
    // (other things along the top edge do not hide the word at the bottom)
    auto both = spirit_low();
    both.push_back(phantom()[0]);
    CHECK(find_skip(both, x, y) && y >= 172);
    both.push_back(obj(0x4002, 0x8070, 0xa0ec));
    CHECK(find_skip(both, x, y) && y >= 172);
    CHECK(!find_skip({phantom()[0]}, x, y));  // (one piece is something else)
    auto low = phantom();
    for (ObjRect& o : low) o.y0 += 150, o.y1 += 150;
    CHECK(!find_skip(low, x, y));  // (a button near the bottom)
    CHECK(!find_skip({spirit_low()[1]}, x, y));  // (one piece at the bottom edge)
    auto left = phantom();
    for (ObjRect& o : left) o.x0 -= 60, o.x1 -= 60;
    CHECK(!find_skip(left, x, y));  // (not at the right edge)
}

// Up as long as it is seen in a scene, and a moment more; never outside one.
void up() {
    SceneSkip s;
    s.step(true, {}, 0, 0);
    CHECK(!s.up());
    s.step(false, phantom(), 0, 0);
    CHECK(!s.up());
    s.step(true, spirit(), 0, 0);
    CHECK(s.up());
    for (int i = 0; i < SceneSkip::kUpFrames - 1; i++) s.step(true, {}, 0, 0);
    CHECK(s.up());
    s.step(true, {}, 0, 0);
    CHECK(!s.up());
    // Half slid in it counts, but is not tapped yet; and from the Start that brings it up, but only in a scene.
    auto high = phantom();
    for (ObjRect& o : high) o.y0 -= 12, o.y1 -= 12;
    int x = 0, y = 0;
    CHECK(!find_skip(high, x, y));
    s.step(true, high, 0, 0);
    CHECK(s.up());
    auto deep = spirit_low();
    for (ObjRect& o : deep) o.y0 += 12, o.y1 += 12;
    CHECK(!find_skip(deep, x, y));
    SceneSkip d;
    d.step(true, deep, 0, 0);
    CHECK(d.up());
    SceneSkip b;
    b.step(false, {}, KeyStart, KeyStart);
    CHECK(!b.up());
    b.step(true, {}, KeyStart, 0);
    CHECK(!b.up());
    b.step(true, {}, KeyStart, KeyStart);
    CHECK(b.up());
    CHECK(SceneSkip::kUpFrames > 30);  // (hud_missing's half second)
}

void start() {
    const auto up = phantom();
    SceneSkip s;
    // The first Start, "Skip" not up yet: the game's.
    auto o = s.step(true, {}, KeyStart, KeyStart);
    CHECK(!o.touch && o.keys == 0);
    for (int i = 0; i < SceneSkip::kSettleFrames; i++) o = s.step(true, up, 0, 0);
    CHECK(!o.touch && o.keys == 0);
    // Again with it up: a tap on it, and the game does not see that Start while it is held.
    o = s.step(true, up, KeyStart, KeyStart);
    CHECK(o.touch && o.x > 230 && (o.keys & KeyStart));
    int frames = 1;
    for (int i = 0; i < 20; i++) {
        o = s.step(true, up, KeyStart, 0);
        frames += o.touch;
        CHECK(o.keys & KeyStart);
    }
    CHECK(frames == SceneSkip::kTapFrames && !o.touch);
    s.step(true, up, 0, 0);
    CHECK(s.step(true, up, 0, 0).keys == 0);
    // Other buttons, or no scene: nothing.
    CHECK(!s.step(true, up, KeyA, KeyA).touch);
    o = s.step(false, up, KeyStart, KeyStart);
    CHECK(!o.touch && o.keys == 0);
    // A tap of Start shorter than a frame still taps for all its frames.
    SceneSkip q;
    frames = q.step(true, up, 0, KeyStart).touch;
    for (int i = 0; i < 10; i++) frames += q.step(true, up, 0, 0).touch;
    CHECK(frames == SceneSkip::kTapFrames);
}

// Which screen's sprites: the touch screen's, or the top one's where the word is there (3D on both).
void lists() {
    std::vector<ObjRect> lists[2];
    const auto get = [&](int layer, std::vector<ObjRect>& out) { out = lists[layer]; };
    const auto found = [&] { int x, y; return find_skip(skip_objs(get), x, y); };
    CHECK(!found());
    lists[0] = spirit_low();
    CHECK(found());
    lists[1] = {spirit()[0]};
    CHECK(found());
    lists[0] = {phantom()[0]};
    CHECK(!found() && skip_objs(get)[0].a0 == spirit()[0].a0);  // (nowhere: the touch screen's)
    lists[1] = spirit();
    CHECK(found());
    // Seen only every other frame: a Start on either frame taps it, one after it has gone does not.
    for (int late : {0, 1, 3}) {
        SceneSkip s;
        s.step(true, {}, KeyStart, KeyStart);
        for (int i = 0; i < 41; i++) s.step(true, i % 2 ? std::vector<ObjRect>{} : spirit_low(), 0, 0);
        for (int i = 0; i < late; i++) s.step(true, {}, 0, 0);
        const auto o = s.step(true, {}, KeyStart, KeyStart);
        CHECK(o.touch == (late < 2) && (!o.touch || o.y >= 172));
    }
}

// A scene over both screens: the same two presses, and the tap is at the bottom.
void both_screens() {
    const auto up = spirit_low();
    SceneSkip s;
    CHECK(!s.step(true, {}, KeyStart, KeyStart).touch);
    for (int i = 0; i < SceneSkip::kSettleFrames; i++) CHECK(!s.step(true, up, 0, 0).touch);
    const auto o = s.step(true, up, KeyStart, KeyStart);
    CHECK(o.touch && o.x > 230 && o.y >= 172 && o.y < 188 && (o.keys & KeyStart));
}

// The first press only brings "Skip" up, however it is pressed.
void by_accident() {
    const auto up = phantom();
    // Held for five seconds: one press.
    SceneSkip s;
    bool touched = s.step(true, {}, KeyStart, KeyStart).touch;
    for (int i = 0; i < 300; i++) touched |= s.step(true, up, KeyStart, 0).touch;
    for (int i = 0; i < 300; i++) touched |= s.step(true, up, 0, 0).touch;
    CHECK(!touched);
    // Bouncing (off and on again within a few frames), and a second press at once: neither skips, and the game does not
    // see them (a second Start would put "Skip" away).
    for (int gap : {1, 2, 5, 15, 25}) {
        SceneSkip b;
        CHECK(b.step(true, {}, KeyStart, KeyStart).keys == 0);
        for (int i = 0; i < gap; i++) CHECK(!b.step(true, up, 0, 0).touch);
        for (int i = 0; i < 40; i++) {  // (and held on past the wait)
            const auto o = b.step(true, up, KeyStart, i ? 0 : KeyStart);
            CHECK(!o.touch && (o.keys & KeyStart));
        }
        for (int i = 0; i < 5; i++) b.step(true, up, 0, 0);
        CHECK(b.step(true, up, KeyStart, KeyStart).touch);  // (let go, and pressed on purpose)
    }
    // Held long, then bouncing as it is let go.
    SceneSkip h;
    h.step(true, {}, KeyStart, KeyStart);
    for (int i = 0; i < 100; i++) h.step(true, up, KeyStart, 0);
    h.step(true, up, 0, 0);
    CHECK(!h.step(true, up, KeyStart, KeyStart).touch);
}
}  // namespace

int main() {
    find();
    up();
    start();
    lists();
    both_screens();
    by_accident();
    if (failures) return std::fprintf(stderr, "%d check(s) failed\n", failures), 1;
    std::printf("scene_skip: all passed\n");
    return 0;
}
