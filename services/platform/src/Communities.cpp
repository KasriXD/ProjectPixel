// Communities (docs/website.md#communities): groups that people start and
// join, with a wall of posts. The person who starts one owns it and can make
// members moderators; owners and moderators remove posts and members and can
// ban people from the community. Anyone can report a post or a community to
// the platform's administrators, who can remove it and ban its author.
//
// What other people write is shown as text only (the page never parses it as
// HTML), goes through the word list (TextFilter.hpp) and is hidden between
// people who blocked each other.
#include "Communities.hpp"

#include "ServiceContext.hpp"

#include <algorithm>
#include <memory>

namespace px::platform {

namespace {

constexpr std::size_t kMinNameLength = 3;     // characters
constexpr std::size_t kMaxNameLength = 40;
constexpr std::size_t kMaxDescriptionLength = 500;
constexpr std::size_t kMaxDescriptionLines = 10;
constexpr std::size_t kMaxPostLength = 1000;
constexpr std::size_t kMaxPostLines = 20;
constexpr std::int64_t kMaxOwned = 5;          // communities one account can own
constexpr std::int64_t kMaxJoined = 100;       // communities one account can be in
constexpr int kMaxPostsPerPage = 50;

// Characters, not bytes (UTF-8 continuation bytes are 10xxxxxx).
std::size_t characters(std::string_view text) {
    return static_cast<std::size_t>(
        std::count_if(text.begin(), text.end(), [](char ch) { return (static_cast<unsigned char>(ch) & 0xC0) != 0x80; }));
}

std::string checkedText(const json& body, const char* field, const char* label, std::size_t maxLength, std::size_t maxLines,
                        bool required) {
    std::string text = cleanText(stringField(body, field, maxLength * 4, required, label), label);
    // Trim blank lines and spaces at both ends.
    const auto first = text.find_first_not_of(" \n");
    if (first == std::string::npos) return {};
    text = text.substr(first, text.find_last_not_of(" \n") - first + 1);
    if (characters(text) > maxLength) fail(400, "bad_request", std::format("{} is longer than {} characters", label, maxLength));
    if (static_cast<std::size_t>(std::count(text.begin(), text.end(), '\n')) >= maxLines) {
        fail(400, "bad_request", std::format("{} may have at most {} lines", label, maxLines));
    }
    return text;
}

// A person's place in a community (ordered: owners can do what moderators can).
enum class Rank { None, Member, Moderator, Owner };

Rank parseRole(std::string_view s) {
    if (s == "owner") return Rank::Owner;
    if (s == "moderator") return Rank::Moderator;
    if (s == "member") return Rank::Member;
    return Rank::None;
}

const char* roleName(Rank r) {
    switch (r) {
        case Rank::Owner: return "owner";
        case Rank::Moderator: return "moderator";
        case Rank::Member: return "member";
        case Rank::None: break;
    }
    return "";
}

struct Community {
    std::int64_t id = 0;
    std::string name;
    std::string description;
    int emblem = 0;
    std::int64_t ownerId = 0;
    std::string ownerName;
    int ownerAvatar = 0;
    std::int64_t members = 0;
    bool hidden = false;
    std::string hiddenNote;
    std::int64_t created = 0;
    std::int64_t lastPost = 0;
};

constexpr const char* kCommunityColumns =
    "c.id, c.name, c.description, c.emblem, c.owner_id, u.username, u.avatar, c.members, c.hidden, c.hidden_note, "
    "c.created, c.last_post";

Community readCommunity(const Statement& st) {
    Community c;
    c.id = st.integer(0);
    c.name = st.text(1);
    c.description = st.text(2);
    c.emblem = static_cast<int>(st.integer(3));
    c.ownerId = st.integer(4);
    c.ownerName = st.text(5);
    c.ownerAvatar = static_cast<int>(st.integer(6));
    c.members = st.integer(7);
    c.hidden = st.integer(8) != 0;
    c.hiddenNote = st.text(9);
    c.created = st.integer(10);
    c.lastPost = st.integer(11);
    return c;
}

struct Communities {
    PlatformService::Context& c;

    explicit Communities(PlatformService::Context& context) : c(context) {}

    // --- lookups (with the database locked) ----------------------------------------------------
    std::optional<Community> byId(std::int64_t id) {
        auto st = c.db().prepare(
            std::format("SELECT {} FROM communities c JOIN users u ON u.id = c.owner_id WHERE c.id = ?1", kCommunityColumns));
        st.bind(1, id);
        if (!st.step()) return std::nullopt;
        return readCommunity(st);
    }

    // A community `viewer` may see: hidden ones only for administrators.
    Community visible(std::int64_t id, const std::optional<User>& viewer) {
        auto community = byId(id);
        if (!community || (community->hidden && !(viewer && viewer->admin()))) {
            fail(404, "not_found", "There is no such community");
        }
        return *community;
    }

