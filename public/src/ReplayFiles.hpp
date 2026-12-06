#pragma once

#include <Geode/Geode.hpp>
#include <filesystem>
#include <string_view>

namespace gdmacros {

geode::Result<std::filesystem::path> saveReplay(
    geode::ByteSpan bytes, std::string_view levelName, std::string_view extension);
std::string displayPath(std::filesystem::path const& path);
bool openReplayFolder(std::filesystem::path const& replay);

} // namespace gdmacros
