// People on the platform (docs/social.md): profiles, friends and friend
// requests, blocking, presence, joining friends' games, invitations and
// reports about accounts.
#include "Social.hpp"

#include "Communities.hpp"
#include "Groups.hpp"

#include "ServiceContext.hpp"
#include "Discover.hpp"
#include "Economy.hpp"
#include "Messages.hpp"

#include <algorithm>
#include <cctype>
#include <set>
#include <tuple>
#include <memory>

namespace px::platform {

namespace {

using online::FriendInfo;
using online::FriendRequestInfo;
using online::Invitation;
using online::JoinPolicy;
using online::PersonInfo;
using online::Presence;
using online::Profile;
using online::SocialSummary;

constexpr std::int64_t kOnlineSeconds = 120;       // "online": seen this recently
constexpr std::int64_t kInvitationSeconds = 600;   // invitations last ten minutes
constexpr std::size_t kMaxOutgoingRequests = 100;
constexpr std::size_t kMaxBlocks = 1000;
constexpr std::size_t kMaxStatusLength = 60;       // characters
constexpr int kBannerCount = 8;                    // banner colours
constexpr std::size_t kMaxFavorites = 6;           // games on a profile
constexpr int kProfileRow = 12;                    // liked games and friends shown on a profile

// An account as other people see it.
struct Person {
    std::int64_t id = 0;
    std::string username;
    int avatar = 0;
    std::string bio;
    JoinPolicy joinPolicy = JoinPolicy::Friends;
    std::int64_t lastSeen = 0;
    std::int64_t created = 0;
    Role role = Role::User;
    bool banned = false;
    std::string status;            // a short line under the name
    int banner = 0;                // the colour behind the top of their page
    std::string favorites;         // game ids, comma-separated, in order
    bool showLikes = true;         // others see the games they like
    bool showFriends = true;       // others see their friends
    bool showGroups = true;        // others see all their groups (else only their main group)

    [[nodiscard]] PersonInfo info() const { return PersonInfo{username, avatar}; }
    [[nodiscard]] UserInfo user() const { return UserInfo{id, username, role, created, false}; }
};

// The columns readPerson() reads, from the users table under the alias u.
constexpr const char* kPersonColumns =
    "u.id, u.username, u.avatar, u.bio, u.join_policy, u.last_seen, u.created, u.role, u.banned, u.status, u.banner, "
    "u.favorites, u.show_likes, u.show_friends, u.show_groups";
constexpr int kPersonColumnCount = 15;

Person readPerson(const Statement& st) {
    Person p;
    p.id = st.integer(0);
    p.username = st.text(1);
    p.avatar = static_cast<int>(st.integer(2));
    p.bio = st.text(3);
    p.joinPolicy = online::parseJoinPolicy(st.text(4)).value_or(JoinPolicy::Friends);
    p.lastSeen = st.integer(5);
    p.created = st.integer(6);
    p.role = st.text(7) == "admin" ? Role::Admin : Role::User;
    p.banned = st.integer(8) != 0;
    p.status = st.text(9);
    p.banner = static_cast<int>(st.integer(10));
    p.favorites = st.text(11);
    p.showLikes = st.integer(12) != 0;
    p.showFriends = st.integer(13) != 0;
    p.showGroups = st.integer(14) != 0;
    return p;
}

struct Social {
    PlatformService::Context& c;

    explicit Social(PlatformService::Context& context) : c(context) {}

    // --- lookups (with the database locked) ----------------------------------------------------
    std::optional<Person> personByName(std::string_view name) {
        auto st = c.db().prepare(std::format("SELECT {} FROM users u WHERE u.username = ?1 COLLATE NOCASE", kPersonColumns));
        st.bind(1, name);
        if (!st.step()) return std::nullopt;
        return readPerson(st);
    }

    std::optional<Person> personById(std::int64_t id) {
        auto st = c.db().prepare(std::format("SELECT {} FROM users u WHERE u.id = ?1", kPersonColumns));
        st.bind(1, id);
        if (!st.step()) return std::nullopt;
        return readPerson(st);
    }

    // Someone other people may see: exists and is not banned.
    Person visiblePerson(std::string_view name) {
        auto p = personByName(name);
        if (!p || p->banned) fail(404, "not_found", std::format("There is no account named '{}'", name));
        return *p;
    }

    bool areFriends(std::int64_t a, std::int64_t b) {
        auto st = c.db().prepare("SELECT 1 FROM friends WHERE user_id = ?1 AND friend_id = ?2");
        st.bind(1, a).bind(2, b);
        return st.step();
    }

    bool hasBlocked(std::int64_t who, std::int64_t whom) {
        auto st = c.db().prepare("SELECT 1 FROM blocks WHERE user_id = ?1 AND blocked_id = ?2");
        st.bind(1, who).bind(2, whom);
        return st.step();
    }

    bool hasRequest(std::int64_t from, std::int64_t to) {
        auto st = c.db().prepare("SELECT 1 FROM friend_requests WHERE from_id = ?1 AND to_id = ?2");
        st.bind(1, from).bind(2, to);
        return st.step();
    }

    std::int64_t count(const char* sql, std::int64_t id) {
        auto st = c.db().prepare(sql);
        st.bind(1, id);
        (void)st.step();
        return st.integer(0);
    }

    std::string relation(std::int64_t viewer, std::int64_t target) {
        if (viewer == target) return "self";
        if (hasBlocked(viewer, target)) return "blocked";
        if (areFriends(viewer, target)) return "friend";
        if (hasRequest(viewer, target)) return "requested";
        if (hasRequest(target, viewer)) return "incoming";
        return "none";
    }