    Rank roleOf(std::int64_t community, std::int64_t user) {
        auto st = c.db().prepare("SELECT role FROM community_members WHERE community_id = ?1 AND user_id = ?2");
        st.bind(1, community).bind(2, user);
        return st.step() ? parseRole(st.text(0)) : Rank::None;
    }

    bool bannedFrom(std::int64_t community, std::int64_t user) {
        auto st = c.db().prepare("SELECT 1 FROM community_bans WHERE community_id = ?1 AND user_id = ?2");
        st.bind(1, community).bind(2, user);
        return st.step();
    }

    std::int64_t count(const char* sql, std::int64_t id) {
        auto st = c.db().prepare(sql);
        st.bind(1, id);
        (void)st.step();
        return st.integer(0);
    }

    void recount(std::int64_t community) {
        auto st = c.db().prepare(
            "UPDATE communities SET members = (SELECT COUNT(*) FROM community_members WHERE community_id = ?1) WHERE id = ?1");
        st.bind(1, community);
        st.run();
    }

    json communityJson(const Community& community, const std::optional<User>& viewer) {
        json j = {{"id", community.id},
                  {"name", community.name},
                  {"description", community.description},
                  {"emblem", community.emblem},
                  {"owner", {{"username", community.ownerName}, {"avatar", community.ownerAvatar}}},
                  {"members", community.members},
                  {"created", community.created},
                  {"lastPost", community.lastPost}};
        if (viewer) {
            j["role"] = roleName(roleOf(community.id, viewer->id));
            if (bannedFrom(community.id, viewer->id)) j["banned"] = true;
            if (viewer->admin() || viewer->id == community.ownerId) {
                if (community.hidden) j["hidden"] = true;
                if (!community.hiddenNote.empty()) j["moderationNote"] = community.hiddenNote;
            }
        }
        return j;
    }

    // A user by name who other people may see (with the database locked).
    std::optional<User> person(std::string_view name) {
        auto user = c.userByName(name);
        if (!user || user->banned) return std::nullopt;
        return user;
    }

    std::string name(const json& body, bool required) {
        std::string name = cleanLine(stringField(body, "name", kMaxNameLength * 4, required, "The name"), "The name");
        if (!required && name.empty()) return name;
        const std::size_t n = characters(name);
        if (n < kMinNameLength || n > kMaxNameLength) {
            fail(400, "bad_request", std::format("Community names are {} to {} characters", kMinNameLength, kMaxNameLength));
        }
        c.checkWords(name, "The name");
        return name;
    }

    std::optional<int> emblem(const json& body) {
        if (!body.contains("emblem")) return std::nullopt;
        if (!body["emblem"].is_number_integer()) fail(400, "bad_request", "emblem must be a number");
        const int e = body["emblem"].get<int>();
        if (e < 0 || e >= online::kAvatarCount) fail(400, "bad_request", std::format("emblem must be 0 to {}", online::kAvatarCount - 1));
        return e;
    }

    // --- communities ---------------------------------------------------------------------------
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
        const char* order = sort == "new" ? "c.created DESC, c.id DESC" : sort == "active" ? "c.last_post DESC, c.members DESC"
                                                                                : "c.members DESC, c.last_post DESC";
        const bool admin = viewer && viewer->admin();
        std::lock_guard lock(c.dbMutex());
        auto st = c.db().prepare(std::format(
            "SELECT {} FROM communities c JOIN users u ON u.id = c.owner_id WHERE (?1 = 1 OR c.hidden = 0) AND "
            "(?2 = '' OR c.name LIKE ?3 ESCAPE '\\' OR c.description LIKE ?3 ESCAPE '\\') ORDER BY {} LIMIT ?4 OFFSET ?5",
            kCommunityColumns, order));
        st.bind(1, admin ? 1 : 0).bind(2, search).bind(3, likePattern(search)).bind(4, limit).bind(5, offset);
        std::vector<Community> rows;
        while (st.step()) rows.push_back(readCommunity(st));
        json out = json::array();
        for (const auto& row : rows) out.push_back(communityJson(row, viewer));
        sendJson(res, 200, {{"communities", out}});
    }

    void ofPerson(const httplib::Request& req, httplib::Response& res) {
        const auto viewer = c.currentUser(req);
        std::lock_guard lock(c.dbMutex());
        auto user = person(req.matches[1].str());
        if (!user && !(viewer && viewer->admin())) fail(404, "not_found", "There is no such account");
        if (!user) user = c.userByName(req.matches[1].str());
        if (!user) fail(404, "not_found", "There is no such account");
        auto st = c.db().prepare(std::format(
            "SELECT {}, m.role FROM community_members m JOIN communities c ON c.id = m.community_id JOIN users u ON "
            "u.id = c.owner_id WHERE m.user_id = ?1 AND c.hidden = 0 ORDER BY c.members DESC LIMIT 100",
            kCommunityColumns));
        st.bind(1, user->id);
        std::vector<std::pair<Community, std::string>> rows;
        while (st.step()) rows.emplace_back(readCommunity(st), st.text(12));
        json out = json::array();
        for (const auto& [row, role] : rows) {
            json j = communityJson(row, viewer);
            j["theirRole"] = role;
            out.push_back(std::move(j));
        }
        sendJson(res, 200, {{"communities", out}});
    }

