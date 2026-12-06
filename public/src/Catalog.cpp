#include "Catalog.hpp"

#include <Geode/utils/file.hpp>
#include <Geode/utils/web.hpp>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <unordered_set>

using namespace geode::prelude;
using Json = matjson::Value;

namespace gdmacros {
namespace {
constexpr auto cacheName = "catalog-v1.json";
constexpr auto refreshSeconds = 3600;
constexpr auto pageSize = 100;
constexpr auto maxPages = 50;
constexpr auto maxPageBytes = 2 * 1024 * 1024;

std::int64_t nowSeconds() {
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

Json field(Json const& json, std::string_view key) {
    auto entry = json.get(key);
    return entry ? entry.unwrap() : Json{};
}

std::string text(Json const& json, std::string_view key) {
    return field(json, key).asString().unwrapOrDefault();
}

std::int64_t number(Json const& json, std::string_view key) {
    return field(json, key).asInt().unwrapOr(-1);
}
} // namespace

int Level::gameId() const {
    int value = 0;
    auto end = id.data() + id.size();
    auto result = std::from_chars(id.data(), end, value);
    return result.ec == std::errc{} && result.ptr == end && value > 0 ? value : 0;
}

std::string_view replayExtension(std::string_view recorder) {
    if (recorder == "Mega Hack" || recorder == "Eclipse") return ".gdr2";
    if (recorder == "zBot") return ".gdr";
    if (recorder == "Silicate") return ".slc";
    return {};
}

bool isHttps(std::string_view url) {
    return url.starts_with("https://") && url.size() > 8 &&
        url.find_first_of(" \t\r\n\\") == std::string_view::npos;
}

Catalog& Catalog::get() {
    static Catalog service;
    return service;
}

Result<std::vector<Level>> Catalog::decode(Json const& data) {
    auto entries = data.asArray();
    if (!entries) return Err("Missing catalog entries.");

    std::vector<Level> levels;
    std::unordered_set<std::string> ids;
    for (auto const& entry : entries.unwrap()) {
        Level level{text(entry, "levelId"), text(entry, "name"), text(entry, "creator"), {}};
        if (level.id.empty() || level.id.size() > 12 ||
            level.id.find_first_not_of("0123456789") != std::string::npos ||
            level.name.empty() || !ids.insert(level.id).second) {
            return Err("Invalid or duplicate catalog level.");
        }
        auto macroData = field(entry, "macros");
        auto recordings = macroData.asArray();
        if (!recordings || recordings.unwrap().empty()) return Err("Missing recordings.");
        for (auto const& item : recordings.unwrap()) {
            Recording recording{text(item, "recorder"), text(item, "author"), text(item, "downloadUrl"),
                field(item, "fps").asDouble().unwrapOr(0)};
            if (recording.recorder.empty() || recording.url.empty() ||
                !std::isfinite(recording.fps) || recording.fps <= 0) {
                return Err("Invalid recording.");
            }
            level.recordings.push_back(std::move(recording));
        }
        levels.push_back(std::move(level));
    }
    return Ok(std::move(levels));
}

Catalog::Catalog() {
    auto stored = file::readJson(Mod::get()->getSaveDir() / cacheName);
    if (!stored || number(stored.unwrap(), "version") != 1) return;
    auto levels = decode(field(stored.unwrap(), "levels"));
    if (!levels) return;
    m_levels = std::move(levels).unwrap();
    m_fetchedAt = number(stored.unwrap(), "fetchedAt");
    m_hasSnapshot = true;
}

arc::Future<Result<Catalog::Snapshot>> Catalog::fetch() {
    Json all = Json::array();
    std::size_t count = 0;
    std::int64_t total = -1;
    std::int64_t pages = 1;

    for (int page = 1; page <= pages; ++page) {
        auto response = co_await web::WebRequest()
            .timeout(asp::Duration::fromSecs(15))
            .acceptEncoding("")
            .get(fmt::format("https://www.gdmacros.com/api/v1/levels?limit={}&page={}", pageSize, page));
        if (!response.ok() || response.data().size() > maxPageBytes) co_return Err("Catalog request failed.");
        auto json = response.json();
        if (!json) co_return Err("Invalid catalog response.");

        auto pagination = field(json.unwrap(), "pagination");
        auto pageData = field(json.unwrap(), "data");
        auto data = pageData.asArray();
        if (page == 1) {
            total = number(pagination, "total");
            if (total < 0 || total > pageSize * maxPages) co_return Err("Catalog size is invalid.");
            pages = (total + pageSize - 1) / pageSize;
        }
        if (!data || number(pagination, "page") != page || number(pagination, "limit") != pageSize ||
            number(pagination, "total") != total || number(pagination, "totalPages") != pages ||
            data.unwrap().size() != static_cast<std::size_t>(std::min<std::int64_t>(
                pageSize, total - static_cast<std::int64_t>(page - 1) * pageSize))) {
            co_return Err("Catalog changed during refresh.");
        }
        for (auto& entry : data.unwrap()) {
            all.push(std::move(entry));
            ++count;
        }
    }

    auto levels = decode(all);
    if (!levels || count != static_cast<std::size_t>(total)) co_return Err("Catalog is incomplete.");
    co_return Ok(Snapshot{std::move(all), std::move(levels).unwrap(), nowSeconds()});
}

void Catalog::refreshIfNeeded() {
    auto now = nowSeconds();
    if (m_request.isPending() || std::chrono::steady_clock::now() < m_retryAfter ||
        (m_hasSnapshot && m_fetchedAt > 0 && m_fetchedAt <= now && now - m_fetchedAt < refreshSeconds)) {
        return;
    }

    m_request.spawn("Refresh GD Macros", fetch(), [this](Result<Snapshot> result) {
        ++m_revision;
        if (!result) {
            m_retryAfter = std::chrono::steady_clock::now() + std::chrono::minutes(5);
            return;
        }
        auto snapshot = std::move(result).unwrap();
        m_levels = std::move(snapshot.levels);
        m_fetchedAt = snapshot.fetchedAt;
        m_hasSnapshot = true;
        auto stored = Json::object();
        stored["version"] = 1;
        stored["fetchedAt"] = snapshot.fetchedAt;
        stored["levels"] = std::move(snapshot.data);
        auto root = Mod::get()->getSaveDir();
        if (!file::createDirectoryAll(root) || !file::writeStringSafe(root / cacheName, stored.dump())) {
            log::warn("Could not save the GD Macros catalog cache.");
        }
    });
}

} // namespace gdmacros
