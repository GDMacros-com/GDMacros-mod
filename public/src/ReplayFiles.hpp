#pragma once

#include <Geode/Geode.hpp>
#include <filesystem>
#include <string_view>

namespace gdmacros {

struct ReplayTarget {
    std::filesystem::path folder;
    std::wstring_view extension;
};

geode::Result<ReplayTarget> recorderTarget(std::string_view recorder);
geode::Result<std::filesystem::path> saveReplay(
    geode::ByteSpan bytes, std::string_view levelName, ReplayTarget const& target);
std::string displayPath(std::filesystem::path const& path);
bool openReplayFolder(std::filesystem::path const& replay);

} // namespace gdmacros
