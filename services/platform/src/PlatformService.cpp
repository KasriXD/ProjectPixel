#include "PlatformService.hpp"
#include "Accounts.hpp"
#include "Communities.hpp"
#include "Discover.hpp"
#include "Economy.hpp"
#include "Groups.hpp"
#include "Leaderboards.hpp"
#include "Messages.hpp"
#include "Sales.hpp"
#include "ServiceContext.hpp"
#include "Social.hpp"

#include "Database.hpp"
#include "WebFiles.hpp"
#include "px/core/Log.hpp"
#include "px/core/Version.hpp"
#include "px/crypto/Encoding.hpp"
#include "px/net/ConnectToken.hpp"
#include "px/online/PackageCheck.hpp"
#include "px/online/Thumbnail.hpp"
#include "px/online/PlatformClient.hpp"
#include "px/online/WireJson.hpp"
#include "px/project/Package.hpp"
#include "px/project/Project.hpp"

#include <httplib.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>

namespace px::platform {

using namespace service;

// =============================================================================================

PlatformService::Context::CheckedPicture PlatformService::Context::checkPicture(std::string_view picture,
                                                                                const std::string& command,
                                                                                std::size_t memoryLimitMiB) {
    const auto tmpDir = s.m_config.dataDir / "tmp";
    std::error_code ec;
    std::filesystem::create_directories(tmpDir, ec);
    auto name = crypto::randomToken(12);
    if (!name) throw std::runtime_error(name.error().message);
    const auto upload = tmpDir / (name.value() + ".picture");
    const auto made = tmpDir / (name.value() + ".checked");
    struct Cleanup {
        std::filesystem::path a, b;
        ~Cleanup() {
            std::error_code e;
            std::filesystem::remove(a, e);
            std::filesystem::remove(b, e);
        }
    } cleanup{upload, made};
    {
        std::ofstream out(upload, std::ios::binary | std::ios::trunc);
        out.write(picture.data(), static_cast<std::streamsize>(picture.size()));
        if (!out) throw std::runtime_error("cannot write the upload");
    }
    ProcessOptions options;
    options.args = {command, upload.string(), "--output", made.string()};
    if (s.m_config.sandbox) options.args.push_back("--sandbox");
    options.capture = true;
    options.memoryLimitMiB = memoryLimitMiB;
    options.cpuLimitSeconds = 25;
    options.cleanEnvironment = true;
    options.singleProcess = true;
    options.maxOpenFiles = 64;
    options.maxFileSizeMiB = 16;
    auto run = runProcess(s.m_config.headlessExe, options, 20.0);
    if (!run) throw std::runtime_error(run.error().message);
    if (run->timedOut || run->exitCode != 0) {
        std::string why = run->errors;
        while (!why.empty() && (why.back() == '\n' || why.back() == '\r'))
            why.pop_back();
        if (why.empty() || why.size() > 300) why = "it could not be read";
        fail(422, "check_failed", "The picture was not accepted: " + why);
    }
    auto bytes = readLocalFile(made);
    if (!bytes || bytes->empty()) throw std::runtime_error("the picture checker wrote nothing");
    return {std::move(bytes.value()), run->output};
}

void PlatformService::Context::storeFile(const std::filesystem::path& where, std::span<const std::uint8_t> bytes) {
    std::error_code ec;
    std::filesystem::create_directories(where.parent_path(), ec);
    const auto part = where.string() + ".part";
    {
        std::ofstream out(part, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        if (!out) throw std::runtime_error("cannot store " + where.filename().string());
    }
    std::filesystem::rename(part, where, ec);
    if (ec) {
        std::filesystem::remove(part, ec);
        throw std::runtime_error("cannot store " + where.filename().string() + ": " + ec.message());
    }
}

struct PlatformService::Impl : PlatformService::Context {
    explicit Impl(PlatformService& service) : Context(service) {}

    // --- handlers: accounts -------------------------------------------------------------
    void registerAccount(const httplib::Request& req, httplib::Response& res) {
        limit("register:" + clientAddress(req), 10, 3600);
        const json body = parseBody(req);
        const std::string username = stringField(body, "username", 64, true, "The name");
        const std::string password = stringField(body, "password", online::kMaxPasswordLength, true, "The password");
        if (!online::isValidUsername(username)) {
            fail(400, "bad_username", "Names are 3 to 20 letters, digits or '_'");
        }
        if (password.size() < online::kMinPasswordLength) {
            fail(400, "weak_password", std::format("Passwords need at least {} characters", online::kMinPasswordLength));
        }
        checkWords(username, "The name");
        {
            std::lock_guard lock(s.m_dbMutex);
            if (userByName(username)) fail(409, "name_taken", "That name is taken");
        }
        auto hash = crypto::hashPassword(password, s.m_config.passwordHashing); // slow: outside the lock
        if (!hash) throw std::runtime_error(hash.error().message);
        std::lock_guard lock(s.m_dbMutex);
        Database::Transaction tx(db());
        if (userByName(username)) fail(409, "name_taken", "That name is taken");
        // --first-account-admin (docs/website.md): the person who sets up a
        // website on their computer makes the first account. (Strictly: a
        // website without an administrator makes the next account one.)
        bool admin = false;
        if (s.m_config.firstAccountAdmin) {
            auto any = db().prepare("SELECT COUNT(*) FROM users WHERE role = 'admin'");
            any.step();
            admin = any.integer(0) == 0;
        }
        auto st = db().prepare("INSERT INTO users (username, password_hash, role, created) VALUES (?1, ?2, ?3, ?4)");
        st.bind(1, username).bind(2, hash.value()).bind(3, admin ? "admin" : "user").bind(4, now());
        st.run();
        const std::int64_t id = db().lastInsertId();
        giveWelcomePixels(*this, id);
        const std::string token = createSession(id);
        tx.commit();
        auto user = userById(id);
        log::info("New account '{}' ({}){}", username, id, admin ? ", the first one: an administrator" : "");
        sendJson(res, 201, {{"user", user->info()}, {"token", token}});
    }

    void login(const httplib::Request& req, httplib::Response& res) {
        limit("login:" + clientAddress(req), 20, 60);
        const json body = parseBody(req);
        const std::string username = stringField(body, "username", 64, true, "The name");
        const std::string password = stringField(body, "password", online::kMaxPasswordLength, true, "The password");
        limit("login-name:" + username, 10, 60);
        std::optional<User> user;
        std::string stored;
        {
            std::lock_guard lock(s.m_dbMutex);
            user = userByName(username);
            if (user) {
                auto st = db().prepare("SELECT password_hash FROM users WHERE id = ?1");
                st.bind(1, user->id);
                if (st.step()) stored = st.text(0);
            }
        }
        const bool ok = crypto::verifyPassword(password, user ? stored : dummyHash);
        if (!user || !ok) fail(401, "bad_login", "Wrong name or password");
        if (user->banned) fail(403, "banned", "This account is banned");
        std::lock_guard lock(s.m_dbMutex);
        const std::string token = createSession(user->id);
        sendJson(res, 200, {{"user", user->info()}, {"token", token}});
    }

    void logout(const httplib::Request& req, httplib::Response& res) {
        const std::string token = bearer(req, "Bearer");
        if (!token.empty()) {
            std::lock_guard lock(s.m_dbMutex);
            auto st = db().prepare("DELETE FROM sessions WHERE token_hash = ?1");
            st.bind(1, crypto::toHex(crypto::hash256(token)));
            st.run();
        }
        sendJson(res, 200, json::object());
    }

    void me(const httplib::Request& req, httplib::Response& res) {
        const User user = requireUser(req);
        sendJson(res, 200, {{"user", user.info()}});
    }

    // --- handlers: games --------------------------------------------------------------------
    void listGames(const httplib::Request& req, httplib::Response& res) {
        const auto viewer = currentUser(req);
        const std::string search = req.get_param_value("search").substr(0, 100);
        const std::string sort = req.get_param_value("sort");
        int limitCount = 50;
        int offset = 0;
        try {
            if (req.has_param("limit")) limitCount = std::clamp(std::stoi(req.get_param_value("limit")), 1, 100);
            if (req.has_param("offset")) offset = std::clamp(std::stoi(req.get_param_value("offset")), 0, 100000);
        } catch (const std::exception&) {
            fail(400, "bad_request", "limit and offset must be numbers");
        }
        const std::string type = req.get_param_value("type").substr(0, 40);
        // ?group=ID: only that group's games (its page lists them).
        std::int64_t group = 0;
        try {
            if (req.has_param("group")) group = std::stoll(req.get_param_value("group"));
        } catch (const std::exception&) {
            fail(400, "bad_request", "group must be a number");
        }
        std::vector<GameRow> rows;
        std::set<std::int64_t> liked;
        std::set<std::int64_t> owned;
        {
            std::lock_guard lock(s.m_dbMutex);
            // Trending: plays in the last 7 days (Discover.cpp has the charts).
            const std::string trending = std::format(
                "COALESCE((SELECT SUM(d.plays) FROM game_days d WHERE d.game_id = g.id AND d.day >= {}), 0) DESC, "
                "g.plays DESC",
                now() / 86400 - 6);
            const std::string order = sort == "recent"   ? "g.updated DESC"
                                      : sort == "new"      ? "g.created DESC, g.id DESC"
                                      : sort == "liked"    ? "g.likes DESC, g.plays DESC, g.updated DESC"
                                      : sort == "trending" ? trending
                                                           : "g.plays DESC, g.updated DESC";
            auto st = db().prepare(std::format(
                "SELECT {} FROM games g JOIN users u ON u.id = g.owner_id WHERE g.visibility = 'public' AND "
                "g.hidden = 0 AND u.banned = 0 AND g.latest_version > 0 AND (?1 = '' OR g.title LIKE ?2 ESCAPE '\\' "
                "OR g.description LIKE ?2 ESCAPE '\\') AND (?5 = '' OR g.game_type = ?5) AND (?6 = 0 OR g.group_id = "
                "?6) "
                "ORDER BY {} LIMIT ?3 OFFSET ?4",
                kGameColumns, order));
            st.bind(1, search).bind(2, likePattern(search)).bind(3, limitCount).bind(4, offset).bind(5, type);
            st.bind(6, group);
            while (st.step()) rows.push_back(readGame(st));
            liked = likedGames(viewer, rows);
            owned = ownedGames(viewer, rows);
        }
        json games = json::array();
        for (auto& r : rows) games.push_back(gameJson(r, viewer, liked.contains(r.info.id), owned.contains(r.info.id)));
        if (sort == "playing") {
            std::stable_sort(games.begin(), games.end(),
                             [](const json& a, const json& b) { return a["playing"].get<int>() > b["playing"].get<int>(); });
        }
        sendJson(res, 200, {{"games", games}});
    }

    void myGames(const httplib::Request& req, httplib::Response& res) {
        const User user = requireUser(req);
        std::vector<GameRow> rows;
        {
            std::lock_guard lock(s.m_dbMutex);
            // Yours, and the games of groups whose role lets you make games (ADR 0078).
            auto st = db().prepare(std::format(
                "SELECT {} FROM games g JOIN users u ON u.id = g.owner_id WHERE g.owner_id = ?1 OR g.group_id IN "
                "(SELECT m.group_id FROM group_members m JOIN group_roles r ON r.id = m.role_id JOIN groups gr ON "
                "gr.id = m.group_id WHERE m.user_id = ?1 AND gr.hidden = 0 AND (r.rank = 255 OR (r.permissions & ?2) "
                "<> 0)) ORDER BY g.updated DESC",
                kGameColumns));
            st.bind(1, user.id).bind(2, kGroupGamesPermission);
            while (st.step()) {
                rows.push_back(readGame(st));
                rows.back().manager = true;
            }
        }
        json games = json::array();
        for (auto& r : rows) games.push_back(gameJson(r, user));
        sendJson(res, 200, {{"games", games}});
    }

    void getGame(const httplib::Request& req, httplib::Response& res) {
        const auto viewer = currentUser(req);
        const GameRow row = viewableGame(pathId(req), viewer);
        bool liked = false;
        bool owned = false;
        json store;
        {
            std::lock_guard lock(s.m_dbMutex);
            liked = likedGames(viewer, {row}).contains(row.info.id);
            owned = ownedGames(viewer, {row}).contains(row.info.id);
            store = storeOfGame(*this, row, viewer);
        }
        json game = gameJson(row, viewer, liked, owned);
        game["products"] = store;
        sendJson(res, 200, {{"game", game}});
    }

    // PUT / DELETE /games/{id}/like: people who like a game (docs/website.md).
    void like(const httplib::Request& req, httplib::Response& res) {
        const User user = requireUser(req);
        limit("like:" + std::to_string(user.id), 120, 3600);
        const std::int64_t id = pathId(req);
        const GameRow row = viewableGame(id, user);
        const bool liking = req.method == "PUT";
        std::lock_guard lock(s.m_dbMutex);
        Database::Transaction tx(db());
        auto st = db().prepare(liking ? "INSERT OR IGNORE INTO game_likes (game_id, user_id, created) VALUES (?1, ?2, ?3)"
                                      : "DELETE FROM game_likes WHERE game_id = ?1 AND user_id = ?2");
        st.bind(1, row.info.id).bind(2, user.id);
        if (liking) st.bind(3, now());
        st.run();
        auto update = db().prepare("UPDATE games SET likes = (SELECT COUNT(*) FROM game_likes WHERE game_id = ?1) WHERE id = ?1");
        update.bind(1, row.info.id);
        update.run();
        std::int64_t likes = 0;
        {
            auto count = db().prepare("SELECT likes FROM games WHERE id = ?1");
            count.bind(1, row.info.id);
            if (count.step()) likes = count.integer(0);
        }
        tx.commit();
        sendJson(res, 200, {{"likes", likes}, {"liked", liking}});
    }

    // The "group" of a game being made or moved: a group id, or 0 / null for none.
    static std::int64_t groupField(const json& body) {
        const auto it = body.find("group");
        if (it == body.end() || it->is_null()) return 0;
        if (!it->is_number_integer() || it->get<std::int64_t>() < 0)
            fail(400, "bad_request", "group must be a group's number");
        return it->get<std::int64_t>();
    }

    // A group `user` may make games for (with the database locked).
    GroupBrief groupForGames(const User& user, std::int64_t groupId) {
        auto group = groupBrief(*this, groupId);
        if (!group || (group->hidden && !user.admin())) fail(404, "not_found", "There is no such group");
        if (!user.admin() && (groupRights(*this, groupId, user.id) & kGroupGamesPermission) == 0) {
            fail(403, "forbidden",
                 std::format("Your role in {} does not let you make its games (it needs the games permission)",
                             group->name));
        }
        return *group;
    }

    void createGame(const httplib::Request& req, httplib::Response& res) {
        const User user = requireUser(req);
        requireCheckedEmail(user);
        limit("create-game:" + std::to_string(user.id), 20, 3600);
        const json body = parseBody(req);
        const std::string title =
            cleanLine(stringField(body, "title", online::kMaxGameTitleLength, true, "The title"), "The title");
        if (title.empty()) fail(400, "bad_request", "The title cannot be empty");
        const std::string description = cleanText(
            stringField(body, "description", online::kMaxGameDescriptionLength, false, "The description"),
            "The description");
        checkWords(title, "The title");
        checkWords(description, "The description");
        Visibility visibility = Visibility::Public;
        if (body.contains("visibility")) {
            const auto v = online::parseVisibility(stringField(body, "visibility", 20, true, "visibility"));
            if (!v) fail(400, "bad_request", "visibility is \"public\", \"unlisted\" or \"private\"");
            visibility = *v;
        }
        const std::int64_t groupId = groupField(body);
        std::lock_guard lock(s.m_dbMutex);
        Database::Transaction tx(db());
        // A group's game belongs to the group's owner (earnings go there) and
        // counts against the group's games, not the maker's own (ADR 0078).
        std::int64_t owner = user.id;
        if (groupId != 0) owner = groupForGames(user, groupId).ownerId;
        auto count = db().prepare("SELECT COUNT(*) FROM games WHERE (?2 = 0 AND owner_id = ?1 AND group_id = 0) OR "
                                  "(?2 <> 0 AND group_id = ?2)");
        count.bind(1, user.id).bind(2, groupId);
        count.step();
        if (static_cast<std::size_t>(count.integer(0)) >= s.m_config.maxGamesPerUser) {
            fail(429, "too_many_games",
                 groupId != 0 ? std::format("A group can have at most {} games", s.m_config.maxGamesPerUser)
                              : std::format("You can have at most {} games", s.m_config.maxGamesPerUser));
        }
        auto st =
            db().prepare("INSERT INTO games (owner_id, title, description, visibility, created, updated, group_id) "
                         "VALUES (?1, ?2, ?3, ?4, ?5, ?5, ?6)");
        st.bind(1, owner)
            .bind(2, title)
            .bind(3, description)
            .bind(4, online::visibilityName(visibility))
            .bind(5, now());
        st.bind(6, groupId);
        st.run();
        auto row = gameById(db().lastInsertId());
        if (groupId != 0) noteGroupGame(*this, groupId, user.id, true, title);
        tx.commit();
        row->manager = true;
        sendJson(res, 201, {{"game", gameJson(*row, user)}});
    }

    void updateGame(const httplib::Request& req, httplib::Response& res) {
        const User user = requireUser(req);
        const std::int64_t id = pathId(req);
        const json body = parseBody(req);
        if (body.contains("title") && body["title"].is_string()) checkWords(body["title"].get<std::string>(), "The title");
        if (body.contains("description") && body["description"].is_string()) {
            checkWords(body["description"].get<std::string>(), "The description");
        }
        std::lock_guard lock(s.m_dbMutex);
        auto row = gameById(id);
        if (!row || !managesGame(user, *row)) fail(404, "not_found", "There is no such game");
        Database::Transaction tx(db());
        if (body.contains("group")) moveGame(user, *row, groupField(body));
        if (body.contains("title")) {
            const std::string title =
                cleanLine(stringField(body, "title", online::kMaxGameTitleLength, true, "The title"), "The title");
            if (title.empty()) fail(400, "bad_request", "The title cannot be empty");
            auto st = db().prepare("UPDATE games SET title = ?1 WHERE id = ?2");
            st.bind(1, title).bind(2, id);
            st.run();
        }
        if (body.contains("description")) {
            auto st = db().prepare("UPDATE games SET description = ?1 WHERE id = ?2");
            st.bind(1, cleanText(stringField(body, "description", online::kMaxGameDescriptionLength, true, "The description"),
                                 "The description"))
                .bind(2, id);
            st.run();
        }
        if (body.contains("visibility")) {
            const auto v = online::parseVisibility(stringField(body, "visibility", 20, true, "visibility"));
            if (!v) fail(400, "bad_request", "visibility is \"public\", \"unlisted\" or \"private\"");
            auto st = db().prepare("UPDATE games SET visibility = ?1 WHERE id = ?2");
            st.bind(1, online::visibilityName(*v)).bind(2, id);
            st.run();
        }
        if (body.contains("price")) {
            if (!body["price"].is_number_integer()) fail(400, "bad_request", "price must be a whole number");
            const std::int64_t price = body["price"].get<std::int64_t>();
            if (price < 0 || price > kMaxGamePrice) {
                fail(400, "bad_request", std::format("price must be 0 (free) to {} Pixels", kMaxGamePrice));
            }
            auto st = db().prepare("UPDATE games SET price = ?1 WHERE id = ?2");
            st.bind(1, price).bind(2, id);
            st.run();
        }
        if (body.contains("maxPlayers")) {
            if (!body["maxPlayers"].is_number_integer()) fail(400, "bad_request", "maxPlayers must be a whole number");
            const int n = body["maxPlayers"].get<int>();
            if (n < 1 || n > 64) fail(400, "bad_request", "maxPlayers must be 1 to 64");
            auto st = db().prepare("UPDATE games SET max_players = ?1 WHERE id = ?2");
            st.bind(1, n).bind(2, id);
            st.run();
        }
        auto touch = db().prepare("UPDATE games SET updated = ?1 WHERE id = ?2");
        touch.bind(1, now()).bind(2, id);
        touch.run();
        tx.commit();
        auto updated = gameById(id);
        (void)managesGame(user, *updated);
        sendJson(res, 200, {{"game", gameJson(*updated, user)}});
    }

    // PATCH {group}: the game's owner gives it to a group they may make games
    // for (the group's owner then owns it), or the group's owner takes it
    // back as their own (0). Only the one who gets its earnings decides.
    void moveGame(const User& user, const GameRow& row, std::int64_t groupId) {
        if (groupId == row.info.groupId) return;
        if (!user.admin() && user.id != row.info.ownerId) {
            fail(403, "forbidden",
                 "Only the game's owner (the group's owner) can move it to another group or out of one");
        }
        std::int64_t owner = row.info.ownerId;
        if (groupId != 0) {
            owner = groupForGames(user, groupId).ownerId;
            auto count = db().prepare("SELECT COUNT(*) FROM games WHERE group_id = ?1");
            count.bind(1, groupId);
            count.step();
            if (static_cast<std::size_t>(count.integer(0)) >= s.m_config.maxGamesPerUser) {
                fail(429, "too_many_games",
                     std::format("A group can have at most {} games", s.m_config.maxGamesPerUser));
            }
        }
        auto st = db().prepare("UPDATE games SET group_id = ?1, owner_id = ?2 WHERE id = ?3");
        st.bind(1, groupId).bind(2, owner).bind(3, row.info.id);
        st.run();
        if (row.info.groupId != 0) noteGroupGame(*this, row.info.groupId, user.id, false, row.info.title);
        if (groupId != 0) noteGroupGame(*this, groupId, user.id, true, row.info.title);
        // Its servers carry the old owner's name; new ones start with the new owner.
        if (owner != row.info.ownerId) s.m_fleet->stopGame(row.info.id);
    }

    void publish(const httplib::Request& req, httplib::Response& res) {
        const User user = requireUser(req);
        requireCheckedEmail(user);
        const std::int64_t id = pathId(req);
        {
            std::lock_guard lock(s.m_dbMutex);
            auto row = gameById(id);
            if (!row || !managesGame(user, *row)) fail(404, "not_found", "There is no such game of yours");
        }
        limit("publish:" + std::to_string(user.id), 30, 3600);
        if (req.body.size() > project::kMaxPackageBytes) fail(413, "too_large", "The game is too large");
        if (req.body.size() < 12) fail(400, "bad_request", "Send the game package as the request body");
        const std::string notes = cleanText(req.get_param_value("notes").substr(0, 500), "The notes");
        sendJson(res, 201, publishPackage(id, user.username, req.body, notes));
    }

    // Checks a game package in its own process and keeps it as the game's
    // next version; the answer to a publish ({version, report}).
    json publishPackage(std::int64_t id, const std::string& by, std::string_view upload, const std::string& notes) {
        // The upload goes to a file and is checked by px-headless in its own,
        // limited process; only its re-encoded output is kept.
        const auto tmpDir = s.m_config.dataDir / "tmp";
        std::error_code ec;
        std::filesystem::create_directories(tmpDir, ec);
        auto name = crypto::randomToken(12);
        if (!name) throw std::runtime_error(name.error().message);
        const auto uploadFile = tmpDir / (name.value() + ".upload.pxpkg");
        const auto checked = tmpDir / (name.value() + ".checked.pxpkg");
        const auto forPlayers = tmpDir / (name.value() + ".player.pxpkg");
        struct Cleanup {
            std::filesystem::path a, b, c;
            ~Cleanup() {
                std::error_code e;
                std::filesystem::remove(a, e);
                std::filesystem::remove(b, e);
                std::filesystem::remove(c, e);
            }
        } cleanup{uploadFile, checked, forPlayers};
        {
            std::ofstream out(uploadFile, std::ios::binary | std::ios::trunc);
            out.write(upload.data(), static_cast<std::streamsize>(upload.size()));
            if (!out) throw std::runtime_error("cannot write the upload");
        }
        ProcessOptions options;
        options.args = {"--check-package", uploadFile.string(), "--output",      checked.string(),
                        "--player-output", forPlayers.string(), "--ticks", std::to_string(s.m_config.checkTicks)};
        if (s.m_config.sandbox) options.args.push_back("--sandbox");
        options.memoryLimitMiB = s.m_config.checkMemoryMiB;
        options.cpuLimitSeconds = static_cast<int>(s.m_config.checkTimeoutSeconds) + 5;
        options.cleanEnvironment = true;
        options.singleProcess = true;
        options.maxOpenFiles = 64;
        options.maxFileSizeMiB = 512;
        auto run = runProcess(s.m_config.headlessExe, options, s.m_config.checkTimeoutSeconds);
        if (!run) throw std::runtime_error(run.error().message);
        if (run->timedOut) fail(422, "check_failed", "The game took too long to load and was not accepted");
        if (run->exitCode != 0) {
            std::string why = run->errors;
            while (!why.empty() && (why.back() == '\n' || why.back() == '\r')) why.pop_back();
            if (why.size() > 800) why = why.substr(0, 800) + "...";
            if (run->exitCode != 1 || why.empty()) {
                log::warn("Package check for game {} stopped with code {}: {}", id, run->exitCode, why);
                why = "the checker stopped unexpectedly (the game may use too much memory)";
            }
            fail(422, "check_failed", "The game was not accepted: " + why);
        }
        auto report = online::reportFromJson(run->output);
        if (!report) throw std::runtime_error(report.error().message);
        // The full package is for the game's servers; players download the
        // one without the server's scripts.
        const auto store = [&](const std::filesystem::path& file) {
            auto read = readLocalFile(file);
            if (!read || read->empty()) throw std::runtime_error("the checker wrote no package");
            const std::string hash = crypto::toHex(crypto::hash256(read.value()));
            const auto stored = packagePath(hash);
            std::error_code e;
            if (!std::filesystem::exists(stored, e)) {
                std::filesystem::create_directories(stored.parent_path(), e);
                std::filesystem::rename(file, stored, e);
                if (e) {
                    std::filesystem::copy_file(file, stored, std::filesystem::copy_options::overwrite_existing, e);
                    if (e) throw std::runtime_error("cannot store the package: " + e.message());
                }
            }
            return std::pair{hash, read->size()};
        };
        const auto [hash, size] = store(checked);
        const auto playerHash = store(forPlayers).first;

        std::lock_guard lock(s.m_dbMutex);
        Database::Transaction tx(db());
        auto next = db().prepare("SELECT COALESCE(MAX(number), 0) + 1 FROM versions WHERE game_id = ?1");
        next.bind(1, id);
        next.step();
        const int number = static_cast<int>(next.integer(0));
        auto st = db().prepare(
            "INSERT INTO versions (game_id, number, package_hash, bytes, notes, engine_version, script_errors, report, "
            "created, leaderboards, products, player_package_hash) VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, "
            "?11, ?12)");
        st.bind(1, id)
            .bind(2, number)
            .bind(3, hash)
            .bind(4, static_cast<std::int64_t>(size))
            .bind(5, notes)
            .bind(6, std::string(version::string))
            .bind(7, report->scriptErrors)
            .bind(8, run->output)
            .bind(9, now())
            .bind(10, online::leaderboardsToJson(report->leaderboards))
            .bind(11, online::productsToJson(report->products))
            .bind(12, playerHash);
        st.run();
        auto upd = db().prepare("UPDATE games SET latest_version = ?1, game_type = ?2, updated = ?3 WHERE id = ?4");
        upd.bind(1, number).bind(2, report->gameType).bind(3, now()).bind(4, id);
        upd.run();
        tx.commit();
        log::info("'{}' published version {} of game {} ({} bytes, {})", by, number, id, size, hash);
        online::VersionInfo v{number, hash, size, notes, std::string(version::string), report->scriptErrors, now()};
        return {{"version", v}, {"report", json::parse(run->output)}};
    }

    // --- thumbnails -------------------------------------------------------------------------


    void uploadThumbnail(const httplib::Request& req, httplib::Response& res) {
        const User user = requireUser(req);
        const std::int64_t id = pathId(req);
        {
            std::lock_guard lock(s.m_dbMutex);
            auto row = gameById(id);
            if (!row || !managesGame(user, *row)) fail(404, "not_found", "There is no such game of yours");
        }
        limit("thumbnail:" + std::to_string(user.id), 30, 3600);
        sendJson(res, 200, {{"thumbnail", storeThumbnail(id, req.body)}});
    }

    // Checks a picture in its own process and makes it the game's; its hash.
    std::string storeThumbnail(std::int64_t id, std::string_view picture) {
        if (picture.size() > online::kMaxThumbnailUploadBytes) fail(413, "too_large", "The picture is larger than 4 MiB");
        if (picture.size() < 8) fail(400, "bad_request", "Send a PNG or JPEG picture as the request body");
        const CheckedPicture png = checkPicture(picture, "--check-thumbnail", 512);
        const std::string hash = crypto::toHex(crypto::hash256(png.bytes)).substr(0, 32);
        const auto stored = thumbnailPath(hash);
        storeFile(stored, png.bytes);
        std::string previous;
        {
            std::lock_guard lock(s.m_dbMutex);
            auto old = db().prepare("SELECT thumbnail FROM games WHERE id = ?1");
            old.bind(1, id);
            previous = old.step() ? old.text(0) : std::string();
            auto st = db().prepare("UPDATE games SET thumbnail = ?1 WHERE id = ?2");
            st.bind(1, hash).bind(2, id);
            st.run();
        }
        if (!previous.empty() && previous != hash) {
            // (Backups take the files lock, then the database's: the same order here.)
            std::lock_guard files(s.m_fileRemovalMutex);
            std::lock_guard lock(s.m_dbMutex);
            auto used = db().prepare("SELECT COUNT(*) FROM games WHERE thumbnail = ?1");
            used.bind(1, previous);
            std::error_code ec;
            if (used.step() && used.integer(0) == 0) std::filesystem::remove(thumbnailPath(previous), ec);
        }
        return hash;
    }

    void getThumbnail(const httplib::Request& req, httplib::Response& res) {
        const auto viewer = currentUser(req);
        const GameRow row = viewableGame(pathId(req), viewer);
        if (row.info.thumbnail.empty()) fail(404, "not_found", "This game has no picture");
        const auto file = thumbnailPath(row.info.thumbnail);
        auto png = readLocalFile(file);
        if (!png) fail(404, "not_found", "This game has no picture");
        const std::string etag = "\"" + row.info.thumbnail + "\"";
        res.set_header("ETag", etag);
        res.set_header("Cache-Control", "no-cache");
        if (req.get_header_value("If-None-Match") == etag) {
            res.status = 304;
            return;
        }
        res.set_content(std::string(png->begin(), png->end()), "image/png");
    }

    void listVersions(const httplib::Request& req, httplib::Response& res) {
        const User user = requireUser(req);
        const std::int64_t id = pathId(req);
        std::lock_guard lock(s.m_dbMutex);
        auto row = gameById(id);
        if (!row || !managesGame(user, *row)) fail(404, "not_found", "There is no such game");
        auto st = db().prepare(
            "SELECT number, package_hash, bytes, notes, engine_version, script_errors, created FROM versions WHERE "
            "game_id = ?1 ORDER BY number DESC");
        st.bind(1, id);
        json versions = json::array();
        while (st.step()) {
            online::VersionInfo v{static_cast<int>(st.integer(0)), st.text(1), static_cast<std::uint64_t>(st.integer(2)),
                                  st.text(3), st.text(4), static_cast<int>(st.integer(5)), st.integer(6)};
            versions.push_back(v);
        }
        sendJson(res, 200, {{"versions", versions}});
    }

    void downloadPackage(const httplib::Request& req, httplib::Response& res) {
        const std::string hash = req.matches[1].str();
        const auto viewer = currentUser(req);
        bool allowed = false;
        {
            // Players get a version's players' package. The full one, with the
            // server's scripts, goes only to the game's owner (and moderators),
            // unless the version has no players' package (published before 0.23).
            std::lock_guard lock(s.m_dbMutex);
            auto st = db().prepare(
                "SELECT game_id, package_hash = ?1, player_package_hash FROM versions WHERE package_hash = ?1 OR "
                "player_package_hash = ?1");
            st.bind(1, hash);
            struct Use {
                std::int64_t game;
                bool full;
                bool split;
            };
            std::vector<Use> uses;
            while (st.step()) uses.push_back({st.integer(0), st.integer(1) != 0, !st.text(2).empty()});
            for (const Use& use : uses) {
                auto row = gameById(use.game);
                if (!row) continue;
                const bool owner = managesGame(viewer, *row);
                if (!mayView(viewer, *row)) continue;
                if (!use.full || !use.split || owner) allowed = true;
            }
        }
        const auto file = packagePath(hash);
        std::error_code ec;
        const auto size = std::filesystem::file_size(file, ec);
        if (!allowed || ec) fail(404, "not_found", "There is no such package");
        auto stream = std::make_shared<std::ifstream>(file, std::ios::binary);
        res.set_content_provider(static_cast<std::size_t>(size), "application/octet-stream",
                                 [stream](std::size_t offset, std::size_t length, httplib::DataSink& sink) {
                                     std::vector<char> buffer(std::min<std::size_t>(length, 64 * 1024));
                                     stream->seekg(static_cast<std::streamoff>(offset));
                                     stream->read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
                                     const auto n = stream->gcount();
                                     if (n <= 0) return false;
                                     return sink.write(buffer.data(), static_cast<std::size_t>(n));
                                 });
    }

    void join(const httplib::Request& req, httplib::Response& res) {
        const User user = requireUser(req);
        limit("join:" + std::to_string(user.id), 30, 60);
        const std::int64_t id = pathId(req);
        const GameRow row = viewableGame(id, user);
        if (row.info.hidden && !user.admin()) fail(403, "hidden", "This game has been taken down by a moderator");
        if (row.info.latestVersion == 0) fail(409, "not_published", "This game has not been published yet");
        {
            std::lock_guard lock(s.m_dbMutex);
            if (!user.admin() && !mayPlay(user, row)) {
                fail(402, "buy_first", std::format("Buy this game first ({} Pixels)", row.info.price));
            }
        }
        Fleet::GameRef ref{id, row.info.latestVersion, packagePath(row.info.packageHash), row.info.maxPlayers,
                           row.info.title};
        std::set<std::string> avoid;
        {
            std::lock_guard lock(s.m_dbMutex);
            avoid = blockedWith(user.id); // never in one server with someone blocked either way
        }
        auto seat = s.m_fleet->reserve(ref, std::to_string(user.id), avoid);
        if (!seat) failSeat(seat.error());
        addressSeat(req, *seat);
        sendJson(res, 200, {{"ticket", issueTicket(user, row.info.id, row.info.latestVersion, row.info.packageHash, *seat)}});
    }

    // The server list (docs/platform.md#server-list): the game's servers
    // running its latest version, without those holding someone this player
    // blocked or who blocked them; friends there are named when they let
    // friends join.
    void listServers(const httplib::Request& req, httplib::Response& res) {
        const User user = requireUser(req);
        limit("servers:" + std::to_string(user.id), 120, 60);
        const GameRow row = viewableGame(pathId(req), user);
        json list = json::array();
        if (row.info.latestVersion > 0 && (!row.info.hidden || user.admin())) {
            const auto servers = s.m_fleet->servers(row.info.id, row.info.latestVersion);
            std::lock_guard lock(s.m_dbMutex);
            const std::set<std::string> avoid = blockedWith(user.id);
            std::map<std::string, std::pair<std::string, int>> friends; // id -> name, portrait (those who let friends join)
            auto st = db().prepare("SELECT u.id, u.username, u.avatar FROM friends f JOIN users u ON u.id = f.friend_id "
                                   "WHERE f.user_id = ?1 AND u.join_policy = 'friends' AND u.deleted = 0");
            st.bind(1, user.id);
            while (st.step()) friends[std::to_string(st.integer(0))] = {st.text(1), static_cast<int>(st.integer(2))};
            for (const auto& v : servers) {
                if (std::any_of(v.playerIds.begin(), v.playerIds.end(), [&](const std::string& p) { return avoid.contains(p); })) {
                    continue;
                }
                json names = json::array();
                bool here = false;
                for (const auto& p : v.playerIds) {
                    if (p == std::to_string(user.id)) here = true;
                    if (const auto f = friends.find(p); f != friends.end()) {
                        names.push_back({{"username", f->second.first}, {"avatar", f->second.second}});
                    }
                }
                list.push_back({{"number", v.number},
                                {"players", v.players},
                                {"maxPlayers", v.maxPlayers},
                                {"full", v.players >= static_cast<std::size_t>(std::max(1, v.maxPlayers))},
                                {"friends", names},
                                {"you", here},
                                {"minutes", static_cast<std::int64_t>(v.ageSeconds / 60.0)}});
            }
        }
        sendJson(res, 200, {{"servers", list}, {"maxPlayers", row.info.maxPlayers}});
    }

    // Coming back (docs/platform.md#coming-back): a ticket to the game server
    // that holds this player now (their connection was lost, their place is
    // kept), whatever way they joined. Not counted as a play.
    void rejoin(const httplib::Request& req, httplib::Response& res) {
        const User user = requireUser(req);
        limit("join:" + std::to_string(user.id), 30, 60);
        const auto where = s.m_fleet->whereIs(std::to_string(user.id));
        if (!where) fail(409, "not_playing", "You are not in a game now");
        std::string packageHash;
        GameRow row;
        {
            std::lock_guard lock(s.m_dbMutex);
            auto game = gameById(where->gameId);
            if (!game || !mayView(user, *game)) fail(409, "not_playing", "You are not in a game now");
            if (game->info.hidden && !user.admin()) fail(403, "hidden", "This game has been taken down by a moderator");
            auto st = db().prepare("SELECT package_hash FROM versions WHERE game_id = ?1 AND number = ?2");
            st.bind(1, where->gameId).bind(2, where->version);
            if (!st.step()) fail(409, "not_found", "That version of the game is gone");
            packageHash = st.text(0);
            row = *game;
        }
        auto seat = s.m_fleet->reserveIn(where->session, std::to_string(user.id));
        if (!seat) failSeat(seat.error());
        addressSeat(req, *seat);
        sendJson(res, 200, {{"ticket", issueTicket(user, row.info.id, where->version, packageHash, *seat, false)},
                            {"gameId", row.info.id}});
    }

    // Joining one server from the list.
    void joinServer(const httplib::Request& req, httplib::Response& res) {
        const User user = requireUser(req);
        limit("join:" + std::to_string(user.id), 30, 60);
        const std::int64_t id = pathId(req);
        const int number = std::stoi(req.matches[2].str());
        const GameRow row = viewableGame(id, user);
        if (row.info.hidden && !user.admin()) fail(403, "hidden", "This game has been taken down by a moderator");
        if (row.info.latestVersion == 0) fail(409, "not_published", "This game has not been published yet");
        std::set<std::string> avoid;
        {
            std::lock_guard lock(s.m_dbMutex);
            if (!user.admin() && !mayPlay(user, row)) {
                fail(402, "buy_first", std::format("Buy this game first ({} Pixels)", row.info.price));
            }
            avoid = blockedWith(user.id);
        }
        auto seat = s.m_fleet->reserveNumber(id, row.info.latestVersion, number, std::to_string(user.id), avoid);
        if (!seat) failSeat(seat.error());
        addressSeat(req, *seat);
        sendJson(res, 200, {{"ticket", issueTicket(user, row.info.id, row.info.latestVersion, row.info.packageHash, *seat)}});
    }

    void reportGame(const httplib::Request& req, httplib::Response& res) {
        const User user = requireUser(req);
        limit("report:" + std::to_string(user.id), 10, 3600);
        const std::int64_t id = pathId(req);
        (void)viewableGame(id, user);
        const json body = parseBody(req);
        const std::string reason = cleanText(stringField(body, "reason", online::kMaxReportLength, true, "The reason"), "The reason");
        if (reason.empty()) fail(400, "bad_request", "Say what is wrong");
        std::lock_guard lock(s.m_dbMutex);
        auto st = db().prepare("INSERT INTO reports (game_id, reporter_id, reason, created) VALUES (?1, ?2, ?3, ?4)");
        st.bind(1, id).bind(2, user.id).bind(3, reason).bind(4, now());
        st.run();
        sendJson(res, 201, {{"report", db().lastInsertId()}});
    }

    std::string storedData(std::int64_t gameId, std::int64_t userId) {
        auto st = db().prepare("SELECT data FROM player_data WHERE game_id = ?1 AND user_id = ?2");
        st.bind(1, gameId).bind(2, userId);
        return st.step() ? st.text(0) : std::string("{}");
    }

    void ownerPlayerData(const httplib::Request& req, httplib::Response& res) {
        const User user = requireUser(req);
        const std::int64_t id = pathId(req);
        std::lock_guard lock(s.m_dbMutex);
        auto row = gameById(id);
        if (!row || !managesGame(user, *row)) fail(404, "not_found", "There is no such game");
        auto player = userByName(req.matches[2].str());
        if (!player) fail(404, "not_found", "There is no such player");
        sendJson(res, 200, {{"data", json::parse(storedData(id, player->id))}});
    }

    // --- handlers: moderation ------------------------------------------------------------
    void listReports(const httplib::Request& req, httplib::Response& res) {
        (void)requireAdmin(req);
        const bool openOnly = req.get_param_value("state") != "all";
        std::lock_guard lock(s.m_dbMutex);
        auto st = db().prepare(std::format(
            "SELECT r.id, r.game_id, g.title, u.username, r.reason, r.state, r.resolution, r.created FROM reports r "
            "JOIN games g ON g.id = r.game_id JOIN users u ON u.id = r.reporter_id {} ORDER BY r.id DESC LIMIT 500",
            openOnly ? "WHERE r.state = 'open'" : ""));
        json reports = json::array();
        while (st.step()) {
            online::ReportInfo r{st.integer(0), st.integer(1), st.text(2), st.text(3),
                                 st.text(4),    st.text(5),    st.text(6), st.integer(7)};
            reports.push_back(r);
        }
        sendJson(res, 200, {{"reports", reports}});
    }

    void hideGame(const User& admin, std::int64_t id, bool hidden, const std::string& note) {
        auto row = gameById(id);
        if (!row) fail(404, "not_found", "There is no such game");
        auto st = db().prepare("UPDATE games SET hidden = ?1, hidden_note = ?2 WHERE id = ?3");
        st.bind(1, hidden ? 1 : 0).bind(2, hidden ? note : std::string()).bind(3, id);
        st.run();
        audit(admin, hidden ? "hide_game" : "unhide_game", std::format("game {} '{}'", id, row->info.title), note);
        if (hidden) s.m_fleet->stopGame(id);
    }

    void resolveReport(const httplib::Request& req, httplib::Response& res) {
        const User admin = requireAdmin(req);
        const std::int64_t id = pathId(req);
        const json body = parseBody(req);
        const std::string action = stringField(body, "action", 20, true, "action");
        const std::string note = cleanText(stringField(body, "note", 500, false, "The note"), "The note");
        std::lock_guard lock(s.m_dbMutex);
        auto st = db().prepare("SELECT game_id FROM reports WHERE id = ?1");
        st.bind(1, id);
        if (!st.step()) fail(404, "not_found", "There is no such report");
        const std::int64_t gameId = st.integer(0);
        Database::Transaction tx(db());
        if (action == "hide_game") {
            hideGame(admin, gameId, true, note);
        } else if (action == "ban_owner") {
            auto row = gameById(gameId);
            auto owner = userById(row->info.ownerId);
            banUser(admin, *owner, true, note);
        } else if (action != "dismiss") {
            fail(400, "bad_request", "action is \"dismiss\", \"hide_game\" or \"ban_owner\"");
        }
        auto upd = db().prepare(
            "UPDATE reports SET state = 'resolved', resolution = ?1, resolved_by = ?2, resolved_at = ?3 WHERE id = ?4");
        upd.bind(1, note.empty() ? action : action + ": " + note).bind(2, admin.id).bind(3, now()).bind(4, id);
        upd.run();
        audit(admin, "resolve_report", std::format("report {}", id), action);
        tx.commit();
        sendJson(res, 200, json::object());
    }

    void adminHide(const httplib::Request& req, httplib::Response& res) {
        const User admin = requireAdmin(req);
        const json body = parseBody(req);
        if (!body.contains("hidden") || !body["hidden"].is_boolean()) fail(400, "bad_request", "hidden must be true or false");
        const std::string note = cleanText(stringField(body, "note", 500, false, "The note"), "The note");
        std::lock_guard lock(s.m_dbMutex);
        hideGame(admin, pathId(req), body["hidden"].get<bool>(), note);
        sendJson(res, 200, json::object());
    }

    void adminBan(const httplib::Request& req, httplib::Response& res) {
        const User admin = requireAdmin(req);
        const json body = parseBody(req);
        if (!body.contains("banned") || !body["banned"].is_boolean()) fail(400, "bad_request", "banned must be true or false");
        const std::string note = cleanText(stringField(body, "note", 500, false, "The note"), "The note");
        std::lock_guard lock(s.m_dbMutex);
        auto target = userByName(req.matches[1].str());
        if (!target) fail(404, "not_found", "There is no such account");
        if (target->id == admin.id) fail(400, "bad_request", "You cannot ban yourself");
        banUser(admin, *target, body["banned"].get<bool>(), note);
        sendJson(res, 200, json::object());
    }

    void auditLog(const httplib::Request& req, httplib::Response& res) {
        (void)requireAdmin(req);
        int n = 100;
        try {
            if (req.has_param("limit")) n = std::clamp(std::stoi(req.get_param_value("limit")), 1, 1000);
        } catch (const std::exception&) {
        }
        std::lock_guard lock(s.m_dbMutex);
        auto st = db().prepare(
            "SELECT a.id, a.at, u.username, a.action, a.target, a.detail FROM audit a JOIN users u ON u.id = a.actor_id "
            "ORDER BY a.id DESC LIMIT ?1");
        st.bind(1, n);
        json entries = json::array();
        while (st.step()) {
            online::AuditEntry e{st.integer(0), st.integer(1), st.text(2), st.text(3), st.text(4), st.text(5)};
            entries.push_back(e);
        }
        sendJson(res, 200, {{"entries", entries}});
    }

    // --- handlers: game servers ------------------------------------------------------------
    void serverReady(const httplib::Request& req, httplib::Response& res) {
        const std::string session = requireServer(req);
        const json body = parseBody(req);
        const int port = body.value("port", 0);
        s.m_fleet->ready(session, static_cast<std::uint16_t>(port));
        sendJson(res, 200, json::object());
    }

    void serverHeartbeat(const httplib::Request& req, httplib::Response& res) {
        const std::string session = requireServer(req);
        const json body = parseBody(req);
        std::vector<std::string> players;
        if (body.contains("players") && body["players"].is_array() && body["players"].size() <= 256) {
            for (const auto& p : body["players"]) {
                if (p.is_string()) players.push_back(p.get<std::string>());
            }
        }
        const bool stop = s.m_fleet->heartbeat(session, players);
        sendJson(res, 200, {{"stop", stop}});
    }

    std::int64_t serverPlayer(const httplib::Request& req, const std::string& session) {
        const std::string userId = req.matches[1].str();
        if (!s.m_fleet->holdsPlayer(session, userId)) {
            fail(403, "not_here", "That player was not sent to this server");
        }
        try {
            return std::stoll(userId);
        } catch (const std::exception&) {
            fail(404, "not_found", "No such player");
        }
    }

    // A player's chat report from a game server (docs/chat.md): it becomes a
    // report about the account, with what that player said lately.
    void serverChatReport(const httplib::Request& req, httplib::Response& res) {
        const std::string session = requireServer(req);
        const json body = parseBody(req);
        const std::string reporterText = stringField(body, "reporter", 20, true, "The reporter");
        const std::string reportedText = stringField(body, "reported", 20, true, "The reported player");
        std::int64_t reporter = 0;
        std::int64_t reported = 0;
        try {
            reporter = std::stoll(reporterText);
            reported = std::stoll(reportedText);
        } catch (const std::exception&) {
            fail(400, "bad_request", "Unknown players");
        }
        if (!s.m_fleet->holdsPlayer(session, reporterText)) fail(403, "not_here", "That player is not on this server");
        if (reporter == reported) fail(400, "bad_request", "A player cannot report themselves");
        limit("report:" + std::to_string(reporter), 10, 3600);
        const std::string reason = cleanText(stringField(body, "reason", 200, false, "The reason"), "The reason");
        std::string said;
        if (const auto it = body.find("said"); it != body.end() && it->is_array()) {
            int n = 0;
            for (const auto& line : *it) {
                if (!line.is_string() || ++n > 20) break;
                said += "\n- " + cleanText(line.get<std::string>().substr(0, 300), "A line");
            }
        }
        const auto game = s.m_fleet->gameOf(session);
        std::lock_guard lock(s.m_dbMutex);
        std::string title = "a game";
        if (game) {
            if (auto row = gameById(*game)) title = "'" + row->info.title + "'";
        }
        {
            auto known = db().prepare("SELECT 1 FROM users WHERE id = ?1");
            known.bind(1, reported);
            if (!known.step()) fail(404, "not_found", "No such player");
        }
        const std::string text = std::format("Chat in {}: {}\nWhat they said lately (recorded by the game server):{}",
                                             title, reason.empty() ? std::string("(no reason given)") : reason,
                                             said.empty() ? std::string(" nothing") : said);
        auto st = db().prepare("INSERT INTO user_reports (user_id, reporter_id, reason, created) VALUES (?1, ?2, ?3, ?4)");
        st.bind(1, reported).bind(2, reporter).bind(3, text).bind(4, now());
        st.run();
        sendJson(res, 201, {{"report", db().lastInsertId()}});
    }

    void serverLoadData(const httplib::Request& req, httplib::Response& res) {
        const std::string session = requireServer(req);
        const std::int64_t user = serverPlayer(req, session);
        const auto game = s.m_fleet->gameOf(session);
        if (!game) fail(404, "not_found", "Unknown session");
        std::lock_guard lock(s.m_dbMutex);
        // The player's groups come with their data: scripts read them
        // (Groups.of, docs/scripting.md#groups), and they stay the same while
        // the player is on this server.
        const auto row = gameById(*game);
        sendJson(res, 200,
                 {{"data", json::parse(storedData(*game, user))},
                  {"groups", playerGroups(*this, user, row ? row->info.groupId : 0)}});
    }

    void serverSaveData(const httplib::Request& req, httplib::Response& res) {
        const std::string session = requireServer(req);
        const std::int64_t user = serverPlayer(req, session);
        const auto game = s.m_fleet->gameOf(session);
        if (!game) fail(404, "not_found", "Unknown session");
        const json body = parseBody(req, 2 * runtime::kMaxPlayerDataBytes + 1024);
        if (!body.contains("data")) fail(400, "bad_request", "data is required");
        auto data = online::playerDataFromJson(body["data"].dump());
        if (!data) fail(400, "bad_data", data.error().message);
        const std::string normalized = online::playerDataToJson(data.value());
        {
            std::lock_guard lock(s.m_dbMutex);
            auto st = db().prepare(
                "INSERT INTO player_data (game_id, user_id, data, updated) VALUES (?1, ?2, ?3, ?4) "
                "ON CONFLICT(game_id, user_id) DO UPDATE SET data = excluded.data, updated = excluded.updated");
            st.bind(1, *game).bind(2, user).bind(3, normalized).bind(4, now());
            st.run();
        }
        if (body.value("release", false)) s.m_fleet->release(session, std::to_string(user));
        sendJson(res, 200, json::object());
    }

    void serverRelease(const httplib::Request& req, httplib::Response& res) {
        const std::string session = requireServer(req);
        const std::int64_t user = serverPlayer(req, session);
        s.m_fleet->release(session, std::to_string(user));
        sendJson(res, 200, json::object());
    }

    void serverEnded(const httplib::Request& req, httplib::Response& res) {
        const std::string session = requireServer(req);
        sendJson(res, 200, json::object());
        // Ending waits for the process; do it after answering.
        std::thread([fleet = s.m_fleet.get(), session] { fleet->ended(session); }).detach();
    }

    // --- a page for browsers -------------------------------------------------------------------
    // --- handlers: the browser page and player (docs/platform.md#browsers) ------------------
    [[nodiscard]] bool hasWebPlayer() const {
        std::error_code ec;
        return !s.m_config.webPlayerDir.empty() &&
               std::filesystem::is_regular_file(s.m_config.webPlayerDir / "px-player.js", ec);
    }

    static void pageHeaders(httplib::Response& res) {
        // Scripts only from here (WebAssembly needs 'wasm-unsafe-eval'); game
        // servers are reached over ws: / wss: on their own ports.
        res.set_header("Content-Security-Policy",
                       "default-src 'none'; script-src 'self' 'wasm-unsafe-eval'; style-src 'self'; "
                       "connect-src 'self' ws: wss:; img-src 'self' data: blob:; base-uri 'none'; "
                       "form-action 'self'; frame-ancestors 'none'");
        res.set_header("X-Frame-Options", "DENY");
        res.set_header("Referrer-Policy", "no-referrer");
        res.set_header("Cache-Control", "no-cache");
    }

    void playPage(const httplib::Request& req, httplib::Response& res) {
        const std::string name = req.matches.size() > 1 && req.matches[1].matched ? req.matches[1].str() : "play.html";
        const auto file = findWebFile(name);
        if (!file) fail(404, "not_found", "There is no such page");
        pageHeaders(res);
        res.set_content(std::string(file->content), file->contentType);
    }

    // px-player.js / .wasm / .data from the WebAssembly build, revalidated
    // with an ETag so browsers keep their copy until it changes.
    void playerFile(const httplib::Request& req, httplib::Response& res) {
        const std::string name = req.matches[1].str();
        if (!hasWebPlayer()) fail(404, "not_found", "This platform has no browser player");
        const auto file = s.m_config.webPlayerDir / name;
        std::error_code ec;
        const auto size = std::filesystem::file_size(file, ec);
        const auto written = ec ? std::filesystem::file_time_type{} : std::filesystem::last_write_time(file, ec);
        if (ec) fail(404, "not_found", "There is no such file");
        const std::string etag =
            std::format("\"{:x}-{:x}\"", size, static_cast<std::uint64_t>(written.time_since_epoch().count()));
        res.set_header("ETag", etag);
        res.set_header("Cache-Control", "no-cache");
        if (req.get_header_value("If-None-Match") == etag) {
            res.status = 304;
            return;
        }
        const std::string type = name.ends_with(".wasm") ? "application/wasm"
                                 : name.ends_with(".js") ? "text/javascript; charset=utf-8"
                                                         : "application/octet-stream";
        auto stream = std::make_shared<std::ifstream>(file, std::ios::binary);
        res.set_content_provider(static_cast<std::size_t>(size), type,
                                 [stream](std::size_t offset, std::size_t length, httplib::DataSink& sink) {
                                     std::vector<char> buffer(std::min<std::size_t>(length, 256 * 1024));
                                     stream->seekg(static_cast<std::streamoff>(offset));
                                     stream->read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
                                     const auto n = stream->gcount();
                                     if (n <= 0) return false;
                                     return sink.write(buffer.data(), static_cast<std::size_t>(n));
                                 });
    }

    // The website lives at /play (docs/website.md).
    void home(const httplib::Request&, httplib::Response& res) { res.set_redirect("/play"); }
};

// =============================================================================================

PlatformService::PlatformService(ServiceConfig config) : m_config(std::move(config)) {}

PlatformService::~PlatformService() { stop(); }

Result<std::unique_ptr<PlatformService>> PlatformService::create(ServiceConfig config) {
    auto service = std::unique_ptr<PlatformService>(new PlatformService(std::move(config)));
    if (auto s = service->initialize(); !s) return s.error();
    return service;
}

Status PlatformService::initialize() {
    std::error_code ec;
    std::filesystem::create_directories(m_config.dataDir / "packages", ec);
    std::filesystem::create_directories(m_config.dataDir / "logs", ec);
    if (ec) return makeError(ErrorCode::IoError, "Cannot create {}: {}", m_config.dataDir.string(), ec.message());

    // The signing key: created once, kept private to this account.
    const auto keyFile = m_config.dataDir / "platform.key";
    std::ifstream in(keyFile);
    std::string seedHex;
    if (in >> seedHex) {
        const auto seed = crypto::fromHex(seedHex);
        if (!seed || seed->size() != 32) return makeError(ErrorCode::InvalidData, "{} is damaged", keyFile.string());
        m_key = crypto::SigningKey::fromSeed(std::span<const std::uint8_t, 32>(seed->data(), 32));
    } else {
        auto key = crypto::SigningKey::generate();
        if (!key) return key.error();
        m_key = key.value();
        {
            std::ofstream create(keyFile, std::ios::trunc);
        }
        std::filesystem::permissions(keyFile, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
                                     std::filesystem::perm_options::replace, ec);
        std::ofstream out(keyFile, std::ios::trunc);
        out << crypto::toHex(std::span<const std::uint8_t>(m_key.secret.data(), 32)) << "\n";
        if (!out) return makeError(ErrorCode::IoError, "Cannot write {}", keyFile.string());
        log::info("Created the platform's signing key in {}", keyFile.string());
    }

    auto db = Database::open(m_config.dataDir / "platform.db");
    if (!db) return db.error();
    m_db = std::move(db.value());
    try {
        migrate();
    } catch (const DatabaseError& e) {
        return makeError(ErrorCode::IoError, "Cannot set up the database: {}", e.what());
    }
    m_limits.setEnabled(m_config.rateLimits);
    auto proxies = AddressRanges::parse(m_config.trustedProxies);
    if (!proxies) return makeError(ErrorCode::InvalidArgument, "Trusted proxies: {}", proxies.error().message);
    m_trustedProxies = std::move(proxies.value());
    m_metrics->started = now();
    if (const auto backups = listBackups(backupDir()); !backups.empty()) m_metrics->lastBackup = backups.front().created;
    m_impl = std::make_unique<Impl>(*this);
    reloadWords(true);
    auto dummy = crypto::hashPassword("not a real password", m_config.passwordHashing);
    if (!dummy) return dummy.error();
    m_impl->dummyHash = dummy.value();
    return {};
}

void PlatformService::migrate() {
    auto st = m_db->prepare("PRAGMA user_version");
    st.step();
    const auto version = st.integer(0);
    if (version < 1) migrateTo1();
    if (version < 2) migrateTo2();
    if (version < 3) migrateTo3();
    if (version < 4) migrateTo4();
    if (version < 5) migrateTo5();
    if (version < 6) migrateTo6();
    if (version < 7) migrateTo7();
    if (version < 8) migrateTo8();
    if (version < 9) migrateTo9();
    if (version < 10) migrateTo10();
    if (version < 11) migrateTo11();
    if (version < 12) migrateTo12();
}

// Version 12 (0.49.1, groups for creators, ADR 0078): a game can belong to
// a group (group_id; 0: to its owner alone). A group's games have the
// group's owner as owner_id, kept so when the group is handed over, so
// earnings, limits and moderation work as for anyone's games. Roles that had
// every permission (31: Admin) get the new one, games (32), as well.
void PlatformService::migrateTo12() {
    m_db->exec(R"SQL(
BEGIN;
ALTER TABLE games ADD COLUMN group_id INTEGER NOT NULL DEFAULT 0;
CREATE INDEX games_group ON games(group_id);
UPDATE group_roles SET permissions = 63 WHERE permissions = 31;
PRAGMA user_version = 12;
COMMIT;
)SQL");
}

// Version 11 (0.49.0, groups, docs/website.md#groups): groups with roles
// (a rank and permissions each), members, join requests, bans and a log; the
// group an account shows on its page and whether it shows the rest;
// notifications about groups (group_id, detail: a role's name).
void PlatformService::migrateTo11() {
    m_db->exec(R"SQL(
BEGIN;
CREATE TABLE groups (
    id INTEGER PRIMARY KEY,
    name TEXT NOT NULL UNIQUE COLLATE NOCASE,
    description TEXT NOT NULL DEFAULT '',
    emblem INTEGER NOT NULL DEFAULT 0,
    banner INTEGER NOT NULL DEFAULT 0,
    owner_id INTEGER NOT NULL REFERENCES users(id),
    members INTEGER NOT NULL DEFAULT 0,
    join_mode TEXT NOT NULL DEFAULT 'open',
    shout TEXT NOT NULL DEFAULT '',
    shout_by INTEGER NOT NULL DEFAULT 0,
    shout_at INTEGER NOT NULL DEFAULT 0,
    hidden INTEGER NOT NULL DEFAULT 0,
    hidden_note TEXT NOT NULL DEFAULT '',
    created INTEGER NOT NULL);
CREATE INDEX groups_owner ON groups(owner_id);
CREATE TABLE group_roles (
    id INTEGER PRIMARY KEY,
    group_id INTEGER NOT NULL REFERENCES groups(id),
    name TEXT NOT NULL,
    rank INTEGER NOT NULL,
    permissions INTEGER NOT NULL DEFAULT 0,
    created INTEGER NOT NULL);
CREATE UNIQUE INDEX group_roles_rank ON group_roles(group_id, rank);
CREATE TABLE group_members (
    group_id INTEGER NOT NULL REFERENCES groups(id),
    user_id INTEGER NOT NULL REFERENCES users(id),
    role_id INTEGER NOT NULL REFERENCES group_roles(id),
    joined INTEGER NOT NULL,
    PRIMARY KEY (group_id, user_id));
CREATE INDEX group_members_user ON group_members(user_id);
CREATE INDEX group_members_role ON group_members(role_id);
CREATE TABLE group_requests (
    group_id INTEGER NOT NULL REFERENCES groups(id),
    user_id INTEGER NOT NULL REFERENCES users(id),
    created INTEGER NOT NULL,
    PRIMARY KEY (group_id, user_id));
CREATE INDEX group_requests_user ON group_requests(user_id);
CREATE TABLE group_bans (
    group_id INTEGER NOT NULL REFERENCES groups(id),
    user_id INTEGER NOT NULL REFERENCES users(id),
    by_id INTEGER NOT NULL,
    created INTEGER NOT NULL,
    PRIMARY KEY (group_id, user_id));
CREATE TABLE group_log (
    id INTEGER PRIMARY KEY,
    group_id INTEGER NOT NULL,
    at INTEGER NOT NULL,
    actor_id INTEGER NOT NULL,
    action TEXT NOT NULL,
    target TEXT NOT NULL DEFAULT '',
    detail TEXT NOT NULL DEFAULT '');
CREATE INDEX group_log_group ON group_log(group_id, id);
ALTER TABLE users ADD COLUMN main_group INTEGER NOT NULL DEFAULT 0;
ALTER TABLE users ADD COLUMN show_groups INTEGER NOT NULL DEFAULT 1;
ALTER TABLE notifications ADD COLUMN group_id INTEGER NOT NULL DEFAULT 0;
ALTER TABLE notifications ADD COLUMN detail TEXT NOT NULL DEFAULT '';
PRAGMA user_version = 11;
COMMIT;
)SQL");
}

// Version 10 (0.42.0, posts 2.0, docs/website.md#communities): replies (a
// post's reply_to is the post it answers; 0 for posts on the wall),
// reactions, pictures in posts (uploaded first: post_id 0 until a post takes
// them), notifications for mentions and replies, who may mention an account,
// and the pictures a report keeps (for the administrators to see).
void PlatformService::migrateTo10() {
    m_db->exec(R"SQL(
BEGIN;
ALTER TABLE posts ADD COLUMN reply_to INTEGER NOT NULL DEFAULT 0;
CREATE INDEX posts_replies ON posts(reply_to, id);
CREATE TABLE post_reactions (
    post_id INTEGER NOT NULL,
    user_id INTEGER NOT NULL REFERENCES users(id),
    kind TEXT NOT NULL,
    created INTEGER NOT NULL,
    PRIMARY KEY (post_id, user_id, kind));
CREATE INDEX post_reactions_user ON post_reactions(user_id);
CREATE TABLE pictures (
    id INTEGER PRIMARY KEY,
    owner_id INTEGER NOT NULL REFERENCES users(id),
    hash TEXT NOT NULL,
    format TEXT NOT NULL,
    width INTEGER NOT NULL,
    height INTEGER NOT NULL,
    bytes INTEGER NOT NULL,
    post_id INTEGER NOT NULL DEFAULT 0,
    place INTEGER NOT NULL DEFAULT 0,
    created INTEGER NOT NULL);
CREATE INDEX pictures_post ON pictures(post_id, place);
CREATE INDEX pictures_owner ON pictures(owner_id, post_id);
CREATE INDEX pictures_hash ON pictures(hash);
CREATE TABLE notifications (
    id INTEGER PRIMARY KEY,
    user_id INTEGER NOT NULL REFERENCES users(id),
    kind TEXT NOT NULL,
    from_id INTEGER NOT NULL REFERENCES users(id),
    community_id INTEGER NOT NULL,
    post_id INTEGER NOT NULL,
    thread_id INTEGER NOT NULL,
    created INTEGER NOT NULL,
    seen INTEGER NOT NULL DEFAULT 0);
CREATE INDEX notifications_user ON notifications(user_id, id);
CREATE INDEX notifications_post ON notifications(post_id);
ALTER TABLE users ADD COLUMN mention_policy TEXT NOT NULL DEFAULT 'everyone';
ALTER TABLE content_reports ADD COLUMN pictures TEXT NOT NULL DEFAULT '';
PRAGMA user_version = 10;
COMMIT;
)SQL");
}

// Version 9 (0.23.0, client scripts): each version's players' download, the
// package without the server's scripts (docs/client-scripts.md). Empty for
// versions published before: players get the full package.
void PlatformService::migrateTo9() {
    m_db->exec(R"SQL(
BEGIN;
ALTER TABLE versions ADD COLUMN player_package_hash TEXT NOT NULL DEFAULT '';
CREATE INDEX versions_player_hash ON versions(player_package_hash);
PRAGMA user_version = 9;
COMMIT;
)SQL");
}

void PlatformService::migrateTo1() {
    m_db->exec(R"SQL(
BEGIN;
CREATE TABLE users (
    id INTEGER PRIMARY KEY,
    username TEXT NOT NULL UNIQUE COLLATE NOCASE,
    password_hash TEXT NOT NULL,
    role TEXT NOT NULL DEFAULT 'user',
    banned INTEGER NOT NULL DEFAULT 0,
    ban_note TEXT NOT NULL DEFAULT '',
    created INTEGER NOT NULL);
CREATE TABLE sessions (
    token_hash TEXT PRIMARY KEY,
    user_id INTEGER NOT NULL REFERENCES users(id),
    created INTEGER NOT NULL,
    expires INTEGER NOT NULL);
CREATE INDEX sessions_user ON sessions(user_id);
CREATE TABLE games (
    id INTEGER PRIMARY KEY,
    owner_id INTEGER NOT NULL REFERENCES users(id),
    title TEXT NOT NULL,
    description TEXT NOT NULL DEFAULT '',
    visibility TEXT NOT NULL DEFAULT 'public',
    game_type TEXT NOT NULL DEFAULT '',
    max_players INTEGER NOT NULL DEFAULT 8,
    latest_version INTEGER NOT NULL DEFAULT 0,
    plays INTEGER NOT NULL DEFAULT 0,
    hidden INTEGER NOT NULL DEFAULT 0,
    hidden_note TEXT NOT NULL DEFAULT '',
    created INTEGER NOT NULL,
    updated INTEGER NOT NULL);
CREATE INDEX games_owner ON games(owner_id);
CREATE TABLE versions (
    game_id INTEGER NOT NULL REFERENCES games(id),
    number INTEGER NOT NULL,
    package_hash TEXT NOT NULL,
    bytes INTEGER NOT NULL,
    notes TEXT NOT NULL DEFAULT '',
    engine_version TEXT NOT NULL,
    script_errors INTEGER NOT NULL DEFAULT 0,
    report TEXT NOT NULL DEFAULT '{}',
    created INTEGER NOT NULL,
    PRIMARY KEY (game_id, number));
CREATE INDEX versions_hash ON versions(package_hash);
CREATE TABLE player_data (
    game_id INTEGER NOT NULL REFERENCES games(id),
    user_id INTEGER NOT NULL REFERENCES users(id),
    data TEXT NOT NULL,
    updated INTEGER NOT NULL,
    PRIMARY KEY (game_id, user_id));
CREATE TABLE reports (
    id INTEGER PRIMARY KEY,
    game_id INTEGER NOT NULL REFERENCES games(id),
    reporter_id INTEGER NOT NULL REFERENCES users(id),
    reason TEXT NOT NULL,
    state TEXT NOT NULL DEFAULT 'open',
    resolution TEXT NOT NULL DEFAULT '',
    resolved_by INTEGER,
    resolved_at INTEGER,
    created INTEGER NOT NULL);
CREATE TABLE audit (
    id INTEGER PRIMARY KEY,
    at INTEGER NOT NULL,
    actor_id INTEGER NOT NULL REFERENCES users(id),
    action TEXT NOT NULL,
    target TEXT NOT NULL,
    detail TEXT NOT NULL DEFAULT '');
PRAGMA user_version = 1;
COMMIT;
)SQL");
}

// Version 2 (0.8.0): profiles, friends, blocks, invitations, reports about
// accounts, leaderboards, thumbnails.
void PlatformService::migrateTo2() {
    m_db->exec(R"SQL(
BEGIN;
ALTER TABLE users ADD COLUMN bio TEXT NOT NULL DEFAULT '';
ALTER TABLE users ADD COLUMN avatar INTEGER NOT NULL DEFAULT 0;
ALTER TABLE users ADD COLUMN join_policy TEXT NOT NULL DEFAULT 'friends';
ALTER TABLE users ADD COLUMN last_seen INTEGER NOT NULL DEFAULT 0;
CREATE TABLE friends (
    user_id INTEGER NOT NULL REFERENCES users(id),
    friend_id INTEGER NOT NULL REFERENCES users(id),
    created INTEGER NOT NULL,
    PRIMARY KEY (user_id, friend_id));
CREATE TABLE friend_requests (
    from_id INTEGER NOT NULL REFERENCES users(id),
    to_id INTEGER NOT NULL REFERENCES users(id),
    created INTEGER NOT NULL,
    PRIMARY KEY (from_id, to_id));
CREATE INDEX friend_requests_to ON friend_requests(to_id);
CREATE TABLE blocks (
    user_id INTEGER NOT NULL REFERENCES users(id),
    blocked_id INTEGER NOT NULL REFERENCES users(id),
    created INTEGER NOT NULL,
    PRIMARY KEY (user_id, blocked_id));
CREATE INDEX blocks_blocked ON blocks(blocked_id);
CREATE TABLE invitations (
    id INTEGER PRIMARY KEY,
    from_id INTEGER NOT NULL REFERENCES users(id),
    to_id INTEGER NOT NULL REFERENCES users(id),
    game_id INTEGER NOT NULL REFERENCES games(id),
    session TEXT NOT NULL,
    created INTEGER NOT NULL,
    expires INTEGER NOT NULL);
CREATE INDEX invitations_to ON invitations(to_id);
CREATE TABLE user_reports (
    id INTEGER PRIMARY KEY,
    user_id INTEGER NOT NULL REFERENCES users(id),
    reporter_id INTEGER NOT NULL REFERENCES users(id),
    reason TEXT NOT NULL,
    state TEXT NOT NULL DEFAULT 'open',
    resolution TEXT NOT NULL DEFAULT '',
    resolved_by INTEGER,
    resolved_at INTEGER,
    created INTEGER NOT NULL);
CREATE TABLE leaderboard_scores (
    game_id INTEGER NOT NULL REFERENCES games(id),
    board TEXT NOT NULL,
    user_id INTEGER NOT NULL REFERENCES users(id),
    value REAL NOT NULL,
    updated INTEGER NOT NULL,
    PRIMARY KEY (game_id, board, user_id));
CREATE INDEX leaderboard_values ON leaderboard_scores(game_id, board, value);
ALTER TABLE versions ADD COLUMN leaderboards TEXT NOT NULL DEFAULT '[]';
ALTER TABLE games ADD COLUMN thumbnail TEXT NOT NULL DEFAULT '';
PRAGMA user_version = 2;
COMMIT;
)SQL");
}

// Version 3 (0.9.0): email addresses, links for checking them and resetting
// passwords, deleted accounts.
void PlatformService::migrateTo3() {
    m_db->exec(R"SQL(
BEGIN;
ALTER TABLE users ADD COLUMN email TEXT NOT NULL DEFAULT '';
ALTER TABLE users ADD COLUMN email_verified INTEGER NOT NULL DEFAULT 0;
ALTER TABLE users ADD COLUMN deleted INTEGER NOT NULL DEFAULT 0;
CREATE INDEX users_email ON users(email) WHERE email <> '';
CREATE TABLE account_tokens (
    token_hash TEXT PRIMARY KEY,
    user_id INTEGER NOT NULL REFERENCES users(id),
    purpose TEXT NOT NULL,
    email TEXT NOT NULL DEFAULT '',
    created INTEGER NOT NULL,
    expires INTEGER NOT NULL);
CREATE INDEX account_tokens_user ON account_tokens(user_id);
PRAGMA user_version = 3;
COMMIT;
)SQL");
}

// Version 4 (0.12.0, the website): likes, communities with members and
// posts, reports about posts and communities.
void PlatformService::migrateTo4() {
    m_db->exec(R"SQL(
BEGIN;
ALTER TABLE games ADD COLUMN likes INTEGER NOT NULL DEFAULT 0;
CREATE TABLE game_likes (
    game_id INTEGER NOT NULL REFERENCES games(id),
    user_id INTEGER NOT NULL REFERENCES users(id),
    created INTEGER NOT NULL,
    PRIMARY KEY (game_id, user_id));
CREATE INDEX game_likes_user ON game_likes(user_id);
CREATE TABLE communities (
    id INTEGER PRIMARY KEY,
    name TEXT NOT NULL UNIQUE COLLATE NOCASE,
    description TEXT NOT NULL DEFAULT '',
    emblem INTEGER NOT NULL DEFAULT 0,
    owner_id INTEGER NOT NULL REFERENCES users(id),
    members INTEGER NOT NULL DEFAULT 0,
    hidden INTEGER NOT NULL DEFAULT 0,
    hidden_note TEXT NOT NULL DEFAULT '',
    created INTEGER NOT NULL,
    last_post INTEGER NOT NULL DEFAULT 0);
CREATE TABLE community_members (
    community_id INTEGER NOT NULL REFERENCES communities(id),
    user_id INTEGER NOT NULL REFERENCES users(id),
    role TEXT NOT NULL DEFAULT 'member',
    joined INTEGER NOT NULL,
    PRIMARY KEY (community_id, user_id));
CREATE INDEX community_members_user ON community_members(user_id);
CREATE TABLE community_bans (
    community_id INTEGER NOT NULL REFERENCES communities(id),
    user_id INTEGER NOT NULL REFERENCES users(id),
    by_id INTEGER NOT NULL REFERENCES users(id),
    created INTEGER NOT NULL,
    PRIMARY KEY (community_id, user_id));
CREATE TABLE posts (
    id INTEGER PRIMARY KEY,
    community_id INTEGER NOT NULL REFERENCES communities(id),
    author_id INTEGER NOT NULL REFERENCES users(id),
    body TEXT NOT NULL,
    created INTEGER NOT NULL);
CREATE INDEX posts_community ON posts(community_id, id);
CREATE INDEX posts_author ON posts(author_id);
CREATE TABLE content_reports (
    id INTEGER PRIMARY KEY,
    kind TEXT NOT NULL,
    target_id INTEGER NOT NULL,
    community_id INTEGER NOT NULL,
    author_id INTEGER NOT NULL,
    excerpt TEXT NOT NULL DEFAULT '',
    reporter_id INTEGER NOT NULL REFERENCES users(id),
    reason TEXT NOT NULL,
    state TEXT NOT NULL DEFAULT 'open',
    resolution TEXT NOT NULL DEFAULT '',
    resolved_by INTEGER,
    resolved_at INTEGER,
    created INTEGER NOT NULL);
PRAGMA user_version = 4;
COMMIT;
)SQL");
}

// Version 5 (0.13.0, avatars): Pixels with a ledger, items people have,
// each account's look. Accounts made before get the welcome gift.
void PlatformService::migrateTo5() {
    m_db->exec(R"SQL(
BEGIN;
ALTER TABLE users ADD COLUMN pixels INTEGER NOT NULL DEFAULT 0;
ALTER TABLE users ADD COLUMN avatar_look TEXT NOT NULL DEFAULT '';
ALTER TABLE users ADD COLUMN daily_claimed INTEGER NOT NULL DEFAULT 0;
CREATE TABLE pixel_transactions (
    id INTEGER PRIMARY KEY,
    user_id INTEGER NOT NULL REFERENCES users(id),
    amount INTEGER NOT NULL,
    balance INTEGER NOT NULL,
    kind TEXT NOT NULL,
    detail TEXT NOT NULL DEFAULT '',
    item TEXT NOT NULL DEFAULT '',
    by_id INTEGER REFERENCES users(id),
    created INTEGER NOT NULL);
CREATE INDEX pixel_transactions_user ON pixel_transactions(user_id, id);
CREATE TABLE owned_items (
    user_id INTEGER NOT NULL REFERENCES users(id),
    item TEXT NOT NULL,
    price INTEGER NOT NULL,
    acquired INTEGER NOT NULL,
    PRIMARY KEY (user_id, item));
PRAGMA user_version = 5;
COMMIT;
)SQL");
    if (m_config.welcomePixels > 0) {
        Database::Transaction tx(*m_db);
        auto give = m_db->prepare("UPDATE users SET pixels = ?1 WHERE deleted = 0");
        give.bind(1, m_config.welcomePixels);
        give.run();
        auto log = m_db->prepare(
            "INSERT INTO pixel_transactions (user_id, amount, balance, kind, detail, created) SELECT id, ?1, ?1, "
            "'welcome', 'Welcome to Pixels', ?2 FROM users WHERE deleted = 0");
        log.bind(1, m_config.welcomePixels).bind(2, service::now());
        log.run();
        tx.commit();
    }
}

// Version 6 (0.14.0, Website 2.0): what each person played and when (the
// home page's Continue row, recommendations), plays per game per day (charts),
// more of a profile, and community settings with join requests.
void PlatformService::migrateTo6() {
    m_db->exec(R"SQL(
BEGIN;
CREATE TABLE play_history (
    user_id INTEGER NOT NULL REFERENCES users(id),
    game_id INTEGER NOT NULL REFERENCES games(id),
    first_played INTEGER NOT NULL,
    last_played INTEGER NOT NULL,
    times INTEGER NOT NULL DEFAULT 1,
    PRIMARY KEY (user_id, game_id));
CREATE INDEX play_history_recent ON play_history(user_id, last_played);
CREATE INDEX play_history_game ON play_history(game_id);
CREATE TABLE game_days (
    game_id INTEGER NOT NULL REFERENCES games(id),
    day INTEGER NOT NULL,
    plays INTEGER NOT NULL DEFAULT 0,
    PRIMARY KEY (game_id, day));
CREATE INDEX game_days_day ON game_days(day);
ALTER TABLE users ADD COLUMN status TEXT NOT NULL DEFAULT '';
ALTER TABLE users ADD COLUMN banner INTEGER NOT NULL DEFAULT 0;
ALTER TABLE users ADD COLUMN favorites TEXT NOT NULL DEFAULT '';
ALTER TABLE users ADD COLUMN show_likes INTEGER NOT NULL DEFAULT 1;
ALTER TABLE users ADD COLUMN show_friends INTEGER NOT NULL DEFAULT 1;
ALTER TABLE communities ADD COLUMN join_mode TEXT NOT NULL DEFAULT 'open';
ALTER TABLE communities ADD COLUMN post_mode TEXT NOT NULL DEFAULT 'members';
ALTER TABLE communities ADD COLUMN rules TEXT NOT NULL DEFAULT '';
ALTER TABLE communities ADD COLUMN banner INTEGER NOT NULL DEFAULT 0;
ALTER TABLE communities ADD COLUMN game_id INTEGER NOT NULL DEFAULT 0;
ALTER TABLE communities ADD COLUMN pinned_post INTEGER NOT NULL DEFAULT 0;
CREATE TABLE community_requests (
    community_id INTEGER NOT NULL REFERENCES communities(id),
    user_id INTEGER NOT NULL REFERENCES users(id),
    created INTEGER NOT NULL,
    PRIMARY KEY (community_id, user_id));
CREATE INDEX community_requests_user ON community_requests(user_id);
PRAGMA user_version = 6;
COMMIT;
)SQL");
}

// Version 7 (0.15.0, Website 3.0): messages between people, Pixels+ (a
// membership with a monthly gift of Pixels) and who may send you messages.
void PlatformService::migrateTo7() {
    m_db->exec(R"SQL(
BEGIN;
CREATE TABLE messages (
    id INTEGER PRIMARY KEY,
    from_id INTEGER NOT NULL REFERENCES users(id),
    to_id INTEGER NOT NULL REFERENCES users(id),
    body TEXT NOT NULL,
    created INTEGER NOT NULL,
    read_at INTEGER NOT NULL DEFAULT 0);
CREATE INDEX messages_from ON messages(from_id, to_id, id);
CREATE INDEX messages_to ON messages(to_id, from_id, id);
CREATE INDEX messages_unread ON messages(to_id, read_at);
ALTER TABLE users ADD COLUMN message_policy TEXT NOT NULL DEFAULT 'friends';
ALTER TABLE users ADD COLUMN plus_tier INTEGER NOT NULL DEFAULT 0;
ALTER TABLE users ADD COLUMN plus_paid INTEGER NOT NULL DEFAULT 0;
ALTER TABLE users ADD COLUMN plus_until INTEGER NOT NULL DEFAULT 0;
ALTER TABLE users ADD COLUMN plus_since INTEGER NOT NULL DEFAULT 0;
PRAGMA user_version = 7;
COMMIT;
)SQL");
}

// Version 8 (0.16.0, paid games and the store): a price on games, products in
// each version, who may play paid games, passes people have, and sales.
void PlatformService::migrateTo8() {
    m_db->exec(R"SQL(
BEGIN;
ALTER TABLE games ADD COLUMN price INTEGER NOT NULL DEFAULT 0;
ALTER TABLE versions ADD COLUMN products TEXT NOT NULL DEFAULT '[]';
ALTER TABLE pixel_transactions ADD COLUMN game_id INTEGER NOT NULL DEFAULT 0;
CREATE TABLE game_access (
    user_id INTEGER NOT NULL REFERENCES users(id),
    game_id INTEGER NOT NULL REFERENCES games(id),
    price INTEGER NOT NULL,
    created INTEGER NOT NULL,
    PRIMARY KEY (user_id, game_id));
CREATE TABLE game_passes (
    user_id INTEGER NOT NULL REFERENCES users(id),
    game_id INTEGER NOT NULL REFERENCES games(id),
    product TEXT NOT NULL,
    price INTEGER NOT NULL,
    created INTEGER NOT NULL,
    PRIMARY KEY (user_id, game_id, product));
CREATE TABLE sales (
    id INTEGER PRIMARY KEY,
    game_id INTEGER NOT NULL REFERENCES games(id),
    buyer_id INTEGER NOT NULL REFERENCES users(id),
    kind TEXT NOT NULL,
    product TEXT NOT NULL DEFAULT '',
    name TEXT NOT NULL DEFAULT '',
    price INTEGER NOT NULL,
    earned INTEGER NOT NULL,
    created INTEGER NOT NULL);
CREATE INDEX sales_game ON sales(game_id, id);
PRAGMA user_version = 8;
COMMIT;
)SQL");
}

void PlatformService::reloadWords(bool force) {
    const auto file = m_config.dataDir / "blocked-words.txt";
    std::error_code ec;
    if (!std::filesystem::exists(file, ec)) {
        std::ofstream out(file);
        out << "# Words people may not use on this platform, one per line, added to the built-in list\n"
               "# (docs/website.md#the-word-list). The platform reads this file again within a minute of a change.\n"
               "#\n"
               "#   word      the whole word in any case\n"
               "#   word*     any word that starts with it\n"
               "#   two words those words one after the other\n";
        force = true;
    }
    const auto changed = std::filesystem::last_write_time(file, ec);
    if (!force && (ec || changed == m_wordsTime)) return;
    m_wordsTime = changed;
    TextFilter words;
    words.add(runtime::builtInBlockedWords());
    const std::size_t builtInCount = words.size();
    std::ifstream in(file, std::ios::binary);
    const std::string own((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    words.add(own);
    log::info("Word list: {} built in, {} from {}", builtInCount, words.size() - builtInCount, file.string());
    std::lock_guard lock(m_wordsMutex);
    m_words = std::move(words);
}

// --examples DIR: a new website gets the example games (docs/website.md),
// published by the account Pixel_Examples, which nobody can log in to.
void PlatformService::publishExamples() {
    {
        std::lock_guard lock(m_dbMutex);
        auto st = m_db->prepare("SELECT COUNT(*) FROM games");
        st.step();
        if (st.integer(0) > 0) return;
    }
    std::vector<std::filesystem::path> folders;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(m_config.examplesDir, ec)) {
        if (entry.is_directory(ec) && std::filesystem::is_regular_file(entry.path() / "project.json", ec)) {
            folders.push_back(entry.path());
        }
    }
    std::sort(folders.begin(), folders.end());
    if (folders.empty()) {
        log::warn("No example games in {}", m_config.examplesDir.string());
        return;
    }
    constexpr const char* kExamplesName = "Pixel_Examples";
    std::int64_t owner = 0;
    {
        auto password = crypto::randomToken(32);
        if (!password) return;
        auto hash = crypto::hashPassword(password.value(), m_config.passwordHashing);
        if (!hash) return;
        std::lock_guard lock(m_dbMutex);
        auto taken = m_db->prepare("SELECT id FROM users WHERE username = ?1 COLLATE NOCASE");
        taken.bind(1, kExamplesName);
        if (taken.step()) {
            log::warn("Not publishing the examples: the name {} is taken", kExamplesName);
            return;
        }
        // The password nobody knows: an account only for showing the examples.
        auto st = m_db->prepare(
            "INSERT INTO users (username, password_hash, role, created, bio, avatar) VALUES (?1, ?2, 'user', ?3, ?4, 9)");
        st.bind(1, kExamplesName)
            .bind(2, hash.value())
            .bind(3, service::now())
            .bind(4, "The example games that come with Project Pixel. Open them in Studio to see how they are made.");
        st.run();
        owner = m_db->lastInsertId();
    }
    std::int64_t firstGame = 0;
    std::int64_t groupGame = 0; // the example whose scripts read groups: the example group's game
    std::vector<std::uint8_t> firstPicture;
    for (const auto& folder : folders) {
        if (!m_running) return;
        try {
            auto package = project::collectPackage(folder);
            if (!package) throw std::runtime_error(package.error().message);
            const auto* manifestFile = package->find(project::kProjectFileName);
            auto manifest = manifestFile ? project::parseProjectManifest(
                                               std::string_view(reinterpret_cast<const char*>(manifestFile->data.data()),
                                                                manifestFile->data.size()),
                                               "project.json")
                                         : Result<project::ProjectManifest>(makeError(ErrorCode::NotFound, "no project.json"));
            if (!manifest) throw std::runtime_error(manifest.error().message);
            std::string title = manifest->name.substr(0, online::kMaxGameTitleLength);
            std::int64_t id = 0;
            {
                std::lock_guard lock(m_dbMutex);
                auto st = m_db->prepare(
                    "INSERT INTO games (owner_id, title, description, visibility, created, updated) VALUES (?1, ?2, ?3, 'public', ?4, ?4)");
                st.bind(1, owner).bind(2, title).bind(3, manifest->description.substr(0, online::kMaxGameDescriptionLength)).bind(4, service::now());
                st.run();
                id = m_db->lastInsertId();
            }
            const auto bytes = project::encodePackage(package.value());
            (void)m_impl->publishPackage(id, kExamplesName,
                                         std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()),
                                         "The example that comes with Project Pixel");
            if (auto picture = readLocalFile(folder / "thumbnail.png"); picture && !picture->empty()) {
                (void)m_impl->storeThumbnail(
                    id, std::string_view(reinterpret_cast<const char*>(picture->data()), picture->size()));
                if (firstGame == 0) firstPicture = std::move(picture.value());
            }
            if (firstGame == 0) firstGame = id;
            if (groupGame == 0 && !manifest->testGroups.empty()) groupGame = id;
            log::info("Published the example '{}' as game {}", title, id);
        } catch (const service::HttpError& e) {
            log::warn("Could not publish the example {}: {}", folder.filename().string(), e.message);
        } catch (const std::exception& e) {
            log::warn("Could not publish the example {}: {}", folder.filename().string(), e.what());
        }
    }
    if (firstGame != 0 && m_running) publishExampleCommunity(owner, firstGame, firstPicture);
    if (m_running) startExampleGroup(*m_impl, owner, groupGame);
}

// The example community (docs/website.md#communities): about the first
// example game, with a pinned welcome post that has a picture, a link that
// opens the game's page, and a reply.
void PlatformService::publishExampleCommunity(std::int64_t owner, std::int64_t game,
                                              const std::vector<std::uint8_t>& picture) {
    try {
        std::int64_t pictureId = 0;
        if (!picture.empty()) {
            pictureId =
                storePostPicture(*m_impl, owner,
                                 std::string_view(reinterpret_cast<const char*>(picture.data()), picture.size()))
                    .id;
        }
        std::lock_guard lock(m_dbMutex);
        Database::Transaction tx(*m_db);
        const std::int64_t at = service::now();
        auto st = m_db->prepare("INSERT INTO communities (name, description, emblem, owner_id, members, created, "
                                "last_post, game_id, banner, rules) "
                                "VALUES (?1, ?2, 9, ?3, 1, ?4, ?4, ?5, 2, ?6)");
        st.bind(1, "Project Pixel Examples")
            .bind(2, "Talk about the example games that come with Project Pixel, and show what you made from them.")
            .bind(3, owner)
            .bind(4, at)
            .bind(5, game)
            .bind(6, "Be kind. Pictures and links are welcome; keep them about games.");
        st.run();
        const std::int64_t community = m_db->lastInsertId();
        auto member = m_db->prepare(
            "INSERT INTO community_members (community_id, user_id, role, joined) VALUES (?1, ?2, 'owner', ?3)");
        member.bind(1, community).bind(2, owner).bind(3, at);
        member.run();
        const auto post = [&](const std::string& body, std::int64_t replyTo) {
            auto p = m_db->prepare(
                "INSERT INTO posts (community_id, author_id, body, created, reply_to) VALUES (?1, ?2, ?3, ?4, ?5)");
            p.bind(1, community).bind(2, owner).bind(3, body).bind(4, at).bind(5, replyTo);
            p.run();
            return m_db->lastInsertId();
        };
        const std::int64_t welcome = post(
            std::format(
                "Welcome! These are the example games that come with Project Pixel. Play the first one here: #game={}\n"
                "Every example opens in Studio too, so you can see how it is made. Reply below with what you "
                "made: add a picture, a link, or mention a friend with @ and their name.",
                game),
            0);
        if (pictureId != 0) {
            auto take = m_db->prepare("UPDATE pictures SET post_id = ?1, place = 0 WHERE id = ?2");
            take.bind(1, welcome).bind(2, pictureId);
            take.run();
        }
        (void)post("Tip: tap a picture to see it bigger, and react to a post with the buttons under it. More places to "
                   "talk: #communities",
                   welcome);
        auto pin = m_db->prepare("UPDATE communities SET pinned_post = ?1 WHERE id = ?2");
        pin.bind(1, welcome).bind(2, community);
        pin.run();
        tx.commit();
        log::info("Started the example community {}", community);
    } catch (const service::HttpError& e) {
        log::warn("Could not start the example community: {}", e.message);
    } catch (const std::exception& e) {
        log::warn("Could not start the example community: {}", e.what());
    }
}

void PlatformService::waitForExamples() {
    if (m_examplesThread.joinable()) m_examplesThread.join();
}

std::string PlatformService::publicUrl() const {
    if (!m_config.publicUrl.empty()) {
        std::string u = m_config.publicUrl;
        while (u.ends_with('/')) u.pop_back();
        return u;
    }
    const std::string host = m_config.publicHost.empty() ? std::string("127.0.0.1") : m_config.publicHost;
    if (m_config.httpsPort != 0) return std::format("https://{}:{}", host, m_httpsPort != 0 ? m_httpsPort : m_config.httpsPort);
    return std::format("http://{}:{}", host, m_port != 0 ? m_port : m_config.port);
}

std::string PlatformService::url() const {
    const std::string host = m_config.bindAddress == "0.0.0.0" ? "127.0.0.1" : m_config.bindAddress;
    return std::format("http://{}:{}", host, m_port);
}

Status PlatformService::setRole(std::string_view username, Role role) {
    std::lock_guard lock(m_dbMutex);
    auto st = m_db->prepare("UPDATE users SET role = ?1 WHERE username = ?2 COLLATE NOCASE");
    st.bind(1, online::roleName(role)).bind(2, username);
    st.run();
    if (m_db->changes() == 0) return makeError(ErrorCode::NotFound, "There is no account named '{}'", username);
    return {};
}

void PlatformService::registerRoutes(httplib::Server& http) {
    Impl& i = *m_impl;
    const auto bind = [&i](void (Impl::*fn)(const httplib::Request&, httplib::Response&)) {
        return i.wrap([&i, fn](const httplib::Request& req, httplib::Response& res) { (i.*fn)(req, res); });
    };
    // Every answer: no guessing of content types by browsers.
    http.set_post_routing_handler([](const httplib::Request&, httplib::Response& res) {
        res.set_header("X-Content-Type-Options", "nosniff");
    });
    http.Get("/", bind(&Impl::home));
    registerSocialRoutes(http, i);
    registerCommunityRoutes(http, i);
    registerGroupRoutes(http, i);
    registerEconomyRoutes(http, i);
    registerDiscoverRoutes(http, i);
    registerMessageRoutes(http, i);
    registerSalesRoutes(http, i);
    registerLeaderboardRoutes(http, i);
    registerAccountRoutes(http, i);
    registerOperationRoutes(http, i);
    http.Get("/play", bind(&Impl::playPage));
    http.Get("/play/", i.wrap([](const httplib::Request&, httplib::Response& res) { res.set_redirect("/play"); }));
    http.Get(R"(/play/(play\.(?:js|css)|avatars\.png))", bind(&Impl::playPage));
    http.Get(R"(/play/player/(px-player\.(?:js|wasm|data)))", bind(&Impl::playerFile));
    http.Get("/api/v1/platform", i.wrap([this](const httplib::Request&, httplib::Response& res) {
        online::PlatformInfo info{m_config.name, std::string(version::string), online::kPlatformApiVersion,
                                  crypto::toHex(m_key.publicKey), m_impl->hasWebPlayer(), m_mailer->enabled()};
        json out = info;
        out["creatorShare"] = std::clamp(m_config.creatorShare, 0, 100); // docs/store.md
        if (m_config.firstAccountAdmin) {
            // A new website: the first account made becomes its administrator (the page says so).
            std::lock_guard lock(m_dbMutex);
            auto st = m_db->prepare("SELECT COUNT(*) FROM users WHERE role = 'admin'");
            st.step();
            out["firstAccountAdmin"] = st.integer(0) == 0;
        }
        sendJson(res, 200, out);
    }));
    http.Post("/api/v1/accounts", bind(&Impl::registerAccount));
    http.Post("/api/v1/sessions", bind(&Impl::login));
    http.Delete("/api/v1/sessions/current", bind(&Impl::logout));
    http.Get("/api/v1/me", bind(&Impl::me));
    http.Get("/api/v1/games", bind(&Impl::listGames));
    http.Get("/api/v1/games/mine", bind(&Impl::myGames));
    http.Post("/api/v1/games", bind(&Impl::createGame));
    http.Get(R"(/api/v1/games/(\d+))", bind(&Impl::getGame));
    http.Patch(R"(/api/v1/games/(\d+))", bind(&Impl::updateGame));
    http.Post(R"(/api/v1/games/(\d+)/versions)", bind(&Impl::publish));
    http.Get(R"(/api/v1/games/(\d+)/versions)", bind(&Impl::listVersions));
    http.Put(R"(/api/v1/games/(\d+)/thumbnail)", bind(&Impl::uploadThumbnail));
    http.Get(R"(/api/v1/games/(\d+)/thumbnail)", bind(&Impl::getThumbnail));
    http.Post(R"(/api/v1/games/(\d+)/join)", bind(&Impl::join));
    http.Get(R"(/api/v1/games/(\d+)/servers)", bind(&Impl::listServers));
    http.Post("/api/v1/me/rejoin", bind(&Impl::rejoin));
    http.Post(R"(/api/v1/games/(\d+)/servers/(\d{1,4})/join)", bind(&Impl::joinServer));
    http.Post(R"(/api/v1/games/(\d+)/reports)", bind(&Impl::reportGame));
    http.Put(R"(/api/v1/games/(\d+)/like)", bind(&Impl::like));
    http.Delete(R"(/api/v1/games/(\d+)/like)", bind(&Impl::like));
    http.Get(R"(/api/v1/games/(\d+)/data/([A-Za-z0-9_]{1,32}))", bind(&Impl::ownerPlayerData));
    http.Get(R"(/api/v1/packages/([0-9a-f]{64}))", bind(&Impl::downloadPackage));
    http.Get("/api/v1/admin/reports", bind(&Impl::listReports));
    http.Post(R"(/api/v1/admin/reports/(\d+)/resolve)", bind(&Impl::resolveReport));
    http.Post(R"(/api/v1/admin/games/(\d+)/hide)", bind(&Impl::adminHide));
    http.Post(R"(/api/v1/admin/users/([A-Za-z0-9_]{1,32})/ban)", bind(&Impl::adminBan));
    http.Get("/api/v1/admin/audit", bind(&Impl::auditLog));
    http.Post("/api/v1/server/ready", bind(&Impl::serverReady));
    http.Post("/api/v1/server/heartbeat", bind(&Impl::serverHeartbeat));
    http.Get(R"(/api/v1/server/data/(\d{1,19}))", bind(&Impl::serverLoadData));
    http.Put(R"(/api/v1/server/data/(\d{1,19}))", bind(&Impl::serverSaveData));
    http.Post(R"(/api/v1/server/release/(\d{1,19}))", bind(&Impl::serverRelease));
    http.Post("/api/v1/server/ended", bind(&Impl::serverEnded));
    http.Post("/api/v1/server/chat-report", bind(&Impl::serverChatReport));
    http.set_error_handler([](const httplib::Request&, httplib::Response& res) {
        if (res.body.empty()) {
            res.set_content(json{{"error", {{"code", "not_found"}, {"message", "Not found"}}}}.dump(), "application/json");
        }
    });
}

std::string PlatformService::httpsUrl() const {
    if (m_httpsPort == 0) return {};
    const std::string bind = m_config.httpsBindAddress.empty() ? m_config.bindAddress : m_config.httpsBindAddress;
    const std::string host = bind == "0.0.0.0" ? "127.0.0.1" : bind;
    return std::format("https://{}:{}", host, m_httpsPort);
}

Status PlatformService::start() {
    const std::size_t threads = m_config.threads;
    const auto configure = [this, threads](httplib::Server& server) {
        server.new_task_queue = [threads] { return new httplib::ThreadPool(threads); };
        server.set_payload_max_length(project::kMaxPackageBytes + (1u << 20));
        server.set_read_timeout(120, 0);
        server.set_write_timeout(120, 0);
        server.set_keep_alive_max_count(100);
        server.set_logger([this](const httplib::Request& req, const httplib::Response& res) {
            const auto cls = static_cast<std::size_t>(std::clamp(res.status / 100, 1, 5));
            ++m_metrics->requests[cls];
            if (req.start_time_ != std::chrono::steady_clock::time_point::min()) {
                m_metrics->requestMicros += static_cast<std::uint64_t>(
                    std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - req.start_time_)
                        .count());
            }
        });
        registerRoutes(server);
    };
    m_http = std::make_unique<httplib::Server>();
    configure(*m_http);
    if (m_config.httpsPort != 0) {
#if defined(PX_HAVE_TLS)
        const std::string cert = m_config.tlsCert.string();
        const std::string key = m_config.tlsKey.string();
        auto https = std::make_unique<httplib::SSLServer>(cert.c_str(), key.c_str());
        if (!https->is_valid()) {
            return makeError(ErrorCode::InvalidData, "Cannot use the TLS certificate {} and key {}", cert, key);
        }
        m_https = std::move(https);
        configure(*m_https);
        if (auto loaded = reloadCertificates(true); !loaded) return loaded;
        const std::string bind = m_config.httpsBindAddress.empty() ? m_config.bindAddress : m_config.httpsBindAddress;
        if (m_config.httpsPort < 0) {
            m_httpsPort = m_https->bind_to_any_port(bind);
        } else if (m_https->bind_to_port(bind, m_config.httpsPort)) {
            m_httpsPort = m_config.httpsPort;
        }
        if (m_httpsPort <= 0) return makeError(ErrorCode::IoError, "Cannot listen for HTTPS on {}:{}", bind, m_config.httpsPort);
#else
        return makeError(ErrorCode::Unsupported, "This build has no TLS support (PX_ENABLE_TLS)");
#endif
    }
    if (m_config.port == 0) {
        m_port = m_http->bind_to_any_port(m_config.bindAddress);
        if (m_port <= 0) return makeError(ErrorCode::IoError, "Cannot listen on {}", m_config.bindAddress);
    } else {
        if (!m_http->bind_to_port(m_config.bindAddress, m_config.port)) {
            return makeError(ErrorCode::IoError, "Cannot listen on {}:{} (is another platform running?)",
                             m_config.bindAddress, m_config.port);
        }
        m_port = m_config.port;
    }
    FleetConfig fleet;
    fleet.serverExe = m_config.serverExe;
    fleet.logDir = m_config.dataDir / "logs";
    fleet.platformUrl = m_config.platformUrl.empty() ? url() : m_config.platformUrl;
    fleet.blockedWordsFile = (m_config.dataDir / "blocked-words.txt").string();
    fleet.publicHost = m_config.publicHost;
    fleet.firstPort = m_config.firstServerPort;
    fleet.portCount = m_config.serverPortCount;
    fleet.maxServers = m_config.maxServers;
    fleet.memoryLimitMiB = m_config.serverMemoryMiB;
    fleet.cpuLimitPercent = m_config.serverCpuPercent;
    fleet.sandbox = m_config.sandbox;
    fleet.platformKeyHex = crypto::toHex(m_key.publicKey);
    if (m_https) {
        fleet.tlsCert = m_config.tlsCert.string();
        fleet.tlsKey = m_config.tlsKey.string();
    }
    m_fleet = std::make_unique<Fleet>(fleet);
    MailConfig mail = m_config.mail;
    if (mail.from.empty()) mail.from = std::format("{} <noreply@localhost>", m_config.name);
    m_mailer = std::make_unique<Mailer>(std::move(mail));
    if (m_mailer->enabled()) {
        log::info("Email: {}", !m_config.mail.outbox.empty() ? "written to " + m_config.mail.outbox.string()
                                                             : "sent through " + m_config.mail.server);
    }

    m_running = true;
    m_listener = std::thread([this] { m_http->listen_after_bind(); });
    if (m_https) m_httpsListener = std::thread([this] { m_https->listen_after_bind(); });
    m_maintenance = std::thread([this] {
        int ticks = 0;
        // The first backup a minute after starting, unless a recent one exists.
        const double interval = m_config.backupHours * 3600.0;
        std::int64_t nextBackup = m_metrics->lastBackup != 0 ? m_metrics->lastBackup + static_cast<std::int64_t>(interval)
                                                             : now() + 60;
        while (m_running) {
            std::this_thread::sleep_for(std::chrono::milliseconds(250));
            if (++ticks % 4 != 0) continue;
            m_fleet->maintain();
            if (ticks % (4 * 60) == 0) {
                if (auto reloaded = reloadCertificates(); !reloaded) log::warn("{}", reloaded.error().message);
                reloadWords();
            }
            if (interval > 0.0 && now() >= nextBackup && !m_backupRunning.exchange(true)) {
                nextBackup = now() + static_cast<std::int64_t>(interval);
                if (m_backupThread.joinable()) m_backupThread.join();
                m_backupThread = std::thread([this] {
                    (void)backup();
                    m_backupRunning = false;
                });
            }
            if (ticks % (4 * 3600) == 0) {
                try {
                    std::lock_guard lock(m_dbMutex);
                    for (const char* sql : {"DELETE FROM sessions WHERE expires < ?1", "DELETE FROM account_tokens WHERE expires < ?1"}) {
                        auto st = m_db->prepare(sql);
                        st.bind(1, now());
                        st.run();
                    }
                } catch (const std::exception& e) {
                    log::error("Cleaning up sessions: {}", e.what());
                }
                try {
                    collectWaitingPictures(*m_impl);
                } catch (const std::exception& e) {
                    log::error("Collecting pictures nobody posted: {}", e.what());
                }
            }
        }
    });
    m_http->wait_until_ready();
    if (m_https) m_https->wait_until_ready();
    if (!m_config.examplesDir.empty()) m_examplesThread = std::thread([this] { publishExamples(); });
    log::info("{} listening on {}{} (data in {})", m_config.name, url(),
              m_https ? std::format(" and {}", httpsUrl()) : std::string(), m_config.dataDir.string());
    return {};
}

void PlatformService::stop() {
    if (!m_running.exchange(false)) return;
    if (m_examplesThread.joinable()) m_examplesThread.join();
    if (m_http) m_http->stop();
    if (m_https) m_https->stop();
    if (m_listener.joinable()) m_listener.join();
    if (m_httpsListener.joinable()) m_httpsListener.join();
    if (m_maintenance.joinable()) m_maintenance.join();
    if (m_backupThread.joinable()) m_backupThread.join();
    if (m_fleet) m_fleet->stopAll();
}

} // namespace px::platform
