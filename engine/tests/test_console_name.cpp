// The DS's own name (frontend/src/console_name.hpp): what the setting keeps, and what each game is given of it.
#include "console_name.hpp"

#include <cstdio>

static int failures = 0;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); failures++; } } while (0)

using namespace ntr::console_name;

int main() {
    // (ConsoleNameTest.java has the same cases)
    CHECK(clean("") == "Link" && clean("  \xE3\x80\x80 ") == "Link");
    CHECK(clean(" 링크\n") == "링크");
    CHECK(clean("ABCDEFGHIJ") == "ABCDEFGH" && clean("ABCDEFG HIJ") == "ABCDEFG" && clean("A B") == "A B");
    CHECK(clean("A\xF0\x9F\x98\x80" "B") == "AB");  // (past U+FFFF)
    CHECK(clean("가나다라마바사아자차") == "가나다라마바사아");
    CHECK(clean("A\xFF\xC0" "B\xED\xA0\x80" "C\xE3\x81") == "ABC");  // (not UTF-8)
    CHECK(clean("x\x7F\xC2\x85y=z") == "xy=z");

    // A Korean game has Hangul; the others would show nothing for it.
    CHECK(for_game("링크", true) == "링크" && for_game("링크", false) == "Link");
    CHECK(for_game("Zé日本뷁ㄱ★é", true) == "Zéㄱ★é" && for_game("Zé日本뷁ㄱ★é", false) == "Zé★é");
    CHECK(for_game("링크 A", false) == "A" && for_game("Link", false) == "Link" && for_game("Link", true) == "Link");
    CHECK(for_game("リンク", true) == "リンク" && for_game("リンク", false) == "リンク");
    CHECK(for_game("Zoë`|~", false) == "Zoë~" && for_game("Éüñç", false) == "Éüñç");
    CHECK(has_letter(0xAC00, true) && has_letter(0xD79D, true) && !has_letter(0xD7A3, true) && !has_letter(0xE000, true));
    int syllables = 0;
    for (unsigned c = 0xAC00; c <= 0xD7A3; c++) syllables += has_letter(c, true);
    CHECK(syllables == 2355);

    if (failures) return std::printf("%d failure(s)\n", failures), 1;
    std::puts("console name: ok");
    return 0;
}
