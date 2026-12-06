#include "Catalog.hpp"

#include <Geode/modify/MenuLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/utils/file.hpp>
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
constexpr std::array filters{"All", "Mega Hack", "Eclipse", "zBot", "Silicate"};
constexpr size_t rowsPerPage = 4;
constexpr size_t maxReplayBytes = 32 * 1024 * 1024;
constexpr ccColor3B white{240, 246, 255};
constexpr ccColor3B muted{166, 188, 219};
constexpr ccColor3B panelFill{24, 39, 62};
constexpr ccColor3B rowFill{32, 53, 82};
constexpr ccColor3B actionFill{47, 94, 153};

struct SelectedRecording {
    Level const* level;
    Recording const* recording;
};

std::string lowercase(std::string value) {
    for (auto& ch : value) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return value;
}

std::string safeStem(std::string_view value) {
    std::string result;
    for (unsigned char ch : value) {
        if (result.size() == 42) break;
        if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9')) {
            result += static_cast<char>(ch);
        } else if (!result.empty() && result.back() != '-') {
            result += '-';
        }
    }
    if (!result.empty() && result.back() == '-') result.pop_back();
    return result;
}

asp::fs::Path downloadFolder() {
    return Mod::get()->getSaveDir() / "downloads";
}

Label* label(std::string value, CCPoint point, float maxWidth, float scale,
    ccColor3B color = white, float anchor = .5f) {
    auto result = Label::create(std::move(value), "chatFont.fnt");
    result->setAnchorPoint({anchor, .5f});
    result->setPosition(point);
    result->setLimitLabelWidth(maxWidth, scale, .4f);
    result->setColor(color);
    return result;
}

NineSlice* surface(CCSize size, ccColor3B fill) {
    auto result = NineSlice::create("surface.png"_spr, {}, {5.f, 5.f, 5.f, 5.f});
    result->setContentSize(size);
    result->setColor(fill);
    return result;
}

CCMenuItemSpriteExtra* action(CCMenu* menu, CCNode* appearance, CCPoint point, Function<void()> callback) {
    auto item = CCMenuItemExt::createSpriteExtra(appearance,
        [trigger = std::move(callback)](auto*) mutable { trigger(); });
    item->setPosition(point);
    menu->addChild(item);
    return item;
}

CCMenuItemSpriteExtra* action(CCMenu* menu, std::string title, CCPoint point, float width,
    Function<void()> callback, bool primary = false) {
    auto background = surface({width, 18.f}, primary ? actionFill : panelFill);
    background->addChild(label(std::move(title), {width / 2, 9.f}, width - 8.f, .58f));
    return action(menu, background, point, std::move(callback));
}

