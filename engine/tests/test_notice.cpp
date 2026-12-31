// The small message's box (engine/frontend/src/notice.hpp): in the window at every shape, long messages in lines.
#include "notice.hpp"

#include <cstdio>

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"  // (button_icons.cpp's font)

using namespace ntr;

static int failures = 0;
#define CHECK(x) \
    do { \
        if (!(x)) std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x), failures++; \
    } while (0)

namespace {
struct Rect {
    float x, y, w, h;
};
struct Fake {
    bool font = true;
    std::vector<Rect> boxes;
    std::vector<Rect> texts;  // (its height: the letters')
    float sharp_label(float x, float cy, float cap, const std::string& s, uint32_t, uint32_t = 0, float = 0, bool draw = true) {
        if (!font) return 0;
        const float w = cap * 0.9f * float(s.size());
        if (draw) texts.push_back({x, cy - cap / 2, w, cap});
        return w;
    }
    float text(float x, float y, float size, const std::string& s, uint32_t) {
        texts.push_back({x, y, size * float(s.size()), size});
        return size * float(s.size());
    }
    void round_rect(const Rect& r, float, uint32_t, float = 0) { boxes.push_back(r); }
};
}  // namespace

int main() {
    const auto one = [](const std::string& s) { return float(s.size()); };
    CHECK(notice::wrap("Autosaved", 20, one) == std::vector<std::string>{"Autosaved"});
    CHECK((notice::wrap("Saved to slot 3", 9, one) == std::vector<std::string>{"Saved to", "slot 3"}));
    CHECK((notice::wrap("a unbreakable b", 5, one) == std::vector<std::string>{"a", "unbreakable", "b"}));
    CHECK(notice::wrap("", 5, one).empty() && notice::wrap("  ", 5, one).empty());

    const std::string longest = "Bug report saved: attach phantom-tracks-report-2026-12-30.zip and say what happened";
    const float sizes[][2] = {{640, 480}, {1280, 800}, {1920, 1080}, {2560, 1080}, {1080, 2280}, {320, 240}};
    for (const bool font : {true, false})
        for (const auto& d : sizes)
            for (const std::string& s : {std::string("Autosaved"), longest}) {
                Fake gl;
                gl.font = font;
                notice::draw(gl, d[0], d[1], std::max(1.0f, std::min(d[0], d[1]) / 576.0f), s, notice::kSea);
                CHECK(gl.boxes.size() == 4 && !gl.texts.empty());
                if (gl.boxes.size() != 4) continue;
                const Rect b = gl.boxes[1];
                CHECK(b.y >= 0 && b.y + b.h <= d[1]);
                if (s != longest || d[0] > 1000) CHECK(b.x >= 0 && b.x + b.w <= d[0]);
                for (const Rect& t : gl.texts)
                    CHECK(t.x >= b.x && t.x + t.w <= b.x + b.w + 0.01f && t.y >= b.y && t.y + t.h <= b.y + b.h);
                if (s == "Autosaved") CHECK(gl.texts.size() == 1);
            }
    Fake none;
    notice::draw(none, 1280, 720, 1, "", notice::kRails);
    CHECK(none.boxes.empty() && none.texts.empty());
    if (!failures) std::printf("notice: ok\n");
    return failures ? 1 : 0;
}
