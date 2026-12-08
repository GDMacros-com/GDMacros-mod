#include "Catalog.hpp"
#include "RecorderFilters.hpp"
#include "ReplayFiles.hpp"
#include "Updater.hpp"
#include "Upload.hpp"

#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/ScrollLayer.hpp>
#include <Geode/ui/Scrollbar.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/utils/general.hpp>
#include <Geode/utils/web.hpp>
#include <algorithm>
#include <array>
#include <cctype>

using namespace geode::prelude;

namespace {
using gdmacros::Catalog;
using gdmacros::Level;
using gdmacros::Recording;

constexpr auto buttonId = "gdmacros.public/open";
constexpr auto adminId = "gdmacros.admin/open";
constexpr auto globeId = "dankmeme.globed2/main-menu-button";
using gdmacros::recorderFilters;
constexpr float listInset = 21.f;
constexpr float listBottom = 29.f;
constexpr float listTop = 88.f;
constexpr float rowHeight = 36.f;
constexpr size_t maxReplayBytes = 32 * 1024 * 1024;
constexpr ccColor3B white{255, 255, 255};
constexpr ccColor3B cream{255, 224, 172};
constexpr ccColor4B rowLight{171, 106, 65, 255};
constexpr ccColor4B rowDark{143, 81, 49, 255};

struct SelectedRecording {
    Level const* level;
    Recording const* recording;
};

std::string lowercase(std::string value) {
    for (auto& ch : value) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return value;
}

Label* label(std::string value, CCPoint point, float maxWidth, float scale,
    ccColor3B color = white, float anchor = .5f, char const* font = "bigFont.fnt") {
    auto result = Label::create(std::move(value), font);
    result->setAnchorPoint({anchor, .5f});
    result->setPosition(point);
    result->setLimitLabelWidth(maxWidth, scale, .28f);
    result->setColor(color);
    return result;
}

CCMenuItemSpriteExtra* action(CCMenu* menu, CCNode* appearance, CCPoint point, Function<void()> callback) {
    auto item = CCMenuItemExt::createSpriteExtra(appearance,
        [trigger = std::move(callback)](auto*) mutable { trigger(); });
    item->setPosition(point);
    menu->addChild(item);
    return item;
}

CCMenuItemSpriteExtra* gameButton(CCMenu* menu, char const* title, CCPoint point, float width,
    Function<void()> callback, char const* texture = "GJ_button_01.png") {
    auto sprite = ButtonSprite::create(title, static_cast<int>(width), true, "bigFont.fnt", texture, 21.f, .50f);
    auto size = sprite->getContentSize();
    auto scale = std::min({1.f, width / size.width, 18.f / size.height});
    auto appearance = CCNode::create();
    appearance->setContentSize(size * scale);
    sprite->setScale(scale);
    sprite->setPosition(appearance->getContentSize() / 2.f);
    appearance->addChild(sprite);
    return action(menu, appearance, point, std::move(callback));
}

CCMenuItemSpriteExtra* backButton(CCMenu* menu, CCPoint point, Function<void()> callback) {
    auto sprite = CCSprite::createWithSpriteFrameName("GJ_arrow_02_001.png");
    sprite->setScale(.7f);
    return action(menu, sprite, point, std::move(callback));
}

std::string replayResponseError(web::WebResponse const& response) {
    if (response.code() != 200 || response.data().empty() || response.data().size() > maxReplayBytes) {
        return "Couldn't download this replay.";
    }
    auto contentType = response.header("Content-Type");
    if (contentType && lowercase(std::string(contentType->data(), contentType->size())).starts_with("text/html")) {
        return "This host returned a download page.";
    }
    auto const& bytes = response.data();
    auto count = std::min<std::size_t>(bytes.size(), 128);
    auto prefix = lowercase(std::string(reinterpret_cast<char const*>(bytes.data()), count));
    auto first = prefix.find_first_not_of(" \r\n\t");
    auto body = first == std::string::npos ? std::string_view{} : std::string_view(prefix).substr(first);
    if (body.starts_with("<!doctype html") || body.starts_with("<html") || body.starts_with("<?xml")) {
        return "The link opened a page instead of a replay file.";
    }
    return {};
}

class Browser : public Popup {
public:
    static Browser* open(PauseLayer* pause = nullptr) {
        auto browser = new Browser();
        if (!browser->setup(pause)) {
            delete browser;
            return nullptr;
        }
        browser->autorelease();
        browser->show();
        return browser;
    }

