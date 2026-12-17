// Groups (docs/website.md#groups, ADR 0078): teams of players and creators,
// a clan or a studio, with members, roles and a page. The person who starts
// a group owns it. Every role has a rank (1 to 254; the owner's is 255) and
// permissions: posting the group's shout, accepting join requests, managing
// the members whose role is below one's own, editing the group's page and
// reading its log. Only the owner renames the group, changes its roles,
// hands it over or deletes it; the website's administrators can do what an
// owner can. What the managers do goes in the group's log.
//
// Like communities, what people write is text only, goes through the word
// list, and is hidden between people who blocked each other; anyone can
// report a group to the administrators, who can hide it.
#include "Groups.hpp"

#include "Communities.hpp"
#include "ServiceContext.hpp"

#include <algorithm>
#include <array>
#include <memory>
#include <tuple>

namespace px::platform {

namespace {

constexpr std::size_t kMinNameLength = 3; // characters
constexpr std::size_t kMaxNameLength = 40;
constexpr std::size_t kMaxDescriptionLength = 1000;
constexpr std::size_t kMaxDescriptionLines = 20;
constexpr std::size_t kMaxShoutLength = 255;
constexpr std::size_t kMaxShoutLines = 5;
constexpr std::size_t kMaxRoleNameLength = 30;
constexpr std::int64_t kMaxOwned = 5;      // groups one account can own
constexpr std::int64_t kMaxJoined = 100;   // groups one account can be in
constexpr std::int64_t kMaxRequests = 500; // join requests waiting in one group
constexpr std::int64_t kMaxRoles = 20;     // the owner's included
constexpr int kBannerCount = 8;            // banner colours (as communities and profiles)
constexpr int kOwnerRank = 255;
constexpr int kMaxRank = 254; // of the other roles
constexpr int kMaxLog = 2000; // entries kept per group
constexpr int kLogPage = 50;
constexpr int kMembersPage = 100;
constexpr std::int64_t kShoutSeconds = 30 * 86400; // the home page shows shouts this recent
constexpr int kHomeShouts = 3;
constexpr std::size_t kLogExcerpt = 100; // characters of a shout in the log

// What a role lets its members do (group_roles.permissions). The owner's
// role always has them all.
constexpr std::int64_t kShout = 1;   // post and clear the shout
constexpr std::int64_t kAccept = 2;  // accept and decline join requests
constexpr std::int64_t kMembers = 4; // change the roles of, remove, ban and unban members below them
constexpr std::int64_t kEdit = 8;    // the description, emblem, banner and who may join
constexpr std::int64_t kLog = 16;    // read the group's log
constexpr std::int64_t kGames = kGroupGamesPermission; // make the group's games and publish them (49b)
constexpr std::int64_t kAllPermissions = kShout | kAccept | kMembers | kEdit | kLog | kGames;
constexpr std::array<std::pair<std::int64_t, std::string_view>, 6> kPermissionNames = {
    {{kShout, "shout"}, {kAccept, "accept"}, {kMembers, "members"}, {kEdit, "edit"}, {kLog, "log"}, {kGames, "games"}}};

// Characters, not bytes (UTF-8 continuation bytes are 10xxxxxx).
std::size_t characters(std::string_view text) {
    return static_cast<std::size_t>(std::count_if(
        text.begin(), text.end(), [](char ch) { return (static_cast<unsigned char>(ch) & 0xC0) != 0x80; }));
}

// The first `n` characters of a text (UTF-8), with "…" when it was longer.
std::string excerpt(std::string_view text, std::size_t n) {
    std::size_t seen = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if ((static_cast<unsigned char>(text[i]) & 0xC0) == 0x80) continue;
        if (seen++ == n) return std::string(text.substr(0, i)) + "\xE2\x80\xA6"; // …
    }
    return std::string(text);
}

std::string checkedText(const json& body, const char* field, const char* label, std::size_t maxLength,
                        std::size_t maxLines, bool required) {
    std::string text = cleanText(stringField(body, field, maxLength * 4, required, label), label);
    const auto first = text.find_first_not_of(" \n");
    if (first == std::string::npos) return {};
    text = text.substr(first, text.find_last_not_of(" \n") - first + 1);
    if (characters(text) > maxLength)
        fail(400, "bad_request", std::format("{} is longer than {} characters", label, maxLength));
    if (static_cast<std::size_t>(std::count(text.begin(), text.end(), '\n')) >= maxLines) {
        fail(400, "bad_request", std::format("{} may have at most {} lines", label, maxLines));
    }
    return text;
}

json permissionList(std::int64_t bits) {
    json out = json::array();
    for (const auto& [bit, name] : kPermissionNames) {
        if ((bits & bit) != 0) out.push_back(name);
    }
    return out;
}

std::int64_t parsePermissions(const json& list) {
    if (!list.is_array()) fail(400, "bad_request", "permissions is a list like [\"shout\", \"accept\"]");
    std::int64_t bits = 0;
    for (const auto& item : list) {
        const auto known = std::find_if(kPermissionNames.begin(), kPermissionNames.end(), [&](const auto& p) {
            return item.is_string() && item.get<std::string>() == p.second;
        });
        if (known == kPermissionNames.end()) {
            fail(400, "bad_request",
                 "A permission is \"shout\", \"accept\", \"members\", \"edit\", \"log\" or \"games\"");
        }
        bits |= known->first;
    }
    return bits;
}

// SQL: nothing from people who blocked the viewer or whom the viewer blocked
// (?n: the viewer's id, -1 for visitors; `who`: the column of the other person).
std::string notBlocked(int n, const char* who) {
    return std::format("NOT EXISTS (SELECT 1 FROM blocks b WHERE (b.user_id = ?{0} AND b.blocked_id = {1}) OR "
                       "(b.user_id = {1} AND b.blocked_id = ?{0}))",
                       n, who);
}

struct Group {
    std::int64_t id = 0;
    std::string name;
    std::string description;
    int emblem = 0;
    int banner = 0;
    std::int64_t ownerId = 0;
    std::string ownerName;
    int ownerAvatar = 0;
    std::int64_t members = 0;
    std::string joinMode = "open"; // "open", "approval" (requests), "closed"
    std::string shout;
    std::int64_t shoutBy = 0;
    std::string shoutByName;
    int shoutByAvatar = 0;
    bool shoutByBanned = false;
    std::int64_t shoutAt = 0;
    bool hidden = false;
    std::string hiddenNote;
    std::int64_t created = 0;
};

constexpr const char* kGroupColumns =
    "g.id, g.name, g.description, g.emblem, g.banner, g.owner_id, u.username, u.avatar, g.members, g.join_mode, "
    "g.shout, g.shout_by, COALESCE(s.username, ''), COALESCE(s.avatar, 0), COALESCE(s.banned, 0), g.shout_at, "
    "g.hidden, g.hidden_note, g.created";
constexpr int kGroupColumnCount = 19;
constexpr const char* kGroupTables =
    "groups g JOIN users u ON u.id = g.owner_id LEFT JOIN users s ON s.id = g.shout_by";

Group readGroup(const Statement& st) {
    Group g;
    g.id = st.integer(0);
    g.name = st.text(1);
    g.description = st.text(2);
    g.emblem = static_cast<int>(st.integer(3));
    g.banner = static_cast<int>(st.integer(4));
    g.ownerId = st.integer(5);
    g.ownerName = st.text(6);
    g.ownerAvatar = static_cast<int>(st.integer(7));
    g.members = st.integer(8);
    g.joinMode = st.text(9);
    g.shout = st.text(10);
    g.shoutBy = st.integer(11);
    g.shoutByName = st.text(12);
    g.shoutByAvatar = static_cast<int>(st.integer(13));
    g.shoutByBanned = st.integer(14) != 0;
    g.shoutAt = st.integer(15);
    g.hidden = st.integer(16) != 0;
    g.hiddenNote = st.text(17);
    g.created = st.integer(18);
    return g;
}

struct Role {
    std::int64_t id = 0;
    std::string name;
    int rank = 0;
    std::int64_t permissions = 0; // what is stored; owner() roles have them all
    std::int64_t members = 0;

    [[nodiscard]] bool owner() const { return rank == kOwnerRank; }
    [[nodiscard]] std::int64_t rights() const { return owner() ? kAllPermissions : permissions; }
};

json roleJson(const Role& r) {
    return {{"id", r.id},
            {"name", r.name},
            {"rank", r.rank},
            {"permissions", permissionList(r.rights())},
            {"members", r.members}};
}

// Where someone stands in a group: their role if they are a member.
// Administrators of the website act as the owner.
struct Standing {
    std::optional<Role> role;
    bool admin = false;

