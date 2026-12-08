#include "Upload.hpp"
#include "UploadCredential.hpp"
#include "RecorderFilters.hpp"
#include "ReplayFiles.hpp"
#include "UpdateCore.hpp"

#include <Geode/ui/Popup.hpp>
#include <Geode/ui/ScrollLayer.hpp>
#include <Geode/ui/Scrollbar.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/utils/base64.hpp>
#include <Geode/utils/general.hpp>
#include <Geode/utils/web.hpp>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <fstream>
#include <random>

using namespace geode::prelude;
namespace fs = std::filesystem;

namespace gdmacros {
namespace {
constexpr auto website = "https://www.gdmacros.com";
constexpr auto maxFileBytes = 2 * 1024 * 1024;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

struct UploadSession {
    std::string verifier;
    std::string code;
    std::string connection;
    std::string username;
    Clock::time_point renewAt;
};

UploadSession uploadSession;
bool loadedSession = false;

bool connectionToken(std::string_view value) {
    return value.size() >= 40 && value.size() <= 6000 &&
        value.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_") == std::string_view::npos;
}

void loadSession() {
    if (loadedSession) return;
    loadedSession = true;
    auto saved = matjson::parse(loadUploadCredential());
    if (!saved) return;
    auto const& value = saved.unwrap();
    auto connection = value["connection"].asString().unwrapOr("");
    auto verifier = value["verifier"].asString().unwrapOr("");
    auto username = value["username"].asString().unwrapOr("");
    if (connectionToken(connection) && verifier.size() == 64 &&
        verifier.find_first_not_of("0123456789abcdef") == std::string::npos && !username.empty()) {
        uploadSession = {std::move(verifier), {}, std::move(connection), std::move(username), {}};
    }
}

bool saveSession() {
    if (uploadSession.connection.empty()) return saveUploadCredential("");
    auto data = matjson::Value::object();
    data["verifier"] = uploadSession.verifier;
    data["connection"] = uploadSession.connection;
    data["username"] = uploadSession.username;
    return saveUploadCredential(data.dump());
}

bool applySession(matjson::Value const& data, std::string const& verifier) {
    auto code = data["code"].asString().unwrapOr("");
    auto connection = data["connection"].asString().unwrapOr("");
    auto username = data["username"].asString().unwrapOr("");
    auto seconds = data["seconds"].asInt().unwrapOr(0);
    if (!connectionToken(code) || !connectionToken(connection) || username.empty() || username.size() > 64 ||
        seconds < 1 || seconds > 1800) return false;
    uploadSession = {verifier, std::move(code), std::move(connection), std::move(username),
        Clock::now() + std::chrono::seconds(std::max<decltype(seconds)>(1, seconds - 30))};
    return true;
}

Label* addLabel(CCNode* parent, std::string text, CCPoint point, float width, float scale = .65f,
    float anchor = 0.f, char const* font = "chatFont.fnt") {
    auto label = Label::create(text, font);
    label->setAnchorPoint({anchor, .5f});
    label->setPosition(point);
    label->setColor({255, 231, 189});
    label->setLimitLabelWidth(width, scale, .1f);
    parent->addChild(label);
    return label;
}

CCMenuItemSpriteExtra* addButton(CCMenu* menu, char const* title, CCPoint point, float width,
    Function<void()> callback, bool green = false) {
    auto sprite = ButtonSprite::create(title, static_cast<int>(width), true,
        "bigFont.fnt", green ? "GJ_button_01.png" : "GJ_button_02.png", 22.f, .55f);
    sprite->setScale(std::min(1.f, width / sprite->getContentSize().width));
    auto item = CCMenuItemExt::createSpriteExtra(sprite,
        [trigger = std::move(callback)](auto*) mutable { trigger(); });
    item->setPosition(point);
    menu->addChild(item);
    return item;
}

void message(char const* title, std::string const& text) {
    FLAlertLayer::create(title, text, "OK")->show();
}

class Picker : public Popup {
public:
    static void open(std::string title, std::vector<std::string> labels, Function<void(size_t)> choose,
        size_t firstInteractive = 0) {
        auto result = new Picker();
        if (!result->setup(std::move(title), labels, std::move(choose), firstInteractive)) {
            delete result;
            return;
        }
        result->autorelease();
        result->show();
    }

private:
    bool setup(std::string title, std::vector<std::string> const& labels, Function<void(size_t)> choose,
        size_t firstInteractive) {
        auto screen = CCDirector::sharedDirector()->getWinSize();
        constexpr float row = 28.f;
        auto w = std::min(350.f, screen.width - 44.f);
        auto h = std::min({screen.height - 44.f, 230.f, 44.f + row * static_cast<float>(labels.size())});
        if (!Popup::init(w, h, "GJ_square01.png")) return false;
        setTitle(title, "goldFont.fnt", .75f);
        m_choose = std::move(choose);

        auto viewport = CCSize{w - 49.f, h - 44.f};
        auto list = ScrollLayer::create(viewport);
        list->setPosition({w / 2.f - 4.f, 12.f + viewport.height / 2.f});
        list->setStealingTouches(true);
        m_mainLayer->addChild(list);
        auto total = row * static_cast<float>(labels.size());
        list->m_contentLayer->setContentSize({viewport.width, total});

        for (size_t i = 0; i < labels.size(); ++i) {
            auto cell = CCNode::create();
            cell->setContentSize({viewport.width, row});
            cell->setPosition({0, total - row * static_cast<float>(i + 1)});
            list->m_contentLayer->addChild(cell);
            auto background = CCLayerColor::create({174, 108, 65, 255}, viewport.width, row - 2.f);
            background->ignoreAnchorPointForPosition(false);
            background->setAnchorPoint({.5f, .5f});
            addLabel(background, labels[i], {9.f, (row - 2.f) / 2.f}, viewport.width - 18.f,
                .77f, 0.f, "chatFont.fnt");
            if (i < firstInteractive) {
                background->setPosition({viewport.width / 2.f, row / 2.f});
                cell->addChild(background);
                continue;
            }

            auto menu = CCMenu::create();
            menu->setPosition({0, 0});
            cell->addChild(menu);
            auto item = CCMenuItemExt::createSpriteExtra(background, [this, i](auto*) {
                auto choose = std::move(m_choose);
                onClose(nullptr);
                choose(i);
            });
            item->setPosition({viewport.width / 2.f, row / 2.f});
            menu->addChild(item);
        }
        list->scrollToTop();
        if (total > viewport.height) {
            auto bar = Scrollbar::create(list, Scrollbar::Style::GDScrollbar);
            bar->setPosition({w - 16.f, 12.f + viewport.height / 2.f});
            m_mainLayer->addChild(bar, 1);
        }
        return true;
    }

