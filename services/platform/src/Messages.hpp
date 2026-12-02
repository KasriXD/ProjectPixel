#pragma once

#include "PlatformService.hpp"

#include <cstdint>
#include <string>

namespace httplib {
class Server;
}

namespace px::platform {

// Messages between people (Messages.cpp, docs/website.md#messages): only
// between friends, never between people who blocked each other, through the
// word list, and reported to administrators like posts.
void registerMessageRoutes(httplib::Server& http, PlatformService::Context& context);

// Messages to `userId` not read yet. Call with the database locked.
[[nodiscard]] std::int64_t unreadMessages(PlatformService::Context& context, std::int64_t userId);

// Whether `from` may send `to` a message; if not, why (for the person sending). Call with
// the database locked.
[[nodiscard]] bool mayMessage(PlatformService::Context& context, std::int64_t from, std::int64_t to, std::string* why = nullptr);

// Deletes everything someone sent or received (deleting the account; with the database
// locked, in its transaction).
void forgetMessages(PlatformService::Context& context, std::int64_t userId);

} // namespace px::platform