    [[nodiscard]] int rank() const { return admin ? kOwnerRank : role ? role->rank : 0; }
    [[nodiscard]] bool owner() const { return rank() == kOwnerRank; }
    [[nodiscard]] bool may(std::int64_t permission) const {
        return owner() || (role && (role->rights() & permission) != 0);
    }
    // What they may do, for the page's buttons ("owner": the owner's own powers).
    [[nodiscard]] json rights() const {
        json out = permissionList(owner() ? kAllPermissions : role ? role->rights() : 0);
        if (owner()) out.push_back("owner");
        return out;
    }
};

std::optional<Role> roleOf(Database& db, std::int64_t group, std::int64_t user) {
    auto st = db.prepare("SELECT r.id, r.name, r.rank, r.permissions FROM group_members m JOIN group_roles r ON r.id = "
                         "m.role_id WHERE m.group_id = ?1 AND m.user_id = ?2");
    st.bind(1, group).bind(2, user);
    if (!st.step()) return std::nullopt;
    return Role{st.integer(0), st.text(1), static_cast<int>(st.integer(2)), st.integer(3), 0};
}

std::vector<Role> rolesOf(Database& db, std::int64_t group) {
    auto st = db.prepare("SELECT r.id, r.name, r.rank, r.permissions, (SELECT COUNT(*) FROM group_members m JOIN users "
                         "u ON u.id = m.user_id WHERE m.role_id = r.id AND u.banned = 0) FROM group_roles r WHERE "
                         "r.group_id = ?1 ORDER BY r.rank DESC");
    st.bind(1, group);
    std::vector<Role> out;
    while (st.step()) {
        out.push_back(Role{st.integer(0), st.text(1), static_cast<int>(st.integer(2)), st.integer(3), st.integer(4)});
    }
    return out;
}

// The role new members get: the lowest one.
std::optional<Role> lowestRole(Database& db, std::int64_t group) {
    auto st = db.prepare("SELECT id, name, rank, permissions FROM group_roles WHERE group_id = ?1 AND rank < 255 ORDER "
                         "BY rank LIMIT 1");
    st.bind(1, group);
    if (!st.step()) return std::nullopt;
    return Role{st.integer(0), st.text(1), static_cast<int>(st.integer(2)), st.integer(3), 0};
}

// The role just below `rank` (where the members of a deleted role go: never up).
std::optional<Role> roleBelow(Database& db, std::int64_t group, int rank) {
    auto st = db.prepare("SELECT id, name, rank, permissions FROM group_roles WHERE group_id = ?1 AND rank < ?2 ORDER "
                         "BY rank DESC LIMIT 1");
    st.bind(1, group).bind(2, rank);
    if (!st.step()) return std::nullopt;
    return Role{st.integer(0), st.text(1), static_cast<int>(st.integer(2)), st.integer(3), 0};
}

// A group's roles, highest first; the lowest is the one new members get.
json rolesJson(Database& db, std::int64_t group) {
    json out = json::array();
    for (const auto& r : rolesOf(db, group))
        out.push_back(roleJson(r));
    if (!out.empty() && out.back()["rank"].get<int>() != kOwnerRank) out.back()["newMembers"] = true;
    return out;
}

// The role an owner gets after handing the group over: the highest but the owner's.
std::optional<Role> highestRole(Database& db, std::int64_t group) {
    auto st = db.prepare("SELECT id, name, rank, permissions FROM group_roles WHERE group_id = ?1 AND rank < 255 "
                         "ORDER BY rank DESC LIMIT 1");
    st.bind(1, group);
    if (!st.step()) return std::nullopt;
    return Role{st.integer(0), st.text(1), static_cast<int>(st.integer(2)), st.integer(3), 0};
}

std::optional<Role> ownerRole(Database& db, std::int64_t group) {
    auto st = db.prepare("SELECT id, name, rank, permissions FROM group_roles WHERE group_id = ?1 AND rank = 255");
    st.bind(1, group);
    if (!st.step()) return std::nullopt;
    return Role{st.integer(0), st.text(1), static_cast<int>(st.integer(2)), st.integer(3), 0};
}

void run(Database& db, const char* sql, std::int64_t a, std::int64_t b = 0) {
    auto st = db.prepare(sql);
    st.bind(1, a);
    if (b != 0) st.bind(2, b);
    st.run();
}

void recount(Database& db, std::int64_t group) {
    run(db, "UPDATE groups SET members = (SELECT COUNT(*) FROM group_members WHERE group_id = ?1) WHERE id = ?1",
        group);
}

// An entry in the group's log (the oldest go once there are more than kMaxLog).
void note(Database& db, std::int64_t group, std::int64_t actor, std::string_view action, std::string_view target = {},
          std::string_view detail = {}) {
    auto st = db.prepare(
        "INSERT INTO group_log (group_id, at, actor_id, action, target, detail) VALUES (?1, ?2, ?3, ?4, ?5, ?6)");
    // (Bound as strings: an empty string_view may have no data, which SQLite takes for NULL.)
    st.bind(1, group).bind(2, now()).bind(3, actor).bind(4, std::string(action)).bind(5, std::string(target));
    st.bind(6, std::string(detail));
    st.run();
    auto trim = db.prepare("DELETE FROM group_log WHERE group_id = ?1 AND id <= (SELECT id FROM group_log WHERE "
                           "group_id = ?1 ORDER BY id DESC LIMIT 1 OFFSET ?2)");
    trim.bind(1, group).bind(2, kMaxLog);
    trim.run();
}

void addMember(Database& db, std::int64_t group, std::int64_t user, std::int64_t role) {
    auto st = db.prepare("INSERT INTO group_members (group_id, user_id, role_id, joined) VALUES (?1, ?2, ?3, ?4)");
    st.bind(1, group).bind(2, user).bind(3, role).bind(4, now());
    st.run();
    recount(db, group);
}

// Someone leaves (or is removed): their main group is cleared if it was this one.
void dropMember(Database& db, std::int64_t group, std::int64_t user) {
    run(db, "DELETE FROM group_members WHERE group_id = ?1 AND user_id = ?2", group, user);
    run(db, "UPDATE users SET main_group = 0 WHERE id = ?2 AND main_group = ?1", group, user);
    recount(db, group);
}

// Removes a group and everything in it (with the database locked, in a transaction).
void eraseGroup(Database& db, std::int64_t id) {
    for (const char* sql :
         {"DELETE FROM group_members WHERE group_id = ?1", "DELETE FROM group_roles WHERE group_id = ?1",
          "DELETE FROM group_requests WHERE group_id = ?1", "DELETE FROM group_bans WHERE group_id = ?1",
          "DELETE FROM group_log WHERE group_id = ?1", "DELETE FROM notifications WHERE group_id = ?1",
          "UPDATE users SET main_group = 0 WHERE main_group = ?1",
          // Its games stay with the owner (owner_id already is the group's owner).
          "UPDATE games SET group_id = 0 WHERE group_id = ?1", "DELETE FROM groups WHERE id = ?1"}) {
        run(db, sql, id);
    }
}

// The three roles a new group starts with (the owner can change them).
void addStartingRoles(Database& db, std::int64_t group, std::int64_t owner) {
    std::int64_t ownerRoleId = 0;
    for (const auto& [name, rank, permissions] :
         {std::tuple{"Owner", kOwnerRank, kAllPermissions}, std::tuple{"Admin", 200, kAllPermissions},
          std::tuple{"Member", 1, std::int64_t{0}}}) {
        auto st = db.prepare(
            "INSERT INTO group_roles (group_id, name, rank, permissions, created) VALUES (?1, ?2, ?3, ?4, ?5)");
        st.bind(1, group).bind(2, name).bind(3, rank).bind(4, permissions).bind(5, now());
        st.run();
        if (rank == kOwnerRank) ownerRoleId = db.lastInsertId();
    }
    auto member = db.prepare("INSERT INTO group_members (group_id, user_id, role_id, joined) VALUES (?1, ?2, ?3, ?4)");
    member.bind(1, group).bind(2, owner).bind(3, ownerRoleId).bind(4, now());
    member.run();
}

struct Groups {
    PlatformService::Context& c;

    explicit Groups(PlatformService::Context& context) : c(context) {}

    // --- lookups (with the database locked) ----------------------------------------------------
    std::optional<Group> byId(std::int64_t id) {
        auto st = c.db().prepare(std::format("SELECT {} FROM {} WHERE g.id = ?1", kGroupColumns, kGroupTables));
        st.bind(1, id);
        if (!st.step()) return std::nullopt;
        return readGroup(st);
    }

    // A group `viewer` may see: hidden ones only for administrators.
    Group visible(std::int64_t id, const std::optional<User>& viewer) {
        auto group = byId(id);
        if (!group || (group->hidden && !(viewer && viewer->admin()))) fail(404, "not_found", "There is no such group");
        return *group;
    }

    Standing standing(std::int64_t group, const User& user) {
        return Standing{roleOf(c.db(), group, user.id), user.admin()};
    }

    bool hasRequested(std::int64_t group, std::int64_t user) {
        auto st = c.db().prepare("SELECT 1 FROM group_requests WHERE group_id = ?1 AND user_id = ?2");
        st.bind(1, group).bind(2, user);
        return st.step();
    }

    bool bannedFrom(std::int64_t group, std::int64_t user) {
        auto st = c.db().prepare("SELECT 1 FROM group_bans WHERE group_id = ?1 AND user_id = ?2");
        st.bind(1, group).bind(2, user);
        return st.step();
    }