    Function<void(size_t)> m_choose;
};

std::string newVerifier() {
    constexpr std::string_view hex = "0123456789abcdef";
    std::random_device random;
    std::string verifier;
    verifier.reserve(64);
    for (int i = 0; i < 32; ++i) {
        auto byte = static_cast<unsigned char>(random());
        verifier += hex[byte >> 4];
        verifier += hex[byte & 15];
    }
    return verifier;
}

std::string responseError(web::WebResponse const& response, std::string fallback) {
    auto json = response.json();
    if (!json) return fallback;
    auto const& body = json.unwrap();
    for (auto key : {"levelId", "file", "fps", "macroAuthor", "recorder"}) {
        auto field = body["fields"][key].asString().unwrapOr("");
        if (!field.empty()) return field;
    }
    return body["error"].asString().unwrapOr(std::move(fallback));
}

class UploadPopup : public Popup {
public:
    static void open(UploadLevel level) {
        auto result = new UploadPopup();
        if (!result->setup(std::move(level))) {
            delete result;
            return;
        }
        result->autorelease();
        result->show();
    }

    void onClose(CCObject* sender) override {
        if (m_sending) return;
        m_task.cancel();
        m_approvalTask.cancel();
        Popup::onClose(sender);
    }

private:
    bool setup(UploadLevel level) {
        auto screen = CCDirector::sharedDirector()->getWinSize();
        auto w = std::min(368.f, screen.width - 36.f);
        auto h = std::min(260.f, screen.height - 34.f);
        if (!Popup::init(w, h, "GJ_square01.png")) return false;
        loadSession();
        setTitle("Upload Replay", "goldFont.fnt", .72f, 16.f);
        auto menu = CCMenu::create();
        menu->setPosition({0, 0});
        m_mainLayer->addChild(menu, 2);

        m_account = addLabel(m_mainLayer, "", {20.f, h - 24.f}, w / 2.f - 102.f, .61f);
        addButton(menu, "My Submissions", {w - 63.f, h - 22.f}, 93.f, [this] { withSession(Intent::History); });
        auto y = [h](float row) { return h - 45.f - row * (h - 88.f) / 7.f; };
        addLabel(m_mainLayer, "Level ID", {18.f, y(0)}, 66.f);
        m_id = input({(w - 22.f) / 2.f, y(0)}, w - 166.f, "Level ID", 12);
        m_id->setFilter("0123456789");
        m_id->setNumericMode(true);
        m_id->setString(level.id);
        m_id->setCallback([this](std::string const&) {
            if (!m_sending) refreshLevel();
        });
        addButton(menu, "Find", {w - 47.f, y(0)}, 57.f, [this] { lookup(); });

        m_current = std::move(level);
        m_level = addLabel(m_mainLayer, "", {18.f, y(1)}, w - 128.f, .8f);
        m_description = addButton(menu, "Description", {w - 63.f, y(1)}, 92.f, [this] {
            auto const& text = m_current.description;
            message("Level description", text.empty() ? "This level has no description." : text);
        });
        refreshLevel();

        addLabel(m_mainLayer, "Recorder", {18.f, y(2)}, 68.f);
        m_recorderLabel = addLabel(m_mainLayer, "", {90.f, y(2)}, w - 184.f);
        addButton(menu, "Choose", {w - 53.f, y(2)}, 68.f, [this] { chooseRecorder(); });

        addLabel(m_mainLayer, "Replay", {18.f, y(3)}, 68.f);
        m_replayLabel = addLabel(m_mainLayer, "", {90.f, y(3)}, w - 184.f);
        addButton(menu, "Choose", {w - 53.f, y(3)}, 68.f, [this] { chooseReplay(); });

        addLabel(m_mainLayer, "Credit", {18.f, y(4)}, 68.f);
        m_credit = input({(w + 65.f) / 2.f, y(4)}, w - 113.f, "Replay author's name", 50);
        auto account = GJAccountManager::sharedState();
        auto name = account ? account->m_username : std::string{};
        m_credit->setString(name.empty() ? GameManager::get()->m_playerName : name);

        addLabel(m_mainLayer, "FPS", {18.f, y(5)}, 68.f);
        m_fps = input({135.f, y(5)}, 90.f, "Auto", 12);
        m_fps->setFilter("0123456789.");
        addLabel(m_mainLayer, "Enter FPS if the replay omits it.", {185.f, y(5)}, w - 205.f, .56f);

        m_status = addLabel(m_mainLayer, "", {w / 2.f, y(6)}, w - 35.f, .64f, .5f);
        status("Uploads are sent to the review queue.");
        addButton(menu, "Submit", {w / 2.f, 24.f}, 96.f, [this] { submit(); }, true);
        m_openApproval = addButton(menu, "Open browser", {w - 62.f, 24.f}, 92.f, [this] { openApproval(); });
        m_openApproval->setVisible(false);
        m_signOut = addButton(menu, "Sign out", {50.f, 24.f}, 64.f, [this] { signOut(); });
        updateAccountLabel();
        return true;
    }

