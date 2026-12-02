#pragma once

#include "PlatformService.hpp"
#include "ServiceContext.hpp"

#include <optional>

namespace httplib {
class Server;
}

namespace px::platform {

// Paid games, passes and in-game products (Sales.cpp, docs/store.md).
void registerSalesRoutes(httplib::Server& http, PlatformService::Context& context);
// What a game sells (its latest version's products) with what `viewer` owns. With the database locked.
nlohmann::json storeOfGame(PlatformService::Context& context, const GameRow& row, const std::optional<User>& viewer);

} // namespace px::platform