    bool blockedEitherWay(std::int64_t a, std::int64_t b) {
        auto st = c.db().prepare(
            "SELECT 1 FROM blocks WHERE (user_id = ?1 AND blocked_id = ?2) OR (user_id = ?2 AND blocked_id = ?1)");
        st.bind(1, a).bind(2, b);
        return st.step();
    }

    std::int64_t count(const char* sql, std::int64_t id) {
        auto st = c.db().prepare(sql);
        st.bind(1, id);
        (void)st.step();
        return st.integer(0);
    }

    std::int64_t mainGroup(std::int64_t user) { return count("SELECT main_group FROM users WHERE id = ?1", user); }

    // A user by name who other people may see (with the database locked).
    std::optional<User> person(std::string_view name) {
        auto user = c.userByName(name);
        if (!user || user->banned) return std::nullopt;
        return user;
    }

    // `full`: the page of one group (with its shout and roles), else a group in a list.
    json groupJson(const Group& g, const std::optional<User>& viewer, bool full) {
        json j = {{"id", g.id},
                  {"name", g.name},
                  {"description", g.description},
                  {"emblem", g.emblem},
                  {"banner", g.banner},
                  {"owner", {{"username", g.ownerName}, {"avatar", g.ownerAvatar}}},
                  {"members", g.members},
                  {"joinMode", g.joinMode},
                  {"created", g.created}};
        if (full) {
            if (!g.shout.empty() && !g.shoutByBanned && !(viewer && blockedEitherWay(viewer->id, g.shoutBy))) {
                j["shout"] = {{"text", g.shout},
                              {"by", {{"username", g.shoutByName}, {"avatar", g.shoutByAvatar}}},
                              {"at", g.shoutAt}};
            }
            j["roles"] = rolesJson(c.db(), g.id);
        }
        if (viewer) {
            const Standing s = standing(g.id, *viewer);
            json you = {{"may", s.rights()}};
            if (s.role) you["role"] = {{"id", s.role->id}, {"name", s.role->name}, {"rank", s.role->rank}};
            if (bannedFrom(g.id, viewer->id)) you["banned"] = true;
            if (!s.role && hasRequested(g.id, viewer->id)) you["requested"] = true;
            if (s.role && mainGroup(viewer->id) == g.id) you["main"] = true;
            if (s.may(kAccept))
                you["requests"] = count("SELECT COUNT(*) FROM group_requests WHERE group_id = ?1", g.id);
            j["you"] = std::move(you);
            if (viewer->admin() || viewer->id == g.ownerId) {
                if (g.hidden) j["hidden"] = true;
                if (!g.hiddenNote.empty()) j["moderationNote"] = g.hiddenNote;
            }
        }
        return j;
    }

    json memberJson(const Statement& st) {
        return {{"username", st.text(0)},
                {"avatar", st.integer(1)},
                {"role", {{"id", st.integer(2)}, {"name", st.text(3)}, {"rank", st.integer(4)}}},
                {"joined", st.integer(5)}};
    }

    std::string name(const json& body, bool required) {
        std::string name = cleanLine(stringField(body, "name", kMaxNameLength * 4, required, "The name"), "The name");
        if (!required && name.empty()) return name;
        const std::size_t n = characters(name);
        if (n < kMinNameLength || n > kMaxNameLength) {
            fail(400, "bad_request",
                 std::format("Group names are {} to {} characters", kMinNameLength, kMaxNameLength));
        }
        c.checkWords(name, "The name");
        return name;
    }

    std::optional<int> number(const json& body, const char* field, int count) {
        if (!body.contains(field)) return std::nullopt;
        if (!body[field].is_number_integer()) fail(400, "bad_request", std::format("{} must be a number", field));
        const int n = body[field].get<int>();
        if (n < 0 || n >= count) fail(400, "bad_request", std::format("{} must be 0 to {}", field, count - 1));
        return n;
    }

    std::optional<std::string> joinMode(const json& body) {
        if (!body.contains("joinMode")) return std::nullopt;
        std::string mode = stringField(body, "joinMode", 20, true, "joinMode");
        if (mode != "open" && mode != "approval" && mode != "closed") {
            fail(400, "bad_request", "joinMode is \"open\", \"approval\" or \"closed\"");
        }
        return mode;
    }

    std::string roleName(const json& body, bool required) {
        std::string name = cleanLine(stringField(body, "name", kMaxRoleNameLength * 4, required, "The role's name"),
                                     "The role's name");
        if (name.empty()) {
            if (required) fail(400, "bad_request", "Give the role a name");
            return name;
        }
        if (characters(name) > kMaxRoleNameLength) {
            fail(400, "bad_request", std::format("A role's name is at most {} characters", kMaxRoleNameLength));
        }
        c.checkWords(name, "The role's name");
        return name;
    }

    std::optional<int> rank(const json& body) {
        if (!body.contains("rank")) return std::nullopt;
        if (!body["rank"].is_number_integer()) fail(400, "bad_request", "rank must be a number");
        const int r = body["rank"].get<int>();
        if (r < 1 || r > kMaxRank)
            fail(400, "bad_request", std::format("A role's rank is 1 to {} (the owner's is 255)", kMaxRank));
        return r;
    }

    void checkRankFree(std::int64_t group, int rank, std::int64_t except) {
        auto st = c.db().prepare("SELECT name FROM group_roles WHERE group_id = ?1 AND rank = ?2 AND id <> ?3");
        st.bind(1, group).bind(2, rank).bind(3, except);
        if (st.step()) fail(409, "rank_taken", std::format("The role {} already has rank {}", st.text(0), rank));
    }

    std::int64_t groupsJoined(std::int64_t user) {
        return count("SELECT COUNT(*) FROM group_members WHERE user_id = ?1", user);
    }

    // A notification for `to` about a group (docs/website.md#notifications).
    void tell(std::int64_t to, const char* kind, std::int64_t from, std::int64_t group,
              const std::string& detail = {}) {
        if (to == from) return;
        addNotification(c, {to, kind, from, 0, 0, 0, group, detail});
    }

    // An administrator acting in a group they have no say in: the website's audit log too.
    void auditIfAdmin(const User& me, const Standing& mine, std::string_view action, const Group& g,
                      std::string_view detail) {
        if (!me.admin() || (mine.role && mine.role->owner())) return;
        c.audit(me, action, std::format("group {} '{}'", g.id, g.name), detail);
    }

    // --- groups --------------------------------------------------------------------------------
    void list(const httplib::Request& req, httplib::Response& res) {
        const auto viewer = c.currentUser(req);
        const std::string search = req.get_param_value("search").substr(0, 100);
        const std::string sort = req.get_param_value("sort");
        int limit = 50;
        int offset = 0;
        try {
            if (req.has_param("limit")) limit = std::clamp(std::stoi(req.get_param_value("limit")), 1, 100);
            if (req.has_param("offset")) offset = std::clamp(std::stoi(req.get_param_value("offset")), 0, 100000);
        } catch (const std::exception&) {
            fail(400, "bad_request", "limit and offset must be numbers");
        }
        const char* order = sort == "new" ? "g.created DESC, g.id DESC" : "g.members DESC, g.id";
        const bool admin = viewer && viewer->admin();
        std::lock_guard lock(c.dbMutex());
        auto st = c.db().prepare(std::format(
            "SELECT {} FROM {} WHERE (?1 = 1 OR g.hidden = 0) AND (?2 = '' OR g.name LIKE ?3 ESCAPE '\\' OR "
            "g.description LIKE ?3 ESCAPE '\\') ORDER BY {} LIMIT ?4 OFFSET ?5",
            kGroupColumns, kGroupTables, order));
        st.bind(1, admin ? 1 : 0).bind(2, search).bind(3, likePattern(search)).bind(4, limit).bind(5, offset);
        std::vector<Group> rows;
        while (st.step())
            rows.push_back(readGroup(st));
        json out = json::array();
        for (const auto& row : rows)
            out.push_back(groupJson(row, viewer, false));
        sendJson(res, 200, {{"groups", out}});
    }