    // An unexpired invitation from `from` to `to` for the game server `session`.
    bool invited(std::int64_t from, std::int64_t to, const std::string& session) {
        auto st = c.db().prepare(
            "SELECT 1 FROM invitations WHERE from_id = ?1 AND to_id = ?2 AND session = ?3 AND expires > ?4");
        st.bind(1, from).bind(2, to).bind(3, session).bind(4, now());
        return st.step();
    }

    // What `viewer` (a friend, or the person themselves) sees of `p`.
    Presence presenceOf(const User& viewer, const Person& p) {
        Presence out;
        if (const auto where = c.fleet().whereIs(std::to_string(p.id))) {
            out.state = "playing";
            if (auto row = c.gameById(where->gameId); row && PlatformService::Context::mayView(viewer, *row)) {
                out.gameId = row->info.id;
                out.gameTitle = row->info.title;
                const bool allowed = viewer.id != p.id && !row->info.hidden &&
                                     (p.joinPolicy == JoinPolicy::Friends || invited(p.id, viewer.id, where->session));
                out.joinable = allowed;
            }
            return out;
        }
        out.state = now() - p.lastSeen <= kOnlineSeconds ? "online" : "offline";
        return out;
    }

    void makeFriends(std::int64_t a, std::int64_t b) {
        for (const auto& [x, y] : {std::pair{a, b}, std::pair{b, a}}) {
            auto st = c.db().prepare("INSERT OR IGNORE INTO friends (user_id, friend_id, created) VALUES (?1, ?2, ?3)");
            st.bind(1, x).bind(2, y).bind(3, now());
            st.run();
        }
        auto del = c.db().prepare(
            "DELETE FROM friend_requests WHERE (from_id = ?1 AND to_id = ?2) OR (from_id = ?2 AND to_id = ?1)");
        del.bind(1, a).bind(2, b);
        del.run();
    }

    void forgetBetween(std::int64_t a, std::int64_t b, bool friendship) {
        if (friendship) {
            auto st = c.db().prepare(
                "DELETE FROM friends WHERE (user_id = ?1 AND friend_id = ?2) OR (user_id = ?2 AND friend_id = ?1)");
            st.bind(1, a).bind(2, b);
            st.run();
        }
        auto req = c.db().prepare(
            "DELETE FROM friend_requests WHERE (from_id = ?1 AND to_id = ?2) OR (from_id = ?2 AND to_id = ?1)");
        req.bind(1, a).bind(2, b);
        req.run();
        auto inv = c.db().prepare(
            "DELETE FROM invitations WHERE (from_id = ?1 AND to_id = ?2) OR (from_id = ?2 AND to_id = ?1)");
        inv.bind(1, a).bind(2, b);
        inv.run();
    }

    void checkFriendRoom(std::int64_t id, const std::string& name) {
        if (count("SELECT COUNT(*) FROM friends WHERE user_id = ?1", id) >= static_cast<std::int64_t>(online::kMaxFriends)) {
            fail(409, "too_many_friends", std::format("{} already has {} friends, the most there can be",
                                                       name, online::kMaxFriends));
        }
    }

    // --- profiles ------------------------------------------------------------------------------
    void profile(const httplib::Request& req, httplib::Response& res) {
        const auto viewer = c.currentUser(req);
        std::lock_guard lock(c.dbMutex());
        auto p = personByName(req.matches[1].str());
        if (!p || (p->banned && !(viewer && viewer->admin()))) fail(404, "not_found", "There is no such account");
        Profile out;
        out.user = p->user();
        out.bio = p->bio;
        out.avatar = p->avatar;
        out.joinPolicy = p->joinPolicy;
        out.friends = static_cast<int>(count("SELECT COUNT(*) FROM friends WHERE user_id = ?1", p->id));
        if (viewer) {
            out.relation = relation(viewer->id, p->id);
            if (out.relation == "friend" || out.relation == "self") out.presence = presenceOf(*viewer, *p);
        }
        auto st = c.db().prepare(std::format(
            "SELECT {} FROM games g JOIN users u ON u.id = g.owner_id WHERE g.owner_id = ?1 AND g.visibility = 'public' "
            "AND g.hidden = 0 AND g.latest_version > 0 ORDER BY g.plays DESC LIMIT 50",
            kGameColumns));
        st.bind(1, p->id);
        std::vector<GameRow> rows;
        while (st.step()) rows.push_back(readGame(st));
        const std::set<std::int64_t> bought = c.ownedGames(viewer, rows);
        for (auto& row : rows) out.games.push_back(c.gameJson(row, viewer, false, bought.contains(row.info.id)).get<GameInfo>());
        json j = out;
        addProfileExtras(j, *p, viewer);
        sendJson(res, 200, {{"profile", j}});
    }

