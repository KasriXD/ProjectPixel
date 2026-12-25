#pragma once

// Inside the platform service: request helpers, accounts and games shared by
// the handler groups (PlatformService.cpp, Social.cpp, Leaderboards.cpp, ...).
// Not part of the service's interface.
#include "Database.hpp"
#include "Groups.hpp"
#include "PlatformService.hpp"
#include "px/core/Log.hpp"
#include "px/crypto/Crypto.hpp"
#include "px/crypto/Encoding.hpp"
#include "px/net/ConnectToken.hpp"
#include "px/online/WireJson.hpp"

#include <httplib.h>
#include <nlohmann/json.hpp>

#include <cstdint>
#include <format>
#include <functional>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace px::platform {

namespace service {

using nlohmann::json;
using online::GameInfo;
using online::Role;
using online::UserInfo;
using online::Visibility;

// An answer other than success: thrown by handlers, turned into
// {"error": {"code": ..., "message": ...}} with the HTTP status.
struct HttpError {
    int status;
    std::string code;
    std::string message;
};

[[noreturn]] inline void fail(int status, std::string code, std::string message) {
    throw HttpError{status, std::move(code), std::move(message)};
}

inline std::int64_t now() { return net::unixTimeNow(); }

inline constexpr std::size_t kMaxJsonBody = 64 * 1024;

inline json parseBody(const httplib::Request& req, std::size_t limit = kMaxJsonBody) {
    if (req.body.size() > limit) fail(413, "too_large", "The request is too large");
    try {
        json j = req.body.empty() ? json::object() : json::parse(req.body);
        if (!j.is_object()) fail(400, "bad_request", "Expected a JSON object");
        return j;
    } catch (const json::exception&) {
        fail(400, "bad_request", "The request is not valid JSON");
    }
}

inline std::string stringField(const json& j, const char* name, std::size_t maxLength, bool required, const char* label) {
    const auto it = j.find(name);
    if (it == j.end() || it->is_null()) {
        if (required) fail(400, "bad_request", std::format("{} is required", label));
        return {};
    }
    if (!it->is_string()) fail(400, "bad_request", std::format("{} must be text", label));
    std::string value = it->get<std::string>();
    if (value.size() > maxLength) fail(400, "bad_request", std::format("{} is longer than {} characters", label, maxLength));
    return value;
}

// Titles and similar single-line text: trimmed, no control characters.
inline std::string cleanLine(std::string text, const char* label) {
    for (const char c : text) {
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F) {
            fail(400, "bad_request", std::format("{} cannot contain line breaks or control characters", label));
        }
    }
    const auto first = text.find_first_not_of(' ');
    if (first == std::string::npos) return {};
    const auto last = text.find_last_not_of(' ');
    return text.substr(first, last - first + 1);
}

inline std::string cleanText(std::string text, const char* label) {
    for (const char c : text) {
        if ((static_cast<unsigned char>(c) < 0x20 && c != '\n') || c == 0x7F) {
            fail(400, "bad_request", std::format("{} cannot contain control characters", label));
        }
    }
    return text;
}

inline std::string likePattern(const std::string& words) {
    std::string out = "%";
    for (const char c : words) {
        if (c == '%' || c == '_' || c == '\\') out += '\\';
        out += c;
    }
    return out + "%";
}

inline std::string htmlEscape(std::string_view s) {
    std::string out;
    for (const char c : s) {
        switch (c) {
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '&': out += "&amp;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&#39;"; break;
            default: out += c;
        }
    }
    return out;
}

inline std::int64_t pathId(const httplib::Request& req, std::size_t index = 1) {
    try {
        return std::stoll(req.matches[static_cast<int>(index)].str());
    } catch (const std::exception&) {
        fail(404, "not_found", "Not found");
    }
}

inline constexpr const char* kGameColumns = R"(g.id, g.title, g.description, g.owner_id, u.username, g.visibility,
    g.game_type, g.max_players, g.latest_version,
    COALESCE((SELECT package_hash FROM versions v WHERE v.game_id = g.id AND v.number = g.latest_version), ''),
    g.plays, g.created, g.updated, g.hidden, g.hidden_note, u.banned, g.thumbnail, g.likes, g.price, g.group_id,
    COALESCE((SELECT gr.name FROM groups gr WHERE gr.id = g.group_id AND gr.hidden = 0), ''))";
