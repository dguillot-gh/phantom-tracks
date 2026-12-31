// Phantom Hourglass's Button names in text (frontend/src/ph_dialogue_rules.cpp): both releases' rules parse together,
// name only this program's controls, keep to one rule a page, and leave any page they were not written for alone.
#include <cstdio>
#include <set>
#include <sstream>
#include <string>
#include <tuple>

#include "bmg_text.hpp"
#include "ph_dialogue.hpp"
#include "tr.hpp"

static int failures = 0;
#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                                   \
        }                                                                                 \
    } while (0)

namespace bmg = ntr::bmg;

static bool is_hex(const std::string& t) {
    return !t.empty() && t.size() % 2 == 0 && t.find_first_not_of("0123456789abcdef") == std::string::npos;
}

// The rules of one list, checked; the characters a line shows, with `name` for a control (codes gone).
static std::vector<bmg::Rule> check_list(const char* text, bool korean) {
    const auto rules = bmg::parse_rules(text);
    std::set<std::tuple<std::string, int, int>> pages;
    for (const auto& r : rules) {
        CHECK(!r.file.empty() && r.crc && r.p0 >= 0 && r.p1 >= r.p0 && !r.any.empty());
        for (int p = r.p0; p <= r.p1; p++) CHECK(pages.insert({r.file, r.msg, p}).second);
        bool control = false;
        for (const std::string* block : {&r.any, &r.pad, &r.phone}) {
            std::istringstream lines(*block);
            for (std::string line; std::getline(lines, line);) {
                size_t shown = 0;
                for (size_t i = 0; i < line.size(); i++) {
                    if (line[i] == '{') {
                        const size_t e = line.find('}', i);
                        CHECK(e != std::string::npos);
                        if (e == std::string::npos) break;
                        const std::string t = line.substr(i + 1, e - i - 1);
                        const bool key = t == "A" || t == "B" || t == "X" || t == "MOVE";
                        control = control || key;
                        if (korean) CHECK(key || t == "NAME" || t == "c0" || t == "c1" || t == "c2" || t == "c3" || is_hex(t));
                        shown += t == "MOVE" ? 5 : key ? 4 : 0;  // (방향 패드; Ctrl)
                        i = e;
                    } else if ((uint8_t(line[i]) & 0xC0) != 0x80) {
                        shown++;
                    }
                }
                if (korean && shown > 20) std::fprintf(stderr, "%s %d: long line \"%s\"\n", r.file.c_str(), r.msg, line.c_str());
                CHECK(!korean || shown <= 20);
            }
        }
        CHECK(!korean || control);
    }
    return rules;
}

int main() {
    const auto western = check_list(ph::dialogue::kRules, false), korean = check_list(ph::dialogue::kRulesKorea, true);
    CHECK(korean.size() == 30);
    // Together, as the game's side parses them: none lost, and no page of one release taken for the other's.
    const auto both = bmg::parse_rules(std::string(ph::dialogue::kRules) + ph::dialogue::kRulesKorea);
    CHECK(both.size() == western.size() + korean.size());
    for (const auto& k : korean)
        for (const auto& w : western)
            CHECK(k.file != w.file || k.msg != w.msg || k.p0 != w.p0 || k.crc != w.crc);
    // A page that is not the one a rule was written for stays the game's own, whatever the controls.
    const bmg::Units other = {u'다', u'른', u' ', u'글'};
    const bmg::Names names = [](std::string_view t) { return std::string(t); };
    for (const auto& r : both)
        for (const auto scheme : {bmg::kTouch, bmg::kKeyboard, bmg::kPad, bmg::kPhone}) {
            bmg::Units out;
            CHECK(!bmg::rewrite_message(both, r.file, r.msg, other, scheme, names, out));
        }

    // The overlays' words (tr.hpp say): in Korean when the menus are, with values, controls and places kept.
    CHECK(ntr::say("Speak") == "Speak" && ntr::say("Travel to ", "Mercay Island") == "Travel to Mercay Island");
    ntr::set_ui_language(ntr::UiLanguage::Korean);
    CHECK(ntr::say("Speak") == "말하기" && ntr::say("Lift") == "들기" && ntr::say("Open") == "열기" && ntr::say("Read") == "읽기");
    CHECK(ntr::say("no such words") == "no such words" && ntr::say("").empty());
    CHECK(ntr::say("Speak  3 / 4") == "말하기  3 / 4" && ntr::say("Space: Speak") == "Space: 말하기");
    ntr::set_ui_language(ntr::UiLanguage::English);

    if (failures) return std::fprintf(stderr, "%d failure(s)\n", failures), 1;
    std::printf("ph dialogue: ok (%zu + %zu rules)\n", western.size(), korean.size());
    return 0;
}