    // What profiles have beyond the apps' Profile type (docs/website.md#your-page): the
    // look, a status, a banner colour, favourite games, numbers, liked games and friends
    // (unless hidden), and for yourself the settings.
    void addProfileExtras(json& j, const Person& p, const std::optional<User>& viewer) {
        const bool self = viewer && viewer->id == p.id;
        const bool admin = viewer && viewer->admin();
        j["look"] = accountLook(c, p.id);
        j["status"] = p.status;
        j["plus"] = plusTierOf(c, p.id);
        j["banner"] = p.banner;
        j["stats"] = {
            {"friends", count("SELECT COUNT(*) FROM friends WHERE user_id = ?1", p.id)},
            {"games", count("SELECT COUNT(*) FROM games WHERE owner_id = ?1 AND visibility = 'public' AND hidden = 0 AND "
                            "latest_version > 0", p.id)},
            {"plays", count("SELECT COALESCE(SUM(plays), 0) FROM games WHERE owner_id = ?1 AND visibility = 'public' AND "
                            "hidden = 0", p.id)},
            {"likes", count("SELECT COALESCE(SUM(likes), 0) FROM games WHERE owner_id = ?1 AND visibility = 'public' AND "
                            "hidden = 0", p.id)},
            {"communities", count("SELECT COUNT(*) FROM community_members m JOIN communities c ON c.id = m.community_id "
                                  "WHERE m.user_id = ?1 AND c.hidden = 0", p.id)},
        };
        // Groups (docs/website.md#groups): the main one always, how many only when shown.
        if (p.showGroups || self || admin) {
            j["stats"]["groups"] = count("SELECT COUNT(*) FROM group_members m JOIN groups g ON g.id = m.group_id "
                                         "WHERE m.user_id = ?1 AND g.hidden = 0",
                                         p.id);
        }
        if (json main = mainGroupOf(c, p.id); !main.is_null()) j["mainGroup"] = std::move(main);
        // Favourite games, in their order (games nobody may see any more are skipped).
        json favorites = json::array();
        for (const std::int64_t id : favoriteIds(p.favorites)) {
            auto row = c.gameById(id);
            if (!row || !PlatformService::Context::mayView(viewer, *row) || row->info.latestVersion == 0) continue;
            if (row->info.visibility != online::Visibility::Public && !self) continue;
            favorites.push_back(c.gameJson(*row, viewer, false, viewer && c.mayPlay(*viewer, *row)));
        }
        j["favorites"] = favorites;
        if (p.showLikes || self || admin) {
            auto st = c.db().prepare(std::format(
                "SELECT {} FROM game_likes l JOIN games g ON g.id = l.game_id JOIN users u ON u.id = g.owner_id WHERE "
                "l.user_id = ?1 AND g.visibility = 'public' AND g.hidden = 0 AND u.banned = 0 AND g.latest_version > 0 "
                "ORDER BY l.created DESC LIMIT ?2",
                kGameColumns));
            st.bind(1, p.id).bind(2, kProfileRow);
            std::vector<GameRow> rows;
            while (st.step()) rows.push_back(readGame(st));
            const std::set<std::int64_t> mine = c.likedGames(viewer, rows);
            const std::set<std::int64_t> bought = c.ownedGames(viewer, rows);
            json liked = json::array();
            for (auto& row : rows) {
                liked.push_back(c.gameJson(row, viewer, mine.contains(row.info.id), bought.contains(row.info.id)));
            }
            j["liked"] = liked;
        }
        if (p.showFriends || self || admin) {
            auto st = c.db().prepare(
                "SELECT u.id, u.username, u.avatar FROM friends f JOIN users u ON u.id = f.friend_id WHERE f.user_id = ?1 "
                "AND u.banned = 0 ORDER BY f.created DESC LIMIT ?2");
            st.bind(1, p.id).bind(2, kProfileRow);
            std::vector<std::tuple<std::int64_t, std::string, std::int64_t>> people;
            while (st.step()) people.emplace_back(st.integer(0), st.text(1), st.integer(2));
            json friends = json::array();
            for (const auto& [id, name, avatar] : people) {
                friends.push_back({{"username", name}, {"avatar", avatar}, {"look", accountLook(c, id)}});
            }
            j["friendList"] = friends;
        }
        if (self) {
            j["showLikes"] = p.showLikes;
            j["showFriends"] = p.showFriends;
            j["showGroups"] = p.showGroups;
            auto st = c.db().prepare("SELECT message_policy, mention_policy FROM users WHERE id = ?1");
            st.bind(1, p.id);
            const bool found = st.step();
            j["messagePolicy"] = found ? st.text(0) : std::string("friends");
            j["mentionPolicy"] = found ? st.text(1) : std::string("everyone");
        } else if (viewer) {
            j["canMessage"] = mayMessage(c, viewer->id, p.id);
        }
    }

    static std::vector<std::int64_t> favoriteIds(const std::string& text) {
        std::vector<std::int64_t> out;
        std::size_t at = 0;
        while (at < text.size() && out.size() < kMaxFavorites) {
            const std::size_t comma = text.find(',', at);
            const std::string part = text.substr(at, comma == std::string::npos ? std::string::npos : comma - at);
            try {
                if (!part.empty()) out.push_back(std::stoll(part));
            } catch (const std::exception&) {
            }
            if (comma == std::string::npos) break;
            at = comma + 1;
        }
        return out;
    }

