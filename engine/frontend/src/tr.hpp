#pragma once

#include <atomic>
#include <string>
#include "ko.hpp"

namespace ntr {
enum class UiLanguage { English, Spanish, Korean };
inline std::atomic<UiLanguage> g_ui_language{UiLanguage::English};
inline void set_ui_language(UiLanguage value) { g_ui_language.store(value, std::memory_order_relaxed); }
inline void set_ui_spanish(bool on) { set_ui_language(on ? UiLanguage::Spanish : UiLanguage::English); }
inline bool ui_spanish() { return g_ui_language.load(std::memory_order_relaxed) == UiLanguage::Spanish; }
inline bool ui_korean() { return g_ui_language.load(std::memory_order_relaxed) == UiLanguage::Korean; }

inline const char* tr_c(const char* en, const char* es) {
    const auto lang = g_ui_language.load(std::memory_order_relaxed);
    if (lang == UiLanguage::Spanish) return es;
    if (lang == UiLanguage::Korean)
        if (const char* ko = ko_lookup(en)) return ko;
    return en;
}
inline std::string tr(const char* en, const char* es) { return std::string(tr_c(en, es)); }

// The games' own overlays (the adventure menu, the quick wheel, the action prompt), written in English: in Korean when
// that is the menus' language and the text is known. A value after two spaces ("Hearts  3 / 4") and a control before a
// colon ("Space: drink it") stay as they are.
inline std::string say(const std::string& en) {
    if (!ui_korean() || en.empty()) return en;
    if (const char* ko = ko_lookup(en)) return ko;
    if (const size_t at = en.find("  "); at != std::string::npos && at)
        if (const char* ko = ko_lookup(std::string_view(en).substr(0, at))) return ko + en.substr(at);
    if (const size_t at = en.find(": "); at != std::string::npos)
        if (const char* ko = ko_lookup(std::string_view(en).substr(at + 2))) return en.substr(0, at + 2) + ko;
    return en;
}
// "Travel to " and a place's name; in Korean the name comes first.
inline std::string say(const std::string& to, const std::string& name) {
    return ui_korean() ? say(name) + say(to) : to + name;
}
}  // namespace ntr
