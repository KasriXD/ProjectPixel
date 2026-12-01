#pragma once

#include "PlatformService.hpp"

#include <nlohmann/json.hpp>

namespace httplib {
class Server;
}

namespace px::platform {

namespace service {
struct User;
}

// Finding games (Discover.cpp, docs/website.md#home-and-charts): what someone
// played lately (the home page's Continue row), games recommended for them,
// and the charts (trending, most played, most liked, playing now, new).
void registerDiscoverRoutes(httplib::Server& http, PlatformService::Context& context);

// The games `me` played, most recent first, each with "lastPlayed". Call with
// the database locked.
[[nodiscard]] nlohmann::json recentGames(PlatformService::Context& context, const service::User& me, int limit);

// Games for `me`: liked by people who like (and played by people who play)
// the same games, liked by friends, of the kinds they play, popular; not ones
// they made, played or liked. Each has a "reason". Call with the database locked.
[[nodiscard]] nlohmann::json recommendedGames(PlatformService::Context& context, const service::User& me, int limit);

} // namespace px::platform
