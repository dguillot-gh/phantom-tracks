// The small word that shows for a moment (engine/frontend/src/quiet_badge.hpp): when it shows, and that its box is whole
// inside the picture at every shape.
#include <cmath>
#include <cstdio>
#include <string>

#include "quiet_badge.hpp"

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"  // (button_icons.cpp's font)

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

namespace {
struct Rect {
    float x, y, w, h;
};
struct Gl {
    bool font = true;
    int boxes = 0, words = 0;
    Rect box{};
    float right = 0;
    float sharp_label(float x, float, float cap, const std::string& s, uint32_t, uint32_t = 0, float = 0, bool draw = true) {
        if (!font) return 0;
        const float w = cap * 0.9f * float(s.size());
        if (draw) words++, right = x + w;
        return w;
    }
    float text(float x, float, float size, const std::string& s, uint32_t) {
        return words++, right = x + size * float(s.size()), size * float(s.size());
    }
    void round_rect(const Rect& r, float, uint32_t, float = 0) { boxes++, box = r; }
};
}  // namespace

int main() {
    using namespace ntr::badge;
    {
        Timer t;
        CHECK(t.step("Zelda", 100.0) == 1.0f && t.step("Zelda", 100.0 + kShown) == 1.0f);
        const float half = t.step("Zelda", 100.0 + kShown + kFade / 2);
        CHECK(half > 0.4f && half < 0.6f);
        CHECK(t.step("Zelda", 104.0) == 0.0f && t.step("Zelda", 108.0) == 0.0f);  // gone, and it stays gone
        CHECK(t.step("Link", 108.1) == 1.0f);                                     // a change: shown again
        t.step("Link", 112.0);
        CHECK(t.step("Link", 113.0) == 0.0f);                  // a short pause (a message) does not bring it back
        CHECK(t.step("Link", 113.0 + kAway + 1.0) == 1.0f);  // long away: new again
    }
    CHECK(faded(0xFF123456u, 0.0f) == 0x00123456u && faded(0xFF123456u, 1.0f) == 0xFF123456u && faded(0x80123456u, 2.0f) == 0x80123456u);
    // 4:3, 16:10, 16:9, 21:9, and a picture with bars in a window of another shape.
    struct Shape {
        Rect on;
        int extra;
    };
    for (const Shape& s : {Shape{{0, 0, 1024, 768}, 0}, Shape{{0, 0, 1280, 800}, 26}, Shape{{0, 0, 1920, 1080}, 43},
                           Shape{{0, 0, 2520, 1080}, 96}, Shape{{0, 40, 1280, 720}, 43}, Shape{{100, 10, 256, 192}, 0}})
        for (const bool font : {true, false})
            for (const float x : {-200.0f, float(-s.extra) + 6, 128.0f, 250.0f + float(s.extra)})
                for (const float y : {0.0f, 176.0f, 192.0f}) {
                    Gl gl;
                    gl.font = font;
                    draw(gl, s.on, s.extra, 1.0f, x, y, "LT", "Torch Phantom", x == 128.0f, 1.0f, kRails);
                    CHECK(gl.boxes == 2 && gl.words == 2);
                    CHECK(gl.box.x >= s.on.x && gl.box.y >= s.on.y && gl.box.y + gl.box.h <= s.on.y + s.on.h);
                    CHECK(gl.box.x + gl.box.w <= s.on.x + s.on.w && gl.right <= gl.box.x + gl.box.w);
                }
    Gl none;
    draw(none, Rect{0, 0, 1280, 800}, 26, 1.0f, 6, 176, "LT", "Link", false, 0.0f, kRails);
    CHECK(none.boxes == 0 && none.words == 0);
    if (failures) return std::fprintf(stderr, "%d failure(s)\n", failures), 1;
    std::puts("quiet badge: ok");
    return 0;
}