    void updateProfile(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        c.limit("profile:" + std::to_string(me.id), 30, 3600);
        const json body = parseBody(req);
        std::optional<std::string> bio;
        if (body.contains("bio")) {
            bio = cleanText(stringField(body, "bio", online::kMaxBioLength * 4, false, "The bio"), "The bio");
            // Count characters, not bytes (UTF-8 continuation bytes are 10xxxxxx).
            const auto characters = std::count_if(bio->begin(), bio->end(),
                                                  [](char ch) { return (static_cast<unsigned char>(ch) & 0xC0) != 0x80; });
            if (characters > static_cast<std::ptrdiff_t>(online::kMaxBioLength)) {
                fail(400, "bad_request", std::format("The bio is longer than {} characters", online::kMaxBioLength));
            }
            const auto lines = std::count(bio->begin(), bio->end(), '\n');
            if (lines > 4) fail(400, "bad_request", "The bio may have at most 5 lines");
            c.checkWords(*bio, "Your bio");
        }
        std::optional<int> avatar;
        if (body.contains("avatar")) {
            if (!body["avatar"].is_number_integer()) fail(400, "bad_request", "avatar must be a number");
            avatar = body["avatar"].get<int>();
            if (*avatar < 0 || *avatar >= online::kAvatarCount) {
                fail(400, "bad_request", std::format("avatar must be 0 to {}", online::kAvatarCount - 1));
            }
        }
        std::optional<std::string> status;
        if (body.contains("status")) {
            status = cleanLine(stringField(body, "status", kMaxStatusLength * 4, false, "The status"), "The status");
            const auto characters = std::count_if(status->begin(), status->end(),
                                                  [](char ch) { return (static_cast<unsigned char>(ch) & 0xC0) != 0x80; });
            if (characters > static_cast<std::ptrdiff_t>(kMaxStatusLength)) {
                fail(400, "bad_request", std::format("The status is longer than {} characters", kMaxStatusLength));
            }
            c.checkWords(*status, "Your status");
        }
        std::optional<int> banner;
        if (body.contains("banner")) {
            if (!body["banner"].is_number_integer()) fail(400, "bad_request", "banner must be a number");
            banner = body["banner"].get<int>();
            if (*banner < 0 || *banner >= kBannerCount) fail(400, "bad_request", std::format("banner must be 0 to {}", kBannerCount - 1));
        }
        std::optional<std::vector<std::int64_t>> favorites;
        if (body.contains("favorites")) {
            if (!body["favorites"].is_array() || body["favorites"].size() > kMaxFavorites) {
                fail(400, "bad_request", std::format("favorites is a list of at most {} game ids", kMaxFavorites));
            }
            favorites.emplace();
            for (const auto& id : body["favorites"]) {
                if (!id.is_number_integer()) fail(400, "bad_request", "favorites is a list of game ids");
                if (std::find(favorites->begin(), favorites->end(), id.get<std::int64_t>()) == favorites->end()) {
                    favorites->push_back(id.get<std::int64_t>());
                }
            }
        }
        const auto flag = [&](const char* field) -> std::optional<bool> {
            if (!body.contains(field)) return std::nullopt;
            if (!body[field].is_boolean()) fail(400, "bad_request", std::format("{} must be true or false", field));
            return body[field].get<bool>();
        };
        std::optional<std::string> messagePolicy;
        if (body.contains("messagePolicy")) {
            messagePolicy = stringField(body, "messagePolicy", 20, true, "messagePolicy");
            if (*messagePolicy != "friends" && *messagePolicy != "nobody") {
                fail(400, "bad_request", "messagePolicy is \"friends\" or \"nobody\"");
            }
        }
        // Who may mention this account in community posts (docs/website.md#mentions).
        std::optional<std::string> mentionPolicy;
        if (body.contains("mentionPolicy")) {
            mentionPolicy = stringField(body, "mentionPolicy", 20, true, "mentionPolicy");
            if (*mentionPolicy != "everyone" && *mentionPolicy != "friends" && *mentionPolicy != "nobody") {
                fail(400, "bad_request", "mentionPolicy is \"everyone\", \"friends\" or \"nobody\"");
            }
        }
        const auto showLikes = flag("showLikes");
        const auto showFriends = flag("showFriends");
        const auto showGroups = flag("showGroups");
        // The group shown on the page (docs/website.md#your-groups): one you are in, or 0/null for none.
        std::optional<std::int64_t> mainGroup;
        if (body.contains("mainGroup")) {
            if (body["mainGroup"].is_null())
                mainGroup = 0;
            else if (!body["mainGroup"].is_number_integer())
                fail(400, "bad_request", "mainGroup must be a group's id, or null");
            else
                mainGroup = body["mainGroup"].get<std::int64_t>();
        }
        std::optional<JoinPolicy> policy;
        if (body.contains("joinPolicy")) {
            policy = online::parseJoinPolicy(stringField(body, "joinPolicy", 20, false, "joinPolicy"));
            if (!policy) fail(400, "bad_request", "joinPolicy must be \"friends\" or \"nobody\"");
        }
        {
            std::lock_guard lock(c.dbMutex());
            if (bio) {
                auto st = c.db().prepare("UPDATE users SET bio = ?1 WHERE id = ?2");
                st.bind(1, *bio).bind(2, me.id);
                st.run();
            }
            if (avatar) {
                auto st = c.db().prepare("UPDATE users SET avatar = ?1 WHERE id = ?2");
                st.bind(1, *avatar).bind(2, me.id);
                st.run();
            }
            if (policy) {
                auto st = c.db().prepare("UPDATE users SET join_policy = ?1 WHERE id = ?2");
                st.bind(1, online::joinPolicyName(*policy)).bind(2, me.id);
                st.run();
            }
            if (status) {
                auto st = c.db().prepare("UPDATE users SET status = ?1 WHERE id = ?2");
                st.bind(1, *status).bind(2, me.id);
                st.run();
            }
            if (banner) {
                auto st = c.db().prepare("UPDATE users SET banner = ?1 WHERE id = ?2");
                st.bind(1, *banner).bind(2, me.id);
                st.run();
            }
            if (favorites) {
                // Only games that exist and you may see; private ones only if they are yours.
                std::string text;
                for (const std::int64_t id : *favorites) {
                    auto row = c.gameById(id);
                    if (!row || !PlatformService::Context::mayView(me, *row) || row->info.latestVersion == 0) {
                        fail(400, "bad_request", std::format("There is no game {} to show", id));
                    }
                    if (!text.empty()) text += ',';
                    text += std::to_string(id);
                }
                auto st = c.db().prepare("UPDATE users SET favorites = ?1 WHERE id = ?2");
                st.bind(1, text).bind(2, me.id);
                st.run();
            }
            if (messagePolicy) {
                auto st = c.db().prepare("UPDATE users SET message_policy = ?1 WHERE id = ?2");
                st.bind(1, *messagePolicy).bind(2, me.id);
                st.run();
            }
            if (mentionPolicy) {
                auto st = c.db().prepare("UPDATE users SET mention_policy = ?1 WHERE id = ?2");
                st.bind(1, *mentionPolicy).bind(2, me.id);
                st.run();
            }
            if (mainGroup) {
                if (*mainGroup != 0 && !inGroup(c, *mainGroup, me.id))
                    fail(400, "bad_request", "You are not in that group");
                auto st = c.db().prepare("UPDATE users SET main_group = ?1 WHERE id = ?2");
                st.bind(1, *mainGroup).bind(2, me.id);
                st.run();
            }
            for (const auto& [value, column] :
                 {std::pair{showLikes, "show_likes"}, std::pair{showFriends, "show_friends"},
                  std::pair{showGroups, "show_groups"}}) {
                if (!value) continue;
                auto st = c.db().prepare(std::format("UPDATE users SET {} = ?1 WHERE id = ?2", column));
                st.bind(1, *value ? 1 : 0).bind(2, me.id);
                st.run();
            }
        }
        profileOf(me, res);
    }