    TextInput* input(CCPoint point, float width, char const* placeholder, size_t limit) {
        auto field = TextInput::create(CCSize{width, 21.f}, placeholder, "chatFont.fnt");
        field->setPosition(point);
        field->setMaxCharCount(limit);
        m_mainLayer->addChild(field, 1);
        return field;
    }

    void status(std::string const& text) {
        m_status->setString(text.c_str());
        m_status->setLimitLabelWidth(m_size.width - 35.f, .64f, .1f);
    }

    void refreshLevel() {
        auto matched = !m_current.id.empty() && m_current.id == m_id->getString();
        auto text = matched ? m_current.name +
            (m_current.creator.empty() ? "" : " by " + m_current.creator) : "Enter a level ID and tap Find.";
        m_level->setString(text.c_str());
        m_level->setLimitLabelWidth(m_size.width - 128.f, .8f, .1f);
        m_description->setVisible(matched);
    }

    void lookup() {
        if (m_sending || connecting() || m_task.isPending()) return;
        auto id = m_id->getString();
        if (id.empty() || id.front() == '0' || id.find_first_not_of("0123456789") != std::string::npos) {
            return status("Enter a valid online level ID.");
        }
        if (id == m_current.id) return;
        status("Finding level...");
        m_task.spawn("Find level", web::WebRequest().followRedirects(false).timeout(asp::Duration::fromSecs(20))
            .get(fmt::format("{}/api/public-mod/level?id={}", website, id)),
            [weak = WeakRef<UploadPopup>(this), id](web::WebResponse response) {
                auto self = weak.lock();
                if (!self || self->m_id->getString() != id) {
                    if (self) self->status("Tap Find to check the edited level ID.");
                    return;
                }
                auto json = response.json();
                if (response.code() != 200 || !json) {
                    return self->status(responseError(response, "Could not load the level. Try again."));
                }
                auto const& body = json.unwrap();
                auto name = body["name"].asString().unwrapOr("");
                if (body["id"].asString().unwrapOr("") != id || name.empty()) {
                    return self->status("Could not verify the level details.");
                }
                self->m_current = {id, std::move(name), body["creator"].asString().unwrapOr(""),
                    body["description"].asString().unwrapOr("")};
                self->refreshLevel();
                self->status("Level found.");
            });
    }

