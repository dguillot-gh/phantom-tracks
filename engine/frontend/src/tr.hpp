// The menu's and the notices' language: English, or (Latin American) Spanish when the game's language is Spanish.
// set_ui_spanish() / ui_spanish() hold the choice; tr() picks the text. Header only, standard library only.
#pragma once

#include <atomic>
#include <string>

namespace ntr {

// Whether tr() answers in Spanish: set by main.cpp (and Android bridge) from the game's language, at start and when
// the setting changes. English is the default.
inline std::atomic<bool> g_ui_spanish{false};
inline void set_ui_spanish(bool on) { g_ui_spanish.store(on, std::memory_order_relaxed); }
inline bool ui_spanish() { return g_ui_spanish.load(std::memory_order_relaxed); }

// `en`, or `es` (UTF-8).
inline const char* tr_c(const char* en, const char* es) {
    return g_ui_spanish.load(std::memory_order_relaxed) ? es : en;
}

inline std::string tr(const char* en, const char* es) { return std::string(tr_c(en, es)); }

}  // namespace ntr