    // GET /users/{name}/groups: the groups someone is in (only their main
    // group when they chose not to show them, docs/website.md#your-groups).
    void ofPerson(const httplib::Request& req, httplib::Response& res) {
        const auto viewer = c.currentUser(req);
        std::lock_guard lock(c.dbMutex());
        auto user = person(req.matches[1].str());
        if (!user && viewer && viewer->admin()) user = c.userByName(req.matches[1].str());
        if (!user) fail(404, "not_found", "There is no such account");
        const bool everything = (viewer && (viewer->admin() || viewer->id == user->id)) ||
                                count("SELECT show_groups FROM users WHERE id = ?1", user->id) != 0;
        const std::int64_t main = mainGroup(user->id);
        auto st = c.db().prepare(std::format(
            "SELECT {}, r.name, r.rank, m.joined, r.permissions FROM group_members m JOIN groups g ON g.id = "
            "m.group_id JOIN users u "
            "ON u.id = g.owner_id LEFT JOIN users s ON s.id = g.shout_by JOIN group_roles r ON r.id = m.role_id WHERE "
            "m.user_id = ?1 AND g.hidden = 0 AND (?2 = 1 OR g.id = ?3) ORDER BY g.id = ?3 DESC, r.rank DESC, "
            "g.members DESC LIMIT 100",
            kGroupColumns));
        st.bind(1, user->id).bind(2, everything ? 1 : 0).bind(3, main);
        struct Row {
            Group group;
            std::string role;
            std::int64_t rank;
            std::int64_t joined;
            std::int64_t permissions;
        };
        std::vector<Row> rows;
        while (st.step()) {
            rows.push_back({readGroup(st), st.text(kGroupColumnCount), st.integer(kGroupColumnCount + 1),
                            st.integer(kGroupColumnCount + 2), st.integer(kGroupColumnCount + 3)});
        }
        json out = json::array();
        for (const auto& row : rows) {
            json j = groupJson(row.group, viewer, false);
            j["theirRole"] = {{"name", row.role}, {"rank", row.rank}};
            j["joined"] = row.joined;
            if (row.group.id == main) j["main"] = true;
            // Studio's Publish window offers the groups you may make games for.
            const bool self = viewer && viewer->id == user->id;
            if (self && (row.rank == kOwnerRank || (row.permissions & kGames) != 0)) j["mayMakeGames"] = true;
            out.push_back(std::move(j));
        }
        json answer = {{"groups", out}};
        if (!everything) answer["onlyMain"] = true;
        sendJson(res, 200, answer);
    }

    void create(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        c.limit("group-create:" + std::to_string(me.id), 5, 86400);
        const json body = parseBody(req);
        const std::string groupName = name(body, true);
        const std::string description =
            checkedText(body, "description", "The description", kMaxDescriptionLength, kMaxDescriptionLines, false);
        c.checkWords(description, "The description");
        const int emblem = number(body, "emblem", online::kAvatarCount).value_or(0);
        const int banner = number(body, "banner", kBannerCount).value_or(0);
        const std::string mode = joinMode(body).value_or("open");
        std::lock_guard lock(c.dbMutex());
        Database::Transaction tx(c.db());
        if (count("SELECT COUNT(*) FROM groups WHERE owner_id = ?1", me.id) >= kMaxOwned) {
            fail(409, "too_many", std::format("You can own at most {} groups", kMaxOwned));
        }
        if (groupsJoined(me.id) >= kMaxJoined) {
            fail(409, "too_many", std::format("You are in {} groups, the most there can be", kMaxJoined));
        }
        {
            auto taken = c.db().prepare("SELECT 1 FROM groups WHERE name = ?1");
            taken.bind(1, groupName);
            if (taken.step()) fail(409, "name_taken", "There is already a group with that name");
        }
        auto st = c.db().prepare("INSERT INTO groups (name, description, emblem, banner, owner_id, members, join_mode, "
                                 "created) VALUES (?1, ?2, ?3, ?4, ?5, 1, ?6, ?7)");
        st.bind(1, groupName)
            .bind(2, description)
            .bind(3, emblem)
            .bind(4, banner)
            .bind(5, me.id)
            .bind(6, mode)
            .bind(7, now());
        st.run();
        const std::int64_t id = c.db().lastInsertId();
        addStartingRoles(c.db(), id, me.id);
        note(c.db(), id, me.id, "create", groupName);
        tx.commit();
        log::info("'{}' started the group '{}' ({})", me.username, groupName, id);
        sendJson(res, 201, {{"group", groupJson(*byId(id), me, true)}});
    }

    void get(const httplib::Request& req, httplib::Response& res) {
        const auto viewer = c.currentUser(req);
        std::lock_guard lock(c.dbMutex());
        const Group group = visible(pathId(req), viewer);
        sendJson(res, 200, {{"group", groupJson(group, viewer, true)}});
    }

    // PATCH /groups/{id}: the owner renames it; roles with "edit" change the rest.
    void update(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        const json body = parseBody(req);
        const std::string newName = body.contains("name") ? name(body, true) : std::string();
        std::optional<std::string> description;
        if (body.contains("description")) {
            description =
                checkedText(body, "description", "The description", kMaxDescriptionLength, kMaxDescriptionLines, false);
            c.checkWords(*description, "The description");
        }
        const auto emblem = number(body, "emblem", online::kAvatarCount);
        const auto banner = number(body, "banner", kBannerCount);
        const auto mode = joinMode(body);
        std::lock_guard lock(c.dbMutex());
        const Group group = visible(pathId(req), me);
        const Standing mine = standing(group.id, me);
        if (!newName.empty() && newName != group.name && !mine.owner())
            fail(403, "forbidden", "Only the owner can rename the group");
        if ((description || emblem || banner || mode) && !mine.may(kEdit)) {
            fail(403, "forbidden", "Your role does not let you change the group's page");
        }
        Database::Transaction tx(c.db());
        std::vector<std::string> changed;
        const auto set = [&](const char* column, const auto& value) {
            auto st = c.db().prepare(std::format("UPDATE groups SET {} = ?1 WHERE id = ?2", column));
            st.bind(1, value).bind(2, group.id);
            st.run();
        };
        if (!newName.empty() && newName != group.name) {
            auto taken = c.db().prepare("SELECT 1 FROM groups WHERE name = ?1 AND id <> ?2");
            taken.bind(1, newName).bind(2, group.id);
            if (taken.step()) fail(409, "name_taken", "There is already a group with that name");
            set("name", newName);
            note(c.db(), group.id, me.id, "rename", newName, group.name);
        }
        if (description && *description != group.description) {
            set("description", *description);
            changed.emplace_back("description");
        }
        if (emblem && *emblem != group.emblem) {
            set("emblem", static_cast<std::int64_t>(*emblem));
            changed.emplace_back("emblem");
        }
        if (banner && *banner != group.banner) {
            set("banner", static_cast<std::int64_t>(*banner));
            changed.emplace_back("banner");
        }
        if (mode && *mode != group.joinMode) {
            set("join_mode", *mode);
            changed.emplace_back("join:" + *mode);
        }
        if (!changed.empty()) {
            std::string what;
            for (const auto& part : changed)
                what += (what.empty() ? "" : ",") + part;
            note(c.db(), group.id, me.id, "edit", "", what);
        }
        auditIfAdmin(me, mine, "edit_group", group, "");
        tx.commit();
        sendJson(res, 200, {{"group", groupJson(*byId(group.id), me, true)}});
    }

    void remove(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        std::lock_guard lock(c.dbMutex());
        const Group group = visible(pathId(req), me);
        const Standing mine = standing(group.id, me);
        if (!mine.owner()) fail(403, "forbidden", "Only the owner can delete the group");
        Database::Transaction tx(c.db());
        eraseGroup(c.db(), group.id);
        auditIfAdmin(me, mine, "delete_group", group, "");
        tx.commit();
        log::info("'{}' deleted the group '{}' ({})", me.username, group.name, group.id);
        sendJson(res, 200, json::object());
    }

    // --- members -------------------------------------------------------------------------------
    // POST /groups/{id}/members: join (open), or ask to (approval).
    void join(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        c.limit("group-join:" + std::to_string(me.id), 60, 3600);
        std::lock_guard lock(c.dbMutex());
        const Group group = visible(pathId(req), me);
        if (bannedFrom(group.id, me.id)) fail(403, "banned", "The group's managers have banned you from it");
        if (!roleOf(c.db(), group.id, me.id)) {
            if (groupsJoined(me.id) >= kMaxJoined) {
                fail(409, "too_many", std::format("You are in {} groups, the most there can be", kMaxJoined));
            }
            if (group.joinMode == "closed" && !me.admin()) fail(403, "closed", "This group is not taking new members");
            if (group.joinMode == "approval" && !me.admin()) {
                if (!hasRequested(group.id, me.id)) {
                    if (count("SELECT COUNT(*) FROM group_requests WHERE group_id = ?1", group.id) >= kMaxRequests) {
                        fail(409, "too_many", "This group has too many requests waiting; try again later");
                    }
                    auto st =
                        c.db().prepare("INSERT INTO group_requests (group_id, user_id, created) VALUES (?1, ?2, ?3)");
                    st.bind(1, group.id).bind(2, me.id).bind(3, now());
                    st.run();
                }
                sendJson(res, 202, {{"requested", true}, {"group", groupJson(group, me, true)}});
                return;
            }
            const auto role = lowestRole(c.db(), group.id);
            if (!role) fail(409, "no_roles", "This group has no role for new members");
            Database::Transaction tx(c.db());
            addMember(c.db(), group.id, me.id, role->id);
            run(c.db(), "DELETE FROM group_requests WHERE group_id = ?1 AND user_id = ?2", group.id, me.id);
            note(c.db(), group.id, me.id, "join");
            tx.commit();
        }
        sendJson(res, 200, {{"group", groupJson(*byId(group.id), me, true)}});
    }