// How many columns kGameColumns has (queries read what they add after it from here).
inline constexpr int kGameColumnCount = 21;

struct GameRow {
    GameInfo info;
    bool ownerBanned = false;
    // The account asking may update it through its group (Context::managesGame
    // sets it where that matters; the owner and administrators always may).
    bool manager = false;
};

inline GameRow readGame(const Statement& s) {
    GameRow row;
    GameInfo& g = row.info;
    g.id = s.integer(0);
    g.title = s.text(1);
    g.description = s.text(2);
    g.ownerId = s.integer(3);
    g.ownerName = s.text(4);
    g.visibility = online::parseVisibility(s.text(5)).value_or(Visibility::Private);
    g.gameType = s.text(6);
    g.maxPlayers = static_cast<int>(s.integer(7));
    g.latestVersion = static_cast<int>(s.integer(8));
    g.packageHash = s.text(9);
    g.plays = s.integer(10);
    g.created = s.integer(11);
    g.updated = s.integer(12);
    g.hidden = s.integer(13) != 0;
    g.moderationNote = s.text(14);
    row.ownerBanned = s.integer(15) != 0;
    g.thumbnail = s.text(16);
    g.likes = s.integer(17);
    g.price = s.integer(18);
    g.groupId = s.integer(19);
    g.groupName = s.text(20);
    return row;
}

struct User {
    std::int64_t id = 0;
    std::string username;
    Role role = Role::User;
    bool banned = false;
    std::int64_t created = 0;

    [[nodiscard]] bool admin() const { return role == Role::Admin; }
    [[nodiscard]] UserInfo info(bool withBan = false) const {
        UserInfo u{id, username, role, created, withBan && banned};
        return u;
    }
};

inline void sendJson(httplib::Response& res, int status, const json& body) {
    res.status = status;
    res.set_content(body.dump(-1, ' ', false, json::error_handler_t::replace), "application/json");
}

} // namespace service

// Handler code uses the helpers above unqualified (internal header only).
using namespace service;

// Economy.cpp: the look an account wears (call with the database locked).
std::string accountLook(PlatformService::Context& context, std::int64_t userId);

// What every handler group needs: the database, the account of a request,
// rate limits, the audit log, games and who may see them.
struct PlatformService::Context {
    PlatformService& s;
    std::string dummyHash; // verified against for unknown names, so timing does not reveal accounts

    explicit Context(PlatformService& service) : s(service) {}
    virtual ~Context() = default;
    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;

    Database& db() { return *s.m_db; }
    std::mutex& dbMutex() { return s.m_dbMutex; }
    Fleet& fleet() { return *s.m_fleet; }
    const ServiceConfig& config() const { return s.m_config; }

    // --- request plumbing ------------------------------------------------------------------
    using Handler = std::function<void(const httplib::Request&, httplib::Response&)>;

    httplib::Server::Handler wrap(Handler handler) {
        return [this, handler](const httplib::Request& req, httplib::Response& res) {
            try {
                if (!s.m_limits.allow("ip:" + clientAddress(req), 600, 60)) {
                    ++s.m_metrics->rateLimited;
                    fail(429, "rate_limited", "Too many requests; slow down");
                }
                handler(req, res);
            } catch (const HttpError& e) {
                sendJson(res, e.status, {{"error", {{"code", e.code}, {"message", e.message}}}});
            } catch (const std::exception& e) {
                log::error("{} {}: {}", req.method, req.path, e.what());
                sendJson(res, 500, {{"error", {{"code", "internal"}, {"message", "The platform had an internal error"}}}});
            }
        };
    }

    // Who sent the request (behind a trusted reverse proxy: from X-Forwarded-For).
    std::string clientAddress(const httplib::Request& req) const {
        if (s.m_trustedProxies.empty()) return req.remote_addr;
        return platform::clientAddress(s.m_trustedProxies, req.remote_addr, req.get_header_value("X-Forwarded-For"));
    }

    void limit(const std::string& key, double perWindow, double windowSeconds) {
        if (!s.m_limits.allow(key, perWindow, windowSeconds)) {
            ++s.m_metrics->rateLimited;
            fail(429, "rate_limited", "Too many attempts; please wait a little and try again");
        }
    }

