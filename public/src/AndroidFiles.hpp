#pragma once

#include <cerrno>
#include <filesystem>
#include <span>
#include <string>
#include <fcntl.h>
#include <unistd.h>

namespace gdmacros::android {

inline bool writeAndClose(int fd, std::span<unsigned char const> bytes) {
    bool complete = true;
    while (!bytes.empty()) {
        auto count = write(fd, bytes.data(), bytes.size());
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) {
            complete = false;
            break;
        }
        bytes = bytes.subspan(static_cast<std::size_t>(count));
    }
    auto synced = complete && fsync(fd) == 0;
    return close(fd) == 0 && synced;
}

class StagedFile {
public:
    explicit StagedFile(std::filesystem::path const& directory, std::span<unsigned char const> bytes) {
        auto name = (directory / ".gdmacros-XXXXXX").native();
        auto fd = mkstemp(name.data());
        if (fd < 0) return;
        m_path = name;
        m_complete = writeAndClose(fd, bytes);
    }

    ~StagedFile() {
        if (!m_path.empty()) unlink(m_path.c_str());
    }

    StagedFile(StagedFile const&) = delete;
    StagedFile& operator=(StagedFile const&) = delete;

    explicit operator bool() const { return m_complete; }
    std::filesystem::path const& path() const { return m_path; }

private:
    std::filesystem::path m_path;
    bool m_complete = false;
};

} // namespace gdmacros::android