    // GET /groups/{id}/members[?role=ID&search=NAME&offset=N]: by role, highest first.
    void members(const httplib::Request& req, httplib::Response& res) {
        const auto viewer = c.currentUser(req);
        std::int64_t role = 0;
        int offset = 0;
        try {
            if (req.has_param("role")) role = std::stoll(req.get_param_value("role"));
            if (req.has_param("offset")) offset = std::clamp(std::stoi(req.get_param_value("offset")), 0, 1000000);
        } catch (const std::exception&) {
            fail(400, "bad_request", "role and offset must be numbers");
        }
        const std::string search = req.get_param_value("search").substr(0, online::kMaxUsernameLength);
        std::lock_guard lock(c.dbMutex());
        const Group group = visible(pathId(req), viewer);
        const char* where = "m.group_id = ?1 AND u.banned = 0 AND (?2 = 0 OR r.id = ?2) AND (?3 = '' OR u.username "
                            "LIKE ?4 ESCAPE '\\')";
        const std::string prefix = [&] {
            std::string p = likePattern(search);
            return p.substr(1); // names that start with it
        }();
        auto st = c.db().prepare(std::format(
            "SELECT u.username, u.avatar, r.id, r.name, r.rank, m.joined FROM group_members m JOIN users u ON u.id = "
            "m.user_id JOIN group_roles r ON r.id = m.role_id WHERE {} ORDER BY r.rank DESC, u.username COLLATE "
            "NOCASE LIMIT ?5 OFFSET ?6",
            where));
        st.bind(1, group.id).bind(2, role).bind(3, search).bind(4, prefix).bind(5, kMembersPage).bind(6, offset);
        json out = json::array();
        while (st.step())
            out.push_back(memberJson(st));
        auto total = c.db().prepare(std::format(
            "SELECT COUNT(*) FROM group_members m JOIN users u ON u.id = m.user_id JOIN group_roles r ON r.id = "
            "m.role_id WHERE {}",
            where));
        total.bind(1, group.id).bind(2, role).bind(3, search).bind(4, prefix);
        (void)total.step();
        json answer = {{"members", out}, {"total", total.integer(0)}, {"pageSize", kMembersPage}};
        // Those who manage members also see who is banned.
        if (viewer && standing(group.id, *viewer).may(kMembers)) {
            auto bans = c.db().prepare(
                "SELECT u.username, u.avatar, b.created, COALESCE(bu.username, '') FROM group_bans b JOIN users u ON "
                "u.id = b.user_id LEFT JOIN users bu ON bu.id = b.by_id WHERE b.group_id = ?1 ORDER BY u.username "
                "COLLATE NOCASE LIMIT 1000");
            bans.bind(1, group.id);
            json banned = json::array();
            while (bans.step()) {
                banned.push_back({{"username", bans.text(0)},
                                  {"avatar", bans.integer(1)},
                                  {"created", bans.integer(2)},
                                  {"by", bans.text(3)}});
            }
            answer["banned"] = banned;
        }
        sendJson(res, 200, answer);
    }

    // DELETE /groups/{id}/members/{name}[?ban=1]: leaving, or removing (and
    // banning) someone whose role is below yours.
    void removeMember(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        const bool ban = req.get_param_value("ban") == "1";
        std::lock_guard lock(c.dbMutex());
        const Group group = visible(pathId(req), me);
        auto target = c.userByName(req.matches[2].str());
        if (!target) fail(404, "not_found", "There is no such account");
        const Standing mine = standing(group.id, me);
        const auto theirs = roleOf(c.db(), group.id, target->id);
        Database::Transaction tx(c.db());
        if (target->id == me.id) {
            if (ban) fail(400, "bad_request", "You cannot ban yourself");
            if (theirs && theirs->owner()) {
                fail(409, "owner", "Owners cannot leave: make someone else the owner first, or delete the group");
            }
            if (theirs) {
                dropMember(c.db(), group.id, me.id);
                note(c.db(), group.id, me.id, "leave");
            }
        } else {
            if (theirs && theirs->owner()) fail(403, "forbidden", "Nobody can remove the owner");
            if (!mine.may(kMembers)) fail(403, "forbidden", "Your role does not let you remove people");
            if (theirs && theirs->rank >= mine.rank()) {
                fail(403, "forbidden", "You can only remove people whose role is below yours");
            }
            if (!theirs && !ban) fail(404, "not_member", std::format("{} is not in the group", target->username));
            if (ban) {
                auto st = c.db().prepare(
                    "INSERT OR IGNORE INTO group_bans (group_id, user_id, by_id, created) VALUES (?1, ?2, ?3, ?4)");
                st.bind(1, group.id).bind(2, target->id).bind(3, me.id).bind(4, now());
                st.run();
                run(c.db(), "DELETE FROM group_requests WHERE group_id = ?1 AND user_id = ?2", group.id, target->id);
            }
            if (theirs) dropMember(c.db(), group.id, target->id);
            note(c.db(), group.id, me.id, ban ? "ban" : "remove", target->username);
            auditIfAdmin(me, mine, ban ? "group_ban" : "group_remove", group, "user " + target->username);
        }
        tx.commit();
        sendJson(res, 200, json::object());
    }

    void unban(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        std::lock_guard lock(c.dbMutex());
        const Group group = visible(pathId(req), me);
        const Standing mine = standing(group.id, me);
        if (!mine.may(kMembers)) fail(403, "forbidden", "Your role does not let you unban people");
        if (auto target = c.userByName(req.matches[2].str()); target && bannedFrom(group.id, target->id)) {
            Database::Transaction tx(c.db());
            run(c.db(), "DELETE FROM group_bans WHERE group_id = ?1 AND user_id = ?2", group.id, target->id);
            note(c.db(), group.id, me.id, "unban", target->username);
            tx.commit();
        }
        sendJson(res, 200, json::object());
    }

    // PUT /groups/{id}/members/{name}/role {roleId}: a role below yours, to
    // someone whose role is below yours (the owner gives any but the owner's).
    void setRole(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        const json body = parseBody(req);
        if (!body.contains("roleId") || !body["roleId"].is_number_integer())
            fail(400, "bad_request", "roleId must be a role's id");
        const std::int64_t roleId = body["roleId"].get<std::int64_t>();
        std::lock_guard lock(c.dbMutex());
        const Group group = visible(pathId(req), me);
        const Standing mine = standing(group.id, me);
        auto target = person(req.matches[2].str());
        if (!target) fail(404, "not_found", "There is no such account");
        const auto theirs = roleOf(c.db(), group.id, target->id);
        if (!theirs) fail(404, "not_member", std::format("{} is not in the group", target->username));
        const auto roles = rolesOf(c.db(), group.id);
        const auto wanted = std::find_if(roles.begin(), roles.end(), [&](const Role& r) { return r.id == roleId; });
        if (wanted == roles.end()) fail(404, "not_found", "The group has no such role");
        if (wanted->owner()) fail(409, "owner", "To make someone the owner, hand the group over to them");
        if (theirs->owner()) fail(409, "owner", "The owner's role changes only when the group is handed over");
        if (!mine.may(kMembers)) fail(403, "forbidden", "Your role does not let you change other people's roles");
        if (!mine.owner()) {
            if (theirs->rank >= mine.rank())
                fail(403, "forbidden", "You can only change the roles of people below you");
            if (wanted->rank >= mine.rank()) fail(403, "forbidden", "You can only give roles below your own");
        }
        if (theirs->id != wanted->id) {
            Database::Transaction tx(c.db());
            auto st = c.db().prepare("UPDATE group_members SET role_id = ?1 WHERE group_id = ?2 AND user_id = ?3");
            st.bind(1, wanted->id).bind(2, group.id).bind(3, target->id);
            st.run();
            note(c.db(), group.id, me.id, "role", target->username, theirs->name + "\n" + wanted->name);
            tell(target->id, "group_role", me.id, group.id, wanted->name);
            auditIfAdmin(me, mine, "group_role", group, std::format("{} is now {}", target->username, wanted->name));
            tx.commit();
        }
        sendJson(res, 200,
                 {{"member",
                   {{"username", target->username},
                    {"role", {{"id", wanted->id}, {"name", wanted->name}, {"rank", wanted->rank}}}}}});
    }

    // PUT /groups/{id}/owner {username}: the owner hands the group to a
    // member, and takes the highest role below the owner's.
    void handOver(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        const json body = parseBody(req);
        const std::string username = stringField(body, "username", online::kMaxUsernameLength, true, "username");
        std::lock_guard lock(c.dbMutex());
        const Group group = visible(pathId(req), me);
        const Standing mine = standing(group.id, me);
        if (!mine.owner()) fail(403, "forbidden", "Only the owner can hand the group over");
        auto target = person(username);
        if (!target) fail(404, "not_found", "There is no such account");
        if (target->id == group.ownerId) fail(409, "owner", std::format("{} already owns the group", target->username));
        if (!roleOf(c.db(), group.id, target->id)) {
            fail(404, "not_member",
                 std::format("{} is not in the group: only members can become its owner", target->username));
        }
        if (count("SELECT COUNT(*) FROM groups WHERE owner_id = ?1", target->id) >= kMaxOwned) {
            fail(409, "too_many",
                 std::format("{} already owns {} groups, the most there can be", target->username, kMaxOwned));
        }
        const auto top = ownerRole(c.db(), group.id);
        const auto next = highestRole(c.db(), group.id);
        if (!top || !next) fail(409, "no_roles", "The group's roles are missing");
        Database::Transaction tx(c.db());
        auto old = c.db().prepare("UPDATE group_members SET role_id = ?1 WHERE group_id = ?2 AND user_id = ?3");
        old.bind(1, next->id).bind(2, group.id).bind(3, group.ownerId);
        old.run();
        auto promote = c.db().prepare("UPDATE group_members SET role_id = ?1 WHERE group_id = ?2 AND user_id = ?3");
        promote.bind(1, top->id).bind(2, group.id).bind(3, target->id);
        promote.run();
        run(c.db(), "UPDATE groups SET owner_id = ?2 WHERE id = ?1", group.id, target->id);
        run(c.db(), "UPDATE games SET owner_id = ?2 WHERE group_id = ?1", group.id, target->id); // earnings follow
        note(c.db(), group.id, me.id, "owner", target->username, group.ownerName);
        tell(target->id, "group_owner", me.id, group.id);
        auditIfAdmin(me, mine, "group_owner", group, "now " + target->username);
        tx.commit();
        log::info("'{}' handed the group {} to '{}'", me.username, group.id, target->username);
        sendJson(res, 200, {{"group", groupJson(*byId(group.id), me, true)}});
    }