    void profileOf(const User& me, httplib::Response& res) {
        std::lock_guard lock(c.dbMutex());
        const auto p = personById(me.id);
        Profile out;
        out.user = p->user();
        out.bio = p->bio;
        out.avatar = p->avatar;
        out.joinPolicy = p->joinPolicy;
        out.relation = "self";
        out.presence = presenceOf(me, *p);
        out.friends = static_cast<int>(count("SELECT COUNT(*) FROM friends WHERE user_id = ?1", me.id));
        json j = out;
        addProfileExtras(j, *p, me);
        sendJson(res, 200, {{"profile", j}});
    }

    // --- the home page -------------------------------------------------------------------------
    // GET /home: what the website's home page shows (docs/website.md#home-and-charts).
    void home(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        std::lock_guard lock(c.dbMutex());
        const auto self = personById(me.id);
        json out;
        out["user"] = {{"username", me.username}, {"avatar", self->avatar}, {"look", accountLook(c, me.id)},
                       {"status", self->status}};
        out["pixels"] = pixelsSummary(c, me.id);
        out["user"]["plus"] = out["pixels"]["plus"]["tier"];
        // Friends: playing first, then online, then the rest; by name within each.
        std::vector<std::pair<Person, Presence>> friends;
        {
            auto st = c.db().prepare(std::format("SELECT {} FROM friends f JOIN users u ON u.id = f.friend_id WHERE "
                                                 "f.user_id = ?1 AND u.banned = 0",
                                                 kPersonColumns));
            st.bind(1, me.id);
            std::vector<Person> people;
            while (st.step()) people.push_back(readPerson(st));
            for (auto& p : people) {
                Presence presence = presenceOf(me, p);
                friends.emplace_back(std::move(p), std::move(presence));
            }
        }
        const auto rank = [](const Presence& pr) { return pr.state == "playing" ? 0 : pr.state == "online" ? 1 : 2; };
        std::sort(friends.begin(), friends.end(), [&](const auto& a, const auto& b) {
            if (rank(a.second) != rank(b.second)) return rank(a.second) < rank(b.second);
            const auto lower = [](std::string text) {
                for (char& ch : text) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                return text;
            };
            return lower(a.first.username) < lower(b.first.username);
        });
        json friendRow = json::array();
        for (const auto& [p, presence] : friends) {
            friendRow.push_back({{"username", p.username}, {"avatar", p.avatar}, {"look", accountLook(c, p.id)},
                                 {"status", p.status}, {"presence", presence}});
        }
        out["friends"] = friendRow;
        out["unreadMessages"] = unreadMessages(c, me.id);
        out["friendRequests"] = count("SELECT COUNT(*) FROM friend_requests r JOIN users u ON u.id = r.from_id WHERE "
                                      "r.to_id = ?1 AND u.banned = 0", me.id);
        out["shouts"] = groupShouts(c, me.id); // "From your groups"
        out["continue"] = recentGames(c, me, 12);
        out["recommended"] = recommendedGames(c, me, 12);
        sendJson(res, 200, out);
    }

    void searchUsers(const httplib::Request& req, httplib::Response& res) {
        const auto viewer = c.currentUser(req);
        const std::string prefix = req.get_param_value("search").substr(0, online::kMaxUsernameLength);
        if (prefix.size() < 2) fail(400, "bad_request", "Type at least two letters of the name");
        std::string pattern;
        for (const char ch : prefix) {
            if (ch == '%' || ch == '_' || ch == '\\') pattern += '\\';
            pattern += ch;
        }
        pattern += '%';
        std::lock_guard lock(c.dbMutex());
        auto st = c.db().prepare(
            "SELECT username, avatar FROM users WHERE username LIKE ?1 ESCAPE '\\' AND banned = 0 AND deleted = 0 ORDER BY username "
            "COLLATE NOCASE LIMIT 20");
        st.bind(1, pattern);
        json people = json::array();
        while (st.step()) people.push_back(PersonInfo{st.text(0), static_cast<int>(st.integer(1))});
        (void)viewer;
        sendJson(res, 200, {{"users", people}});
    }