    void create(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        c.limit("community-create:" + std::to_string(me.id), 5, 86400);
        const json body = parseBody(req);
        const std::string communityName = name(body, true);
        const std::string description =
            checkedText(body, "description", "The description", kMaxDescriptionLength, kMaxDescriptionLines, false);
        c.checkWords(description, "The description");
        const int e = emblem(body).value_or(0);
        std::lock_guard lock(c.dbMutex());
        Database::Transaction tx(c.db());
        if (count("SELECT COUNT(*) FROM communities WHERE owner_id = ?1", me.id) >= kMaxOwned) {
            fail(409, "too_many", std::format("You can own at most {} communities", kMaxOwned));
        }
        if (count("SELECT COUNT(*) FROM community_members WHERE user_id = ?1", me.id) >= kMaxJoined) {
            fail(409, "too_many", std::format("You are in {} communities, the most there can be", kMaxJoined));
        }
        {
            auto taken = c.db().prepare("SELECT 1 FROM communities WHERE name = ?1");
            taken.bind(1, communityName);
            if (taken.step()) fail(409, "name_taken", "There is already a community with that name");
        }
        auto st = c.db().prepare(
            "INSERT INTO communities (name, description, emblem, owner_id, members, created) VALUES (?1, ?2, ?3, ?4, 1, ?5)");
        st.bind(1, communityName).bind(2, description).bind(3, e).bind(4, me.id).bind(5, now());
        st.run();
        const std::int64_t id = c.db().lastInsertId();
        auto member = c.db().prepare(
            "INSERT INTO community_members (community_id, user_id, role, joined) VALUES (?1, ?2, 'owner', ?3)");
        member.bind(1, id).bind(2, me.id).bind(3, now());
        member.run();
        tx.commit();
        log::info("'{}' started the community '{}' ({})", me.username, communityName, id);
        sendJson(res, 201, {{"community", communityJson(*byId(id), me)}});
    }

    void get(const httplib::Request& req, httplib::Response& res) {
        const auto viewer = c.currentUser(req);
        std::lock_guard lock(c.dbMutex());
        const Community community = visible(pathId(req), viewer);
        sendJson(res, 200, {{"community", communityJson(community, viewer)}});
    }

    void update(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        const json body = parseBody(req);
        const std::string newName = body.contains("name") ? name(body, true) : std::string();
        std::optional<std::string> description;
        if (body.contains("description")) {
            description = checkedText(body, "description", "The description", kMaxDescriptionLength, kMaxDescriptionLines, false);
            c.checkWords(*description, "The description");
        }
        const auto e = emblem(body);
        std::lock_guard lock(c.dbMutex());
        const Community community = visible(pathId(req), me);
        if (community.ownerId != me.id && !me.admin()) fail(403, "forbidden", "Only the owner can change the community");
        Database::Transaction tx(c.db());
        if (!newName.empty() && newName != community.name) {
            auto taken = c.db().prepare("SELECT 1 FROM communities WHERE name = ?1 AND id <> ?2");
            taken.bind(1, newName).bind(2, community.id);
            if (taken.step()) fail(409, "name_taken", "There is already a community with that name");
            auto st = c.db().prepare("UPDATE communities SET name = ?1 WHERE id = ?2");
            st.bind(1, newName).bind(2, community.id);
            st.run();
        }
        if (description) {
            auto st = c.db().prepare("UPDATE communities SET description = ?1 WHERE id = ?2");
            st.bind(1, *description).bind(2, community.id);
            st.run();
        }
        if (e) {
            auto st = c.db().prepare("UPDATE communities SET emblem = ?1 WHERE id = ?2");
            st.bind(1, *e).bind(2, community.id);
            st.run();
        }
        if (community.ownerId != me.id) c.audit(me, "edit_community", std::format("community {} '{}'", community.id, community.name), "");
        tx.commit();
        sendJson(res, 200, {{"community", communityJson(*byId(community.id), me)}});
    }

    // Removes a community and everything in it (with the database locked, in a transaction).
    void erase(std::int64_t id) {
        for (const char* sql : {"DELETE FROM posts WHERE community_id = ?1", "DELETE FROM community_members WHERE community_id = ?1",
                                "DELETE FROM community_bans WHERE community_id = ?1", "DELETE FROM communities WHERE id = ?1"}) {
            auto st = c.db().prepare(sql);
            st.bind(1, id);
            st.run();
        }
    }