    // --- join requests -------------------------------------------------------------------------
    void requests(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        std::lock_guard lock(c.dbMutex());
        const Group group = visible(pathId(req), me);
        if (!standing(group.id, me).may(kAccept))
            fail(403, "forbidden", "Your role does not let you see join requests");
        auto st = c.db().prepare(
            "SELECT u.username, u.avatar, q.created FROM group_requests q JOIN users u ON u.id = q.user_id WHERE "
            "q.group_id = ?1 AND u.banned = 0 ORDER BY q.created LIMIT 500");
        st.bind(1, group.id);
        json out = json::array();
        while (st.step())
            out.push_back({{"username", st.text(0)}, {"avatar", st.integer(1)}, {"created", st.integer(2)}});
        sendJson(res, 200, {{"requests", out}});
    }

    // POST /groups/{id}/requests/{name}: accept; DELETE: decline (or take back your own).
    void answerRequest(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        const bool accept = req.method == "POST";
        std::lock_guard lock(c.dbMutex());
        const Group group = visible(pathId(req), me);
        auto target = c.userByName(req.matches[2].str());
        if (!target) fail(404, "not_found", "There is no such account");
        const Standing mine = standing(group.id, me);
        if (!mine.may(kAccept) && !(target->id == me.id && !accept)) {
            fail(403, "forbidden", "Your role does not let you answer join requests");
        }
        if (!hasRequested(group.id, target->id)) fail(404, "not_found", "There is no such request");
        Database::Transaction tx(c.db());
        run(c.db(), "DELETE FROM group_requests WHERE group_id = ?1 AND user_id = ?2", group.id, target->id);
        if (accept && !target->banned && !bannedFrom(group.id, target->id) && !roleOf(c.db(), group.id, target->id)) {
            if (groupsJoined(target->id) >= kMaxJoined) {
                fail(409, "too_many",
                     std::format("{} is in {} groups, the most there can be", target->username, kMaxJoined));
            }
            const auto role = lowestRole(c.db(), group.id);
            if (!role) fail(409, "no_roles", "This group has no role for new members");
            addMember(c.db(), group.id, target->id, role->id);
            note(c.db(), group.id, me.id, "accept", target->username);
            tell(target->id, "group_accepted", me.id, group.id);
        } else if (!accept && target->id != me.id) {
            note(c.db(), group.id, me.id, "decline", target->username);
        }
        tx.commit();
        sendJson(res, 200, json::object());
    }

    // --- roles (the owner's) -------------------------------------------------------------------
    json rolesAnswer(std::int64_t group) { return {{"roles", rolesJson(c.db(), group)}}; }

    void roles(const httplib::Request& req, httplib::Response& res) {
        const auto viewer = c.currentUser(req);
        std::lock_guard lock(c.dbMutex());
        const Group group = visible(pathId(req), viewer);
        sendJson(res, 200, rolesAnswer(group.id));
    }

    Group ownedBy(const httplib::Request& req, const User& me, Standing& mine) {
        const Group group = visible(pathId(req), me);
        mine = standing(group.id, me);
        if (!mine.owner()) fail(403, "forbidden", "Only the owner can change the group's roles");
        return group;
    }

    std::optional<Role> roleById(std::int64_t group, std::int64_t id) {
        for (auto& r : rolesOf(c.db(), group)) {
            if (r.id == id) return r;
        }
        return std::nullopt;
    }

    // POST /groups/{id}/roles {name, rank, permissions}
    void addRole(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        const json body = parseBody(req);
        const std::string newRoleName = roleName(body, true);
        const auto r = rank(body);
        if (!r) fail(400, "bad_request", "rank is required (1 to 254)");
        const std::int64_t permissions = body.contains("permissions") ? parsePermissions(body["permissions"]) : 0;
        std::lock_guard lock(c.dbMutex());
        Standing mine;
        const Group group = ownedBy(req, me, mine);
        if (count("SELECT COUNT(*) FROM group_roles WHERE group_id = ?1", group.id) >= kMaxRoles) {
            fail(409, "too_many", std::format("A group can have at most {} roles", kMaxRoles));
        }
        checkRankFree(group.id, *r, 0);
        Database::Transaction tx(c.db());
        auto st = c.db().prepare(
            "INSERT INTO group_roles (group_id, name, rank, permissions, created) VALUES (?1, ?2, ?3, ?4, ?5)");
        st.bind(1, group.id).bind(2, newRoleName).bind(3, *r).bind(4, permissions).bind(5, now());
        st.run();
        const std::int64_t id = c.db().lastInsertId();
        note(c.db(), group.id, me.id, "role_add", newRoleName, std::to_string(*r));
        auditIfAdmin(me, mine, "group_role_add", group, newRoleName);
        tx.commit();
        json answer = rolesAnswer(group.id);
        answer["role"] = id;
        sendJson(res, 201, answer);
    }

    // PATCH /groups/{id}/roles/{role} {name?, rank?, permissions?} (the
    // owner's role keeps its rank and permissions; only its name changes).
    void editRole(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        const json body = parseBody(req);
        const std::string newName = body.contains("name") ? roleName(body, true) : std::string();
        const auto newRank = rank(body);
        const std::optional<std::int64_t> permissions =
            body.contains("permissions") ? std::optional(parsePermissions(body["permissions"])) : std::nullopt;
        std::lock_guard lock(c.dbMutex());
        Standing mine;
        const Group group = ownedBy(req, me, mine);
        const auto role = roleById(group.id, pathId(req, 2));
        if (!role) fail(404, "not_found", "The group has no such role");
        if (role->owner() && (newRank || permissions)) {
            fail(409, "owner", "The owner's role always has rank 255 and every permission");
        }
        Database::Transaction tx(c.db());
        std::vector<std::string> changed;
        const auto set = [&](const char* column, const auto& value) {
            auto st = c.db().prepare(std::format("UPDATE group_roles SET {} = ?1 WHERE id = ?2", column));
            st.bind(1, value).bind(2, role->id);
            st.run();
        };
        if (!newName.empty() && newName != role->name) {
            set("name", newName);
            changed.push_back("name:" + role->name);
        }
        if (newRank && *newRank != role->rank) {
            checkRankFree(group.id, *newRank, role->id);
            set("rank", static_cast<std::int64_t>(*newRank));
            changed.push_back("rank:" + std::to_string(*newRank));
        }
        if (permissions && *permissions != role->permissions) {
            set("permissions", *permissions);
            std::string list;
            for (const auto& p : permissionList(*permissions))
                list += (list.empty() ? "" : "+") + p.get<std::string>();
            changed.push_back("permissions:" + list);
        }
        if (!changed.empty()) {
            std::string what;
            // One change a line: a role's name may hold commas, never a line break.
            for (const auto& part : changed)
                what += "\n" + part;
            note(c.db(), group.id, me.id, "role_edit", newName.empty() ? role->name : newName, what.substr(1));
            auditIfAdmin(me, mine, "group_role_edit", group, role->name);
        }
        tx.commit();
        sendJson(res, 200, rolesAnswer(group.id));
    }

    // DELETE /groups/{id}/roles/{role}: its members get the role just below
    // it (never one above). The lowest role stays: new members get it.
    void deleteRole(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        std::lock_guard lock(c.dbMutex());
        Standing mine;
        const Group group = ownedBy(req, me, mine);
        const auto role = roleById(group.id, pathId(req, 2));
        if (!role) fail(404, "not_found", "The group has no such role");
        if (role->owner()) fail(409, "owner", "The owner's role cannot be deleted");
        const auto heir = roleBelow(c.db(), group.id, role->rank);
        if (!heir) {
            fail(409, "lowest_role", "New members get the lowest role, so it stays: rename or change it instead");
        }
        Database::Transaction tx(c.db());
        run(c.db(), "UPDATE group_members SET role_id = ?2 WHERE role_id = ?1", role->id, heir->id);
        run(c.db(), "DELETE FROM group_roles WHERE id = ?1", role->id);
        note(c.db(), group.id, me.id, "role_delete", role->name, heir->name);
        auditIfAdmin(me, mine, "group_role_delete", group, role->name);
        tx.commit();
        sendJson(res, 200, rolesAnswer(group.id));
    }

