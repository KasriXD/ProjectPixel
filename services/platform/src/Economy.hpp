#pragma once

#include "PlatformService.hpp"
#include "px/project/Project.hpp"

#include <cstdint>
#include <set>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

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

// Balance, daily reward (with the Pixels+ bonus), Pixels+ and whether the test store is
// open, renewing Pixels+ when its month is over. Call with the database locked.
[[nodiscard]] nlohmann::json pixelsSummary(PlatformService::Context& context, std::int64_t userId);

// 0 (none) or the Pixels+ tier (1-3), for badges. Call with the database locked.
[[nodiscard]] int plusTierOf(PlatformService::Context& context, std::int64_t userId);

// --- Selling games, passes and products (docs/store.md) ----------------------------------
inline constexpr std::int64_t kMaxGamePrice = 100'000;
struct Sale {
    std::int64_t gameId = 0;
    std::int64_t ownerId = 0;
    std::string game;    // its title
    std::string kind;    // "game", "pass" or "consumable"
    std::string product; // the product's id ("" for the game)
    std::string name;    // the product's name
    std::int64_t price = 0;
};
// Sells to `buyerId` (with the database locked): their Pixels go down, the creator gets
// their share (ServiceConfig::creatorShare), the sale is recorded; a game or a pass becomes
// theirs. Creators get their own things for free. 402 with "You need N more Pixels" when
// they have too few; 409 when they have it already. Answers {paid, balance, free}.
nlohmann::json sell(PlatformService::Context& context, std::int64_t buyerId, const Sale& sale);
// A version's products (version 0: the latest), as published. With the database locked.
[[nodiscard]] std::vector<project::ProductDef> productsOf(PlatformService::Context& context, std::int64_t gameId,
                                                          int version = 0);
// The passes of a game someone has. With the database locked.
[[nodiscard]] std::set<std::string> passesOf(PlatformService::Context& context, std::int64_t userId, std::int64_t gameId);

// A new account's welcome gift (inside the registration's transaction).
void giveWelcomePixels(PlatformService::Context& context, std::int64_t userId);

} // namespace px::platform