    void chooseRecorder() {
        if (m_sending || connecting()) return;
        std::vector<std::string> choices(recorderFilters.begin() + 1, recorderFilters.end());
        Picker::open("Choose Recorder", std::move(choices), [weak = WeakRef<UploadPopup>(this)](size_t i) {
            auto self = weak.lock();
            if (!self || self->m_recorder == recorderFilters[i + 1]) return;
            self->m_recorder = recorderFilters[i + 1];
            self->m_replay.clear();
            self->m_recorderLabel->setString(self->m_recorder.c_str());
            self->m_replayLabel->setString("");
            self->m_fps->setString("");
        });
    }

    void chooseReplay() {
        if (m_sending || connecting()) return;
        if (m_recorder.empty()) return status("Choose the replay recorder first.");
        auto target = recorderTarget(m_recorder);
        if (!target) return status(fmt::format("Could not locate {} replays. Check the recorder is installed.", m_recorder));
        auto const& folder = target.unwrap().folder;
        auto expectedExtension = lowercase(displayPath(fs::path(target.unwrap().extension)));
        std::error_code error;
        std::vector<std::pair<fs::file_time_type, fs::path>> replays;
        for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
            std::error_code fileError;
            if (!fs::is_regular_file(it->symlink_status(fileError)) ||
                lowercase(displayPath(it->path().extension())) != expectedExtension) continue;
            auto size = it->file_size(fileError);
            if (fileError || size == 0 || size > maxFileBytes) continue;
            replays.emplace_back(it->last_write_time(fileError), it->path());
        }
        if (error && error != std::errc::no_such_file_or_directory) return status("Could not read the replay folder.");
        if (replays.empty()) return status("No matching replays up to 2 MB in this recorder's folder.");
        std::sort(replays.begin(), replays.end(), std::greater<>{});
        std::vector<std::string> filenames;
        filenames.reserve(replays.size());
        for (auto const& entry : replays) filenames.push_back(displayPath(entry.second.filename()));
        Picker::open("Choose Replay", std::move(filenames), [weak = WeakRef<UploadPopup>(this),
            replays = std::move(replays)](size_t i) {
            if (auto self = weak.lock()) {
                self->m_replay = replays[i].second;
                self->m_replayLabel->setString(displayPath(self->m_replay.filename()).c_str());
                self->m_replayLabel->setLimitLabelWidth(self->m_size.width - 184.f, .65f, .1f);
                self->m_fps->setString("");
                self->status("Replay selected.");
            }
        });
    }