    void onClose(CCObject* sender) override {
        m_download.cancel();
        Popup::onClose(sender);
    }

private:
    bool setup(PauseLayer* pause) {
        auto size = CCDirector::sharedDirector()->getWinSize();
        if (!Popup::init(std::min(400.f, size.width - 36.f), std::min(266.f, size.height - 34.f),
            "GJ_square01.png")) {
            return false;
        }
        setTitle("GD Macros", "goldFont.fnt", .82f, 15.f);
        m_closeBtn->setScale(.62f);
        m_closeBtn->setLayoutOptions(nullptr);
        m_closeBtn->setPosition({m_size.width - 17.f, m_size.height - 17.f});
        if (pause) {
            m_pause = WeakRef<PauseLayer>(pause);
            auto play = PlayLayer::get();
            auto level = play ? play->m_level : nullptr;
            if (level) {
                m_levelId = static_cast<int>(level->m_levelID);
                m_levelName = level->m_levelName;
                m_uploadLevel = gdmacros::currentUploadLevel(level);
            }
        }
        m_levelOnly = pause != nullptr;
        auto& catalog = Catalog::get();
        catalog.refreshIfNeeded();

        auto w = m_size.width;
        auto h = m_size.height;
        m_controls = CCMenu::create();
        m_controls->setID("catalog-controls"_spr);
        m_controls->setPosition({0, 0});
        m_mainLayer->addChild(m_controls, 2);

        m_back = backButton(m_controls, {23.f, h - 17.f}, [this] {
            m_levelOnly = false;
            m_filter = 0;
            updateView();
        });

        m_search = TextInput::create(CCSize{w - 44.f, 24.f}, "Search macros", "bigFont.fnt");
        m_search->setID("catalog-search"_spr);
        m_search->setPosition({w / 2, h - 44.f});
        m_search->setMaxCharCount(80);
        m_search->setCallback([this](std::string const& value) {
            m_query = lowercase(value);
            auto first = m_query.find_first_not_of(" \t");
            m_query = first == std::string::npos ? std::string{} :
                m_query.substr(first, m_query.find_last_not_of(" \t") - first + 1);
            drawRows();
        });
        m_mainLayer->addChild(m_search, 2);
        m_subtitle = label("", {w / 2, h - 44.f}, w - 42.f, .72f, white, .5f, "goldFont.fnt");
        m_mainLayer->addChild(m_subtitle);

        auto viewport = CCSize{w - 2.f * listInset - 9.f, h - listTop - listBottom};
        m_list = ScrollLayer::create(viewport);
        m_list->setID("macro-list"_spr);
        m_list->setPosition({listInset + viewport.width / 2.f, listBottom + viewport.height / 2.f});
        m_list->setStealingTouches(true);
        m_mainLayer->addChild(m_list, 1);

        m_scrollbar = Scrollbar::create(m_list, Scrollbar::Style::GDScrollbar);
        m_scrollbar->setID("catalog-scrollbar"_spr);
        m_scrollbar->setPosition({w - listInset - 3.f, listBottom + viewport.height / 2.f});
        m_mainLayer->addChild(m_scrollbar, 2);

        gameButton(m_controls, "Upload", {w - 43.f, 16.f}, 65.f, [this] {
            gdmacros::showUpload(m_levelOnly ? m_uploadLevel : gdmacros::UploadLevel{});
        })->setID("upload-replay"_spr);
        m_account = label("", {42.f, h - 17.f}, w / 2.f - 100.f, .61f, cream, 0.f, "chatFont.fnt");
        m_mainLayer->addChild(m_account);
        updateAccountLabel();
        m_footer = label("", {w / 2 - 20.f, 16.f}, w - 146.f, .48f, cream);
        m_mainLayer->addChild(m_footer);

        updateView();
        m_seenRevision = catalog.revision();
        schedule(schedule_selector(Browser::checkCatalog), .25f);
        return true;
    }

