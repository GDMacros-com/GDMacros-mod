#include "ReplayFiles.hpp"

#include <Windows.h>
#include <Shellapi.h>
#include <algorithm>
#include <cwctype>

using namespace geode::prelude;
namespace fs = std::filesystem;

namespace gdmacros {
namespace {
struct Recorder {
    std::string_view name;
    std::string_view modId;
    std::wstring_view extension;
    bool usePersistentFolder = false;
};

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
} // namespace

Result<ReplayTarget> recorderTarget(std::string_view name) {
    for (auto const& recorder : recorders) {
        if (recorder.name != name) continue;
        auto mod = Loader::get()->getInstalledMod(recorder.modId);
        if (!mod) return Err(fmt::format("Install {} in Geode to save to its replay folder.", name));
        auto base = recorder.usePersistentFolder ? mod->getPersistentDir(false) : mod->getSaveDir();
        if (base.native().empty()) return Err(fmt::format("Could not locate the {} replay folder.", name));
        return Ok(ReplayTarget{fs::path(base.native()) / L"replays", recorder.extension});
    }
    return Err(fmt::format("GD Macros could not locate a replay folder for {}.", name));
}

Result<fs::path> saveReplay(ByteSpan bytes, std::string_view levelName, ReplayTarget const& target) {
    if (bytes.empty() || bytes.size() > MAXDWORD) return Err("The replay is empty or too large.");
    std::error_code folderError;
    fs::create_directories(target.folder, folderError);
    if (folderError) return Err("Could not create the recorder's replay folder.");

    auto stem = filenameStem(levelName);
    auto size = static_cast<DWORD>(bytes.size());
    for (int copy = 1; copy <= 999; ++copy) {
        auto filename = stem;
        if (copy > 1) filename += L" (" + std::to_wstring(copy) + L")";
        filename += target.extension;
        auto path = target.folder / filename;

        std::error_code error;
        if (fs::exists(path, error)) continue;
        if (error) return Err("Could not check the replay destination.");

        auto partial = path;
        partial += L".part";
        auto handle = CreateFileW(partial.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
            FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle == INVALID_HANDLE_VALUE) {
            auto code = GetLastError();
            if (code == ERROR_FILE_EXISTS || code == ERROR_ALREADY_EXISTS) continue;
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
            if (code == ERROR_FILE_EXISTS || code == ERROR_ALREADY_EXISTS) continue;
            return Err("Windows could not finish saving the replay.");
        }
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

bool openReplayFolder(fs::path const& replay) {
    auto folder = replay.parent_path();
    if (reinterpret_cast<INT_PTR>(
        ShellExecuteW(nullptr, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32) {
        return true;
    }
    wchar_t windows[MAX_PATH];
    auto length = GetWindowsDirectoryW(windows, MAX_PATH);
    if (!length || length >= MAX_PATH) return false;
    auto explorer = fs::path(windows) / L"explorer.exe";
    auto argument = L"\"" + folder.native() + L"\"";
    return reinterpret_cast<INT_PTR>(
        ShellExecuteW(nullptr, L"open", explorer.c_str(), argument.c_str(), nullptr, SW_SHOWNORMAL)) > 32;
}

} // namespace gdmacros
