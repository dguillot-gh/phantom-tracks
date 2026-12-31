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
}  // namespace ntr