    void updateView() {
        m_back->setVisible(m_levelOnly);
        m_search->setVisible(!m_levelOnly);
        m_subtitle->setVisible(m_levelOnly);
        m_subtitle->setString((m_levelName.empty() ? std::string("Current level") : m_levelName).c_str());

        if (m_filters) m_filters->removeFromParent();
        m_filters = CCMenu::create();
        m_filters->setID("recorder-filters"_spr);
        m_filters->setPosition({0, 0});
        m_mainLayer->addChild(m_filters, 2);
        constexpr float inset = 21.f;
        auto step = (m_size.width - 2.f * inset) / static_cast<float>(recorderFilters.size());
        for (size_t i = 0; i < recorderFilters.size(); ++i) {
            gameButton(m_filters, recorderFilters[i], {inset + step * (static_cast<float>(i) + .5f), m_size.height - 71.f},
                step - 8.f, [weak = WeakRef<Browser>(this), i] {
                    queueInMainThread([weak, i] {
                        auto browser = weak.lock();
                        if (!browser || !browser->getParent()) return;
                        browser->m_filter = i;
                        browser->updateView();
                    });
                }, i == m_filter ? "GJ_button_01.png" : "GJ_button_05.png")
                ->setID(fmt::format("{}-{}", "recorder-filter"_spr, i));
        }
        drawRows();
    }

    void updateAccountLabel() {
        auto const& name = gdmacros::uploadUsername();
        if (m_accountName == name) return;
        m_accountName = name;
        auto text = name.empty() ? std::string{} : "Logged in as " + name;
        m_account->setString(text.c_str());
        m_account->setLimitLabelWidth(m_size.width / 2.f - 100.f, .61f, .22f);
    }

    void checkCatalog(float) {
        updateAccountLabel();
        auto revision = Catalog::get().revision();
        if (m_seenRevision == revision) return;
        m_seenRevision = revision;
        drawRows(true);
    }

    void drawRows(bool keepOffset = false) {
        auto offset = keepOffset ? m_list->getScrollFromTop() : 0.f;
        auto viewport = m_list->getContentSize();
        auto content = m_list->m_contentLayer;
        content->removeAllChildren();

        auto& catalog = Catalog::get();
        std::vector<SelectedRecording> matches;
        bool hasLevelRecordings = false;
        for (auto const& level : catalog.levels()) {
            if (m_levelOnly && (!m_levelId || level.gameId() != m_levelId)) continue;
            auto levelMatches = m_query.empty() || lowercase(
                level.name + " " + level.creator + " " + level.id).find(m_query) != std::string::npos;
            for (auto const& recording : level.recordings) {
                if (!gdmacros::showRecorder(recording.recorder)) continue;
                hasLevelRecordings = true;
                if (m_filter && recording.recorder != recorderFilters[m_filter]) continue;
                if (!m_levelOnly && !levelMatches &&
                    lowercase(recording.author + " " + recording.recorder).find(m_query) == std::string::npos) {
                    continue;
                }
                matches.push_back({&level, &recording});
            }
        }

        auto totalHeight = std::max(viewport.height, static_cast<float>(matches.size()) * rowHeight);
        content->setContentSize({viewport.width, totalHeight});
        auto scrollable = totalHeight > viewport.height;
        m_scrollbar->setVisible(scrollable);
        m_list->enableScrollWheel(scrollable);
        m_footer->setString(matches.empty() ? "" :
            fmt::format("{} {}", matches.size(), matches.size() == 1 ? "recording" : "recordings").c_str());
        if (matches.empty()) {
            auto message = "No matching recordings.";
            if (m_levelOnly && !m_levelId) message = "No macros for this level.";
            else if (!catalog.hasSnapshot()) {
                message = catalog.refreshing() ? "Loading macros..." : "Could not load the catalog.";
            } else if (m_levelOnly && !hasLevelRecordings) message = "No macros for this level.";
            content->addChild(label(message, {viewport.width / 2.f, viewport.height / 2.f},
                viewport.width - 16.f, .57f, cream));
        }

        for (size_t index = 0; index < matches.size(); ++index) {
            auto bottom = totalHeight - rowHeight * static_cast<float>(index + 1);
            drawRow(*matches[index].level, *matches[index].recording, viewport.width, bottom, index);
        }
        m_list->scrollToFromTop(offset);
    }

