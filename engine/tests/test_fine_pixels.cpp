// The maps' finer pixels (runtime/include/ntr/fine_pixels.hpp). Small pictures made up here: no game data.
#include <cstdio>
#include <string>
#include <vector>

#include "ntr/fine_pixels.hpp"

namespace {
int failures = 0;
#define CHECK(c)                                                                  \
    do {                                                                          \
        if (!(c)) {                                                               \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);     \
            failures++;                                                           \
        }                                                                         \
    } while (0)

using Rows = std::vector<std::string>;

int colour(char c) { return c == '.' ? ntr::fine::kNothing : c == '#' ? 0 : c == 'o' ? 0x7FFF : 0x1F; }
char letter(int c) { return c == ntr::fine::kNothing ? '.' : c == 0 ? '#' : c == 0x7FFF ? 'o' : 'r'; }

Rows twice(const Rows& in) {
    constexpr int r = ntr::fine::kReach;
    const int w = int(in[0].size()), h = int(in.size());
    std::vector<int> a(size_t(w + 2 * r) * (h + 2 * r), ntr::fine::kNothing), b(size_t(w) * h * 4);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) a[(y + r) * (w + 2 * r) + x + r] = colour(in[y][x]);
    ntr::fine::twice(a.data(), w, h, b.data());
    Rows out(size_t(h) * 2, std::string(size_t(w) * 2, ' '));
    for (int y = 0; y < h * 2; y++)
        for (int x = 0; x < w * 2; x++) out[y][x] = letter(b[y * w * 2 + x]);
    return out;
}
Rows mirrored(Rows r) {
    for (auto& l : r) l = std::string(l.rbegin(), l.rend());
    return r;
}
Rows over(const Rows& r) { return Rows(r.rbegin(), r.rend()); }
}  // namespace

int main() {
    // A full picture stays full, one pixel alone stays one square.
    CHECK(twice({"oo", "oo"}) == Rows({"oooo", "oooo", "oooo", "oooo"}));
    CHECK(twice({"ooo", "o#o", "ooo"}) == Rows({"oooooo", "oooooo", "oo##oo", "oo##oo", "oooooo", "oooooo"}));
    // A slope gets steps half as large.
    const Rows slope = {"#....", ".#...", "..#..", "...#.", "....#"};
    const Rows fine = twice(slope);
    int steps = 0;
    for (int y = 1; y < 10; y++) steps += fine[y] != fine[y - 1];
    CHECK(steps > 4);
    // A face keeps its shape: the same picture turned over gives the same result turned over, and no colour is new.
    const Rows face = {"..####..", ".#rrrr#.", "#ro##or#", "#r#oo#r#", "#ro##or#", "#rrrrrr#", ".##oo##.", "...##..."};
    const Rows big = twice(face);
    CHECK(twice(mirrored(face)) == mirrored(big));
    CHECK(twice(over(face)) == over(big));
    int counts[2] = {};
    for (const auto& l : face) for (char c : l) counts[0] += c != '.';
    for (const auto& l : big) for (char c : l) counts[1] += c != '.';
    CHECK(counts[1] > counts[0] * 3 && counts[1] < counts[0] * 5);
    if (!failures) std::puts("fine_pixels: ok");
    return failures != 0;
}
