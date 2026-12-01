#pragma once

#include "PlatformService.hpp"

#include <cstdint>
#include <string>

namespace httplib {
class Server;
}

namespace px::platform {

// Pixels, the catalog and avatars (Economy.cpp, docs/avatars.md,
// docs/website.md#pixels): every account's balance with a ledger of every
// change, a welcome gift and a daily reward, buying catalog items, the look
// each account wears, and administrators giving or taking Pixels. Pixels
// cannot be bought with money yet.
void registerEconomyRoutes(httplib::Server& http, PlatformService::Context& context);

// The look an account wears in games: their saved look, else the catalog's
// default. Call with the database locked.
[[nodiscard]] std::string accountLook(PlatformService::Context& context, std::int64_t userId);

// A new account's welcome gift (inside the registration's transaction).
void giveWelcomePixels(PlatformService::Context& context, std::int64_t userId);

} // namespace px::platform