    void drawRow(Level const& level, Recording const& recording, float width, float bottom, size_t index) {
        constexpr float downloadWidth = 66.f;
        constexpr float viewWidth = 42.f;
        auto downloadX = width - 8.f - downloadWidth / 2.f;
        auto viewX = downloadX - downloadWidth / 2.f - 8.f - viewWidth / 2.f;
        auto textWidth = (m_levelOnly ? downloadX - downloadWidth / 2.f : viewX - viewWidth / 2.f) - 18.f;
        auto row = CCLayerColor::create(index % 2 == 0 ? rowLight : rowDark, width, rowHeight - 1.f);
        row->setID(fmt::format("{}-{}", "macro-row"_spr, index));
        row->setAnchorPoint({0, 0});
        row->setPosition({0, bottom});
        m_list->m_contentLayer->addChild(row);
        auto const& title = m_levelOnly ? recording.recorder : level.name;
        auto detail = fmt::format("{}  -  {} FPS", m_levelOnly ? recording.author : recording.recorder,
            recording.fps);
        if (!m_levelOnly && !recording.author.empty()) detail += "  -  " + recording.author;
        row->addChild(label(title, {10.f, rowHeight * .71f}, textWidth, .54f, white, 0.f));
        row->addChild(label(std::move(detail), {10.f, rowHeight * .28f}, textWidth, .55f,
            cream, 0.f, "chatFont.fnt"));

        auto menu = CCMenu::create();
        menu->setID("replay-actions"_spr);
        menu->setPosition({0, 0});
        row->addChild(menu, 1);
        if (!m_levelOnly && level.gameId() > 0) {
            gameButton(menu, "View", {viewX, rowHeight / 2.f}, viewWidth,
                [this, id = level.gameId(), name = level.name] { openLevel(id, name); }, "GJ_button_02.png")
                ->setID("view-level"_spr);
        }
        gameButton(menu, "Download", {downloadX, rowHeight / 2.f}, downloadWidth,
            [this, name = level.name, recording] { download(name, recording); })->setID("download-replay"_spr);
    }

    void openLevel(int id, std::string const& name) {
        if (auto pause = m_pause.lock()) {
            if (m_levelId == id) {
                onClose(nullptr);
                return;
            }
            createQuickPopup("Leave this level?", "Opening another level will end your run.", "Stay", "Leave",
                [weak = WeakRef<Browser>(this), id, name](auto*, bool confirmed) {
                    if (auto browser = weak.lock(); confirmed && browser) browser->navigate(id, name);
                });
        } else {
            navigate(id, name);
        }
    }

    void navigate(int id, std::string const& name) {
        auto level = GameLevelManager::sharedState()->getSavedLevel(id);
        if (!level) {
            level = GJGameLevel::create();
            if (!level) return;
            level->setLevelID(id);
            level->m_levelName = name;
            level->m_levelType = GJLevelType::SearchResult;
        }
        auto scene = LevelInfoLayer::scene(level, false);
        if (!scene) {
            FLAlertLayer::create("GD Macros", "Couldn't open this level.", "OK")->show();
            return;
        }

        auto pause = m_pause.lock();
        onClose(nullptr);
        if (pause) pause->onQuit(nullptr);
        CCDirector::sharedDirector()->replaceScene(scene);
    }

