// The pause screen (frontend/src/ph_pause.hpp): found by its flag and the stripes that dim the field, and its two
// buttons where the game draws them.
#include <cstdint>
#include <cstdio>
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

void test_buttons() {
    // (PH-PC-Recomp's: the gold plates, 160 x 40, one above the other in the middle of the touch screen)
    const auto& b = ph::pause::kButtons;
    CHECK(b[0].x0 == 48 && b[0].x1 == 208 && b[0].y0 == 47 && b[0].y1 == 87);
    CHECK(b[1].x0 == 48 && b[1].x1 == 208 && b[1].y0 == 105 && b[1].y1 == 145);
    for (const auto& k : b) CHECK(k.x0 + k.x1 == 256);  // centred
}

}  // namespace

int main() {
    test_stripes();
    test_paused();
    test_buttons();
    if (failures) std::fprintf(stderr, "%d failure(s)\n", failures);
    else std::printf("pause: all checks passed\n");
    return failures ? 1 : 0;
}
