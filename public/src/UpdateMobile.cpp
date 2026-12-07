#include "UpdateCore.hpp"
#include "MobileFiles.hpp"

#include <chrono>
#include <sys/file.h>
#include <sys/stat.h>

namespace fs = std::filesystem;

namespace gdmacros::update {
namespace {
struct FileLock {
    int fd;
    ~FileLock() { if (fd >= 0) close(fd); }
};

bool ordinaryFile(fs::path const& path) {
    std::error_code error;
    return fs::is_regular_file(fs::symlink_status(path, error)) && !error;
}
} // namespace

bool installPackage(fs::path const& mods, fs::path const& installed, Bytes bytes,
    PackageCheck validate, void const* context, fs::path const& lockDirectory) {
    std::error_code error;
    if (bytes.empty() || bytes.size() > maxPackageBytes || !installed.is_absolute() ||
        installed.extension() != ".geode" || !fs::equivalent(mods, installed.parent_path(), error) ||
        error || !ordinaryFile(installed)) return false;

    // Android shared storage may reject flock. Use the launcher's private directory there.
    // Leaving the lock inode in place lets another process recover immediately after a crash.
    auto lockPath = lockDirectory.empty()
        ? fs::path(installed.native() + ".gdmacros-lock")
        : lockDirectory / "gdmacros.public-update.lock";
    FileLock lock{open(lockPath.c_str(), O_CREAT | O_NOFOLLOW | O_CLOEXEC | O_RDWR, 0600)};
    if (lock.fd < 0 || flock(lock.fd, LOCK_EX | LOCK_NB) != 0) return false;
    if (!ordinaryFile(installed) || !validate(installed, context)) return false;

    mobile::StagedFile stage(mods, bytes);
    if (!stage || !validate(stage.path(), context)) return false;
    auto installedStamp = fs::last_write_time(installed, error);
    if (error) return false;
    auto stamp = fs::file_time_type::clock::now();
    if (std::chrono::abs(stamp - installedStamp) < std::chrono::seconds(3)) {
        stamp = installedStamp + std::chrono::seconds(3);
    }
    fs::last_write_time(stage.path(), stamp, error);
    if (error) return false;

    auto previous = installed;
    previous += ".gdmacros-previous";
    auto stagedBackup = installed;
    stagedBackup += ".gdmacros-backup-stage";
    // A previous interruption may have left an incomplete backup. Remove only our regular staging file.
    struct stat status {};
    if (lstat(stagedBackup.c_str(), &status) == 0 &&
        (!S_ISREG(status.st_mode) || unlink(stagedBackup.c_str()) != 0)) return false;
    if (lstat(previous.c_str(), &status) == 0 && !S_ISREG(status.st_mode)) return false;
    if (!fs::copy_file(installed, stagedBackup, error) || error) return false;
    FileLock backup{open(stagedBackup.c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC)};
    if (backup.fd < 0 || fsync(backup.fd) != 0 || rename(stagedBackup.c_str(), previous.c_str()) != 0) {
        unlink(stagedBackup.c_str());
        return false;
    }
    return rename(stage.path().c_str(), installed.c_str()) == 0;
}

} // namespace gdmacros::update