    static std::string lowercase(std::string text) {
        for (auto& ch : text) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        return text;
    }

    enum class Intent { Submit, History };

    void updateAccountLabel() {
        auto label = uploadSession.username.empty() ? std::string("Signed out") :
            "Logged in as " + uploadSession.username;
        m_account->setString(label.c_str());
        m_account->setLimitLabelWidth(m_size.width / 2.f - 102.f, .61f, .22f);
        m_signOut->setVisible(!uploadSession.connection.empty());
    }

    bool connecting() const {
        return !m_verifier.empty();
    }

    void setInputsEnabled(bool enabled) {
        m_id->setEnabled(enabled);
        m_credit->setEnabled(enabled);
        m_fps->setEnabled(enabled);
    }

    void openApproval() {
        if (m_ticket.empty()) return;
        web::openLinkInBrowser(fmt::format("{}/submit/mod-connect?ticket={}", website, m_ticket));
    }

    void clearConnection() {
        unschedule(schedule_selector(UploadPopup::checkConnection));
        m_verifier.clear();
        m_ticket.clear();
        m_openApproval->setVisible(false);
        setInputsEnabled(true);
    }

    void connect() {
        try {
            m_verifier = newVerifier();
        } catch (std::exception const&) {
            return status("Could not start account connection.");
        }
        auto challenge = update::sha256Hex(m_verifier);
        if (challenge.empty()) {
            clearConnection();
            return status("Could not start account connection.");
        }
        auto payload = matjson::Value::object();
        payload["challenge"] = challenge;
        payload["remember"] = true;
        setInputsEnabled(false);
        status("Opening GD Macros sign-in...");
        m_approvalTask.spawn("Start account connection", web::WebRequest()
            .followRedirects(false).timeout(asp::Duration::fromSecs(15)).bodyJSON(payload)
            .post(fmt::format("{}/api/public-mod/connect", website)),
            [weak = WeakRef<UploadPopup>(this), challenge](web::WebResponse response) {
                auto self = weak.lock();
                if (!self) return;
                auto data = response.json();
                auto ticket = data ? data.unwrap()["ticket"].asString().unwrapOr("") : "";
                auto seconds = data ? data.unwrap()["expiresIn"].asInt().unwrapOr(0) : 0;
                if (response.code() != 201 || !connectionToken(ticket) || seconds < 1 || seconds > 600) {
                    self->clearConnection();
                    return self->status(responseError(response, "Could not open sign-in. Tap Submit to retry."));
                }
                self->m_ticket = std::move(ticket);
                self->m_deadline = Clock::now() + std::chrono::seconds(seconds);
                self->m_lastCheck = Clock::now();
                self->m_nextCheck = self->m_lastCheck + 4s;
                self->m_interval = 4s;
                auto pair = challenge.substr(0, 6);
                for (auto& ch : pair) ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
                self->status(fmt::format("Approve in your browser, then return here. Pair {}", pair));
                self->m_openApproval->setVisible(true);
                self->schedule(schedule_selector(UploadPopup::checkConnection), 1.f);
                self->openApproval();
            });
    }

