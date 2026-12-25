// What the Adventure menu and the quick wheel call their buttons: the DS's letters, or the control the player has for
// them (a key, or a button of the controller in use), worked out by the window's thread as the other hints' names are.
// Plain text, no icons: the games' own fonts draw it. No SDL (tests/test_quick_wheel.cpp).
#pragma once

#include <string>

namespace ntr {

struct MenuKeys {
    std::string a = "A", b = "B", l = "L", r = "R";
    bool operator==(const MenuKeys&) const = default;
    // The control for a DS letter; for "A: put in hand" and "L R" the text with it in the letters' place.
    std::string text(const std::string& s) const {
        if (s == "L R") return l + " " + r;
        if (s.empty() || (s.size() > 1 && s[1] != ':')) return s;
        const std::string* n = s[0] == 'A' ? &a : s[0] == 'B' ? &b : s[0] == 'L' ? &l : s[0] == 'R' ? &r : nullptr;
        return n && !n->empty() ? *n + s.substr(1) : s;
    }
};

}  // namespace ntr