    void remove(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        std::lock_guard lock(c.dbMutex());
        const Community community = visible(pathId(req), me);
        if (community.ownerId != me.id && !me.admin()) fail(403, "forbidden", "Only the owner can delete the community");
        Database::Transaction tx(c.db());
        erase(community.id);
        c.audit(me, "delete_community", std::format("community {} '{}'", community.id, community.name), "");
        tx.commit();
        sendJson(res, 200, json::object());
    }

    // --- members -------------------------------------------------------------------------------
    void join(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        c.limit("community-join:" + std::to_string(me.id), 60, 3600);
        std::lock_guard lock(c.dbMutex());
        const Community community = visible(pathId(req), me);
        if (bannedFrom(community.id, me.id)) fail(403, "banned", "The community's moderators have banned you from it");
        if (roleOf(community.id, me.id) == Rank::None) {
            if (count("SELECT COUNT(*) FROM community_members WHERE user_id = ?1", me.id) >= kMaxJoined) {
                fail(409, "too_many", std::format("You are in {} communities, the most there can be", kMaxJoined));
            }
            Database::Transaction tx(c.db());
            auto st = c.db().prepare(
                "INSERT INTO community_members (community_id, user_id, role, joined) VALUES (?1, ?2, 'member', ?3)");
            st.bind(1, community.id).bind(2, me.id).bind(3, now());
            st.run();
            recount(community.id);
            tx.commit();
        }
        sendJson(res, 200, {{"community", communityJson(*byId(community.id), me)}});
    }

    void members(const httplib::Request& req, httplib::Response& res) {
        const auto viewer = c.currentUser(req);
        std::lock_guard lock(c.dbMutex());
        const Community community = visible(pathId(req), viewer);
        auto st = c.db().prepare(
            "SELECT u.username, u.avatar, m.role, m.joined FROM community_members m JOIN users u ON u.id = m.user_id "
            "WHERE m.community_id = ?1 AND u.banned = 0 ORDER BY CASE m.role WHEN 'owner' THEN 0 WHEN 'moderator' THEN 1 "
            "ELSE 2 END, u.username COLLATE NOCASE LIMIT 1000");
        st.bind(1, community.id);
        json out = json::array();
        while (st.step()) {
            out.push_back({{"username", st.text(0)}, {"avatar", st.integer(1)}, {"role", st.text(2)}, {"joined", st.integer(3)}});
        }
        json answer = {{"members", out}};
        // Moderators also see who is banned.
        if (viewer && (viewer->admin() || roleOf(community.id, viewer->id) >= Rank::Moderator)) {
            auto bans = c.db().prepare(
                "SELECT u.username, u.avatar, b.created FROM community_bans b JOIN users u ON u.id = b.user_id "
                "WHERE b.community_id = ?1 ORDER BY u.username COLLATE NOCASE");
            bans.bind(1, community.id);
            json banned = json::array();
            while (bans.step()) banned.push_back({{"username", bans.text(0)}, {"avatar", bans.integer(1)}, {"created", bans.integer(2)}});
            answer["banned"] = banned;
        }
        sendJson(res, 200, answer);
    }

    // DELETE /communities/{id}/members/{name}[?ban=1]: leaving, or removing
    // someone (owners remove anyone, moderators members).
    void removeMember(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        const bool ban = req.get_param_value("ban") == "1";
        std::lock_guard lock(c.dbMutex());
        const Community community = visible(pathId(req), me);
        auto target = c.userByName(req.matches[2].str());
        if (!target) fail(404, "not_found", "There is no such account");
        const Rank mine = me.admin() ? Rank::Owner : roleOf(community.id, me.id);
        const Rank theirs = roleOf(community.id, target->id);
        Database::Transaction tx(c.db());
        if (target->id == me.id) {
            if (ban) fail(400, "bad_request", "You cannot ban yourself");
            if (theirs == Rank::Owner) {
                fail(409, "owner", "Owners cannot leave: make someone else the owner first, or delete the community");
            }
        } else {
            if (theirs == Rank::Owner) fail(403, "forbidden", "Nobody can remove the owner");
            const bool allowed = mine == Rank::Owner || (mine == Rank::Moderator && theirs <= Rank::Member);
            if (!allowed) fail(403, "forbidden", "Only the owner and moderators can remove people");
            if (ban) {
                auto st = c.db().prepare(
                    "INSERT OR IGNORE INTO community_bans (community_id, user_id, by_id, created) VALUES (?1, ?2, ?3, ?4)");
                st.bind(1, community.id).bind(2, target->id).bind(3, me.id).bind(4, now());
                st.run();
            }
            log::info("'{}' removed '{}' from community {}{}", me.username, target->username, community.id, ban ? " and banned them" : "");
            if (me.admin() && roleOf(community.id, me.id) < Rank::Moderator) {
                c.audit(me, ban ? "community_ban" : "community_remove", "user " + target->username,
                        std::format("community {}", community.id));
            }
        }
        auto st = c.db().prepare("DELETE FROM community_members WHERE community_id = ?1 AND user_id = ?2");
        st.bind(1, community.id).bind(2, target->id);
        st.run();
        recount(community.id);
        tx.commit();
        sendJson(res, 200, json::object());
    }

