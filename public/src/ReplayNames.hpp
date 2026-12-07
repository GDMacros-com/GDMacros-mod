#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace gdmacros {

inline std::filesystem::path replayFilename(std::string_view stem, std::string_view extension,
    int copy = 1) {
    std::string filename(stem);
    if (copy > 1) {
        filename += '(';
        filename += std::to_string(copy);
        filename += ')';
    }
    filename += extension;
    return std::filesystem::path(filename);
}

inline std::filesystem::path replayFilename(std::wstring_view stem, std::wstring_view extension,
    int copy = 1) {
    std::wstring filename(stem);
    if (copy > 1) {
        filename.push_back(L'(');
        filename.append(std::to_wstring(copy));
        filename.push_back(L')');
    }
    filename.append(extension);
    return std::filesystem::path(filename);
}

} // namespace gdmacros
