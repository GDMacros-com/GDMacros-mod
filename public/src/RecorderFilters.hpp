#pragma once

#include <array>
#include <string_view>

namespace gdmacros {

inline constexpr std::array recorderFilters{
    "All", "Mega Hack", "Eclipse",
#ifndef __ANDROID__
    "zBot", "Silicate",
#endif
};

constexpr bool showRecorder(std::string_view name) {
#ifdef __ANDROID__
    return name != "Silicate" && name != "zBot";
#else
    return true;
#endif
}

} // namespace gdmacros
