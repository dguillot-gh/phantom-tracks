// The pause screen (frontend/src/ph_pause.hpp): found by its flag and the stripes that dim the field, and its two
// buttons where the game draws them.
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

#include "ph_pause.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

namespace {

// A sprite of `w` x `h` at (x, y) with tile `tile` (attr2's low 10 bits).
ntr::ObjRect obj(float x, float y, float w, float h, int tile) {
    ntr::ObjRect o;
    o.x0 = x, o.y0 = y, o.x1 = x + w, o.y1 = y + h;
    o.a2 = uint16_t(tile & 0x3FF);
    return o;
}

// The stripes: 4 x 3 sprites of 64x64 over the screen, one tile.
std::vector<ntr::ObjRect> stripes(int count = 12, int tile = 0x40) {
    std::vector<ntr::ObjRect> v;
    for (int i = 0; i < count; i++) v.push_back(obj(float(i % 4) * 64, float(i / 4) * 64, 64, 64, tile));
    return v;
}

void test_stripes() {
    CHECK(ph::pause::stripes(stripes()));
    CHECK(!ph::pause::stripes(stripes(11)));  // (fewer than twelve)
    CHECK(!ph::pause::stripes({}));
    // twelve 64x64 sprites of different tiles: not the stripes
    std::vector<ntr::ObjRect> mixed;
    for (int i = 0; i < 12; i++) mixed.push_back(obj(0, 0, 64, 64, i));
    CHECK(!ph::pause::stripes(mixed));
    // other sprites around them don't matter; 32x32 ones of the same tile don't count
    std::vector<ntr::ObjRect> v = stripes();
    v.push_back(obj(10, 10, 16, 16, 3));
    CHECK(ph::pause::stripes(v));
    std::vector<ntr::ObjRect> small;
    for (int i = 0; i < 20; i++) small.push_back(obj(0, 0, 32, 32, 0x40));
    CHECK(!ph::pause::stripes(small));
}

void test_paused() {
    const auto s = stripes();
    CHECK(ph::pause::paused(2, false, 0x00000000u, s));
    CHECK(ph::pause::paused(2, false, 0xABCDEF00u, s));   // (only the low byte is the flag)
    CHECK(!ph::pause::paused(2, false, 0x00000001u, s));  // flag set: not paused
    CHECK(!ph::pause::paused(3, false, 0, s));            // not in play (the file select)
    CHECK(!ph::pause::paused(2, true, 0, s));             // the title's course
    CHECK(!ph::pause::paused(2, false, 0, {}));           // no stripes
}

void test_needs_pointer() {
    const auto s = stripes();
    CHECK(ph::pause::needs_pointer(2, false, false, s));
    CHECK(!ph::pause::needs_pointer(2, false, true, s));   // "Save your progress?": the choice selector's
    CHECK(!ph::pause::needs_pointer(2, true, false, s));   // the title
    CHECK(!ph::pause::needs_pointer(3, false, false, s));  // the file select (its own pointer)
    CHECK(!ph::pause::needs_pointer(2, false, false, {}));
}

// Game Over's plates, as the game draws them (from the pad log): the ends of each, tile 0x30, and other pieces.
std::vector<ntr::ObjRect> plates() {
    return {obj(48, 47, 16, 32, 0x30), obj(192, 47, 16, 32, 0x30), obj(128, 47, 64, 32, 0x3c),
            obj(48, 102, 16, 32, 0x30), obj(192, 102, 16, 32, 0x30), obj(128, 102, 64, 32, 0x3c),
            obj(64, 114, 32, 16, 0x6c)};
}

void test_game_over() {
    CHECK(ph::pause::game_over(plates()));
    CHECK(!ph::pause::game_over({}));
    CHECK(!ph::pause::game_over(stripes()));  // (the pause screen)
    for (int gone : {0, 1, 3, 4}) {  // (an end missing: something else)
        auto v = plates();
        v.erase(v.begin() + gone);
        CHECK(!ph::pause::game_over(v));
    }
    auto close = plates();  // (one plate only, or two right together)
    for (int i : {3, 4}) close[size_t(i)] = obj(close[size_t(i)].x0, 60, 16, 32, 0x30);
    CHECK(!ph::pause::game_over(close));
}

// (its questions have no plates: the pointer stays until the scene is over, which an answer ends)
void test_game_over_questions() {
    ph::pause::GameOver g;
    CHECK(!g.step(true, 42, {}));         // Link falling, the ship sinking: a scene like any other
    CHECK(!g.step(false, 42, plates()));  // not in a scene
    auto paused = plates();  // (the pause screen: the same plates, over the stripes)
    for (const ntr::ObjRect& o : stripes()) paused.push_back(o);
    CHECK(ph::pause::game_over(paused) && !g.step(true, 42, paused) && !g.step(false, 42, paused));
    CHECK(g.step(true, 42, plates()));
    CHECK(g.step(true, 42, {}));          // "Save your progress?"
    CHECK(g.step(true, 42, stripes()));   // (whatever they are drawn with)
    CHECK(!g.step(false, 42, {}));        // the title
    CHECK(!g.step(true, 42, {}));         // ... and its scenes
}

// Continue: the scene ends, and the plates are still drawn as the next one begins (Link walks in).
void test_game_over_continue() {
    ph::pause::GameOver g;
    CHECK(g.step(true, 50, plates()));
    CHECK(!g.step(false, 50, plates()));
    CHECK(!g.step(false, -1, plates()));
    CHECK(!g.step(true, 0, plates()) && !g.ended());
    CHECK(!g.step(true, 0, {}) && g.ended());
    CHECK(g.step(true, 0, plates()) && !g.ended());  // (lost again)
    CHECK(!g.step(true, 29, {}));      // another course, had no frame without a scene been seen
    CHECK(!g.step(true, 29, {}));
}

// The pause screen's buttons as the game draws them (from the pad log): the stripes, and each plate with its word's tile.
std::vector<ntr::ObjRect> pause_screen(std::initializer_list<std::pair<float, int>> buttons) {
    auto v = stripes();
    for (const auto& [y, word] : buttons)
        for (const ntr::ObjRect& o : {obj(64, y + 12, 32, 16, word), obj(96, y + 12, 32, 16, word + 8), obj(64, y + 28, 32, 8, word + 0x20),
                                      obj(192, y, 16, 32, 0x30), obj(192, y + 32, 16, 16, 0x38), obj(128, y, 64, 32, 0x3c),
                                      obj(48, y, 16, 32, 0x30), obj(48, y + 32, 16, 16, 0x38), obj(64, y, 64, 32, 0x3c)})
            v.push_back(o);
    return v;
}

void test_shown_buttons() {
    const auto is = [](const std::vector<ntr::ObjRect>& objs, std::initializer_list<std::pair<int, const char*>> want) {
        const uint32_t p = ph::pause::shown_buttons(objs);
        ph::pause::Button b;
        int i = 0;
        for (const auto& [top, word] : want) {
            if (!ph::pause::button_of(p, i++, b)) return false;
            if (b.x0 != 48 || b.x1 != 208 || b.y0 != top || b.y1 != top + 40 || std::string(b.word) != word) return false;
        }
        return i == 2 || !ph::pause::button_of(p, i, b);
    };
    CHECK(is(pause_screen({{102, 0x6c}, {44, 0}}), {{47, "Continue"}, {105, "Save and Quit"}}));   // the usual one
    CHECK(is(pause_screen({{74, 0}}), {{77, "Continue"}}));                                        // no saving here
    CHECK(is(pause_screen({{76, 0}}), {{79, "Continue"}}));                                        // (pressed: it gives way)
    CHECK(is(pause_screen({{102, 0xdc}, {44, 0}}), {{47, "Continue"}, {105, "Quit Minigame"}}));   // the Cannon Game
    // Anything else stays the game's own: a word not known, no word, no plate, three of them.
    CHECK(!ph::pause::shown_buttons(pause_screen({{102, 0x148}, {44, 0}})));
    CHECK(!ph::pause::shown_buttons(plates()) && !ph::pause::shown_buttons(stripes()) && !ph::pause::shown_buttons({}));
    CHECK(!ph::pause::shown_buttons(pause_screen({{20, 0}, {74, 0}, {128, 0}})));
    ph::pause::Button b;
    CHECK(!ph::pause::button_of(0, 0, b) && !ph::pause::button_of(0, 1, b));
}

}  // namespace

int main() {
    test_stripes();
    test_paused();
    test_needs_pointer();
    test_game_over();
    test_game_over_questions();
    test_game_over_continue();
    test_shown_buttons();
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    else std::printf("pause: all checks passed\n");
    return failures ? 1 : 0;
}