Result<std::string> saveReplay(web::WebResponse const& response, std::string const& stem,
    std::string_view extension) {
    if (!response.ok() || response.data().empty() || response.data().size() > maxReplayBytes) {
        return Err("The file host did not return a usable replay.");
    }
    auto contentType = response.header("Content-Type");
    if (contentType && std::string_view(contentType->data(), contentType->size()).starts_with("text/html")) {
        return Err("This host returned a download page.");
    }
    auto const& bytes = response.data();
    auto count = std::min<std::size_t>(bytes.size(), 128);
    auto prefix = lowercase(std::string(reinterpret_cast<char const*>(bytes.data()), count));
    auto first = prefix.find_first_not_of(" \r\n\t");
    auto body = first == std::string::npos ? std::string_view{} : std::string_view(prefix).substr(first);
    if (body.starts_with("<!doctype html") || body.starts_with("<html") || body.starts_with("<?xml")) {
        return Err("This host returned a page instead of a replay.");
    }

    auto folder = downloadFolder();
    if (!file::createDirectoryAll(folder)) return Err("Could not create the downloads folder.");
    for (int copy = 1; copy <= 999; ++copy) {
        auto filename = copy == 1
            ? fmt::format("{}{}", stem, extension) : fmt::format("{}-{}{}", stem, copy, extension);
        auto path = folder / filename;
        if (path.exists()) continue;
        if (!file::writeBinarySafe(path, bytes)) return Err("Could not save the replay file.");
        return Ok(std::move(filename));
    }
    return Err("The downloads folder has too many copies of this replay.");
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
        if (!Popup::init(std::min(400.f, size.width - 22.f), std::min(278.f, size.height - 18.f),
            "GJ_square01.png")) {
            return false;
        }
        m_bgSprite->setColor({66, 94, 143});
        setTitle("GD Macros", "goldFont.fnt", .67f, 14.f);
        m_closeBtn->setPosition({m_size.width - 5.f, m_size.height - 5.f});
        if (pause) {
            m_pause = WeakRef<PauseLayer>(pause);
            auto play = PlayLayer::get();
            auto level = play ? play->m_level : nullptr;
            if (level) {
                m_levelId = static_cast<int>(level->m_levelID);
                m_levelName = level->m_levelName;
            }
        }
        m_levelOnly = pause != nullptr;
        auto& catalog = Catalog::get();
        catalog.refreshIfNeeded();

        auto w = m_size.width;
        auto h = m_size.height;
        m_controls = CCMenu::create();
        m_controls->setPosition({0, 0});
        m_mainLayer->addChild(m_controls, 2);

        m_back = action(m_controls, "Back", {38.f, h - 15.f}, 49.f, [this] {
            m_levelOnly = false;
            m_filter = 0;
            m_page = 0;
            updateView();
        });

        m_search = TextInput::create(w - 32.f, "Search levels, IDs or authors", "chatFont.fnt");
        m_search->setPosition({w / 2, h - 44.f});
        m_search->setMaxCharCount(80);
        m_search->setCallback([this](std::string const& value) {
            m_query = lowercase(value);
            auto first = m_query.find_first_not_of(" \t");
            m_query = first == std::string::npos ? std::string{} :
                m_query.substr(first, m_query.find_last_not_of(" \t") - first + 1);
            m_page = 0;
            drawRows();
        });
        m_mainLayer->addChild(m_search, 2);
        m_subtitle = label("", {w / 2, h - 44.f}, w - 42.f, .73f);
        m_mainLayer->addChild(m_subtitle);

        m_prev = action(m_controls, "<", {27.f, 16.f}, 27.f, [this] {
            if (m_page > 0) --m_page;
            drawRows();
        });
        m_next = action(m_controls, ">", {w - 27.f, 16.f}, 27.f, [this] {
            ++m_page;
            drawRows();
        });
        m_footer = label("", {w / 2, 16.f}, w - 99.f, .62f, muted);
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
        m_filters->setPosition({0, 0});
        m_mainLayer->addChild(m_filters, 2);
        auto step = (m_size.width - 32.f) / static_cast<float>(filters.size());
        for (size_t i = 0; i < filters.size(); ++i) {
            action(m_filters, filters[i], {16.f + step * (static_cast<float>(i) + .5f), m_size.height - 69.f},
                step - 4.f, [weak = WeakRef<Browser>(this), i] {
                    queueInMainThread([weak, i] {
                        auto browser = weak.lock();
                        if (!browser || !browser->getParent()) return;
                        browser->m_filter = i;
                        browser->m_page = 0;
                        browser->updateView();
                    });
                }, i == m_filter);
        }
        drawRows();
    }

    void checkCatalog(float) {
        auto revision = Catalog::get().revision();
        if (m_seenRevision == revision) return;
        m_seenRevision = revision;
        drawRows();
    }

    void drawRows() {
        if (m_rows) m_rows->removeFromParent();
        m_rows = CCMenu::create();
        m_rows->setPosition({0, 0});
        m_mainLayer->addChild(m_rows, 1);

        auto& catalog = Catalog::get();
        std::vector<SelectedRecording> matches;
        bool hasLevelRecordings = false;
        for (auto const& level : catalog.levels()) {
            if (m_levelOnly && (!m_levelId || level.gameId() != m_levelId)) continue;
            hasLevelRecordings = true;
            auto levelMatches = m_query.empty() || lowercase(
                level.name + " " + level.creator + " " + level.id).find(m_query) != std::string::npos;
            for (auto const& recording : level.recordings) {
                if (m_filter && recording.recorder != filters[m_filter]) continue;
                if (!m_levelOnly && !levelMatches &&
                    lowercase(recording.author + " " + recording.recorder).find(m_query) == std::string::npos) {
                    continue;
                }
                matches.push_back({&level, &recording});
            }
        }

        auto width = m_size.width;
        auto pages = std::max<size_t>(1, (matches.size() + rowsPerPage - 1) / rowsPerPage);
        m_page = std::min(m_page, pages - 1);
        m_prev->setVisible(m_page > 0);
        m_next->setVisible(m_page + 1 < pages);
        m_footer->setString(matches.empty() ? "" :
            fmt::format("{} / {}   |   {} {}", m_page + 1, pages, matches.size(),
                matches.size() == 1 ? "recording" : "recordings").c_str());
        if (matches.empty()) {
            auto message = "No matching recordings.";
            if (m_levelOnly && !m_levelId) message = "No macros for this level.";
            else if (!catalog.hasSnapshot()) {
                message = catalog.refreshing() ? "Loading macros..." : "Could not load the catalog.";
            } else if (m_levelOnly && !hasLevelRecordings) message = "No macros for this level.";
            m_rows->addChild(label(message, {width / 2, m_size.height / 2 - 22.f}, width - 36.f, .78f, muted));
            return;
        }

        auto start = m_page * rowsPerPage;
        auto end = std::min(start + rowsPerPage, matches.size());
        auto step = (m_size.height - 109.f) / static_cast<float>(rowsPerPage);
        for (auto index = start; index < end; ++index) {
            auto y = m_size.height - 84.f - step * (static_cast<float>(index - start) + .5f);
            drawRow(*matches[index].level, *matches[index].recording, y, step - 4.f);
        }
    }

    void drawRow(Level const& level, Recording const& recording, float y, float height) {
        auto w = m_size.width;
        auto row = surface({w - 32.f, height}, rowFill);
        row->setPosition({w / 2, y});
        m_rows->addChild(row);
        auto title = m_levelOnly ? recording.recorder : level.name;
        auto creator = !m_levelOnly && !level.creator.empty() ? "  |  " + level.creator : std::string{};
        row->addChild(label(title + creator, {9.f, height * .69f}, w - 185.f, .73f, white, 0.f));
        auto detail = fmt::format("{}  |  {} FPS  |  {}",
            m_levelOnly ? level.id : recording.recorder, recording.fps, recording.author);
        row->addChild(label(std::move(detail), {9.f, height * .29f}, w - 185.f, .53f, muted, 0.f));
        if (!m_levelOnly && level.gameId() > 0) {
            action(m_rows, "Level", {w - 112.f, y}, 42.f,
                [this, id = level.gameId(), name = level.name] { openLevel(id, name); });
        }
        action(m_rows, "Download", {w - 52.f, y}, 62.f,
            [this, id = level.id, name = level.name, recording] { download(id, name, recording); }, true);
    }

    void openLevel(int id, std::string const& name) {
        if (auto pause = m_pause.lock()) {
            if (m_levelId == id) {
                onClose(nullptr);
                return;
            }
            createQuickPopup("Open another level?", "Your current run will end.", "Stay", "Open level",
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
            FLAlertLayer::create("GD Macros", "Geometry Dash could not open this level.", "OK")->show();
            return;
        }

        auto pause = m_pause.lock();
        onClose(nullptr);
        if (pause) pause->onQuit(nullptr);
        CCDirector::sharedDirector()->replaceScene(scene);
    }

    void download(std::string const& id, std::string const& name, Recording const& recording) {
        if (!gdmacros::isHttps(recording.url)) {
            FLAlertLayer::create("Download unavailable", "This recording has an invalid download link.", "OK")->show();
            return;
        }
        auto extension = gdmacros::replayExtension(recording.recorder);
        if (extension.empty()) {
            offerFileHost("This replay format needs to be downloaded from its file host.", recording.url);
            return;
        }
        auto stem = fmt::format("{}-{}-{}-{}", id, safeStem(name), safeStem(recording.recorder),
            safeStem(recording.author));

        if (m_download.isPending()) return;
        auto wait = createQuickPopup("Downloading replay", "Saving the original replay file.", "Cancel", nullptr,
            [weak = WeakRef<Browser>(this)](auto*, bool) {
                if (auto browser = weak.lock()) browser->m_download.cancel();
            });
        m_download.spawn("Download replay", web::WebRequest().timeout(asp::Duration::fromSecs(60)).get(recording.url),
            [weak = WeakRef<Browser>(this), wait = WeakRef<FLAlertLayer>(wait), stem = std::move(stem),
                extension, url = recording.url](web::WebResponse response) {
                auto browser = weak.lock();
                if (!browser) return;
                if (auto popup = wait.lock()) popup->removeFromParent();
                auto saved = saveReplay(response, stem, extension);
                if (!saved) {
                    offerFileHost(saved.unwrapErr(), url);
                    return;
                }
                createQuickPopup("Replay saved", fmt::format("{}\n\nSaved to your GD Macros downloads folder.", saved.unwrap()), "Done", "Open folder",
                    [](auto*, bool open) {
                        if (open && !file::openFolder(downloadFolder())) {
                            FLAlertLayer::create("GD Macros", "Could not open the downloads folder.", "OK")->show();
                        }
                    }, true, true);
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
    size_t m_page = 0;
    std::uint64_t m_seenRevision = 0;
    std::string m_levelName;
    std::string m_query;
    TextInput* m_search = nullptr;
    Label* m_subtitle = nullptr;
    Label* m_footer = nullptr;
    CCMenu* m_controls = nullptr;
    CCMenu* m_filters = nullptr;
    CCMenu* m_rows = nullptr;
    CCMenuItemSpriteExtra* m_back = nullptr;
    CCMenuItemSpriteExtra* m_prev = nullptr;
    CCMenuItemSpriteExtra* m_next = nullptr;
    async::TaskHolder<web::WebResponse> m_download;
};

CCMenuItemSpriteExtra* menuButton(Function<void()> open) {
    auto sprite = CCSprite::create("public-icon.png"_spr);
    if (!sprite) return nullptr;
    sprite->setScale(28.f / sprite->getContentWidth());
    auto button = CCMenuItemExt::createSpriteExtra(sprite,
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
    auto button = menuButton([] { Browser::open(); });
    if (!button) return;
    if (auto row = layer->getChildByID("bottom-menu")) {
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
            if (auto layer = weak.lock()) addHomeButton(layer.data());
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
