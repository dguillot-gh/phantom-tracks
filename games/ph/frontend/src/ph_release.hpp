#pragma once

#include <string_view>

namespace ph {

// Runtime layout selection follows the known dump check.
enum class Release { Unknown, Usa, Europe, Korea };

constexpr Release release_for(std::string_view code) {
    if (code == "AZEE") return Release::Usa;
    if (code == "AZEP") return Release::Europe;
    if (code == "AZEK") return Release::Korea;
    return Release::Unknown;
}

constexpr bool supports_release(Release release) {
    return release == Release::Usa || release == Release::Europe || release == Release::Korea;
}

}  // namespace ph
