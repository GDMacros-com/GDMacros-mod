#pragma once

#include <cerrno>
#include <filesystem>
#include <span>
#include <string>
#include <fcntl.h>
#include <unistd.h>

#ifdef __ANDROID__
#include <linux/fs.h>
#include <sys/syscall.h>
#else
#include <cstdio>
#endif

namespace gdmacros::mobile {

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

enum class ReplayWrite { Saved, NameTaken, Failed };

inline ReplayWrite saveReplay(std::filesystem::path const& path, std::span<unsigned char const> bytes) {
    StagedFile partial(path.parent_path(), bytes);
    if (!partial) return ReplayWrite::Failed;
#ifdef __ANDROID__
    auto published = syscall(SYS_renameat2, AT_FDCWD, partial.path().c_str(), AT_FDCWD, path.c_str(), RENAME_NOREPLACE);
#else
    auto published = renamex_np(partial.path().c_str(), path.c_str(), RENAME_EXCL);
#endif
    if (published == 0) return ReplayWrite::Saved;
    if (errno == EEXIST) return ReplayWrite::NameTaken;
    if (errno != ENOSYS && errno != EINVAL && errno != EOPNOTSUPP) return ReplayWrite::Failed;

    // Some filesystems lack an exclusive rename. Reserve the destination name before writing.
    auto fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0) return errno == EEXIST ? ReplayWrite::NameTaken : ReplayWrite::Failed;
    if (writeAndClose(fd, bytes)) return ReplayWrite::Saved;
    unlink(path.c_str());
    return ReplayWrite::Failed;
}

} // namespace gdmacros::mobile