    void checkConnection(float) {
        if (m_ticket.empty() || m_approvalTask.isPending()) return;
        auto now = Clock::now();
        if (now >= m_deadline) {
            clearConnection();
            return status("Connection expired. Tap Submit to try again.");
        }
        if (now < m_nextCheck) return;
        m_lastCheck = now;
        m_interval = std::min(m_interval * 2, 30s);
        m_nextCheck = now + m_interval;

        auto payload = matjson::Value::object();
        payload["ticket"] = m_ticket;
        payload["verifier"] = m_verifier;
        m_approvalTask.spawn("Check account connection", web::WebRequest()
            .followRedirects(false).timeout(asp::Duration::fromSecs(10)).bodyJSON(payload)
            .post(fmt::format("{}/api/public-mod/connect", website)),
            [weak = WeakRef<UploadPopup>(this)](web::WebResponse response) {
                auto self = weak.lock();
                if (!self || !self->connecting()) return;
                if (response.code() == 202 || response.code() == 429 || response.code() == 503 || response.code() < 100) {
                    return;
                }

                auto data = response.json();
                if (response.code() != 200 || !data || !applySession(data.unwrap(), self->m_verifier)) {
                    self->clearConnection();
                    return self->status(responseError(response, "Could not connect. Tap Submit to retry."));
                }
                self->clearConnection();
                self->ready();
            });
    }

    void ready() {
        updateAccountLabel();
        if (!saveSession()) {
            message("Account storage", "GD Macros could not save this sign-in on your device.");
        }
        runIntent();
    }

    void runIntent() {
        if (m_intent == Intent::History) return showHistory();
        sendReplay();
    }

    void forgetSession() {
        uploadSession = {};
        saveSession();
        updateAccountLabel();
    }

    void withSession(Intent intent) {
        if (m_sending || m_task.isPending() || connecting() || m_approvalTask.isPending()) return;
        m_intent = intent;
        if (uploadSession.connection.empty()) return connect();
        if (!uploadSession.code.empty() && Clock::now() < uploadSession.renewAt) return runIntent();
        refreshSession(false);
    }

    void refreshSession(bool disconnect) {
        setSending(true);
        status(disconnect ? "Signing out..." : "Checking your GD Macros account...");
        auto request = web::WebRequest().followRedirects(false).timeout(asp::Duration::fromSecs(20))
            .header("Authorization", "Bearer " + uploadSession.connection)
            .header("X-GDMacros-Verifier", uploadSession.verifier)
            .bodyJSON(matjson::Value::object());
        m_approvalTask.spawn("Check GD Macros account", request.post(fmt::format("{}/api/public-mod/account{}", website,
            disconnect ? "?action=disconnect" : "")), [weak = WeakRef<UploadPopup>(this), disconnect](web::WebResponse response) {
            auto self = weak.lock();
            if (!self) return;
            self->setSending(false);
            if (response.code() == 401 || (disconnect && response.code() == 200)) {
                self->forgetSession();
                return self->status(disconnect ? "Signed out." : "Your session ended. Connect again to continue.");
            }
            auto data = response.json();
            if (response.code() != 200 || !data || !applySession(data.unwrap(), uploadSession.verifier)) {
                return self->status(responseError(response, disconnect ? "Could not sign out. Try again."
                    : "Could not check the account. Try again."));
            }
            self->ready();
        });
    }

    void signOut() {
        if (m_sending || connecting() || m_task.isPending() || m_approvalTask.isPending() || uploadSession.connection.empty()) return;
        createQuickPopup("Sign out?", "Sign out of GD Macros on this device?", "Keep account", "Sign out",
            [weak = WeakRef<UploadPopup>(this)](auto*, bool confirmed) {
                if (auto self = weak.lock(); self && confirmed) self->refreshSession(true);
            }, true, true);
    }

