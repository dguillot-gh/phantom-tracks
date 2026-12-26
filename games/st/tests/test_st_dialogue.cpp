// Spirit Tracks's Button names in text (frontend/src/st_dialogue_rules.cpp): the rules parse, name only this program's
// controls, keep to one rule a page and to the message box's width, and the INF1 groups are named as zeldaret/st's
// BMGGroup_ enum.
#include <cstdio>
#include <cstring>
#include <set>
#include <sstream>
#include <string>
#include <tuple>

#include "bmg_text.hpp"
#include "st_dialogue.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

namespace d = st::dialogue;

int main() {
    // Every rule names a known group, a page range in order, and replacement lines.
    const auto rules = ntr::bmg::parse_rules(d::kRules);
    CHECK(d::has_rules() == !rules.empty());
    for (const auto& r : rules) {
        bool known = false;
        for (int g = 0; g < 64; g++)
            if (d::group_name(g) && r.file == d::group_name(g)) known = true;
        CHECK(known);
        CHECK(r.p0 >= 0 && r.p1 >= r.p0 && !r.any.empty());
    }
    // The rules ported (ST-PC-Recomp's pages; the rest wait for the assists they describe): no more, no fewer.
    CHECK(rules.size() == 23);
    CHECK(d::has_rules());
    std::set<std::tuple<std::string, int, int>> pages;
    for (const auto& r : rules) {
        CHECK(r.flags.empty());  // (no Phantom Zelda free / drawn pages yet)
        for (int p = r.p0; p <= r.p1; p++) CHECK(pages.insert({r.file, r.msg, p}).second);  // (one rule a page)
        for (const std::string* block : {&r.any, &r.pad}) {
            // Only the tokens this program names (text_controls in main.cpp), the colours and the game's own codes
            // (lower-case hex) - not ST-PC-Recomp's {K:...}, {Y}, {RB}, {PARTNER}, {BACK}, {L3}.
            for (size_t i = block->find('{'); i != std::string::npos; i = block->find('{', i + 1)) {
                const size_t e = block->find('}', i);
                CHECK(e != std::string::npos);
                if (e == std::string::npos) break;
                const std::string t = block->substr(i + 1, e - i - 1);
                const bool hex = !t.empty() && t.size() % 2 == 0 &&
                                 t.find_first_not_of("0123456789abcdef") == std::string::npos;
                const bool ok = t == "A" || t == "B" || t == "X" || t == "MOVE" || t == "NAME" || t == "c0" ||
                                t == "c1" || t == "c2" || t == "c3" || hex;
                if (!ok) std::fprintf(stderr, "%s %d: token {%s}\n", r.file.c_str(), r.msg, t.c_str());
                CHECK(ok);
            }
            // The width: each line with the tokens as the longest names they get ("the arrow keys", a controller's
            // "Triangle") and the codes gone stays within the box (a rough check; play decides).
            std::istringstream lines(*block);
            for (std::string line; std::getline(lines, line);) {
                std::string shown;
                for (size_t i = 0; i < line.size(); i++) {
                    if (line[i] != '{') { shown += line[i]; continue; }
                    const size_t e = line.find('}', i);
                    const std::string t = line.substr(i + 1, e - i - 1);
                    shown += t == "MOVE" ? "the arrow keys" : (t == "A" || t == "B" || t == "X") ? "Triangle" : "";
                    i = e;
                }
                if (shown.size() > 34) std::fprintf(stderr, "%s %d: long line \"%s\"\n", r.file.c_str(), r.msg, shown.c_str());
                CHECK(shown.size() <= 34);
            }
        }
    }
    CHECK(std::strcmp(d::group_name(0), "regular") == 0);
    CHECK(d::group_name(1) == nullptr && d::group_name(6) == nullptr);
    CHECK(std::strcmp(d::group_name(0x07), "field") == 0 && std::strcmp(d::group_name(0x09), "train") == 0);
    CHECK(std::strcmp(d::group_name(0x20), "train_extra") == 0);
    CHECK(d::group_name(0x21) == nullptr && d::group_name(-1) == nullptr);
    // (erasing a file and copying over one start on "No"; a new file's questions, and other text, do not)
    CHECK(d::loses_a_file("select", 29) && d::loses_a_file("select", 39));
    CHECK(!d::loses_a_file("select", 38) && !d::loses_a_file("field", 39));

    if (failures) return std::fprintf(stderr, "%d failure(s)\n", failures), 1;
    std::printf("st dialogue: ok (%zu rules)\n", rules.size());
    return 0;
}