    void unban(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        std::lock_guard lock(c.dbMutex());
        const Community community = visible(pathId(req), me);
        if (!me.admin() && roleOf(community.id, me.id) < Rank::Moderator) {
            fail(403, "forbidden", "Only the owner and moderators can do this");
        }
        if (auto target = c.userByName(req.matches[2].str())) {
            auto st = c.db().prepare("DELETE FROM community_bans WHERE community_id = ?1 AND user_id = ?2");
            st.bind(1, community.id).bind(2, target->id);
            st.run();
        }
        sendJson(res, 200, json::object());
    }

    // PUT /communities/{id}/members/{name}/role {role}: the owner makes
    // members moderators (and back), or hands the community over.
    void setRole(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        const json body = parseBody(req);
        const Rank role = parseRole(stringField(body, "role", 20, true, "role"));
        if (role == Rank::None) fail(400, "bad_request", "role is \"member\", \"moderator\" or \"owner\"");
        std::lock_guard lock(c.dbMutex());
        const Community community = visible(pathId(req), me);
        if (community.ownerId != me.id && !me.admin()) fail(403, "forbidden", "Only the owner can change roles");
        auto target = person(req.matches[2].str());
        if (!target) fail(404, "not_found", "There is no such account");
        const Rank theirs = roleOf(community.id, target->id);
        if (theirs == Rank::None) fail(404, "not_member", std::format("{} is not a member", target->username));
        if (theirs == Rank::Owner) fail(409, "owner", "Make someone else the owner instead");
        Database::Transaction tx(c.db());
        auto st = c.db().prepare("UPDATE community_members SET role = ?1 WHERE community_id = ?2 AND user_id = ?3");
        st.bind(1, roleName(role)).bind(2, community.id).bind(3, target->id);
        st.run();
        if (role == Rank::Owner) {
            auto old = c.db().prepare("UPDATE community_members SET role = 'moderator' WHERE community_id = ?1 AND user_id = ?2");
            old.bind(1, community.id).bind(2, community.ownerId);
            old.run();
            auto owner = c.db().prepare("UPDATE communities SET owner_id = ?1 WHERE id = ?2");
            owner.bind(1, target->id).bind(2, community.id);
            owner.run();
            if (community.ownerId != me.id) {
                c.audit(me, "community_owner", std::format("community {}", community.id), "now " + target->username);
            }
        }
        tx.commit();
        sendJson(res, 200, {{"community", communityJson(*byId(community.id), me)}});
    }

    // --- posts ---------------------------------------------------------------------------------
    void posts(const httplib::Request& req, httplib::Response& res) {
        const auto viewer = c.currentUser(req);
        std::int64_t before = 0;
        int limit = 30;
        try {
            if (req.has_param("before")) before = std::stoll(req.get_param_value("before"));
            if (req.has_param("limit")) limit = std::clamp(std::stoi(req.get_param_value("limit")), 1, kMaxPostsPerPage);
        } catch (const std::exception&) {
            fail(400, "bad_request", "before and limit must be numbers");
        }
        std::lock_guard lock(c.dbMutex());
        const Community community = visible(pathId(req), viewer);
        const Rank mine = !viewer ? Rank::None : viewer->admin() ? Rank::Owner : roleOf(community.id, viewer->id);
        // Nothing between people who blocked each other (either way).
        auto st = c.db().prepare(
            "SELECT p.id, u.username, u.avatar, p.body, p.created, p.author_id FROM posts p JOIN users u ON u.id = p.author_id "
            "WHERE p.community_id = ?1 AND u.banned = 0 AND (?2 = 0 OR p.id < ?2) AND NOT EXISTS (SELECT 1 FROM blocks b "
            "WHERE (b.user_id = ?3 AND b.blocked_id = p.author_id) OR (b.user_id = p.author_id AND b.blocked_id = ?3)) "
            "ORDER BY p.id DESC LIMIT ?4");
        st.bind(1, community.id).bind(2, before).bind(3, viewer ? viewer->id : std::int64_t{-1}).bind(4, limit + 1);
        json out = json::array();
        bool more = false;
        while (st.step()) {
            if (static_cast<int>(out.size()) == limit) {
                more = true; // the one past the page
                break;
            }
            const bool mineToo = viewer && st.integer(5) == viewer->id;
            const std::string authorRole = roleName(roleOf(community.id, st.integer(5)));
            out.push_back({{"id", st.integer(0)},
                           {"author", {{"username", st.text(1)}, {"avatar", st.integer(2)}, {"role", authorRole}}},
                           {"body", st.text(3)},
                           {"created", st.integer(4)},
                           {"canDelete", mineToo || mine >= Rank::Moderator}});
        }
        sendJson(res, 200, {{"posts", out}, {"more", more}});
    }

