#pragma once

#include <string>

class GJGameLevel;

namespace gdmacros {

struct UploadLevel {
    std::string id;
    std::string name;
    std::string creator;
    std::string description;
};

UploadLevel currentUploadLevel(GJGameLevel* level);
void showUpload(UploadLevel level);
std::string const& uploadUsername();

} // namespace gdmacros