    std::optional<User> userById(std::int64_t id) {
        auto st = db().prepare("SELECT id, username, role, banned, created FROM users WHERE id = ?1");
        st.bind(1, id);
        if (!st.step()) return std::nullopt;
        return User{st.integer(0), st.text(1), st.text(2) == "admin" ? Role::Admin : Role::User, st.integer(3) != 0,
                    st.integer(4)};
    }

    std::optional<User> userByName(std::string_view name) {
        auto st = db().prepare("SELECT id, username, role, banned, created FROM users WHERE username = ?1 COLLATE NOCASE AND deleted = 0");
        st.bind(1, name);
        if (!st.step()) return std::nullopt;
        return User{st.integer(0), st.text(1), st.text(2) == "admin" ? Role::Admin : Role::User, st.integer(3) != 0,
                    st.integer(4)};
    }

    static std::string bearer(const httplib::Request& req, std::string_view scheme) {
        const std::string header = req.get_header_value("Authorization");
        const std::string prefix = std::string(scheme) + " ";
        return header.starts_with(prefix) ? header.substr(prefix.size()) : std::string();
    }

    std::optional<User> currentUser(const httplib::Request& req) {
        const std::string token = bearer(req, "Bearer");
        if (token.empty() || token.size() > 100) return std::nullopt;
        const std::string hash = crypto::toHex(crypto::hash256(token));
        std::lock_guard lock(s.m_dbMutex);
        auto st = db().prepare("SELECT user_id, expires FROM sessions WHERE token_hash = ?1");
        st.bind(1, hash);
        if (!st.step()) return std::nullopt;
        if (st.integer(1) < now()) return std::nullopt;
        auto user = userById(st.integer(0));
        if (user && user->banned) fail(403, "banned", "This account is banned");
        if (user) {
            // Presence: "online" means seen in the last two minutes.
            auto seen = db().prepare("UPDATE users SET last_seen = ?1 WHERE id = ?2 AND last_seen < ?3");
            seen.bind(1, now()).bind(2, user->id).bind(3, now() - 30);
            seen.run();
        }
        return user;
    }

    User requireUser(const httplib::Request& req) {
        auto user = currentUser(req);
        if (!user) fail(401, "not_logged_in", "Log in first");
        return *user;
    }

    // The session of the game server making the request ("Authorization: Server <key>").
    std::string requireServer(const httplib::Request& req) {
        const std::string key = bearer(req, "Server");
        auto session = key.empty() || key.size() > 100 ? std::nullopt : s.m_fleet->sessionForKey(key);
        if (!session) fail(401, "not_a_server", "Unknown game server");
        return *session;
    }

    // --requireVerifiedEmail: publishing needs a confirmed address.
    void requireCheckedEmail(const User& user) {
        if (!s.m_config.requireVerifiedEmail) return;
        std::lock_guard lock(s.m_dbMutex);
        auto st = db().prepare("SELECT email_verified FROM users WHERE id = ?1");
        st.bind(1, user.id);
        if (!st.step() || st.integer(0) == 0) {
            fail(403, "email_unverified", "Confirm your email address first (on your account page)");
        }
    }

    Mailer& mailer() { return *s.m_mailer; }

    // Text other people see: refused when it has a word on the word list
    // (TextFilter.hpp). `label` names the field ("The title").
    void checkWords(std::string_view text, const char* label) {
        if (text.empty()) return;
        std::lock_guard lock(s.m_wordsMutex);
        if (s.m_words.find(text)) {
            fail(400, "blocked_words", std::format("{} has a word that is not allowed here. Please choose other words.", label));
        }
    }
    std::mutex& fileRemovalMutex() { return s.m_fileRemovalMutex; }

    // Where packages (by content hash) and game pictures are kept.
    std::filesystem::path packagePath(const std::string& hash) const {
        return s.m_config.dataDir / "packages" / hash.substr(0, 2) / (hash + ".pxpkg");
    }
    std::filesystem::path thumbnailPath(const std::string& hash) const {
        return s.m_config.dataDir / "thumbnails" / (hash + ".png");
    }
    // Pictures in community posts (Communities.cpp): `format` is "png" or "jpeg".
    std::filesystem::path picturePath(const std::string& hash, const std::string& format) const {
        return s.m_config.dataDir / "pictures" / hash.substr(0, 2) / (hash + (format == "jpeg" ? ".jpg" : ".png"));
    }