    void showHistory() {
        setSending(true);
        status("Loading your submissions...");
        auto request = web::WebRequest().followRedirects(false).timeout(asp::Duration::fromSecs(20))
            .header("Authorization", "Bearer " + uploadSession.code)
            .header("X-GDMacros-Verifier", uploadSession.verifier);
        m_task.spawn("Load my submissions", request.get(fmt::format("{}/api/public-mod/account", website)),
            [weak = WeakRef<UploadPopup>(this)](web::WebResponse response) {
                auto self = weak.lock();
                if (!self) return;
                self->setSending(false);
                if (response.code() == 401) {
                    uploadSession.code.clear();
                    return self->status("Tap My Submissions to check your sign-in again.");
                }
                auto result = response.json();
                if (response.code() != 200 || !result) {
                    return self->status(responseError(response, "Could not load your submissions."));
                }
                auto entries = result.unwrap()["submissions"].asArray();
                if (!entries) return self->status("Could not read your submissions.");
                std::vector<std::string> rows;
                for (auto const& entry : entries.unwrap()) {
                    auto state = entry["status"].asString().unwrapOr("");
                    auto label = state == "pending" ? "Waiting for review" : state == "processing" ? "In review" :
                        state == "published" || state == "approved" ? "Published" :
                        state == "rejected" ? "Declined" : "Submitted";
                    rows.push_back(fmt::format("{} (#{}): {} · {}", entry["level"].asString().unwrapOr(""),
                        entry["id"].asString().unwrapOr(""), entry["recorder"].asString().unwrapOr(""), label));
                }
                if (rows.empty()) return self->status("You haven't submitted any replays yet.");
                bool more = result.unwrap()["more"].asBool().unwrapOr(false);
                auto firstInteractive = rows.size();
                if (more) rows.push_back("Open full history on GD Macros");
                self->status("Your submissions are up to date.");
                Picker::open("My Submissions", std::move(rows), [](size_t) {
                    web::openLinkInBrowser(fmt::format("{}/submissions", website));
                }, firstInteractive);
            });
    }

    void setSending(bool sending) {
        m_sending = sending;
        setInputsEnabled(!sending);
    }

    void submit() {
        if (m_sending || m_task.isPending()) return;
        if (connecting()) {
            if (!m_ticket.empty() && Clock::now() >= m_lastCheck + 3s) {
                m_nextCheck = Clock::now();
                checkConnection(0.f);
            }
            return;
        }
        if (m_current.id.empty() || m_id->getString() != m_current.id) return status("Tap Find to confirm the level ID.");
        if (m_replay.empty()) return status("Choose the replay to upload.");
        auto credit = m_credit->getString();
        if (credit.find_first_not_of(" \t\r\n") == std::string::npos) return status("Enter the replay author's name.");
        withSession(Intent::Submit);
    }

    void showReceipt(web::WebResponse const& response) {
        auto body = response.json();
        auto id = body ? body.unwrap()["id"].asString().unwrapOr("") : "";
        if (id.size() != 36 || id.find_first_not_of("0123456789abcdef-") != std::string::npos) {
            return status("Could not confirm submission. Check My Submissions before retrying.");
        }

        m_replay.clear();
        m_replayLabel->setString("");
        m_fps->setString("");
        status("Submitted for review.");
        auto receipt = fmt::format("{} | {}\n\nSubmission ID\n{}", m_current.name, m_recorder, id);
        createQuickPopup("Submitted for review", std::move(receipt), "Done", "Copy ID", [id = std::move(id)](auto*, bool copy) {
                if (copy) clipboard::write(id);
            }, true, true);
    }

