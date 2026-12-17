#pragma once

#include "PlatformService.hpp"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <string>

namespace httplib {
class Server;
}

namespace px::platform {

namespace service {
struct User;
}

// Groups (Groups.cpp, docs/website.md#groups, ADR 0078): teams of players and
// creators, like a clan or a studio, with members, roles that have a rank and
// permissions, join requests, bans, a shout and a log of what the managers did.
void registerGroupRoutes(httplib::Server& http, PlatformService::Context& context);

// An account that is being deleted leaves every group: a group it owns passes
// to the member with the highest role (the longest-serving of them) or, when
// nobody is left, is deleted; its shouts go. Call with the database locked,
// inside the deletion's transaction.
void leaveAllGroups(PlatformService::Context& context, std::int64_t userId);

// An administrator hides a group (a report about it was answered with
// "remove") or shows it again. False when there is no such group. Call with
// the database locked.
bool hideGroup(PlatformService::Context& context, const service::User& admin, std::int64_t groupId, bool hidden,
               const std::string& note);

// Whether the account is a member of the group (and the group is not
// hidden). Call with the database locked.
[[nodiscard]] bool inGroup(PlatformService::Context& context, std::int64_t groupId, std::int64_t userId);

// The group an account shows on its page ({id, name, emblem, role}), or null
// when it has none (or left it, or it was hidden). Call with the database locked.
[[nodiscard]] nlohmann::json mainGroupOf(PlatformService::Context& context, std::int64_t userId);

// The home page's "From your groups": the newest shouts (of the last 30 days)
// of the groups the account is in, without those of people blocked either
// way. Call with the database locked.
[[nodiscard]] nlohmann::json groupShouts(PlatformService::Context& context, std::int64_t userId);

// The example group --examples makes: owned by the examples' account, with a
// shout and a role of its own. Call with nothing locked.
void startExampleGroup(PlatformService::Context& context, std::int64_t owner);

} // namespace px::platform
