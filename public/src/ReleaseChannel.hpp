#pragma once

#include <string_view>

namespace gdmacros::update {

struct ReleaseChannel {
    std::string_view platform;
    std::string_view releases;
    std::string_view manifest;
    std::string_view package;
};

inline constexpr ReleaseChannel windowsChannel{
    "win", "https://github.com/GDMacros-com/GDMMod-Windows/releases",
    "update-manifest.json", "gdmacros.public.geode",
};
inline constexpr ReleaseChannel androidChannel{
    "android", "https://github.com/GDMacros-com/GDMMod-Android/releases",
    "update-manifest-android.json", "gdmacros.public-android.geode",
};
inline constexpr ReleaseChannel iosChannel{
    "ios", "https://github.com/GDMacros-com/GDMMod-IOS/releases",
    "update-manifest-ios.json", "gdmacros.public-ios.geode",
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