    // An uploaded picture checked in its own limited process, like uploaded
    // games (px-headless `command` PICTURE --output FILE): the file it wrote
    // (only that is kept) and what it printed. Fails with 422 and the
    // checker's reason when it is not accepted (PlatformService.cpp).
    struct CheckedPicture {
        std::vector<std::uint8_t> bytes;
        std::string printed;
    };
    CheckedPicture checkPicture(std::string_view picture, const std::string& command, std::size_t memoryLimitMiB);
    // Writes a checked file where it is kept (a file of the same content may already be there).
    static void storeFile(const std::filesystem::path& where, std::span<const std::uint8_t> bytes);

    User requireAdmin(const httplib::Request& req) {
        User user = requireUser(req);
        if (!user.admin()) fail(403, "forbidden", "Only administrators can do this");
        return user;
    }

    std::string createSession(std::int64_t userId) {
        auto token = crypto::randomToken(32);
        if (!token) throw std::runtime_error(token.error().message);
        auto st = db().prepare("INSERT INTO sessions (token_hash, user_id, created, expires) VALUES (?1, ?2, ?3, ?4)");
        st.bind(1, crypto::toHex(crypto::hash256(token.value())))
            .bind(2, userId)
            .bind(3, now())
            .bind(4, now() + std::int64_t{s.m_config.sessionDays} * 86400);
        st.run();
        return token.value();
    }

    void audit(const User& actor, std::string_view action, std::string_view target, std::string_view detail) {
        auto st = db().prepare("INSERT INTO audit (at, actor_id, action, target, detail) VALUES (?1, ?2, ?3, ?4, ?5)");
        st.bind(1, now()).bind(2, actor.id).bind(3, action).bind(4, target).bind(5, detail);
        st.run();
        log::info("audit: {} {} {} {}", actor.username, action, target, detail);
    }

    // An account an administrator bans: logged out everywhere, their games' servers stop.
    void banUser(const User& admin, const User& target, bool banned, const std::string& note) {
        if (target.admin() && banned) fail(400, "bad_request", "Administrators cannot be banned; remove their role first");
        auto st = db().prepare("UPDATE users SET banned = ?1, ban_note = ?2 WHERE id = ?3");
        st.bind(1, banned ? 1 : 0).bind(2, note).bind(3, target.id);
        st.run();
        if (banned) {
            auto del = db().prepare("DELETE FROM sessions WHERE user_id = ?1");
            del.bind(1, target.id);
            del.run();
            auto games = db().prepare("SELECT id FROM games WHERE owner_id = ?1");
            games.bind(1, target.id);
            while (games.step()) s.m_fleet->stopGame(games.integer(0));
        }
        audit(admin, banned ? "ban_user" : "unban_user", "user " + target.username, note);
    }

    // Accounts that blocked `userId` or that it blocked (as fleet user ids). Call with the database locked.
    std::set<std::string> blockedWith(std::int64_t userId) {
        std::set<std::string> out;
        auto st = db().prepare("SELECT blocked_id FROM blocks WHERE user_id = ?1 UNION SELECT user_id FROM blocks WHERE blocked_id = ?1");
        st.bind(1, userId);
        while (st.step()) out.insert(std::to_string(st.integer(0)));
        return out;
    }

    // Where players reach game servers: --public-host, else the address this
    // player reached the platform at (a phone on the home network gets the
    // computer's network address, an emulated phone 10.0.2.2), docs/platform.md.
    void addressSeat(const httplib::Request& req, Seat& seat) const {
        if (!seat.host.empty()) return;
        std::string host = req.get_header_value("Host");
        if (const auto colon = host.rfind(':'); colon != std::string::npos && host.find(']') == std::string::npos) {
            host.resize(colon);
        }
        const bool plain = !host.empty() && host.size() <= 253 && std::all_of(host.begin(), host.end(), [](char ch) {
            return std::isalnum(static_cast<unsigned char>(ch)) || ch == '.' || ch == '-';
        });
        seat.host = plain ? host : std::string("127.0.0.1");
        const bool secure = seat.webSocket.starts_with("wss:");
        seat.webSocket = std::format("{}://{}:{}/play", secure ? "wss" : "ws", seat.host, seat.port);
    }