    // --- friends -------------------------------------------------------------------------------
    void summary(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        SocialSummary out;
        std::lock_guard lock(c.dbMutex());
        {
            auto st = c.db().prepare(std::format(
                "SELECT {}, f.created FROM friends f JOIN users u ON u.id = f.friend_id WHERE f.user_id = ?1 "
                "AND u.banned = 0 ORDER BY u.username COLLATE NOCASE",
                kPersonColumns));
            st.bind(1, me.id);
            while (st.step()) {
                const Person p = readPerson(st);
                FriendInfo f{p.username, p.avatar, presenceOf(me, p), st.integer(kPersonColumnCount)};
                out.friends.push_back(std::move(f));
            }
        }
        const auto requests = [&](const char* sql, std::vector<FriendRequestInfo>& into) {
            auto st = c.db().prepare(sql);
            st.bind(1, me.id);
            while (st.step()) into.push_back({st.text(0), static_cast<int>(st.integer(1)), st.integer(2)});
        };
        requests("SELECT u.username, u.avatar, r.created FROM friend_requests r JOIN users u ON u.id = r.from_id "
                 "WHERE r.to_id = ?1 AND u.banned = 0 ORDER BY r.created",
                 out.incoming);
        requests("SELECT u.username, u.avatar, r.created FROM friend_requests r JOIN users u ON u.id = r.to_id "
                 "WHERE r.from_id = ?1 AND u.banned = 0 ORDER BY r.created",
                 out.outgoing);
        {
            auto st = c.db().prepare(
                "SELECT i.id, u.username, u.avatar, i.game_id, g.title, i.expires, i.session, i.from_id "
                "FROM invitations i JOIN users u ON u.id = i.from_id JOIN games g ON g.id = i.game_id "
                "WHERE i.to_id = ?1 AND i.expires > ?2 AND u.banned = 0 ORDER BY i.created DESC LIMIT 20");
            st.bind(1, me.id).bind(2, now());
            while (st.step()) {
                // Only while the friend is still in that game.
                const auto where = c.fleet().whereIs(std::to_string(st.integer(7)));
                if (!where || where->session != st.text(6)) continue;
                out.invitations.push_back(
                    {st.integer(0), st.text(1), static_cast<int>(st.integer(2)), st.integer(3), st.text(4), st.integer(5)});
            }
        }
        json j = out;
        j["unreadMessages"] = unreadMessages(c, me.id);
        j["notifications"] = unseenNotifications(c, me.id); // mentions and replies (Communities.cpp)
        sendJson(res, 200, {{"social", j}});
    }

    void requestFriend(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        c.limit("friend-request:" + std::to_string(me.id), 30, 3600);
        const json body = parseBody(req);
        const std::string name = stringField(body, "username", 64, true, "The name");
        std::lock_guard lock(c.dbMutex());
        Database::Transaction tx(c.db());
        const Person other = visiblePerson(name);
        if (other.id == me.id) fail(400, "bad_request", "You cannot be your own friend");
        if (hasBlocked(me.id, other.id)) fail(409, "blocked", std::format("Unblock {} first", other.username));
        if (hasBlocked(other.id, me.id)) fail(403, "forbidden", std::format("You cannot send {} a friend request", other.username));
        std::string status = "requested";
        if (areFriends(me.id, other.id)) {
            status = "friends";
        } else if (hasRequest(other.id, me.id)) {
            checkFriendRoom(me.id, "You");
            checkFriendRoom(other.id, other.username);
            makeFriends(me.id, other.id);
            status = "friends";
        } else {
            checkFriendRoom(me.id, "You");
            if (count("SELECT COUNT(*) FROM friend_requests WHERE from_id = ?1", me.id) >=
                static_cast<std::int64_t>(kMaxOutgoingRequests)) {
                fail(409, "too_many_requests", "You have too many friend requests waiting for an answer");
            }
            auto st = c.db().prepare("INSERT OR IGNORE INTO friend_requests (from_id, to_id, created) VALUES (?1, ?2, ?3)");
            st.bind(1, me.id).bind(2, other.id).bind(3, now());
            st.run();
        }
        tx.commit();
        sendJson(res, 200, {{"status", status}, {"username", other.username}});
    }

    void acceptFriend(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        std::lock_guard lock(c.dbMutex());
        Database::Transaction tx(c.db());
        const Person other = visiblePerson(req.matches[1].str());
        if (!hasRequest(other.id, me.id)) {
            fail(404, "not_found", std::format("{} has not asked to be your friend", other.username));
        }
        checkFriendRoom(me.id, "You");
        checkFriendRoom(other.id, other.username);
        makeFriends(me.id, other.id);
        tx.commit();
        sendJson(res, 200, {{"status", "friends"}, {"username", other.username}});
    }

    void removeRequest(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        std::lock_guard lock(c.dbMutex());
        auto other = personByName(req.matches[1].str());
        if (other) {
            auto st = c.db().prepare(
                "DELETE FROM friend_requests WHERE (from_id = ?1 AND to_id = ?2) OR (from_id = ?2 AND to_id = ?1)");
            st.bind(1, me.id).bind(2, other->id);
            st.run();
        }
        sendJson(res, 200, json::object());
    }

    void removeFriend(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        std::lock_guard lock(c.dbMutex());
        if (auto other = personByName(req.matches[1].str())) forgetBetween(me.id, other->id, true);
        sendJson(res, 200, json::object());
    }

