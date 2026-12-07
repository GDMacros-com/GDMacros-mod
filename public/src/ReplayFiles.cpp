#include "ReplayFiles.hpp"
#include "ReplayNames.hpp"

#ifdef GEODE_IS_ANDROID
#include "AndroidFiles.hpp"
#include <linux/fs.h>
#include <sys/syscall.h>
#else
#include <Windows.h>
#include <Shellapi.h>
#endif
#include <algorithm>
#include <cwctype>
#include <limits>

using namespace geode::prelude;
namespace fs = std::filesystem;

namespace gdmacros {
namespace {
struct Recorder {
    std::string_view name;
    std::string_view modId;
    std::basic_string_view<fs::path::value_type> extension;
    bool usePersistentFolder = false;
};

#ifdef GEODE_IS_ANDROID
constexpr Recorder recorders[] = {
    {"Mega Hack", "absolllute.megahack", ".gdr2"},
    {"Eclipse", "eclipse.eclipse-menu", ".gdr2"},
    {"zBot", "fig.zbot", ".gdr"},
    {"Silicate", "peony.silicate", ".slc", true},
};

std::string filenameStem(std::string_view name) {
    constexpr std::size_t maxBytes = 120;
    auto length = std::min(maxBytes, name.size());
    // Avoid ending the filename in the middle of a UTF-8 code point.
    while (length < name.size() && length && (static_cast<unsigned char>(name[length]) & 0xc0) == 0x80) --length;
    std::string stem(name.substr(0, length));
    for (auto& ch : stem) {
        if (static_cast<unsigned char>(ch) < 32 || std::string_view("<>:\"/\\|?*").find(ch) != std::string_view::npos) {
            ch = '_';
        }
    }
    while (!stem.empty() && (stem.back() == '.' || stem.back() == ' ')) stem.pop_back();
    return stem.empty() ? "Replay" : stem;
}

enum class ReplayWrite { Saved, NameTaken, Failed };

ReplayWrite saveAndroidReplay(fs::path const& path, ByteSpan bytes) {
    android::StagedFile partial(path.parent_path(), bytes);
    if (!partial) return ReplayWrite::Failed;
    if (syscall(SYS_renameat2, AT_FDCWD, partial.path().c_str(), AT_FDCWD, path.c_str(), RENAME_NOREPLACE) == 0) {
        return ReplayWrite::Saved;
    }
    if (errno == EEXIST) return ReplayWrite::NameTaken;
    if (errno != ENOSYS && errno != EINVAL && errno != EOPNOTSUPP) return ReplayWrite::Failed;

    // Some emulated-storage filesystems do not support RENAME_NOREPLACE. Reserve the name exclusively.
    auto fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (fd < 0) return errno == EEXIST ? ReplayWrite::NameTaken : ReplayWrite::Failed;
    if (android::writeAndClose(fd, bytes)) return ReplayWrite::Saved;
    unlink(path.c_str());
    return ReplayWrite::Failed;
}
#else
constexpr Recorder recorders[] = {
    {"Mega Hack", "absolllute.megahack", L".gdr2"},
    {"Eclipse", "eclipse.eclipse-menu", L".gdr2"},
    {"zBot", "fig.zbot", L".gdr"},
    {"Silicate", "peony.silicate", L".slc", true},
};

std::wstring filenameStem(std::string_view name) {
    std::wstring stem;
    try {
        stem = fs::u8path(name.begin(), name.end()).native();
    } catch (fs::filesystem_error const&) {
        return L"Replay";
    }
    for (auto& ch : stem) {
        if (ch < 32 || std::wstring_view(L"<>:\"/\\|?*").find(ch) != std::wstring_view::npos) {
            ch = L'_';
        }
    }

    constexpr size_t maxLength = 120;
    if (stem.size() > maxLength) {
        stem.resize(maxLength);
        if (stem.back() >= 0xd800 && stem.back() <= 0xdbff) stem.pop_back();
    }
    while (!stem.empty() && (stem.back() == L'.' || stem.back() == L' ')) stem.pop_back();
    if (stem.empty()) return L"Replay";

    auto device = stem.substr(0, stem.find(L'.'));
    while (!device.empty() && device.back() == L' ') device.pop_back();
    std::transform(device.begin(), device.end(), device.begin(),
        [](wchar_t ch) { return static_cast<wchar_t>(std::towupper(ch)); });
    if (device == L"CON" || device == L"PRN" || device == L"AUX" || device == L"NUL" ||
        (device.size() == 4 && (device.starts_with(L"COM") || device.starts_with(L"LPT")) &&
            std::wstring_view(L"123456789\u00b9\u00b2\u00b3").find(device.back()) != std::wstring_view::npos)) {
        stem.insert(stem.begin(), L'_');
    }
    return stem;
}
#endif

} // namespace

Result<ReplayTarget> recorderTarget(std::string_view name) {
    for (auto const& recorder : recorders) {
        if (recorder.name != name) continue;
        auto mod = Loader::get()->getInstalledMod(recorder.modId);
        if (!mod) return Err(fmt::format("Install {} in Geode to save to its replay folder.", name));
        auto base = recorder.usePersistentFolder ? mod->getPersistentDir(false) : mod->getSaveDir();
        if (base.native().empty()) return Err(fmt::format("Could not locate the {} replay folder.", name));
        return Ok(ReplayTarget{fs::path(base.native()) / "replays", recorder.extension});
    }
    return Err(fmt::format("GD Macros could not locate a replay folder for {}.", name));
}

Result<std::optional<fs::path>> existingReplay(std::string_view levelName, ReplayTarget const& target) {
    auto path = target.folder / replayFilename(filenameStem(levelName), target.extension);
    std::error_code error;
    auto exists = fs::exists(path, error);
    if (error) return Err("Could not check the replay destination.");
    if (!exists) return Ok(std::optional<fs::path>{});
    if (!fs::is_regular_file(path, error) || error) return Err("A non-file entry is using this replay name.");
    return Ok(std::optional<fs::path>{std::move(path)});
}

Result<fs::path> saveReplay(ByteSpan bytes, std::string_view levelName, ReplayTarget const& target,
    bool numberedCopy) {
    if (bytes.empty() || bytes.size() > std::numeric_limits<std::uint32_t>::max()) return Err("The replay is empty or too large.");
    std::error_code folderError;
    fs::create_directories(target.folder, folderError);
    if (folderError) return Err("Could not create the recorder's replay folder.");

    auto stem = filenameStem(levelName);
#ifndef GEODE_IS_ANDROID
    auto size = static_cast<DWORD>(bytes.size());
#endif
    constexpr auto nameTaken = "This replay name became unavailable during the download. Try Download again.";
    auto first = numberedCopy ? 2 : 1;
    auto last = numberedCopy ? 999 : 1;
    for (int copy = first; copy <= last; ++copy) {
        auto filename = replayFilename(stem, target.extension, copy);
        if (filename.extension().native() != target.extension || !filename.stem().native().starts_with(stem)) {
            return Err("Could not construct a valid replay filename.");
        }
        auto path = target.folder / filename;

        std::error_code error;
        if (fs::exists(path, error)) {
            if (numberedCopy) continue;
            return Err(nameTaken);
        }
        if (error) return Err("Could not check the replay destination.");

#ifdef GEODE_IS_ANDROID
        auto saved = saveAndroidReplay(path, bytes);
        if (saved == ReplayWrite::NameTaken) {
            if (numberedCopy) continue;
            return Err(nameTaken);
        }
        if (saved == ReplayWrite::Failed) return Err("Android could not save the replay in the recorder's folder.");
#else
        auto partial = path;
        partial += L".part-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
        auto handle = CreateFileW(partial.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
            FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle == INVALID_HANDLE_VALUE) {
            auto code = GetLastError();
            if (code == ERROR_FILE_EXISTS || code == ERROR_ALREADY_EXISTS) {
                if (numberedCopy) continue;
                return Err("Another download is using this replay name. Try again when it finishes.");
            }
            return Err("Windows could not create the file in the recorder's replay folder.");
        }

        DWORD written = 0;
        auto complete = WriteFile(handle, bytes.data(), size, &written, nullptr) && written == size;
        auto closed = CloseHandle(handle);
        if (!complete || !closed) {
            fs::remove(partial, error);
            return Err("Windows could not write the complete replay.");
        }

        // Publish the completed file without overwriting an earlier download.
        if (!MoveFileExW(partial.c_str(), path.c_str(), MOVEFILE_WRITE_THROUGH)) {
            auto code = GetLastError();
            fs::remove(partial, error);
            if (code == ERROR_FILE_EXISTS || code == ERROR_ALREADY_EXISTS) {
                if (numberedCopy) continue;
                return Err(nameTaken);
            }
            return Err("Windows could not finish saving the replay.");
        }
#endif
        if (fs::file_size(path, error) != bytes.size() || error) {
            return Err("Could not verify the file in the recorder's replay folder.");
        }
        return Ok(std::move(path));
    }
    return Err("There are too many downloads with this level name.");
}

std::string displayPath(fs::path const& path) {
    auto utf8 = path.u8string();
    return {utf8.begin(), utf8.end()};
}

bool openReplayFolder(fs::path const& replay, bool selectFile) {
    auto folder = replay.parent_path();
#ifdef GEODE_IS_ANDROID
    return file::openFolder(asp::fs::Path(folder.native()));
#else
    if (!selectFile && reinterpret_cast<INT_PTR>(
        ShellExecuteW(nullptr, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32) {
        return true;
    }
    wchar_t windows[MAX_PATH];
    auto length = GetWindowsDirectoryW(windows, MAX_PATH);
    if (!length || length >= MAX_PATH) return false;
    auto explorer = fs::path(windows) / L"explorer.exe";
    auto argument = selectFile ? L"/select,\"" + replay.native() + L"\"" :
        L"\"" + folder.native() + L"\"";
    return reinterpret_cast<INT_PTR>(
        ShellExecuteW(nullptr, L"open", explorer.c_str(), argument.c_str(), nullptr, SW_SHOWNORMAL)) > 32;
#endif
}

} // namespace gdmacros
