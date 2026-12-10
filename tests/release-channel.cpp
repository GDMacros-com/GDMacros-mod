#include "../public/src/ReleaseChannel.hpp"

using gdmacros::update::channel;

static_assert(channel.releases == "https://github.com/GDMacros-com/" EXPECTED_REPOSITORY "/releases");
static_assert(channel.platform == EXPECTED_PLATFORM);
static_assert(channel.manifest == "update-manifest" EXPECTED_SUFFIX ".json");
static_assert(channel.package == "gdmacros.public" EXPECTED_SUFFIX ".geode");