    // --- playing together ----------------------------------------------------------------------
    void joinFriend(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        c.limit("join:" + std::to_string(me.id), 30, 60);
        std::string session;
        GameRow row;
        int version = 0;
        std::string packageHash;
        {
            std::lock_guard lock(c.dbMutex());
            const Person other = visiblePerson(req.matches[1].str());
            if (!areFriends(me.id, other.id)) fail(403, "not_friends", std::format("{} is not your friend", other.username));
            const auto where = c.fleet().whereIs(std::to_string(other.id));
            if (!where) fail(409, "not_playing", std::format("{} is not in a game now", other.username));
            if (other.joinPolicy == JoinPolicy::Nobody && !invited(other.id, me.id, where->session)) {
                fail(403, "not_allowed", std::format("{} lets friends join only when invited", other.username));
            }
            auto game = c.gameById(where->gameId);
            if (!game || !PlatformService::Context::mayView(me, *game)) {
                fail(403, "not_allowed", std::format("{} is in a game you cannot play", other.username));
            }
            if (game->info.hidden && !me.admin()) fail(403, "hidden", "This game has been taken down by a moderator");
            if (!me.admin() && !c.mayPlay(me, *game)) {
                fail(402, "buy_first", std::format("Buy {} first ({} Pixels) to join {}", game->info.title,
                                                   game->info.price, other.username));
            }
            auto st = c.db().prepare("SELECT package_hash FROM versions WHERE game_id = ?1 AND number = ?2");
            st.bind(1, where->gameId).bind(2, where->version);
            if (!st.step()) fail(409, "not_found", "That version of the game is gone");
            packageHash = st.text(0);
            session = where->session;
            version = where->version;
            row = *game;
        }
        auto seat = c.fleet().reserveIn(session, std::to_string(me.id));
        if (!seat) PlatformService::Context::failSeat(seat.error());
        c.addressSeat(req, *seat);
        sendJson(res, 200, {{"ticket", c.issueTicket(me, row.info.id, version, packageHash, *seat)}});
    }

    void invite(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        c.limit("invite:" + std::to_string(me.id), 30, 600);
        const auto where = c.fleet().whereIs(std::to_string(me.id));
        if (!where) fail(409, "not_playing", "Start a game first, then invite friends to it");
        std::lock_guard lock(c.dbMutex());
        Database::Transaction tx(c.db());
        const Person other = visiblePerson(req.matches[1].str());
        if (!areFriends(me.id, other.id)) fail(403, "not_friends", std::format("{} is not your friend", other.username));
        auto del = c.db().prepare("DELETE FROM invitations WHERE from_id = ?1 AND to_id = ?2");
        del.bind(1, me.id).bind(2, other.id);
        del.run();
        auto st = c.db().prepare(
            "INSERT INTO invitations (from_id, to_id, game_id, session, created, expires) VALUES (?1, ?2, ?3, ?4, ?5, ?6)");
        st.bind(1, me.id).bind(2, other.id).bind(3, where->gameId).bind(4, where->session).bind(5, now()).bind(
            6, now() + kInvitationSeconds);
        st.run();
        const std::int64_t id = c.db().lastInsertId();
        tx.commit();
        sendJson(res, 201, {{"invitation", id}});
    }

    void dismissInvitation(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        std::lock_guard lock(c.dbMutex());
        auto st = c.db().prepare("DELETE FROM invitations WHERE id = ?1 AND to_id = ?2");
        st.bind(1, pathId(req)).bind(2, me.id);
        st.run();
        sendJson(res, 200, json::object());
    }

    // --- blocking ------------------------------------------------------------------------------
    void listBlocks(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        std::lock_guard lock(c.dbMutex());
        auto st = c.db().prepare(
            "SELECT u.username, u.avatar FROM blocks b JOIN users u ON u.id = b.blocked_id WHERE b.user_id = ?1 "
            "ORDER BY u.username COLLATE NOCASE");
        st.bind(1, me.id);
        json people = json::array();
        while (st.step()) people.push_back(PersonInfo{st.text(0), static_cast<int>(st.integer(1))});
        sendJson(res, 200, {{"blocked", people}});
    }

    void block(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        c.limit("block:" + std::to_string(me.id), 60, 3600);
        const json body = parseBody(req);
        const std::string name = stringField(body, "username", 64, true, "The name");
        std::lock_guard lock(c.dbMutex());
        Database::Transaction tx(c.db());
        auto other = personByName(name);
        if (!other) fail(404, "not_found", std::format("There is no account named '{}'", name));
        if (other->id == me.id) fail(400, "bad_request", "You cannot block yourself");
        if (count("SELECT COUNT(*) FROM blocks WHERE user_id = ?1", me.id) >= static_cast<std::int64_t>(kMaxBlocks)) {
            fail(409, "too_many", "You have blocked as many accounts as you can");
        }
        auto st = c.db().prepare("INSERT OR IGNORE INTO blocks (user_id, blocked_id, created) VALUES (?1, ?2, ?3)");
        st.bind(1, me.id).bind(2, other->id).bind(3, now());
        st.run();
        forgetBetween(me.id, other->id, true);
        tx.commit();
        sendJson(res, 200, {{"username", other->username}});
    }

    void unblock(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        std::lock_guard lock(c.dbMutex());
        if (auto other = personByName(req.matches[1].str())) {
            auto st = c.db().prepare("DELETE FROM blocks WHERE user_id = ?1 AND blocked_id = ?2");
            st.bind(1, me.id).bind(2, other->id);
            st.run();
        }
        sendJson(res, 200, json::object());
    }

