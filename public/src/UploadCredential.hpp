#pragma once

#include <string>
#include <string_view>

namespace gdmacros {
std::string loadUploadCredential();
bool saveUploadCredential(std::string_view value);
}