    void download(std::string const& name, Recording const& recording) {
        if (!gdmacros::isHttps(recording.url)) {
            FLAlertLayer::create("Download unavailable", "The replay link is invalid.", "OK")->show();
            return;
        }
        if (m_download.isPending()) return;
        auto target = gdmacros::recorderTarget(recording.recorder);
        if (!target) {
            FLAlertLayer::create("Recorder unavailable", target.unwrapErr(), "OK")->show();
            return;
        }
        auto destination = std::move(target).unwrap();
        auto existing = gdmacros::existingReplay(name, destination);
        if (!existing) {
            FLAlertLayer::create("Download unavailable", existing.unwrapErr(), "OK")->show();
            return;
        }
        if (existing.unwrap()) {
            auto path = std::move(*existing.unwrap());
            auto filename = gdmacros::displayPath(path.filename());
            createQuickPopup("Replay already exists", fmt::format("{} is already in your {} replays.",
                filename, recording.recorder), "Show existing", "Save copy",
                [weak = WeakRef<Browser>(this), path = std::move(path), name, recording,
                    destination = std::move(destination)](auto*, bool saveCopy) {
                    if (!saveCopy) {
                        showReplayLocation(path, true);
                    } else if (auto browser = weak.lock()) {
                        browser->startDownload(name, recording, destination, true);
                    }
                }, true, true);
            return;
        }
        startDownload(name, recording, std::move(destination), false);
    }

    void startDownload(std::string const& name, Recording const& recording, gdmacros::ReplayTarget target,
        bool numberedCopy) {
        if (m_download.isPending()) return;
        auto wait = createQuickPopup("Downloading", fmt::format("Downloading {} for {}...", name, recording.recorder), "Cancel", nullptr,
            [weak = WeakRef<Browser>(this)](auto*, bool) {
                if (auto browser = weak.lock()) browser->m_download.cancel();
            });
        m_download.spawn("Download replay", web::WebRequest().timeout(asp::Duration::fromSecs(60)).get(recording.url),
            [weak = WeakRef<Browser>(this), wait = WeakRef<FLAlertLayer>(wait), name,
                target = std::move(target), recorder = recording.recorder,
                url = recording.url, numberedCopy](web::WebResponse response) {
                auto browser = weak.lock();
                if (!browser) return;
                if (auto popup = wait.lock()) popup->removeFromParent();
                auto hostError = replayResponseError(response);
                if (!hostError.empty()) {
                    offerFileHost(std::move(hostError), url);
                    return;
                }
                auto saved = gdmacros::saveReplay(response.data(), name, target, numberedCopy);
                if (!saved) {
                    FLAlertLayer::create("Download failed", saved.unwrapErr(), "OK")->show();
                    return;
                }
                auto path = std::move(saved).unwrap();
                auto filename = gdmacros::displayPath(path.filename());
                createQuickPopup("Replay saved", fmt::format("{}\n\nSaved in {} replays.", filename, recorder),
                    "Done", "Open folder", [path = std::move(path)](auto*, bool open) {
                        if (open) showReplayLocation(path);
                    }, true, true);
            });
    }

    static void showReplayLocation(std::filesystem::path const& path, bool selectFile = false) {
        if (gdmacros::openReplayFolder(path, selectFile)) return;
        auto fullPath = gdmacros::displayPath(path);
        createQuickPopup("Replay location", fullPath, "Done", "Copy path",
            [fullPath](auto*, bool copy) {
                if (copy) clipboard::write(fullPath);
            });
    }

    static void offerFileHost(std::string message, std::string const& url) {
        createQuickPopup("Download replay", std::move(message), "Close", "Open file host",
            [url](auto*, bool open) { if (open) web::openLinkInBrowser(url); }, true, true);
    }

