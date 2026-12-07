#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>

namespace gdmacros::update {

inline constexpr std::string_view modId = "gdmacros.public";
inline constexpr std::string_view releases = "https://github.com/GDMacros-com/GDMacros-mod/releases";
inline constexpr std::size_t maxManifestBytes = 16 * 1024;
inline constexpr std::size_t maxPackageBytes = 16 * 1024 * 1024;

using Bytes = std::span<unsigned char const>;
using PackageCheck = bool (*)(std::filesystem::path const&, void const*);

std::string sha256Hex(std::string_view input);
bool stableVersion(std::string_view version);
bool verifySignature(std::string_view payload, std::string_view signature, std::string_view publicKey);
bool verifyPackage(Bytes bytes, std::size_t size, std::string_view digest);

// The validator checks the installed and staged archive while the transaction holds its lock.
bool installPackage(std::filesystem::path const& mods, std::filesystem::path const& installed,
    Bytes bytes, PackageCheck validate, void const* context,
    std::filesystem::path const& lockDirectory = {});

} // namespace gdmacros::update