    // A seat the fleet could not give, as an answer for the player.
    [[noreturn]] static void failSeat(const Error& error) {
        const int status = error.code == ErrorCode::LimitExceeded   ? 503
                           : error.code == ErrorCode::InvalidArgument ? 409
                           : error.code == ErrorCode::NotFound        ? 409
                                                                      : 502;
        fail(status, "no_server", error.message);
    }

    // The signed ticket for a seat; counts a play of the game (unless `countPlay` is false: coming back).
    online::JoinTicket issueTicket(const User& user, std::int64_t gameId, int version, const std::string& packageHash,
                                   const Seat& seat, bool countPlay = true) {
        net::ConnectToken token;
        token.session = seat.session;
        token.userId = std::to_string(user.id);
        token.username = user.username;
        token.expires = now() + net::kConnectTokenLifetimeSeconds;
        auto nonce = crypto::randomToken(16);
        if (!nonce) throw std::runtime_error(nonce.error().message);
        token.nonce = nonce.value();
        // Players download the version's package without the server's scripts
        // (docs/client-scripts.md); versions published before it have only the full one.
        std::string download = packageHash;
        {
            std::lock_guard lock(s.m_dbMutex);
            token.avatar = accountLook(*this, user.id);
            // Whom they blocked: the server passes no chat between them (docs/chat.md).
            auto blocks = db().prepare(std::format(
                "SELECT blocked_id FROM blocks WHERE user_id = ?1 ORDER BY created DESC LIMIT {}", net::kMaxTokenBlocks));
            blocks.bind(1, user.id);
            while (blocks.step()) token.blocked.push_back(std::to_string(blocks.integer(0)));
            auto st = db().prepare("SELECT player_package_hash FROM versions WHERE game_id = ?1 AND number = ?2");
            st.bind(1, gameId).bind(2, version);
            if (st.step() && !st.text(0).empty()) download = st.text(0);
        }
        online::JoinTicket ticket;
        ticket.token = net::signConnectToken(token, s.m_key);
        ticket.host = seat.host;
        ticket.port = seat.port;
        ticket.session = seat.session;
        ticket.expires = token.expires;
        ticket.version = version;
        ticket.packageHash = download;
        ticket.webSocket = seat.webSocket;
        ticket.serverKey = seat.serverKey;
        if (!countPlay) return ticket;
        std::lock_guard lock(s.m_dbMutex);
        Database::Transaction tx(db());
        auto st = db().prepare("UPDATE games SET plays = plays + 1 WHERE id = ?1");
        st.bind(1, gameId);
        st.run();
        // What this person played (Continue, recommendations) and plays per day (charts).
        const std::int64_t at = now();
        auto history = db().prepare(
            "INSERT INTO play_history (user_id, game_id, first_played, last_played) VALUES (?1, ?2, ?3, ?3) "
            "ON CONFLICT (user_id, game_id) DO UPDATE SET last_played = ?3, times = times + 1");
        history.bind(1, user.id).bind(2, gameId).bind(3, at);
        history.run();
        auto day = db().prepare("INSERT INTO game_days (game_id, day, plays) VALUES (?1, ?2, 1) "
                                "ON CONFLICT (game_id, day) DO UPDATE SET plays = plays + 1");
        day.bind(1, gameId).bind(2, at / 86400);
        day.run();
        tx.commit();
        return ticket;
    }

    // --- games ---------------------------------------------------------------------------
    std::optional<GameRow> gameById(std::int64_t id) {
        auto st = db().prepare(std::format("SELECT {} FROM games g JOIN users u ON u.id = g.owner_id WHERE g.id = ?1",
                                           kGameColumns));
        st.bind(1, id);
        if (!st.step()) return std::nullopt;
        return readGame(st);
    }

    static bool owns(const std::optional<User>& user, const GameInfo& g) { return user && user->id == g.ownerId; }

