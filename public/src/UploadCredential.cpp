#include "UploadCredential.hpp"
#include <Geode/Geode.hpp>

#ifdef GEODE_IS_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <dpapi.h>
#include <Geode/utils/base64.hpp>
#endif

namespace gdmacros {
namespace {
constexpr auto key = "upload-account";

#ifdef GEODE_IS_WINDOWS
std::string protect(std::string_view value, bool encrypt) {
    DATA_BLOB input{static_cast<DWORD>(value.size()), reinterpret_cast<BYTE*>(const_cast<char*>(value.data()))};
    DATA_BLOB output{};
    auto ok = encrypt
        ? CryptProtectData(&input, L"GD Macros account", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output)
        : CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &output);
    if (!ok) return {};
    std::string result(reinterpret_cast<char const*>(output.pbData), output.cbData);
    LocalFree(output.pbData);
    return result;
}
#endif
} // namespace

std::string loadUploadCredential() {
    auto stored = geode::Mod::get()->getSavedValue<std::string>(key);
#ifdef GEODE_IS_WINDOWS
    auto bytes = geode::utils::base64::decodeString(stored);
    return bytes && !bytes.unwrap().empty() ? protect(bytes.unwrap(), false) : std::string{};
#else
    return stored;
#endif
}

bool saveUploadCredential(std::string_view value) {
    std::string stored(value);
#ifdef GEODE_IS_WINDOWS
    if (!stored.empty()) {
        auto protectedValue = protect(stored, true);
        if (protectedValue.empty()) return false;
        stored = geode::utils::base64::encode(protectedValue, geode::utils::base64::Base64Variant::Url);
    }
#endif
    geode::Mod::get()->setSavedValue(key, stored);
    return geode::Mod::get()->saveData().isOk();
}
} // namespace gdmacros
