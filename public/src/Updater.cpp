#include "Updater.hpp"
#include "UpdateCore.hpp"
#include "UpdateKey.hpp"

#include <Geode/Geode.hpp>
#include <Geode/binding/MenuLayer.hpp>
#include <Geode/loader/Dirs.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/file.hpp>
#include <Geode/utils/web.hpp>

#ifdef GEODE_IS_ANDROID
#include <Geode/cocos/platform/android/jni/JniHelper.h>
#elif defined(GEODE_IS_WINDOWS)
#include <Windows.h>
#include <Shellapi.h>
#endif
#include <optional>

using namespace geode::prelude;
namespace fs = std::filesystem;

namespace gdmacros {
namespace {
#ifdef GEODE_IS_ANDROID
constexpr auto platform = "android";
constexpr auto manifestAsset = "update-manifest-android.json";
constexpr auto packageAsset = "gdmacros.public-android.geode";
#elif defined(GEODE_IS_IOS)
constexpr auto platform = "ios";
constexpr auto manifestAsset = "update-manifest-ios.json";
constexpr auto packageAsset = "gdmacros.public-ios.geode";
#else
constexpr auto platform = "win";
constexpr auto manifestAsset = "update-manifest.json";
constexpr auto packageAsset = "gdmacros.public.geode";
#endif

struct Release {
    VersionInfo version;
    VersionInfo geode;
    std::string game;
    std::size_t size;
    std::string sha256;
};

std::string value(matjson::Value const& json, std::string_view key) {
    auto field = json.get(key);
    return field ? field.unwrap().asString().unwrapOrDefault() : std::string{};
}

std::optional<Release> parseRelease(web::WebResponse const& response) {
    if (!response.ok() || response.data().size() > update::maxManifestBytes) return {};
    auto envelope = response.json();
    if (!envelope) return {};
    auto payload = value(envelope.unwrap(), "manifest");
    auto signature = value(envelope.unwrap(), "signature");
    if (!update::verifySignature(payload, signature, update::releasePublicKey)) return {};

    auto parsed = matjson::parse(payload);
    if (!parsed) return {};
    auto const& json = parsed.unwrap();
    if (value(json, "id") != update::modId || value(json, "platform") != platform) return {};
    auto game = value(json, "gd");
    auto tag = value(json, "version");
    auto requiredGeode = value(json, "geode");
    if (!update::stableVersion(tag) || !update::stableVersion(requiredGeode) ||
        game != Loader::get()->getGameVersion()) return {};
    auto version = VersionInfo::parse(tag);
    auto geode = VersionInfo::parse(requiredGeode);
    auto length = json.get("size");
    auto size = length ? length.unwrap().asInt().unwrapOr(-1) : -1;
    auto digest = value(json, "sha256");
    auto loader = Loader::get()->getVersion();
    if (!version || version.unwrap() <= Mod::get()->getVersion() || !geode ||
        geode.unwrap().getMajor() != loader.getMajor() || geode.unwrap() > loader ||
        size <= 0 || size > static_cast<std::int64_t>(update::maxPackageBytes) ||
        digest.size() != 64 || digest.find_first_not_of("0123456789abcdef") != std::string::npos) return {};
    return Release{version.unwrap(), geode.unwrap(), std::move(game), static_cast<std::size_t>(size), std::move(digest)};
}

bool validateArchive(fs::path const& path, void const* info) {
    auto const& release = *static_cast<Release const*>(info);
#if defined(GEODE_IS_ANDROID) || defined(GEODE_IS_IOS)
    auto geodePath = asp::fs::Path(path.native());
#else
    auto geodePath = asp::fs::Path::fromWide(path.native());
#endif
    auto metadata = ModMetadata::createFromGeodeFile(geodePath);
    if (metadata.getID() != update::modId || !metadata.getErrors().empty()) return false;
    if (path.extension() == ".geode") {
        // Another game process may already have installed a different version.
        return metadata.getVersion() == Mod::get()->getVersion();
    }

    auto archive = file::Unzip::create(geodePath);
    return metadata.getVersion() == release.version &&
        metadata.getGameVersion() == release.game && metadata.getGeodeVersion() == release.geode &&
        metadata.checkTargetVersions().isOk() && archive &&
        archive.unwrap().hasEntry(metadata.getBinaryName().view());
}

bool restartGame() {
#ifdef GEODE_IS_ANDROID
    JniMethodInfo method{};
    if (!JniHelper::getStaticMethodInfo(method, "com/geode/launcher/utils/GeodeUtils", "restartGame", "()V")) {
        auto vm = JniHelper::getJavaVM();
        JNIEnv* env = nullptr;
        if (vm && vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) == JNI_OK) env->ExceptionClear();
        return false;
    }
    method.env->DeleteLocalRef(method.classID);
    game::restart(true);
#elif defined(GEODE_IS_IOS)
    game::restart(true);
#else
    auto directory = dirs::getGameDir().native();
    auto helper = fs::path(directory) / L"GeodeUpdater.exe";
    std::error_code error;
    if (!fs::is_regular_file(helper, error)) return false;