    WeakRef<PauseLayer> m_pause;
    int m_levelId = 0;
    bool m_levelOnly = false;
    size_t m_filter = 0;
    std::uint64_t m_seenRevision = 0;
    std::string m_levelName;
    gdmacros::UploadLevel m_uploadLevel;
    std::string m_query;
    TextInput* m_search = nullptr;
    Label* m_subtitle = nullptr;
    Label* m_footer = nullptr;
    Label* m_account = nullptr;
    std::string m_accountName;
    CCMenu* m_controls = nullptr;
    CCMenu* m_filters = nullptr;
    ScrollLayer* m_list = nullptr;
    Scrollbar* m_scrollbar = nullptr;
    CCMenuItemSpriteExtra* m_back = nullptr;
    async::TaskHolder<web::WebResponse> m_download;
};

CCMenuItemSpriteExtra* menuButton(Function<void()> open, float diameter = 28.f) {
    auto sprite = CCSprite::create("public-icon.png"_spr);
    if (!sprite) return nullptr;
    auto appearance = CCNode::create();
    appearance->setContentSize({diameter, diameter});
    sprite->setScale(diameter / sprite->getContentHeight());
    sprite->setPosition(appearance->getContentSize() / 2.f);
    appearance->addChild(sprite);
    auto button = CCMenuItemExt::createSpriteExtra(appearance,
        [open = std::move(open)](auto*) mutable { open(); });
    button->setID(buttonId);
    return button;
}

void attachFallback(CCNode* layer, CCMenuItemSpriteExtra* button, CCPoint position) {
    auto menu = CCMenu::create();
    menu->setPosition(position);
    menu->addChild(button);
    layer->addChild(menu, 10);
}

void addHomeButton(MenuLayer* layer) {
    if (layer->getChildByIDRecursive(buttonId)) return;
    auto row = layer->getChildByID("bottom-menu");
    auto settings = row ? row->getChildByID("settings-button") : nullptr;
    // The row applies its own scale after the button is inserted.
    auto referenceHeight = settings ? settings->getContentSize().height : 0.f;
    auto button = menuButton([] { Browser::open(); }, referenceHeight > 0.f ? referenceHeight : 40.f);
    if (!button) return;
    if (row) {
        auto globe = row->getChildByID(globeId);
        if (globe) row->insertAfter(button, globe);
        else row->addChild(button, 6);
        row->updateLayout();
        return;
    }
    auto size = CCDirector::sharedDirector()->getWinSize();
    attachFallback(layer, button, {size.width * .5f + 134.f, 30.f});
}

void addPauseButton(PauseLayer* layer) {
    if (layer->getChildByIDRecursive(buttonId)) return;
    auto button = menuButton([weak = WeakRef<PauseLayer>(layer)] {
        if (auto pause = weak.lock()) Browser::open(pause.data());
    });
    if (!button) return;
    auto admin = layer->getChildByIDRecursive(adminId);
    auto right = layer->getChildByIDRecursive("right-button-menu");
    if (right && right->getLayout()) {
        auto axis = typeinfo_cast<AxisLayout*>(right->getLayout());
        if (admin && admin->getParent() == right) {
            if (axis && axis->getAxisReverse()) right->insertAfter(button, admin);
            else right->insertBefore(button, admin);
        } else {
            right->addChild(button);
        }
        right->updateLayout();
        return;
    }
    auto size = CCDirector::sharedDirector()->getWinSize();
    CCPoint position{size.width - 36.f, size.height - 158.f};
    if (admin && admin->getParent()) {
        auto world = admin->getParent()->convertToWorldSpace(admin->getPosition());
        position = layer->convertToNodeSpace(world) - CCPoint{0.f, 32.f};
    }
    attachFallback(layer, button, position);
}
} // namespace

class $modify(PublicMenu, MenuLayer) {
    bool init() {
        if (!MenuLayer::init()) return false;
        queueInMainThread([weak = WeakRef<MenuLayer>(this)] {
            if (auto layer = weak.lock()) {
                addHomeButton(layer.data());
                gdmacros::checkForUpdate(layer.data());
            }
        });
        return true;
    }
};

class $modify(PublicPause, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        // Queue a second pass so co-installed mods can finish creating their buttons.
        queueInMainThread([weak = WeakRef<PauseLayer>(this)] {
            queueInMainThread([weak] {
                if (auto layer = weak.lock(); layer && layer->getParent()) addPauseButton(layer.data());
            });
        });
    }
};
