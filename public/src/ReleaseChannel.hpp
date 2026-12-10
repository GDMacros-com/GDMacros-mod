#pragma once

#include <string_view>

namespace gdmacros::update {

inline constexpr std::string_view releases = "https://github.com/GDMacros-com/GDMacros-mod/releases";

struct ReleaseChannel {
    std::string_view platform;
    std::string_view manifest;
    std::string_view package;
};

inline constexpr ReleaseChannel windowsChannel{
    "win", "update-manifest.json", "gdmacros.public.geode",
};
inline constexpr ReleaseChannel androidChannel{
    "android", "update-manifest-android.json", "gdmacros.public-android.geode",
};
inline constexpr ReleaseChannel iosChannel{
    "ios", "update-manifest-ios.json", "gdmacros.public-ios.geode",
};

#if defined(GEODE_IS_ANDROID)
inline constexpr auto channel = androidChannel;
#elif defined(GEODE_IS_IOS)
inline constexpr auto channel = iosChannel;
#elif defined(GEODE_IS_WINDOWS)
inline constexpr auto channel = windowsChannel;
#else
#error Unsupported GD Macros update platform
#endif

} // namespace gdmacros::update
