#include "UpdateCore.hpp"

#if defined(__ANDROID__) || defined(__APPLE__)
#include "UpdateCrypto.hpp"
#else
#define NOMINMAX
#include <Windows.h>
#include <bcrypt.h>
#endif

#include <array>
#include <charconv>
#include <chrono>
#include <cstring>
#include <memory>

namespace fs = std::filesystem;

namespace gdmacros::update {
namespace {
template <std::size_t Size>
bool decodeHex(std::string_view input, std::array<unsigned char, Size>& output) {
    if (input.size() != Size * 2) return false;
    for (std::size_t index = 0; index < Size; ++index) {
        auto first = input.data() + index * 2;
        unsigned value;
        auto [end, error] = std::from_chars(first, first + 2, value, 16);
        if (error != std::errc{} || end != first + 2) return false;
        output[index] = static_cast<unsigned char>(value);
    }
    return true;
}

bool sha256(Bytes bytes, std::array<unsigned char, 32>& digest) {
#if defined(__ANDROID__) || defined(__APPLE__)
    return platformSha256(bytes, digest);
#else
    return BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0,
        const_cast<unsigned char*>(bytes.data()), static_cast<ULONG>(bytes.size()),
        digest.data(), static_cast<ULONG>(digest.size())) == 0;
#endif
}

#if !defined(__ANDROID__) && !defined(__APPLE__)
bool ordinaryFile(fs::path const& file) {
    auto attributes = GetFileAttributesW(file.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES &&
        (attributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) == 0;
}

struct CloseHandleDeleter {
    void operator()(void* handle) const { CloseHandle(handle); }
};
using Handle = std::unique_ptr<void, CloseHandleDeleter>;

struct TempFile {
    fs::path path;
    ~TempFile() { DeleteFileW(path.c_str()); }
};
#endif
} // namespace

std::string sha256Hex(std::string_view input) {
    std::array<unsigned char, 32> digest{};
    if (!sha256({reinterpret_cast<unsigned char const*>(input.data()), input.size()}, digest)) return {};
    constexpr std::string_view hex = "0123456789abcdef";
    std::string result;
    result.reserve(digest.size() * 2);
    for (auto byte : digest) {
        result += hex[byte >> 4];
        result += hex[byte & 15];
    }
    return result;
}

bool stableVersion(std::string_view version) {
    if (!version.starts_with('v')) return false;
    version.remove_prefix(1);
    for (int index = 0; index < 3; ++index) {
        auto separator = version.find('.');
        if ((separator == std::string_view::npos) != (index == 2)) return false;
        auto part = version.substr(0, separator);
        if (part.empty() || part.size() > 5 || (part.size() > 1 && part.front() == '0')) return false;
        for (auto digit : part) {
            if (digit < '0' || digit > '9') return false;
        }
        if (index < 2) version.remove_prefix(separator + 1);
    }
    return true;
}

bool verifySignature(std::string_view payload, std::string_view signature, std::string_view publicKey) {
    auto bytes = Bytes(reinterpret_cast<unsigned char const*>(payload.data()), payload.size());
#if defined(__ANDROID__) || defined(__APPLE__)
    std::array<unsigned char, 64> coordinates;
    std::array<unsigned char, 64> sig;
    return !payload.empty() && payload.size() <= maxManifestBytes &&
        decodeHex(signature, sig) && decodeHex(publicKey, coordinates) &&
        platformVerifySignature(bytes, sig, coordinates);
#else
    struct {
        BCRYPT_ECCKEY_BLOB header{BCRYPT_ECDSA_PUBLIC_P256_MAGIC, 32};
        std::array<unsigned char, 64> coordinates;
    } blob;
    std::array<unsigned char, 64> sig;
    std::array<unsigned char, 32> digest;
    if (payload.empty() || payload.size() > maxManifestBytes ||
        !decodeHex(signature, sig) || !decodeHex(publicKey, blob.coordinates) ||
        !sha256(bytes, digest)) {
        return false;
    }
    BCRYPT_KEY_HANDLE key;
    if (BCryptImportKeyPair(BCRYPT_ECDSA_P256_ALG_HANDLE, nullptr, BCRYPT_ECCPUBLIC_BLOB, &key,
            reinterpret_cast<unsigned char*>(&blob), sizeof(blob), 0) != 0) {
        return false;
    }
    auto status = BCryptVerifySignature(key, nullptr, digest.data(), static_cast<ULONG>(digest.size()),
        sig.data(), static_cast<ULONG>(sig.size()), 0);
    BCryptDestroyKey(key);
    return status == 0;
#endif
}

bool verifyPackage(Bytes bytes, std::size_t size, std::string_view digest) {
    std::array<unsigned char, 32> expected;
    std::array<unsigned char, 32> actual;
    return size > 0 && size <= maxPackageBytes && bytes.size() == size &&
        decodeHex(digest, expected) && sha256(bytes, actual) && actual == expected;
}

#if !defined(__ANDROID__) && !defined(__APPLE__)
bool installPackage(fs::path const& mods, fs::path const& installed, Bytes bytes,
    PackageCheck validate, void const* context, fs::path const&) {
    std::error_code error;
    if (bytes.empty() || bytes.size() > maxPackageBytes || !installed.is_absolute() ||
        installed.extension() != L".geode" || !fs::equivalent(mods, installed.parent_path(), error) ||
        error || !ordinaryFile(installed)) {
        return false;
    }

    // An exclusive Windows file handle serializes installs, including installs from another game process.
    // Delete-on-close also clears the lock after a process crash.
    auto lockPath = installed;
    lockPath += L".gdmacros-lock";
    auto lockHandle = CreateFileW(lockPath.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW,
        FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (lockHandle == INVALID_HANDLE_VALUE) return false;
    Handle lock(lockHandle);

    auto stagePath = installed;
    stagePath += L".gdmacros-stage";
    auto previous = installed;
    previous += L".gdmacros-previous";
    if (GetFileAttributesW(stagePath.c_str()) != INVALID_FILE_ATTRIBUTES) {
        if (!ordinaryFile(stagePath) || !DeleteFileW(stagePath.c_str())) return false;
    }
    TempFile stage{stagePath};
    auto writer = CreateFileW(stage.path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (writer == INVALID_HANDLE_VALUE) return false;
    {
        Handle handle(writer);
        DWORD written = 0;
        auto size = static_cast<DWORD>(bytes.size());
        if (!WriteFile(writer, bytes.data(), size, &written, nullptr) ||
            written != size || !FlushFileBuffers(writer)) return false;
    }

    if (!ordinaryFile(installed) || !validate(installed, context) || !validate(stage.path, context)) return false;
    auto installedStamp = fs::last_write_time(installed, error);
    if (error) return false;
    auto stamp = fs::file_time_type::clock::now();
    if (std::chrono::abs(stamp - installedStamp) < std::chrono::seconds(3)) {
        stamp = installedStamp + std::chrono::seconds(3);
    }
    fs::last_write_time(stage.path, stamp, error);
    if (error) return false;

    // Make a complete backup before replacing the live archive with a same-directory rename.
    auto backupPath = installed;
    backupPath += L".gdmacros-backup-stage";
    if (GetFileAttributesW(backupPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
        if (!ordinaryFile(backupPath) || !DeleteFileW(backupPath.c_str())) return false;
    }
    TempFile backup{backupPath};
    if (!CopyFileW(installed.c_str(), backup.path.c_str(), TRUE)) return false;
    if (GetFileAttributesW(previous.c_str()) != INVALID_FILE_ATTRIBUTES && !ordinaryFile(previous)) return false;
    if (!MoveFileExW(backup.path.c_str(), previous.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        return false;
    }
    return MoveFileExW(stage.path.c_str(), installed.c_str(),
        MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}
#endif
} // namespace gdmacros::update