    std::wstring executable(32768, L'\0');
    auto length = GetModuleFileNameW(nullptr, executable.data(), static_cast<DWORD>(executable.size()));
    if (!length || length == executable.size()) return false;
    executable.resize(length);
    auto arguments = L"\"" + fs::path(executable).filename().native() + L"\"";
    auto result = ShellExecuteW(nullptr, L"open", helper.c_str(), arguments.c_str(), directory.c_str(), SW_HIDE);
    if (reinterpret_cast<INT_PTR>(result) <= 32) return false;
    game::exit(true);
#endif
    return true;
}

class Updater {
public:
    void open(MenuLayer* menu) {
#ifndef GEODE_IS_IOS
        if (Loader::get()->isPatchless()) return;
#endif
        if (!m_checked) {
            m_checked = true;
            m_request.spawn("Check for GD Macros update",
                web::WebRequest().timeout(asp::Duration::fromSecs(10))
                    .get(fmt::format("{}/latest/download/{}", update::releases, manifestAsset)),
                [this](web::WebResponse response) { m_release = parseRelease(response); });
        }
        // The menu owns this action. While a level or another scene is open, it cannot show an update.
        auto action = CCSequence::create(CCDelayTime::create(0.35f), CallFuncExt::create([this, menu] {
            auto scene = CCDirector::sharedDirector()->getRunningScene();
            if (scene && menu->getParent() == scene && menu->isRunning()) showPending();
        }), nullptr);
        menu->runAction(CCRepeatForever::create(action));
    }

private:
    enum class InstallResult { None, Installed, Failed };

    void showPending() {
        auto result = std::exchange(m_result, InstallResult::None);
        if (result == InstallResult::Failed) {
            createQuickPopup("Update failed",
                "GD Macros could not install the update. You can try again the next time you open Geometry Dash.",
                "OK", nullptr, {}, true, true);
            return;
        }
        if (result == InstallResult::Installed) {
            createQuickPopup("Update installed", "Restart Geometry Dash to finish updating GD Macros.",
                "Restart Later", "Restart Now", [](auto*, bool restart) {
                    if (restart && !restartGame()) {
                        createQuickPopup("Restart required",
                            "Quit and reopen Geometry Dash to finish updating GD Macros.",
                            "OK", nullptr, {}, true, true);
                    }
                }, true, true);
            return;
        }

        if (!m_release) return;
        auto release = std::exchange(m_release, std::nullopt).value();
#ifdef GEODE_IS_IOS
        if (Loader::get()->isPatchless()) {
            auto message = fmt::format("GD Macros {} is available. Install it through the Geode launcher.",
                release.version.toVString());
            createQuickPopup("GD Macros Update", std::move(message), "Later", "Open Release",
                [tag = release.version.toVString()](auto*, bool open) {
                    if (open) web::openLinkInBrowser(fmt::format("{}/tag/{}", update::releases, tag));
                }, true, true);
            return;
        }
#endif
        auto message = fmt::format("GD Macros {} is available. Install it now?", release.version.toVString());
        createQuickPopup("GD Macros Update", std::move(message), "Later", "Install",
            [this, release = std::move(release)](auto*, bool install) {
                if (install) download(release);
            }, true, true);
    }

    void download(Release release) {
        auto url = fmt::format("{}/download/{}/{}", update::releases,
            release.version.toVString(), packageAsset);
        m_download.spawn("Download GD Macros update",
            web::WebRequest().timeout(asp::Duration::fromSecs(45)).get(url),
            [this, release = std::move(release)](web::WebResponse response) {
                auto installed = Mod::get()->getPackagePath();
                auto mods = dirs::getModsDir();
                fs::path lockDirectory;
#ifdef GEODE_IS_ANDROID
                lockDirectory = fs::path(dirs::getGeodeInternalDir().native());
#endif
                auto success = response.ok() && update::verifyPackage(response.data(), release.size, release.sha256) &&
                    update::installPackage(fs::path(mods.native()), fs::path(installed.native()), response.data(),
                        validateArchive, &release, lockDirectory);
                m_result = success ? InstallResult::Installed : InstallResult::Failed;
            });
    }

    bool m_checked = false;
    InstallResult m_result = InstallResult::None;
    std::optional<Release> m_release;
    async::TaskHolder<web::WebResponse> m_request;
    async::TaskHolder<web::WebResponse> m_download;
};
} // namespace

void checkForUpdate(MenuLayer* menu) {
    static Updater updater;
    updater.open(menu);
}
} // namespace gdmacros