    // --- the shout -----------------------------------------------------------------------------
    // PUT /groups/{id}/shout {text}: what the group says to its members (on
    // its page and their home pages); DELETE clears it.
    void shout(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        const bool clear = req.method == "DELETE";
        std::string text;
        if (!clear) {
            c.limit("group-shout:" + std::to_string(me.id), 20, 3600);
            const json body = parseBody(req);
            text = checkedText(body, "text", "The shout", kMaxShoutLength, kMaxShoutLines, true);
            if (text.empty()) fail(400, "bad_request", "Write something to shout");
            c.checkWords(text, "The shout");
        }
        std::lock_guard lock(c.dbMutex());
        const Group group = visible(pathId(req), me);
        const Standing mine = standing(group.id, me);
        if (!mine.may(kShout)) fail(403, "forbidden", "Your role does not let you post the group's shout");
        Database::Transaction tx(c.db());
        auto st = c.db().prepare("UPDATE groups SET shout = ?1, shout_by = ?2, shout_at = ?3 WHERE id = ?4");
        st.bind(1, text).bind(2, clear ? 0 : me.id).bind(3, clear ? 0 : now()).bind(4, group.id);
        st.run();
        note(c.db(), group.id, me.id, clear ? "clear_shout" : "shout", "",
             clear ? std::string() : excerpt(text, kLogExcerpt));
        auditIfAdmin(me, mine, clear ? "group_clear_shout" : "group_shout", group, "");
        tx.commit();
        sendJson(res, 200, {{"group", groupJson(*byId(group.id), me, true)}});
    }

    // --- the log -------------------------------------------------------------------------------
    // GET /groups/{id}/log[?before=ID]: what happened, newest first.
    void history(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        std::int64_t before = 0;
        try {
            if (req.has_param("before")) before = std::stoll(req.get_param_value("before"));
        } catch (const std::exception&) {
            fail(400, "bad_request", "before must be a number");
        }
        std::lock_guard lock(c.dbMutex());
        const Group group = visible(pathId(req), me);
        if (!standing(group.id, me).may(kLog)) fail(403, "forbidden", "Your role does not let you see the group's log");
        auto st = c.db().prepare(
            "SELECT l.id, l.at, COALESCE(u.username, ''), COALESCE(u.avatar, 0), l.action, l.target, l.detail FROM "
            "group_log l LEFT JOIN users u ON u.id = l.actor_id WHERE l.group_id = ?1 AND (?2 = 0 OR l.id < ?2) ORDER "
            "BY l.id DESC LIMIT ?3");
        st.bind(1, group.id).bind(2, before).bind(3, kLogPage + 1);
        json out = json::array();
        while (st.step()) {
            out.push_back({{"id", st.integer(0)},
                           {"at", st.integer(1)},
                           {"by", {{"username", st.text(2)}, {"avatar", st.integer(3)}}},
                           {"action", st.text(4)},
                           {"target", st.text(5)},
                           {"detail", st.text(6)}});
        }
        const bool more = out.size() > static_cast<std::size_t>(kLogPage);
        if (more) out.erase(out.end() - 1);
        sendJson(res, 200, {{"entries", out}, {"more", more}});
    }

    // --- reports and administrators ------------------------------------------------------------
    void report(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        c.limit("report:" + std::to_string(me.id), 10, 3600);
        const json body = parseBody(req);
        const std::string reason =
            cleanText(stringField(body, "reason", online::kMaxReportLength, true, "The reason"), "The reason");
        if (reason.empty()) fail(400, "bad_request", "Say what is wrong");
        std::lock_guard lock(c.dbMutex());
        const Group group = visible(pathId(req), me);
        // The report keeps what the group said, so the administrators see it
        // even after it changed.
        std::string kept = group.name;
        if (!group.description.empty()) kept += "\n" + group.description;
        if (!group.shout.empty()) kept += "\n" + group.shoutByName + ": " + group.shout;
        auto st = c.db().prepare("INSERT INTO content_reports (kind, target_id, community_id, author_id, excerpt, "
                                 "reporter_id, reason, created) VALUES ('group', ?1, 0, ?2, ?3, ?4, ?5, ?6)");
        st.bind(1, group.id).bind(2, group.ownerId).bind(3, kept).bind(4, me.id).bind(5, reason).bind(6, now());
        st.run();
        sendJson(res, 201, {{"report", c.db().lastInsertId()}});
    }

    void adminHide(const httplib::Request& req, httplib::Response& res) {
        const User admin = c.requireAdmin(req);
        const json body = parseBody(req);
        if (!body.contains("hidden") || !body["hidden"].is_boolean())
            fail(400, "bad_request", "hidden must be true or false");
        const std::string note = cleanText(stringField(body, "note", 500, false, "The note"), "The note");
        std::lock_guard lock(c.dbMutex());
        if (!hideGroup(c, admin, pathId(req), body["hidden"].get<bool>(), note))
            fail(404, "not_found", "There is no such group");
        sendJson(res, 200, json::object());
    }
};

} // namespace

std::int64_t groupRights(PlatformService::Context& context, std::int64_t groupId, std::int64_t userId) {
    if (groupId == 0) return 0;
    auto st = context.db().prepare("SELECT r.rank, r.permissions FROM group_members m JOIN group_roles r ON r.id = "
                                   "m.role_id JOIN groups g ON g.id = m.group_id WHERE m.group_id = ?1 AND m.user_id = "
                                   "?2 AND g.hidden = 0");
    st.bind(1, groupId).bind(2, userId);
    if (!st.step()) return 0;
    return st.integer(0) == kOwnerRank ? kAllPermissions : st.integer(1);
}

std::optional<GroupBrief> groupBrief(PlatformService::Context& context, std::int64_t groupId) {
    auto st = context.db().prepare("SELECT id, name, owner_id, hidden FROM groups WHERE id = ?1");
    st.bind(1, groupId);
    if (!st.step()) return std::nullopt;
    return GroupBrief{st.integer(0), st.text(1), st.integer(2), st.integer(3) != 0};
}

void noteGroupGame(PlatformService::Context& context, std::int64_t groupId, std::int64_t actor, bool added,
                   const std::string& title) {
    note(context.db(), groupId, actor, added ? "game" : "game_out", title);
}

nlohmann::json playerGroups(PlatformService::Context& context, std::int64_t userId, std::int64_t gameGroup) {
    Database& db = context.db();
    std::int64_t main = 0;
    bool shows = true;
    {
        auto st = db.prepare("SELECT main_group, show_groups FROM users WHERE id = ?1");
        st.bind(1, userId);
        if (st.step()) {
            main = st.integer(0);
            shows = st.integer(1) != 0;
        }
    }
    // Like their page: someone who keeps their groups to themself shows the
    // game only their main group, and the group that made the game.
    auto st = db.prepare(std::format(
        "SELECT g.id, g.name, r.name, r.rank FROM group_members m JOIN groups g ON g.id = m.group_id JOIN group_roles "
        "r "
        "ON r.id = m.role_id WHERE m.user_id = ?1 AND g.hidden = 0 AND (?2 = 1 OR g.id = ?3 OR g.id = ?4) ORDER BY "
        "g.id LIMIT {}",
        kMaxJoined));
    st.bind(1, userId).bind(2, shows ? 1 : 0).bind(3, main).bind(4, gameGroup);
    json out = json::array();
    while (st.step()) {
        out.push_back({{"id", st.integer(0)}, {"name", st.text(1)}, {"role", st.text(2)}, {"rank", st.integer(3)}});
    }
    return out;
}

void leaveAllGroups(PlatformService::Context& context, std::int64_t userId) {
    Database& db = context.db();
    std::vector<std::int64_t> owned;
    {
        auto st = db.prepare("SELECT id FROM groups WHERE owner_id = ?1");
        st.bind(1, userId);
        while (st.step())
            owned.push_back(st.integer(0));
    }
    for (const std::int64_t id : owned) {
        // The member with the highest role takes over (the longest-serving of them).
        auto next =
            db.prepare("SELECT m.user_id FROM group_members m JOIN users u ON u.id = m.user_id JOIN group_roles "
                       "r ON r.id = m.role_id WHERE m.group_id = ?1 AND m.user_id <> ?2 AND u.banned = 0 AND "
                       "u.deleted = 0 ORDER BY r.rank DESC, m.joined, m.user_id LIMIT 1");
        next.bind(1, id).bind(2, userId);
        if (next.step()) {
            const std::int64_t heir = next.integer(0);
            const auto top = ownerRole(db, id);
            run(db, "UPDATE groups SET owner_id = ?2 WHERE id = ?1", id, heir);
            run(db, "UPDATE games SET owner_id = ?2 WHERE group_id = ?1", id, heir);
            if (top) {
                auto st = db.prepare("UPDATE group_members SET role_id = ?1 WHERE group_id = ?2 AND user_id = ?3");
                st.bind(1, top->id).bind(2, id).bind(3, heir);
                st.run();
            }
            auto name = db.prepare("SELECT username FROM users WHERE id = ?1");
            name.bind(1, heir);
            note(db, id, heir, "inherit", name.step() ? name.text(0) : std::string());
        } else {
            eraseGroup(db, id);
        }
    }
    std::vector<std::int64_t> joined;
    {
        auto st = db.prepare("SELECT group_id FROM group_members WHERE user_id = ?1");
        st.bind(1, userId);
        while (st.step())
            joined.push_back(st.integer(0));
    }
    run(db, "DELETE FROM group_members WHERE user_id = ?1", userId);
    run(db, "DELETE FROM group_requests WHERE user_id = ?1", userId);
    run(db, "DELETE FROM group_bans WHERE user_id = ?1", userId);
    run(db, "UPDATE groups SET shout = '', shout_by = 0, shout_at = 0 WHERE shout_by = ?1", userId);
    run(db, "UPDATE users SET main_group = 0 WHERE id = ?1", userId);
    for (const std::int64_t id : joined)
        recount(db, id);
}