    void post(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        c.limit("post:" + std::to_string(me.id), 20, 600);
        const json body = parseBody(req);
        const std::string text = checkedText(body, "body", "The post", kMaxPostLength, kMaxPostLines, true);
        if (text.empty()) fail(400, "bad_request", "Write something first");
        c.checkWords(text, "The post");
        std::lock_guard lock(c.dbMutex());
        const Community community = visible(pathId(req), me);
        if (bannedFrom(community.id, me.id)) fail(403, "banned", "The community's moderators have banned you from it");
        if (roleOf(community.id, me.id) == Rank::None) fail(403, "not_member", "Join the community to post in it");
        Database::Transaction tx(c.db());
        auto st = c.db().prepare("INSERT INTO posts (community_id, author_id, body, created) VALUES (?1, ?2, ?3, ?4)");
        st.bind(1, community.id).bind(2, me.id).bind(3, text).bind(4, now());
        st.run();
        const std::int64_t id = c.db().lastInsertId();
        auto touch = c.db().prepare("UPDATE communities SET last_post = ?1 WHERE id = ?2");
        touch.bind(1, now()).bind(2, community.id);
        touch.run();
        tx.commit();
        sendJson(res, 201, {{"post", {{"id", id}, {"body", text}, {"created", now()}}}});
    }

    void deletePost(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        std::lock_guard lock(c.dbMutex());
        const Community community = visible(pathId(req), me);
        auto st = c.db().prepare("SELECT author_id FROM posts WHERE id = ?1 AND community_id = ?2");
        st.bind(1, pathId(req, 2)).bind(2, community.id);
        if (!st.step()) fail(404, "not_found", "There is no such post");
        const std::int64_t author = st.integer(0);
        const Rank mine = roleOf(community.id, me.id);
        if (author != me.id && mine < Rank::Moderator && !me.admin()) {
            fail(403, "forbidden", "Only the author, the owner and moderators can remove a post");
        }
        auto del = c.db().prepare("DELETE FROM posts WHERE id = ?1");
        del.bind(1, pathId(req, 2));
        del.run();
        if (author != me.id && me.admin() && mine < Rank::Moderator) {
            c.audit(me, "remove_post", std::format("post {} in community {}", pathId(req, 2), community.id), "");
        }
        sendJson(res, 200, json::object());
    }

    // --- reports -------------------------------------------------------------------------------
    void fileReport(const User& me, const httplib::Request& req, const std::string& kind, std::int64_t target,
                    std::int64_t community, std::int64_t author, const std::string& excerpt) {
        const json body = parseBody(req);
        const std::string reason =
            cleanText(stringField(body, "reason", online::kMaxReportLength, true, "The reason"), "The reason");
        if (reason.empty()) fail(400, "bad_request", "Say what is wrong");
        auto st = c.db().prepare(
            "INSERT INTO content_reports (kind, target_id, community_id, author_id, excerpt, reporter_id, reason, created) "
            "VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8)");
        st.bind(1, kind).bind(2, target).bind(3, community).bind(4, author).bind(5, excerpt).bind(6, me.id).bind(7, reason).bind(8, now());
        st.run();
    }

    void reportPost(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        c.limit("report:" + std::to_string(me.id), 10, 3600);
        std::lock_guard lock(c.dbMutex());
        const Community community = visible(pathId(req), me);
        auto st = c.db().prepare("SELECT author_id, body FROM posts WHERE id = ?1 AND community_id = ?2");
        st.bind(1, pathId(req, 2)).bind(2, community.id);
        if (!st.step()) fail(404, "not_found", "There is no such post");
        fileReport(me, req, "post", pathId(req, 2), community.id, st.integer(0), st.text(1));
        sendJson(res, 201, {{"report", c.db().lastInsertId()}});
    }

    void reportCommunity(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        c.limit("report:" + std::to_string(me.id), 10, 3600);
        std::lock_guard lock(c.dbMutex());
        const Community community = visible(pathId(req), me);
        fileReport(me, req, "community", community.id, community.id, community.ownerId,
                   community.name + (community.description.empty() ? "" : "\n" + community.description));
        sendJson(res, 201, {{"report", c.db().lastInsertId()}});
    }