    // Whether `user` may update and publish the game: its owner, an
    // administrator, or a member of its group whose role has the "games"
    // permission (ADR 0078). Remembered in the row. With the database locked.
    // Whether `user` may change the game: its owner, a maker in its group (a
    // role with the games permission), or an administrator. Only the first
    // two are its `manager`s, who own (play) it without buying it:
    // administrators buy paid games like anyone.
    bool managesGame(const User& user, GameRow& row) {
        row.manager =
            user.id == row.info.ownerId || (groupRights(*this, row.info.groupId, user.id) & kGroupGamesPermission) != 0;
        return row.manager || user.admin();
    }
    bool managesGame(const std::optional<User>& user, GameRow& row) { return user && managesGame(*user, row); }

    // Which of these games `viewer` likes. Call with the database locked.
    std::set<std::int64_t> likedGames(const std::optional<User>& viewer, const std::vector<GameRow>& rows) {
        std::set<std::int64_t> out;
        if (!viewer || rows.empty()) return out;
        auto st = db().prepare("SELECT game_id FROM game_likes WHERE user_id = ?1");
        st.bind(1, viewer->id);
        std::set<std::int64_t> wanted;
        for (const auto& r : rows) wanted.insert(r.info.id);
        while (st.step()) {
            if (wanted.contains(st.integer(0))) out.insert(st.integer(0));
        }
        return out;
    }

    // Whether `user` may see (and play) the game.
    static bool mayView(const std::optional<User>& user, const GameRow& row) {
        if (user && (user->admin() || user->id == row.info.ownerId || row.manager)) return true;
        if (row.info.hidden || row.ownerBanned) return false;
        return row.info.visibility != Visibility::Private;
    }

    GameRow viewableGame(std::int64_t id, const std::optional<User>& user) {
        std::lock_guard lock(s.m_dbMutex);
        auto row = gameById(id);
        if (row) (void)managesGame(user, *row);
        if (!row || !mayView(user, *row)) fail(404, "not_found", "There is no such game");
        return *row;
    }

    // Whether `user` may play the game: it is free, theirs, or they bought it (docs/store.md).
    // With the database locked.
    bool mayPlay(const User& user, const GameRow& row) {
        if (row.info.price == 0 || user.id == row.info.ownerId || row.manager) return true;
        // The group's game makers play it without buying it (they test it).
        if ((groupRights(*this, row.info.groupId, user.id) & kGroupGamesPermission) != 0) return true;
        auto st = db().prepare("SELECT 1 FROM game_access WHERE user_id = ?1 AND game_id = ?2");
        st.bind(1, user.id).bind(2, row.info.id);
        return st.step();
    }

    // Which of these games `viewer` bought. With the database locked.
    std::set<std::int64_t> ownedGames(const std::optional<User>& viewer, const std::vector<GameRow>& rows) {
        std::set<std::int64_t> out;
        if (!viewer || rows.empty()) return out;
        auto st = db().prepare("SELECT game_id FROM game_access WHERE user_id = ?1");
        st.bind(1, viewer->id);
        std::set<std::int64_t> wanted;
        for (const auto& r : rows) wanted.insert(r.info.id);
        while (st.step()) {
            if (wanted.contains(st.integer(0))) out.insert(st.integer(0));
        }
        return out;
    }

    // `liked`: whether the viewer likes it (likedGames() asks the database).
    json gameJson(GameRow row, const std::optional<User>& viewer, bool liked = false, bool owned = false) {
        row.info.playing = s.m_fleet->playing(row.info.id);
        row.info.liked = viewer && liked;
        row.info.owned = row.info.price == 0 || (viewer && (owned || viewer->id == row.info.ownerId || row.manager));
        const bool privileged = viewer && (viewer->admin() || viewer->id == row.info.ownerId || row.manager);
        row.info.canEdit = privileged;
        // A hidden group is not named (its members still see which it was).
        if (row.info.groupName.empty() && !privileged) row.info.groupId = 0;
        if (!privileged) {
            row.info.hidden = false;
            row.info.moderationNote.clear();
        }
        return row.info;
    }

};

// /healthz, /metrics and backups for administrators (Operations.cpp).
void registerOperationRoutes(httplib::Server& http, PlatformService::Context& context);

} // namespace px::platform