    // --- reports about accounts ----------------------------------------------------------------
    void reportUser(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        c.limit("report:" + std::to_string(me.id), 10, 3600);
        const json body = parseBody(req);
        const std::string reason =
            cleanText(stringField(body, "reason", online::kMaxReportLength, true, "The reason"), "The reason");
        if (reason.empty()) fail(400, "bad_request", "Say what is wrong");
        std::lock_guard lock(c.dbMutex());
        const Person other = visiblePerson(req.matches[1].str());
        if (other.id == me.id) fail(400, "bad_request", "You cannot report yourself");
        auto st = c.db().prepare("INSERT INTO user_reports (user_id, reporter_id, reason, created) VALUES (?1, ?2, ?3, ?4)");
        st.bind(1, other.id).bind(2, me.id).bind(3, reason).bind(4, now());
        st.run();
        sendJson(res, 201, {{"report", c.db().lastInsertId()}});
    }

    void listUserReports(const httplib::Request& req, httplib::Response& res) {
        (void)c.requireAdmin(req);
        const bool openOnly = req.get_param_value("state") != "all";
        std::lock_guard lock(c.dbMutex());
        auto st = c.db().prepare(std::format(
            "SELECT r.id, u.username, rep.username, r.reason, r.state, r.resolution, r.created FROM user_reports r "
            "JOIN users u ON u.id = r.user_id JOIN users rep ON rep.id = r.reporter_id {} ORDER BY r.id DESC LIMIT 500",
            openOnly ? "WHERE r.state = 'open'" : ""));
        json reports = json::array();
        while (st.step()) {
            reports.push_back(online::UserReportInfo{st.integer(0), st.text(1), st.text(2), st.text(3), st.text(4),
                                                     st.text(5), st.integer(6)});
        }
        sendJson(res, 200, {{"reports", reports}});
    }

    void resolveUserReport(const httplib::Request& req, httplib::Response& res) {
        const User admin = c.requireAdmin(req);
        const json body = parseBody(req);
        const std::string action = stringField(body, "action", 32, true, "The action");
        const std::string note = cleanText(stringField(body, "note", 1000, false, "The note"), "The note");
        if (action != "dismiss" && action != "clear_profile" && action != "ban") {
            fail(400, "bad_request", "action must be dismiss, clear_profile or ban");
        }
        std::lock_guard lock(c.dbMutex());
        Database::Transaction tx(c.db());
        auto st = c.db().prepare("SELECT user_id, state FROM user_reports WHERE id = ?1");
        st.bind(1, pathId(req));
        if (!st.step()) fail(404, "not_found", "There is no such report");
        const std::int64_t userId = st.integer(0);
        auto target = c.userById(userId);
        if (!target) fail(404, "not_found", "The account is gone");
        if (action == "clear_profile") {
            auto clear = c.db().prepare("UPDATE users SET bio = '', avatar = 0 WHERE id = ?1");
            clear.bind(1, userId);
            clear.run();
            c.audit(admin, "clear_profile", "user " + target->username, note);
        } else if (action == "ban") {
            c.banUser(admin, *target, true, note);
        }
        auto done = c.db().prepare(
            "UPDATE user_reports SET state = 'resolved', resolution = ?1, resolved_by = ?2, resolved_at = ?3 WHERE id = ?4");
        done.bind(1, action + (note.empty() ? "" : ": " + note)).bind(2, admin.id).bind(3, now()).bind(4, pathId(req));
        done.run();
        c.audit(admin, "resolve_user_report", std::format("report {}", pathId(req)), action);
        tx.commit();
        sendJson(res, 200, json::object());
    }
};

} // namespace

void registerSocialRoutes(httplib::Server& http, PlatformService::Context& context) {
    auto social = std::make_shared<Social>(context);
    const auto bind = [&context, social](void (Social::*fn)(const httplib::Request&, httplib::Response&)) {
        return context.wrap([social, fn](const httplib::Request& req, httplib::Response& res) { ((*social).*fn)(req, res); });
    };
    constexpr const char* kName = "([A-Za-z0-9_]{1,32})";
    http.Get("/api/v1/users", bind(&Social::searchUsers));
    http.Get(std::format("/api/v1/users/{}", kName), bind(&Social::profile));
    http.Post(std::format("/api/v1/users/{}/reports", kName), bind(&Social::reportUser));
    http.Patch("/api/v1/me", bind(&Social::updateProfile));
    http.Get("/api/v1/me/social", bind(&Social::summary));
    http.Get("/api/v1/home", bind(&Social::home));
    http.Post("/api/v1/friends/requests", bind(&Social::requestFriend));
    http.Post(std::format("/api/v1/friends/requests/{}/accept", kName), bind(&Social::acceptFriend));
    http.Delete(std::format("/api/v1/friends/requests/{}", kName), bind(&Social::removeRequest));
    http.Delete(std::format("/api/v1/friends/{}", kName), bind(&Social::removeFriend));
    http.Post(std::format("/api/v1/friends/{}/join", kName), bind(&Social::joinFriend));
    http.Post(std::format("/api/v1/friends/{}/invite", kName), bind(&Social::invite));
    http.Delete(R"(/api/v1/invitations/(\d{1,18}))", bind(&Social::dismissInvitation));
    http.Get("/api/v1/blocks", bind(&Social::listBlocks));
    http.Post("/api/v1/blocks", bind(&Social::block));
    http.Delete(std::format("/api/v1/blocks/{}", kName), bind(&Social::unblock));
    http.Get("/api/v1/admin/user-reports", bind(&Social::listUserReports));
    http.Post(R"(/api/v1/admin/user-reports/(\d{1,18})/resolve)", bind(&Social::resolveUserReport));
}

} // namespace px::platform
