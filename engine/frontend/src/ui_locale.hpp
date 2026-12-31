#pragma once
#include "tr.hpp"
#include <SDL3/SDL.h>
#include <string_view>

namespace ntr {
// The launcher passes its UI preference to child games without changing DS firmware settings.
inline bool korean_locale() {
    int count = 0;
    SDL_Locale** locales = SDL_GetPreferredLocales(&count);
    const bool ko = count && locales && locales[0] && locales[0]->language &&
                    std::string_view(locales[0]->language) == "ko";
    SDL_free(locales);
    return ko;
}

inline void apply_ui_locale(bool spanish) {
#ifdef __ANDROID__
    // The app sends its own choice (UiLanguage.syncNative), at the start and when the DS language changes: the phone's
    // language here would undo it.
    (void)spanish;
#else
    const char* value = SDL_getenv("PHANTOM_TRACKS_UI_LANGUAGE");
    const std::string_view choice = value ? value : "auto";
    if (choice == "ko" || (choice == "auto" && korean_locale())) set_ui_language(UiLanguage::Korean);
    else set_ui_spanish(choice != "en" && spanish);
#endif
}
}  // namespace ntr
