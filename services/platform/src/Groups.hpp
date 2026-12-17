#pragma once

#include "PlatformService.hpp"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <optional>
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

// The "games" permission (ADR 0078, 49b): make games for the group and
// update and publish its games.
inline constexpr std::int64_t kGroupGamesPermission = 32;

// What the account may do in the group (permission bits; the owner has them
// all), 0 when it is not a member or the group is hidden. Call with the
// database locked.
[[nodiscard]] std::int64_t groupRights(PlatformService::Context& context, std::int64_t groupId, std::int64_t userId);

struct GroupBrief {
    std::int64_t id = 0;
    std::string name;
    std::int64_t ownerId = 0;
    bool hidden = false;
};
// A group's name and owner, or nullopt. Call with the database locked.
[[nodiscard]] std::optional<GroupBrief> groupBrief(PlatformService::Context& context, std::int64_t groupId);

// The group's log: a game was made for it or moved into it (`added`), or
// moved out of it. Call with the database locked.
void noteGroupGame(PlatformService::Context& context, std::int64_t groupId, std::int64_t actor, bool added,
                   const std::string& title);

// The groups a game server's scripts see for a player ([{id, name, role,
// rank}]): all of them when the player shows their groups, else only their
// main group and `gameGroup` (the game's own). Call with the database locked.
[[nodiscard]] nlohmann::json playerGroups(PlatformService::Context& context, std::int64_t userId,
                                          std::int64_t gameGroup);

// The example group --examples makes: owned by the examples' account, with a
// shout and a role of its own, and `game` (0: none) as its game. Call with
// nothing locked.
void startExampleGroup(PlatformService::Context& context, std::int64_t owner, std::int64_t game);

} // namespace px::platform