    // --- administrators ------------------------------------------------------------------------
    void listReports(const httplib::Request& req, httplib::Response& res) {
        (void)c.requireAdmin(req);
        const bool openOnly = req.get_param_value("state") != "all";
        std::lock_guard lock(c.dbMutex());
        auto st = c.db().prepare(std::format(
            "SELECT r.id, r.kind, r.target_id, r.community_id, COALESCE(c.name, ''), a.username, r.excerpt, rep.username, "
            "r.reason, r.state, r.resolution, r.created, (c.id IS NOT NULL AND (r.kind = 'community' OR EXISTS (SELECT 1 "
            "FROM posts p WHERE p.id = r.target_id))) FROM content_reports r LEFT JOIN communities c ON c.id = r.community_id "
            "JOIN users a ON a.id = r.author_id JOIN users rep ON rep.id = r.reporter_id {} ORDER BY r.id DESC LIMIT 500",
            openOnly ? "WHERE r.state = 'open'" : ""));
        json out = json::array();
        while (st.step()) {
            out.push_back({{"id", st.integer(0)},
                           {"kind", st.text(1)},
                           {"targetId", st.integer(2)},
                           {"communityId", st.integer(3)},
                           {"community", st.text(4)},
                           {"author", st.text(5)},
                           {"excerpt", st.text(6)},
                           {"reporter", st.text(7)},
                           {"reason", st.text(8)},
                           {"state", st.text(9)},
                           {"resolution", st.text(10)},
                           {"created", st.integer(11)},
                           {"present", st.integer(12) != 0}});
        }
        sendJson(res, 200, {{"reports", out}});
    }

    void hide(const User& admin, std::int64_t id, bool hidden, const std::string& note) {
        auto community = byId(id);
        if (!community) fail(404, "not_found", "There is no such community");
        auto st = c.db().prepare("UPDATE communities SET hidden = ?1, hidden_note = ?2 WHERE id = ?3");
        st.bind(1, hidden ? 1 : 0).bind(2, hidden ? note : std::string()).bind(3, id);
        st.run();
        c.audit(admin, hidden ? "hide_community" : "unhide_community", std::format("community {} '{}'", id, community->name), note);
    }

    void resolveReport(const httplib::Request& req, httplib::Response& res) {
        const User admin = c.requireAdmin(req);
        const json body = parseBody(req);
        const std::string action = stringField(body, "action", 32, true, "The action");
        const std::string note = cleanText(stringField(body, "note", 1000, false, "The note"), "The note");
        if (action != "dismiss" && action != "remove" && action != "ban_author") {
            fail(400, "bad_request", "action is \"dismiss\", \"remove\" or \"ban_author\"");
        }
        std::lock_guard lock(c.dbMutex());
        Database::Transaction tx(c.db());
        const std::int64_t reportId = pathId(req);
        auto st = c.db().prepare("SELECT kind, target_id, author_id FROM content_reports WHERE id = ?1");
        st.bind(1, reportId);
        if (!st.step()) fail(404, "not_found", "There is no such report");
        const std::string kind = st.text(0);
        const std::int64_t target = st.integer(1);
        const std::int64_t authorId = st.integer(2);
        if (action == "remove" || action == "ban_author") {
            if (kind == "post") {
                auto del = c.db().prepare("DELETE FROM posts WHERE id = ?1");
                del.bind(1, target);
                del.run();
                c.audit(admin, "remove_post", std::format("post {}", target), note);
            } else if (byId(target)) {
                hide(admin, target, true, note);
            }
        }
        if (action == "ban_author") {
            auto author = c.userById(authorId);
            if (author && !author->banned) c.banUser(admin, *author, true, note);
        }
        // Other open reports about the same thing are answered with this one.
        const std::string resolution = action + (note.empty() ? "" : ": " + note);
        auto done = c.db().prepare(
            "UPDATE content_reports SET state = 'resolved', resolution = ?1, resolved_by = ?2, resolved_at = ?3 WHERE id = ?4 "
            "OR (?5 = 1 AND state = 'open' AND kind = ?6 AND target_id = ?7)");
        done.bind(1, resolution).bind(2, admin.id).bind(3, now()).bind(4, reportId).bind(5, action == "dismiss" ? 0 : 1)
            .bind(6, kind).bind(7, target);
        done.run();
        c.audit(admin, "resolve_content_report", std::format("report {}", reportId), action);
        tx.commit();
        sendJson(res, 200, json::object());
    }

    void adminHide(const httplib::Request& req, httplib::Response& res) {
        const User admin = c.requireAdmin(req);
        const json body = parseBody(req);
        if (!body.contains("hidden") || !body["hidden"].is_boolean()) fail(400, "bad_request", "hidden must be true or false");
        const std::string note = cleanText(stringField(body, "note", 500, false, "The note"), "The note");
        std::lock_guard lock(c.dbMutex());
        hide(admin, pathId(req), body["hidden"].get<bool>(), note);
        sendJson(res, 200, json::object());
    }
};

} // namespace