    void sendReplay() {
        auto credit = m_credit->getString();
        std::error_code error;
        if (!fs::is_regular_file(fs::symlink_status(m_replay, error))) return status("Choose a replay file again.");
        std::ifstream input(m_replay, std::ios::binary);
        if (!input) return status("The selected replay could not be opened.");
        ByteVector bytes(maxFileBytes + 1);
        input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        auto size = input.gcount();
        if (!input.eof() || input.bad() || size < 1 || size > maxFileBytes) {
            return status("The selected replay could not be read or exceeds 2 MB.");
        }
        bytes.resize(static_cast<size_t>(size));

        web::MultipartForm form;
        form.param("levelId", m_current.id)
            .param("gameVersion", GEODE_GD_VERSION_STRING)
            .param("recorder", m_recorder)
            .param("fps", m_fps->getString())
            .param("macroAuthor", credit)
            .file("file", bytes, "replay" + lowercase(displayPath(m_replay.extension())));
        auto request = web::WebRequest().followRedirects(false).timeout(asp::Duration::fromSecs(60))
            .header("Authorization", "Bearer " + uploadSession.code)
            .header("X-GDMacros-Verifier", uploadSession.verifier)
            .bodyMultipart(form);
        setSending(true);
        status("Submitting for review...");
        m_task.spawn("Submit replay", request.post(fmt::format("{}/api/submissions", website)),
            [weak = WeakRef<UploadPopup>(this)](web::WebResponse response) {
                auto self = weak.lock();
                if (!self) return;
                self->setSending(false);
                if (response.code() == 201) return self->showReceipt(response);
                if (response.code() == 409) {
                    self->status("Check My Submissions for the existing replay.");
                    return message("Replay already submitted", responseError(response, "Check My Submissions before retrying."));
                }
                if (response.code() == 401) {
                    uploadSession.code.clear();
                    self->status("Tap Submit to check your sign-in and retry.");
                    return;
                }
                if (response.code() == 403) {
                    self->status("Choose your website username, then retry.");
                    createQuickPopup("Finish account setup", "Choose a username for your GD Macros account. "
                        "Your replay credit and selection will stay here.", "Close", "Open account",
                        [](auto*, bool open) {
                            if (open) web::openLinkInBrowser(fmt::format("{}/account", website));
                        });
                    return;
                }
                message("Replay submission", responseError(response, response.code() < 100 ?
                    "Could not confirm the upload. Check your submissions on GD Macros before retrying." :
                    "Could not submit the replay."));
                self->status("Your selection is still here.");
            });
    }

    UploadLevel m_current;
    TextInput* m_id = nullptr;
    TextInput* m_credit = nullptr;
    TextInput* m_fps = nullptr;
    CCMenuItemSpriteExtra* m_description = nullptr;
    Label* m_level = nullptr;
    Label* m_recorderLabel = nullptr;
    Label* m_replayLabel = nullptr;
    Label* m_status = nullptr;
    Label* m_account = nullptr;
    CCMenuItemSpriteExtra* m_signOut = nullptr;
    Intent m_intent = Intent::Submit;
    std::string m_recorder;
    fs::path m_replay;
    std::string m_verifier;
    std::string m_ticket;
    CCMenuItemSpriteExtra* m_openApproval = nullptr;
    Clock::time_point m_deadline;
    Clock::time_point m_lastCheck;
    Clock::time_point m_nextCheck;
    std::chrono::seconds m_interval = 4s;
    async::TaskHolder<web::WebResponse> m_approvalTask;
    bool m_sending = false;
    async::TaskHolder<web::WebResponse> m_task;
};
} // namespace

UploadLevel currentUploadLevel(GJGameLevel* level) {
    auto id = static_cast<int>(level->m_levelID);
    if (id <= 0) return {};
    auto description = base64::decodeString(level->m_levelDesc).unwrapOr("");
    return {std::to_string(id), level->m_levelName, level->m_creatorName, std::move(description)};
}

std::string const& uploadUsername() {
    loadSession();
    return uploadSession.username;
}

void showUpload(UploadLevel level) {
    UploadPopup::open(std::move(level));
}
} // namespace gdmacros
