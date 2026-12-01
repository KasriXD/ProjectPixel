#pragma once

#include "PlatformService.hpp"

#include <cstdint>

namespace httplib {
class Server;
}

namespace px::platform {

// Communities (Communities.cpp, docs/website.md#communities): groups people
// join, with posts, owners and moderators; reports about posts and
// communities for the platform's administrators.
void registerCommunityRoutes(httplib::Server& http, PlatformService::Context& context);

// An account that is being deleted leaves every community: its posts go,
// and a community it owns passes to its longest-serving moderator (else
// member) or, when nobody is left, is deleted. Call with the database
// locked, inside the deletion's transaction.
void leaveAllCommunities(PlatformService::Context& context, std::int64_t userId);

} // namespace px::platform