void leaveAllCommunities(PlatformService::Context& context, std::int64_t userId) {
    Database& db = context.db();
    const auto run = [&](const char* sql, std::int64_t a, std::int64_t b = 0) {
        auto st = db.prepare(sql);
        st.bind(1, a);
        if (b != 0) st.bind(2, b);
        st.run();
    };
    std::vector<std::int64_t> owned;
    {
        auto st = db.prepare("SELECT id FROM communities WHERE owner_id = ?1");
        st.bind(1, userId);
        while (st.step()) owned.push_back(st.integer(0));
    }
    for (const std::int64_t id : owned) {
        // The longest-serving moderator, else member, takes over.
        auto next = db.prepare(
            "SELECT m.user_id FROM community_members m JOIN users u ON u.id = m.user_id WHERE m.community_id = ?1 AND "
            "m.user_id <> ?2 AND u.banned = 0 AND u.deleted = 0 ORDER BY CASE m.role WHEN 'moderator' THEN 0 ELSE 1 END, "
            "m.joined LIMIT 1");
        next.bind(1, id).bind(2, userId);
        if (next.step()) {
            const std::int64_t heir = next.integer(0);
            run("UPDATE communities SET owner_id = ?2 WHERE id = ?1", id, heir);
            run("UPDATE community_members SET role = 'owner' WHERE community_id = ?1 AND user_id = ?2", id, heir);
        } else {
            for (const char* sql : {"DELETE FROM posts WHERE community_id = ?1", "DELETE FROM community_members WHERE community_id = ?1",
                                    "DELETE FROM community_bans WHERE community_id = ?1", "DELETE FROM communities WHERE id = ?1"}) {
                run(sql, id);
            }
        }
    }
    run("DELETE FROM posts WHERE author_id = ?1", userId);
    std::vector<std::int64_t> joined;
    {
        auto st = db.prepare("SELECT community_id FROM community_members WHERE user_id = ?1");
        st.bind(1, userId);
        while (st.step()) joined.push_back(st.integer(0));
    }
    run("DELETE FROM community_members WHERE user_id = ?1", userId);
    run("DELETE FROM community_bans WHERE user_id = ?1", userId);
    for (const std::int64_t id : joined) {
        run("UPDATE communities SET members = (SELECT COUNT(*) FROM community_members WHERE community_id = ?1) WHERE id = ?1", id);
    }
}

void registerCommunityRoutes(httplib::Server& http, PlatformService::Context& context) {
    auto communities = std::make_shared<Communities>(context);
    const auto bind = [&context, communities](void (Communities::*fn)(const httplib::Request&, httplib::Response&)) {
        return context.wrap(
            [communities, fn](const httplib::Request& req, httplib::Response& res) { ((*communities).*fn)(req, res); });
    };
    constexpr const char* kId = R"((\d{1,18}))";
    constexpr const char* kName = "([A-Za-z0-9_]{1,32})";
    http.Get("/api/v1/communities", bind(&Communities::list));
    http.Post("/api/v1/communities", bind(&Communities::create));
    http.Get(std::format("/api/v1/communities/{}", kId), bind(&Communities::get));
    http.Patch(std::format("/api/v1/communities/{}", kId), bind(&Communities::update));
    http.Delete(std::format("/api/v1/communities/{}", kId), bind(&Communities::remove));
    http.Post(std::format("/api/v1/communities/{}/members", kId), bind(&Communities::join));
    http.Get(std::format("/api/v1/communities/{}/members", kId), bind(&Communities::members));
    http.Delete(std::format("/api/v1/communities/{}/members/{}", kId, kName), bind(&Communities::removeMember));
    http.Put(std::format("/api/v1/communities/{}/members/{}/role", kId, kName), bind(&Communities::setRole));
    http.Delete(std::format("/api/v1/communities/{}/bans/{}", kId, kName), bind(&Communities::unban));
    http.Get(std::format("/api/v1/communities/{}/posts", kId), bind(&Communities::posts));
    http.Post(std::format("/api/v1/communities/{}/posts", kId), bind(&Communities::post));
    http.Delete(std::format("/api/v1/communities/{}/posts/{}", kId, kId), bind(&Communities::deletePost));
    http.Post(std::format("/api/v1/communities/{}/posts/{}/reports", kId, kId), bind(&Communities::reportPost));
    http.Post(std::format("/api/v1/communities/{}/reports", kId), bind(&Communities::reportCommunity));
    http.Get(std::format("/api/v1/users/{}/communities", kName), bind(&Communities::ofPerson));
    http.Get("/api/v1/admin/content-reports", bind(&Communities::listReports));
    http.Post(std::format("/api/v1/admin/content-reports/{}/resolve", kId), bind(&Communities::resolveReport));
    http.Post(std::format("/api/v1/admin/communities/{}/hide", kId), bind(&Communities::adminHide));
}

} // namespace px::platform
