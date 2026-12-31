// The randomizer's item messages (frontend/src/ph_rando_text.hpp): a message file's sections, the language in use.
#include <cstdio>

#include "ph_rando_text.hpp"

static int failures = 0;
#define CHECK(x) \
    do { \
        if (!(x)) std::fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x), ++failures; \
    } while (0)

using namespace ph::rando_text;

static void put(std::vector<uint8_t>& f, uint32_t v) {
    for (int i = 0; i < 4; i++) f.push_back(uint8_t(v >> 8 * i));
}
static void section(std::vector<uint8_t>& f, const char* tag, std::vector<uint32_t> words) {
    for (int i = 0; i < 4; i++) f.push_back(uint8_t(tag[i]));
    put(f, uint32_t(8 + 4 * words.size()));
    for (uint32_t w : words) put(f, w);
}
static std::vector<uint8_t> file(int group, uint32_t text, bool flow) {
    std::vector<uint8_t> f;
    for (char ch : std::string("MESGbmg1")) f.push_back(uint8_t(ch));
    put(f, 0), put(f, flow ? 4 : 2);
    f.resize(32, 0);
    section(f, "INF1", {0x00080001u, uint32_t(group), 0, 0});  // 32
    section(f, "DAT1", {text, 0});                             // 56
    if (flow) section(f, "FLW1", {0}), section(f, "FLI1", {0});  // 72, 84
    return f;
}

int main() {
    const Layout a = layout(file(21, 7, false));
    CHECK(a.group == 21 && a.at[0] == 0 && a.at[1] == 32 && a.at[2] == 0 && a.at[3] == 0 && a.at[4] == 64);
    const Layout b = layout(file(13, 7, true));
    CHECK(b.group == 13 && b.at[2] == 72 && b.at[3] == 84);
    std::vector<uint8_t> f = file(13, 7, true);
    const auto longer = [](uint32_t more) {  // the last section says it is longer than what is there
        std::vector<uint8_t> v = file(13, 7, true);
        v[88] = uint8_t(v[88] + more);
        return layout(v);
    };
    CHECK(longer(24).group == 13 && longer(24).at[3] == 84);  // (as the game's own files)
    CHECK(longer(32).group == -1);
    f.resize(80);  // cut off in the section before
    CHECK(layout(f).group == -1);
    f.resize(84);  // the last section is missing
    CHECK(layout(f).group == -1);
    f.resize(20);
    CHECK(layout(f).group == -1 && layout({}).group == -1);
    f = file(1, 1, false), f[0] = 'X';
    CHECK(layout(f).group == -1);

    Texts t;
    t.add("English", file(0, 1, true)), t.add("English", file(21, 2, false));
    t.add("French", file(0, 3, true)), t.add("French", file(21, 4, false)), t.add("French", {1, 2, 3});
    const auto in_memory = file(0, 3, true);
    const auto* use = t.language_of([&](const std::vector<uint8_t>& s) { return s == in_memory; });
    CHECK(use && use->size() == 2 && use->at(21) == file(21, 4, false));
    CHECK(!t.language_of([](const std::vector<uint8_t>&) { return false; }));

    if (failures) return std::fprintf(stderr, "%d check(s) failed\n", failures), 1;
    std::puts("rando text: all checks passed");
    return 0;
}