bool hideGroup(PlatformService::Context& context, const service::User& admin, std::int64_t groupId, bool hidden,
               const std::string& note) {
    auto st = context.db().prepare("SELECT name FROM groups WHERE id = ?1");
    st.bind(1, groupId);
    if (!st.step()) return false;
    const std::string name = st.text(0);
    auto set = context.db().prepare("UPDATE groups SET hidden = ?1, hidden_note = ?2 WHERE id = ?3");
    set.bind(1, hidden ? 1 : 0).bind(2, hidden ? note : std::string()).bind(3, groupId);
    set.run();
    context.audit(admin, hidden ? "hide_group" : "unhide_group", std::format("group {} '{}'", groupId, name), note);
    return true;
}

bool inGroup(PlatformService::Context& context, std::int64_t groupId, std::int64_t userId) {
    auto st = context.db().prepare("SELECT 1 FROM group_members m JOIN groups g ON g.id = m.group_id WHERE "
                                   "m.group_id = ?1 AND m.user_id = ?2 AND g.hidden = 0");
    st.bind(1, groupId).bind(2, userId);
    return st.step();
}

nlohmann::json mainGroupOf(PlatformService::Context& context, std::int64_t userId) {
    auto st = context.db().prepare(
        "SELECT g.id, g.name, g.emblem, g.banner, r.name, r.rank FROM users me JOIN groups g ON g.id = me.main_group "
        "JOIN group_members m ON m.group_id = g.id AND m.user_id = me.id JOIN group_roles r ON r.id = m.role_id "
        "WHERE me.id = ?1 AND g.hidden = 0");
    st.bind(1, userId);
    if (!st.step()) return nullptr;
    return {{"id", st.integer(0)},
            {"name", st.text(1)},
            {"emblem", st.integer(2)},
            {"banner", st.integer(3)},
            {"role", {{"name", st.text(4)}, {"rank", st.integer(5)}}}};
}

nlohmann::json groupShouts(PlatformService::Context& context, std::int64_t userId) {
    auto st = context.db().prepare(std::format(
        "SELECT g.id, g.name, g.emblem, g.shout, s.username, s.avatar, g.shout_at FROM group_members m JOIN groups g "
        "ON g.id = m.group_id JOIN users s ON s.id = g.shout_by WHERE m.user_id = ?1 AND g.hidden = 0 AND g.shout <> "
        "'' AND g.shout_at >= ?2 AND s.banned = 0 AND {} ORDER BY g.shout_at DESC LIMIT ?3",
        notBlocked(1, "g.shout_by")));
    st.bind(1, userId).bind(2, now() - kShoutSeconds).bind(3, kHomeShouts);
    json out = json::array();
    while (st.step()) {
        out.push_back({{"group", {{"id", st.integer(0)}, {"name", st.text(1)}, {"emblem", st.integer(2)}}},
                       {"text", st.text(3)},
                       {"by", {{"username", st.text(4)}, {"avatar", st.integer(5)}}},
                       {"at", st.integer(6)}});
    }
    return out;
}

void startExampleGroup(PlatformService::Context& context, std::int64_t owner, std::int64_t game) {
    try {
        std::lock_guard lock(context.dbMutex());
        Database& db = context.db();
        Database::Transaction tx(db);
        const std::int64_t at = now();
        auto st =
            db.prepare("INSERT INTO groups (name, description, emblem, banner, owner_id, members, join_mode, "
                       "shout, shout_by, shout_at, created) VALUES (?1, ?2, 9, 5, ?3, 1, 'open', ?4, ?3, ?5, ?5)");
        st.bind(1, "Project Pixel Makers")
            .bind(2, "A group for everyone who makes games with Project Pixel. Join to see the shout on your home "
                     "page; the roles show what a group can have: an owner, admins, testers and members.")
            .bind(3, owner)
            .bind(4, "Welcome, makers! Try the example games, then show what you made in #communities.")
            .bind(5, at);
        st.run();
        const std::int64_t id = db.lastInsertId();
        addStartingRoles(db, id, owner);
        auto tester = db.prepare(
            "INSERT INTO group_roles (group_id, name, rank, permissions, created) VALUES (?1, 'Tester', 50, ?2, ?3)");
        tester.bind(1, id).bind(2, kShout).bind(3, at);
        tester.run();
        note(db, id, owner, "create", "Project Pixel Makers");
        // Its main group: the examples' page shows how a main group looks.
        run(db, "UPDATE users SET main_group = ?1 WHERE id = ?2", id, owner);
        // A game of the group (its scripts greet the group's members, ADR 0078).
        if (game != 0) {
            run(db, "UPDATE games SET group_id = ?1 WHERE id = ?2", id, game);
            auto title = db.prepare("SELECT title FROM games WHERE id = ?1");
            title.bind(1, game);
            note(db, id, owner, "game", title.step() ? title.text(0) : std::string());
        }
        tx.commit();
        log::info("Started the example group {}", id);
    } catch (const HttpError& e) {
        log::warn("Could not start the example group: {}", e.message);
    } catch (const std::exception& e) {
        log::warn("Could not start the example group: {}", e.what());
    }
}

void registerGroupRoutes(httplib::Server& http, PlatformService::Context& context) {
    auto groups = std::make_shared<Groups>(context);
    const auto bind = [&context, groups](void (Groups::*fn)(const httplib::Request&, httplib::Response&)) {
        return context.wrap(
            [groups, fn](const httplib::Request& req, httplib::Response& res) { ((*groups).*fn)(req, res); });
    };
    constexpr const char* kId = R"((\d{1,18}))";
    constexpr const char* kName = "([A-Za-z0-9_]{1,32})";
    http.Get("/api/v1/groups", bind(&Groups::list));
    http.Post("/api/v1/groups", bind(&Groups::create));
    http.Get(std::format("/api/v1/groups/{}", kId), bind(&Groups::get));
    http.Patch(std::format("/api/v1/groups/{}", kId), bind(&Groups::update));
    http.Delete(std::format("/api/v1/groups/{}", kId), bind(&Groups::remove));
    http.Post(std::format("/api/v1/groups/{}/members", kId), bind(&Groups::join));
    http.Get(std::format("/api/v1/groups/{}/members", kId), bind(&Groups::members));
    http.Delete(std::format("/api/v1/groups/{}/members/{}", kId, kName), bind(&Groups::removeMember));
    http.Put(std::format("/api/v1/groups/{}/members/{}/role", kId, kName), bind(&Groups::setRole));
    http.Put(std::format("/api/v1/groups/{}/owner", kId), bind(&Groups::handOver));
    http.Delete(std::format("/api/v1/groups/{}/bans/{}", kId, kName), bind(&Groups::unban));
    http.Get(std::format("/api/v1/groups/{}/requests", kId), bind(&Groups::requests));
    http.Post(std::format("/api/v1/groups/{}/requests/{}", kId, kName), bind(&Groups::answerRequest));
    http.Delete(std::format("/api/v1/groups/{}/requests/{}", kId, kName), bind(&Groups::answerRequest));
    http.Get(std::format("/api/v1/groups/{}/roles", kId), bind(&Groups::roles));
    http.Post(std::format("/api/v1/groups/{}/roles", kId), bind(&Groups::addRole));
    http.Patch(std::format("/api/v1/groups/{}/roles/{}", kId, kId), bind(&Groups::editRole));
    http.Delete(std::format("/api/v1/groups/{}/roles/{}", kId, kId), bind(&Groups::deleteRole));
    http.Put(std::format("/api/v1/groups/{}/shout", kId), bind(&Groups::shout));
    http.Delete(std::format("/api/v1/groups/{}/shout", kId), bind(&Groups::shout));
    http.Get(std::format("/api/v1/groups/{}/log", kId), bind(&Groups::history));
    http.Post(std::format("/api/v1/groups/{}/reports", kId), bind(&Groups::report));
    http.Get(std::format("/api/v1/users/{}/groups", kName), bind(&Groups::ofPerson));
    http.Post(std::format("/api/v1/admin/groups/{}/hide", kId), bind(&Groups::adminHide));
}

} // namespace px::platform
