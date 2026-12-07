#pragma once

#include <Geode/Geode.hpp>
#include <filesystem>
#include <optional>
#include <string_view>

namespace gdmacros {

struct ReplayTarget {
    std::filesystem::path folder;
    std::basic_string_view<std::filesystem::path::value_type> extension;
};

geode::Result<ReplayTarget> recorderTarget(std::string_view recorder);
geode::Result<std::optional<std::filesystem::path>> existingReplay(
    std::string_view levelName, ReplayTarget const& target);
geode::Result<std::filesystem::path> saveReplay(
    geode::ByteSpan bytes, std::string_view levelName, ReplayTarget const& target, bool numberedCopy);
std::string displayPath(std::filesystem::path const& path);
bool openReplayFolder(std::filesystem::path const& replay, bool selectFile = false);

} // namespace gdmacros
