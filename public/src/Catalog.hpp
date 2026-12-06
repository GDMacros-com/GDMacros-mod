#pragma once

#include <Geode/Geode.hpp>
#include <Geode/utils/async.hpp>
#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gdmacros {

struct Recording {
    std::string recorder;
    std::string author;
    std::string url;
    double fps = 0;
};

struct Level {
    std::string id;
    std::string name;
    std::string creator;
    std::vector<Recording> recordings;

    int gameId() const;
};

std::string_view replayExtension(std::string_view recorder);
bool isHttps(std::string_view url);

class Catalog {
public:
    static Catalog& get();

    void refreshIfNeeded();
    bool hasSnapshot() const { return m_hasSnapshot; }
    bool refreshing() const { return m_request.isPending(); }
    std::uint64_t revision() const { return m_revision; }
    std::vector<Level> const& levels() const { return m_levels; }

private:
    struct Snapshot {
        matjson::Value data;
        std::vector<Level> levels;
        std::int64_t fetchedAt = 0;
    };

    Catalog();
    static geode::Result<std::vector<Level>> decode(matjson::Value const& data);
    static arc::Future<geode::Result<Snapshot>> fetch();

    geode::async::TaskHolder<geode::Result<Snapshot>> m_request;
    std::vector<Level> m_levels;
    std::int64_t m_fetchedAt = 0;
    std::chrono::steady_clock::time_point m_retryAfter{};
    std::uint64_t m_revision = 0;
    bool m_hasSnapshot = false;
};

} // namespace gdmacros
