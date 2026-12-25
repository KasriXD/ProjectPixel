#include "px/online/PlatformClient.hpp"

#include "px/core/FileSystem.hpp"
#include "px/crypto/Crypto.hpp"
#include "px/crypto/Encoding.hpp"
#include "px/online/WireJson.hpp"

#include <httplib.h>

#include <cmath>
#include <cstdlib>
#include <format>
#include <fstream>

namespace px::online {

using nlohmann::json;

namespace {
// The text to send. Players and scripts write some of it: half a character in a chat message or
// in saved data becomes the sign for "not a character" instead of a throw, which would end the
// game server for everyone.
std::string written(const json& j) { return j.dump(-1, ' ', false, json::error_handler_t::replace); }

std::string encodeQuery(std::string_view text) {
    std::string out;
    for (const char c : text) {
        const auto u = static_cast<unsigned char>(c);
        if (std::isalnum(u) != 0 || c == '-' || c == '_' || c == '.' || c == '~') {
            out += c;
        } else {
            out += std::format("%{:02X}", u);
        }
    }
    return out;
}

ErrorCode codeForStatus(int status) {
    switch (status) {
        case 400: return ErrorCode::InvalidArgument;
        case 401:
        case 403: return ErrorCode::AccessDenied;
        case 404: return ErrorCode::NotFound;
        case 409: return ErrorCode::InvalidArgument;
        case 413:
        case 429: return ErrorCode::LimitExceeded;
        case 422: return ErrorCode::InvalidData;
        default: return ErrorCode::Unknown;
    }
}

template <class T>
Result<T> parseAs(const std::string& body, const char* key = nullptr) {
    try {
        const json j = json::parse(body);
        return key != nullptr ? j.at(key).get<T>() : j.get<T>();
    } catch (const std::exception& e) {
        return makeError(ErrorCode::InvalidData, "The platform sent an answer this program does not understand ({})",
                         e.what());
    }
}
} // namespace

PlatformClient::PlatformClient(std::string baseUrl) : m_baseUrl(std::move(baseUrl)) {
    while (m_baseUrl.ends_with('/')) m_baseUrl.pop_back();
    if (const char* ca = std::getenv("PX_PLATFORM_CA"); ca != nullptr && *ca != 0) m_caFile = ca;
}

Result<PlatformClient::Response> PlatformClient::request(const char* method, const std::string& path,
                                                         const std::string& body, const char* contentType, Auth auth) {
    const bool https = m_baseUrl.starts_with("https://");
    if (!https && !m_baseUrl.starts_with("http://")) {
        return makeError(ErrorCode::InvalidArgument, "'{}' is not an https:// or http:// address", m_baseUrl);
    }
#if !defined(PX_HAVE_TLS)
    if (https) return makeError(ErrorCode::Unsupported, "This build has no HTTPS support; use an http:// address");
#endif
    httplib::Client client(m_baseUrl);
#if defined(PX_HAVE_TLS)
    if (https) {
        client.enable_server_certificate_verification(true);
        if (!m_caFile.empty()) {
            client.set_ca_cert_path(m_caFile);
        } else {
#if defined(__ANDROID__)
            // Android keeps the trusted roots one file each.
            client.set_ca_cert_path("", "/system/etc/security/cacerts");
#endif
        }
    }
#endif
    client.set_connection_timeout(5);
    client.set_read_timeout(m_timeoutSeconds);
    client.set_write_timeout(m_timeoutSeconds);
    httplib::Headers headers;
    if (auth == Auth::User && !m_token.empty()) headers.emplace("Authorization", "Bearer " + m_token);
    if (auth == Auth::Server && !m_serverKey.empty()) headers.emplace("Authorization", "Server " + m_serverKey);
    const std::string full = "/api/v1" + path;
    httplib::Result res;
    const std::string m(method);
    if (m == "GET") {
        res = client.Get(full, headers);
    } else if (m == "POST") {
        res = client.Post(full, headers, body, contentType);
    } else if (m == "PUT") {
        res = client.Put(full, headers, body, contentType);
    } else if (m == "PATCH") {
        res = client.Patch(full, headers, body, contentType);
    } else {
        res = client.Delete(full, headers, body, contentType);
    }
    if (!res) {
        if (res.error() == httplib::Error::SSLServerVerification || res.error() == httplib::Error::SSLServerHostnameVerification) {
            return makeError(ErrorCode::AccessDenied,
                             "The platform at {} has a certificate this computer does not trust ({}); for a development "
                             "certificate set PX_PLATFORM_CA to its file",
                             m_baseUrl, httplib::to_string(res.error()));
        }
        return makeError(ErrorCode::IoError, "Cannot reach the platform at {} ({})", m_baseUrl,
                         httplib::to_string(res.error()));
    }
    return Response{res->status, std::move(res->body)};
}

Result<std::string> PlatformClient::call(const char* method, const std::string& path, const std::string& body,
                                         Auth auth, const char* contentType) {
    auto response = request(method, path, body, contentType, auth);
    if (!response) return response.error();
    if (response->status >= 200 && response->status < 300) return std::move(response->body);
    std::string message = std::format("The platform answered {}", response->status);
    try {
        const json j = json::parse(response->body);
        message = j.at("error").at("message").get<std::string>();
    } catch (const std::exception&) {
    }
    return Error{codeForStatus(response->status), std::move(message)};
}

Result<PlatformInfo> PlatformClient::info() {
    auto body = call("GET", "/platform", {}, Auth::None);
    if (!body) return body.error();
    return parseAs<PlatformInfo>(body.value());
}

Result<AuthResult> PlatformClient::registerAccount(const std::string& username, const std::string& password) {
    auto body = call("POST", "/accounts", written(json{{"username", username}, {"password", password}}), Auth::None);
    if (!body) return body.error();
    auto user = parseAs<UserInfo>(body.value(), "user");
    auto token = parseAs<std::string>(body.value(), "token");
    if (!user) return user.error();
    if (!token) return token.error();
    m_token = token.value();
    return AuthResult{std::move(user.value()), std::move(token.value())};
}

Result<AuthResult> PlatformClient::login(const std::string& username, const std::string& password) {
    auto body = call("POST", "/sessions", written(json{{"username", username}, {"password", password}}), Auth::None);
    if (!body) return body.error();
    auto user = parseAs<UserInfo>(body.value(), "user");
    auto token = parseAs<std::string>(body.value(), "token");
    if (!user) return user.error();
    if (!token) return token.error();
    m_token = token.value();
    return AuthResult{std::move(user.value()), std::move(token.value())};
}

Status PlatformClient::logout() {
    auto body = call("DELETE", "/sessions/current");
    m_token.clear();
    if (!body) return body.error();
    return {};
}

Result<UserInfo> PlatformClient::me() {
    auto body = call("GET", "/me");
    if (!body) return body.error();
    return parseAs<UserInfo>(body.value(), "user");
}

// --- Your account -----------------------------------------------------------------------------

Result<AccountSettings> PlatformClient::account() {
    auto body = call("GET", "/me/account");
    if (!body) return body.error();
    return parseAs<AccountSettings>(body.value());
}

Status PlatformClient::setEmail(const std::string& email, const std::string& password) {
    auto body = call("PUT", "/me/email", written(json{{"email", email}, {"password", password}}));
    if (!body) return body.error();
    return {};
}

Status PlatformClient::resendVerification() {
    auto body = call("POST", "/me/email/verification", "{}");
    if (!body) return body.error();
    return {};
}

Result<std::string> PlatformClient::verifyEmail(const std::string& token) {
    auto body = call("POST", "/email-verifications", written(json{{"token", token}}), Auth::None);
    if (!body) return body.error();
    return parseAs<std::string>(body.value(), "username");
}

Status PlatformClient::requestPasswordReset(const std::string& nameOrEmail) {
    auto body = call("POST", "/password-resets", written(json{{"name", nameOrEmail}}), Auth::None);
    if (!body) return body.error();
    return {};
}

Result<std::string> PlatformClient::completePasswordReset(const std::string& token, const std::string& password) {
    auto body =
        call("POST", "/password-resets/complete", written(json{{"token", token}, {"password", password}}), Auth::None);
    if (!body) return body.error();
    return parseAs<std::string>(body.value(), "username");
}

Status PlatformClient::changePassword(const std::string& current, const std::string& password) {
    auto body = call("PUT", "/me/password", written(json{{"current", current}, {"password", password}}));
    if (!body) return body.error();
    return {};
}

Status PlatformClient::deleteAccount(const std::string& password) {
    auto body = call("DELETE", "/me", written(json{{"password", password}}));
    if (!body) return body.error();
    m_token.clear();
    return {};
}

Result<std::string> PlatformClient::exportData() { return call("GET", "/me/export"); }

Result<std::vector<GameInfo>> PlatformClient::games(const GameQuery& q) {
    auto body = call("GET", std::format("/games?search={}&sort={}&type={}&limit={}&offset={}", encodeQuery(q.search),
                                        encodeQuery(q.sort), encodeQuery(q.type), q.limit, q.offset),
                     {}, m_token.empty() ? Auth::None : Auth::User);
    if (!body) return body.error();
    return parseAs<std::vector<GameInfo>>(body.value(), "games");
}

Result<std::vector<GameInfo>> PlatformClient::myGames() {
    auto body = call("GET", "/games/mine");
    if (!body) return body.error();
    return parseAs<std::vector<GameInfo>>(body.value(), "games");
}

Result<GameInfo> PlatformClient::game(std::int64_t id) {
    auto body = call("GET", std::format("/games/{}", id), {}, m_token.empty() ? Auth::None : Auth::User);
    if (!body) return body.error();
    return parseAs<GameInfo>(body.value(), "game");
}

Result<std::vector<GroupSummary>> PlatformClient::groupsOf(const std::string& username) {
    auto body =
        call("GET", "/users/" + encodeQuery(username) + "/groups", {}, m_token.empty() ? Auth::None : Auth::User);
    if (!body) return body.error();
    try {
        std::vector<GroupSummary> out;
        const json answer = json::parse(body.value()); // kept: a loop over a temporary's member reads freed memory
        for (const auto& g : answer.at("groups")) {
            GroupSummary s;
            s.id = g.at("id").get<std::int64_t>();
            s.name = g.at("name").get<std::string>();
            s.emblem = g.value("emblem", 0);
            s.members = g.value("members", std::int64_t{0});
            if (const auto role = g.find("theirRole"); role != g.end()) {
                s.role = role->value("name", std::string());
                s.rank = role->value("rank", 0);
            }
            s.main = g.value("main", false);
            s.mayMakeGames = g.value("mayMakeGames", false);
            out.push_back(std::move(s));
        }
        return out;
    } catch (const std::exception& e) {
        return makeError(ErrorCode::InvalidData, "Unexpected answer: {}", e.what());
    }
}

Result<GameInfo> PlatformClient::createGame(const std::string& title, const std::string& description,
                                            Visibility visibility, std::int64_t groupId) {
    json request{{"title", title}, {"description", description}, {"visibility", visibilityName(visibility)}};
    if (groupId != 0) request["group"] = groupId;
    auto body = call("POST", "/games", written(request));
    if (!body) return body.error();
    return parseAs<GameInfo>(body.value(), "game");
}

Result<GameInfo> PlatformClient::updateGame(std::int64_t id, const GameUpdate& update) {
    json j = json::object();
    if (update.title) j["title"] = *update.title;
    if (update.description) j["description"] = *update.description;
    if (update.visibility) j["visibility"] = visibilityName(*update.visibility);
    if (update.maxPlayers) j["maxPlayers"] = *update.maxPlayers;
    if (update.groupId) j["group"] = *update.groupId;
    auto body = call("PATCH", std::format("/games/{}", id), written(j));
    if (!body) return body.error();
    return parseAs<GameInfo>(body.value(), "game");
}

Result<VersionInfo> PlatformClient::publish(std::int64_t gameId, const std::vector<std::uint8_t>& package,
                                            const std::string& notes) {
    const std::string bytes(package.begin(), package.end());
    const int saved = m_timeoutSeconds;
    m_timeoutSeconds = std::max(m_timeoutSeconds, 180); // the platform checks the game first
    auto body = call("POST", std::format("/games/{}/versions?notes={}", gameId, encodeQuery(notes)), bytes,
                     Auth::User, "application/octet-stream");
    m_timeoutSeconds = saved;
    if (!body) return body.error();
    return parseAs<VersionInfo>(body.value(), "version");
}

Result<std::vector<VersionInfo>> PlatformClient::versions(std::int64_t gameId) {
    auto body = call("GET", std::format("/games/{}/versions", gameId));
    if (!body) return body.error();
    return parseAs<std::vector<VersionInfo>>(body.value(), "versions");
}

Result<std::vector<std::uint8_t>> PlatformClient::downloadPackage(const std::string& hash) {
    auto expected = crypto::fromHex(hash);
    if (!expected || expected->size() != 32) return makeError(ErrorCode::InvalidArgument, "'{}' is not a package hash", hash);
    const int saved = m_timeoutSeconds;
    m_timeoutSeconds = std::max(m_timeoutSeconds, 300);
    auto body = call("GET", "/packages/" + hash, {}, m_token.empty() ? Auth::None : Auth::User);
    m_timeoutSeconds = saved;
    if (!body) return body.error();
    std::vector<std::uint8_t> bytes(body->begin(), body->end());
    const auto actual = crypto::hash256(bytes);
    if (!crypto::constantTimeEqual(actual, *expected)) {
        return makeError(ErrorCode::InvalidData, "The downloaded game is damaged (its hash does not match)");
    }
    return bytes;
}

Result<JoinTicket> PlatformClient::join(std::int64_t gameId) {
    auto body = call("POST", std::format("/games/{}/join", gameId), "{}");
    if (!body) return body.error();
    return parseAs<JoinTicket>(body.value(), "ticket");
}

Result<std::vector<ServerListing>> PlatformClient::gameServers(std::int64_t gameId) {
    auto body = call("GET", std::format("/games/{}/servers", gameId));
    if (!body) return body.error();
    return parseAs<std::vector<ServerListing>>(body.value(), "servers");
}

Result<JoinTicket> PlatformClient::joinServer(std::int64_t gameId, int number) {
    auto body = call("POST", std::format("/games/{}/servers/{}/join", gameId, number), "{}");
    if (!body) return body.error();
    return parseAs<JoinTicket>(body.value(), "ticket");
}

Result<JoinTicket> PlatformClient::rejoin() {
    auto body = call("POST", "/me/rejoin", "{}");
    if (!body) return body.error();
    return parseAs<JoinTicket>(body.value(), "ticket");
}

Status PlatformClient::report(std::int64_t gameId, const std::string& reason) {
    auto body = call("POST", std::format("/games/{}/reports", gameId), written(json{{"reason", reason}}));
    if (!body) return body.error();
    return {};
}

Result<std::string> PlatformClient::avatar() {
    auto body = call("GET", "/me/avatar");
    if (!body) return body.error();
    return parseAs<std::string>(body.value(), "look");
}

Result<std::string> PlatformClient::setAvatar(const std::string& look) {
    auto body = call("PUT", "/me/avatar", written(json{{"look", look}}));
    if (!body) return body.error();
    return parseAs<std::string>(body.value(), "look");
}

Result<std::int64_t> PlatformClient::setLiked(std::int64_t gameId, bool liked) {
    auto body = call(liked ? "PUT" : "DELETE", std::format("/games/{}/like", gameId), liked ? std::string("{}") : std::string());
    if (!body) return body.error();
    return parseAs<std::int64_t>(body.value(), "likes");
}

Result<std::string> PlatformClient::playerData(std::int64_t gameId, const std::string& username) {
    auto body = call("GET", std::format("/games/{}/data/{}", gameId, encodeQuery(username)));
    if (!body) return body.error();
    try {
        return json::parse(body.value()).at("data").dump();
    } catch (const std::exception& e) {
        return makeError(ErrorCode::InvalidData, "Unexpected answer: {}", e.what());
    }
}

// --- People ---------------------------------------------------------------------------------

Result<Profile> PlatformClient::profile(const std::string& username) {
    auto body = call("GET", "/users/" + encodeQuery(username), {}, m_token.empty() ? Auth::None : Auth::User);
    if (!body) return body.error();
    return parseAs<Profile>(body.value(), "profile");
}

Result<Profile> PlatformClient::updateProfile(const ProfileUpdate& update) {
    json j = json::object();
    if (update.bio) j["bio"] = *update.bio;
    if (update.avatar) j["avatar"] = *update.avatar;
    if (update.joinPolicy) j["joinPolicy"] = joinPolicyName(*update.joinPolicy);
    auto body = call("PATCH", "/me", written(j));
    if (!body) return body.error();
    return parseAs<Profile>(body.value(), "profile");
}

Result<std::vector<PersonInfo>> PlatformClient::searchUsers(const std::string& prefix) {
    auto body = call("GET", "/users?search=" + encodeQuery(prefix), {}, m_token.empty() ? Auth::None : Auth::User);
    if (!body) return body.error();
    return parseAs<std::vector<PersonInfo>>(body.value(), "users");
}

Result<SocialSummary> PlatformClient::social() {
    auto body = call("GET", "/me/social");
    if (!body) return body.error();
    return parseAs<SocialSummary>(body.value(), "social");
}

Result<std::string> PlatformClient::requestFriend(const std::string& username) {
    auto body = call("POST", "/friends/requests", written(json{{"username", username}}));
    if (!body) return body.error();
    return parseAs<std::string>(body.value(), "status");
}

Status PlatformClient::acceptFriend(const std::string& username) {
    auto body = call("POST", "/friends/requests/" + encodeQuery(username) + "/accept", "{}");
    if (!body) return body.error();
    return {};
}

Status PlatformClient::removeFriendRequest(const std::string& username) {
    auto body = call("DELETE", "/friends/requests/" + encodeQuery(username));
    if (!body) return body.error();
    return {};
}

Status PlatformClient::removeFriend(const std::string& username) {
    auto body = call("DELETE", "/friends/" + encodeQuery(username));
    if (!body) return body.error();
    return {};
}

Result<JoinTicket> PlatformClient::joinFriend(const std::string& username) {
    auto body = call("POST", "/friends/" + encodeQuery(username) + "/join", "{}");
    if (!body) return body.error();
    return parseAs<JoinTicket>(body.value(), "ticket");
}

Status PlatformClient::invite(const std::string& username) {
    auto body = call("POST", "/friends/" + encodeQuery(username) + "/invite", "{}");
    if (!body) return body.error();
    return {};
}

Status PlatformClient::dismissInvitation(std::int64_t id) {
    auto body = call("DELETE", std::format("/invitations/{}", id));
    if (!body) return body.error();
    return {};
}

Result<std::vector<PersonInfo>> PlatformClient::blocked() {
    auto body = call("GET", "/blocks");
    if (!body) return body.error();
    return parseAs<std::vector<PersonInfo>>(body.value(), "blocked");
}

Status PlatformClient::block(const std::string& username) {
    auto body = call("POST", "/blocks", written(json{{"username", username}}));
    if (!body) return body.error();
    return {};
}

Status PlatformClient::unblock(const std::string& username) {
    auto body = call("DELETE", "/blocks/" + encodeQuery(username));
    if (!body) return body.error();
    return {};
}

Status PlatformClient::reportUser(const std::string& username, const std::string& reason) {
    auto body = call("POST", "/users/" + encodeQuery(username) + "/reports", written(json{{"reason", reason}}));
    if (!body) return body.error();
    return {};
}

// --- Leaderboards -----------------------------------------------------------------------------

Result<std::vector<LeaderboardView>> PlatformClient::leaderboards(std::int64_t gameId, int limit) {
    auto body = call("GET", std::format("/games/{}/leaderboards?limit={}", gameId, limit), {},
                     m_token.empty() ? Auth::None : Auth::User);
    if (!body) return body.error();
    return parseAs<std::vector<LeaderboardView>>(body.value(), "leaderboards");
}

Status PlatformClient::clearLeaderboard(std::int64_t gameId, const std::string& board, const std::string& username) {
    std::string path = std::format("/games/{}/leaderboards/{}", gameId, encodeQuery(board));
    if (!username.empty()) path += "/" + encodeQuery(username);
    auto body = call("DELETE", path);
    if (!body) return body.error();
    return {};
}

// --- Thumbnails -------------------------------------------------------------------------------

Status PlatformClient::uploadThumbnail(std::int64_t gameId, const std::vector<std::uint8_t>& image) {
    const std::string bytes(image.begin(), image.end());
    auto body = call("PUT", std::format("/games/{}/thumbnail", gameId), bytes, Auth::User, "application/octet-stream");
    if (!body) return body.error();
    return {};
}

Result<std::vector<std::uint8_t>> PlatformClient::thumbnail(std::int64_t gameId) {
    auto response = request("GET", std::format("/games/{}/thumbnail", gameId), {}, nullptr,
                            m_token.empty() ? Auth::None : Auth::User);
    if (!response) return response.error();
    if (response->status == 404) return std::vector<std::uint8_t>{};
    if (response->status != 200) return makeError(ErrorCode::IoError, "The platform answered {}", response->status);
    return std::vector<std::uint8_t>(response->body.begin(), response->body.end());
}

Result<std::vector<ReportInfo>> PlatformClient::reports(bool openOnly) {
    auto body = call("GET", std::format("/admin/reports?state={}", openOnly ? "open" : "all"));
    if (!body) return body.error();
    return parseAs<std::vector<ReportInfo>>(body.value(), "reports");
}

Status PlatformClient::resolveReport(std::int64_t reportId, const std::string& action, const std::string& note) {
    auto body = call("POST", std::format("/admin/reports/{}/resolve", reportId),
                     written(json{{"action", action}, {"note", note}}));
    if (!body) return body.error();
    return {};
}

Status PlatformClient::setGameHidden(std::int64_t gameId, bool hidden, const std::string& note) {
    auto body =
        call("POST", std::format("/admin/games/{}/hide", gameId), written(json{{"hidden", hidden}, {"note", note}}));
    if (!body) return body.error();
    return {};
}

Status PlatformClient::setUserBanned(const std::string& username, bool banned, const std::string& note) {
    auto body = call("POST", std::format("/admin/users/{}/ban", encodeQuery(username)),
                     written(json{{"banned", banned}, {"note", note}}));
    if (!body) return body.error();
    return {};
}

Result<std::vector<AuditEntry>> PlatformClient::audit(int limit) {
    auto body = call("GET", std::format("/admin/audit?limit={}", limit));
    if (!body) return body.error();
    return parseAs<std::vector<AuditEntry>>(body.value(), "entries");
}

Result<std::vector<UserReportInfo>> PlatformClient::userReports(bool openOnly) {
    auto body = call("GET", std::string("/admin/user-reports?state=") + (openOnly ? "open" : "all"));
    if (!body) return body.error();
    return parseAs<std::vector<UserReportInfo>>(body.value(), "reports");
}

Status PlatformClient::resolveUserReport(std::int64_t reportId, const std::string& action, const std::string& note) {
    auto body = call("POST", std::format("/admin/user-reports/{}/resolve", reportId),
                     written(json{{"action", action}, {"note", note}}));
    if (!body) return body.error();
    return {};
}

Status PlatformClient::serverSubmitScores(const std::vector<ScoreSubmission>& scores) {
    json list = json::array();
    for (const auto& s : scores) list.push_back({{"userId", s.userId}, {"board", s.board}, {"value", s.value}});
    auto body = call("POST", "/server/leaderboards", written(json{{"scores", list}}), Auth::Server);
    if (!body) return body.error();
    return {};
}

Result<PlatformClient::ServerLeaderboards> PlatformClient::serverLeaderboards(int limit,
                                                                           const std::vector<std::string>& userIds) {
    std::string users;
    for (const std::string& id : userIds) users += (users.empty() ? "" : ",") + encodeQuery(id);
    auto body = call("GET", std::format("/server/leaderboards?limit={}&users={}", limit, users), {}, Auth::Server);
    if (!body) return body.error();
    try {
        const json j = json::parse(body.value());
        ServerLeaderboards out;
        out.boards = j.at("leaderboards").get<std::vector<LeaderboardView>>();
        if (j.contains("players")) {
            for (const auto& [account, boards] : j["players"].items()) {
                for (const auto& [board, entry] : boards.items()) out.players[account][board] = entry.get<LeaderboardEntry>();
            }
        }
        return out;
    } catch (const std::exception& e) {
        return makeError(ErrorCode::InvalidData, "Unexpected answer: {}", e.what());
    }
}

Status PlatformClient::serverReady(std::uint16_t port) {
    auto body = call("POST", "/server/ready", written(json{{"port", port}}), Auth::Server);
    if (!body) return body.error();
    return {};
}

Status PlatformClient::serverReportChat(const runtime::ChatReport& report) {
    const json payload{{"reporter", report.reporterAccount},
                       {"reported", report.reportedAccount},
                       {"reason", report.reason},
                       {"said", report.said}};
    auto body = call("POST", "/server/chat-report", written(payload), Auth::Server);
    if (!body) return body.error();
    return {};
}

Result<bool> PlatformClient::serverHeartbeat(const std::vector<std::string>& userIds) {
    auto body = call("POST", "/server/heartbeat", written(json{{"players", userIds}}), Auth::Server);
    if (!body) return body.error();
    return parseAs<bool>(body.value(), "stop");
}

Result<runtime::PlayerData> PlatformClient::serverLoadData(const std::string& userId,
                                                           std::vector<scripting::PlayerGroup>* groups) {
    auto body = call("GET", "/server/data/" + encodeQuery(userId), {}, Auth::Server);
    if (!body) return body.error();
    try {
        const json answer = json::parse(body.value());
        if (groups != nullptr) {
            groups->clear();
            for (const auto& g : answer.value("groups", json::array())) {
                if (groups->size() >= scripting::kMaxPlayerGroups) break;
                groups->push_back({g.at("id").get<std::int64_t>(), g.at("name").get<std::string>(),
                                   g.at("role").get<std::string>(), g.at("rank").get<int>()});
            }
        }
        return playerDataFromJson(answer.at("data").dump());
    } catch (const std::exception& e) {
        return makeError(ErrorCode::InvalidData, "Unexpected answer: {}", e.what());
    }
}

Status PlatformClient::serverSaveData(const std::string& userId, const runtime::PlayerData& data, bool release) {
    const std::string payload = std::format(R"({{"data":{},"release":{}}})", playerDataToJson(data), release);
    auto body = call("PUT", "/server/data/" + encodeQuery(userId), payload, Auth::Server);
    if (!body) return body.error();
    return {};
}

Status PlatformClient::serverRelease(const std::string& userId) {
    auto body = call("POST", "/server/release/" + encodeQuery(userId), "{}", Auth::Server);
    if (!body) return body.error();
    return {};
}

Result<std::vector<std::string>> PlatformClient::serverPasses(const std::string& userId) {
    auto body = call("GET", "/server/store/" + encodeQuery(userId), {}, Auth::Server);
    if (!body) return body.error();
    try {
        return json::parse(body.value()).at("passes").get<std::vector<std::string>>();
    } catch (const std::exception& e) {
        return makeError(ErrorCode::InvalidData, "Unexpected answer: {}", e.what());
    }
}

Result<std::int64_t> PlatformClient::serverBuy(const std::string& userId, const std::string& product) {
    auto body = call("POST", "/server/store/" + encodeQuery(userId), written(json{{"product", product}}), Auth::Server);
    if (!body) return body.error();
    try {
        return json::parse(body.value()).at("paid").get<std::int64_t>();
    } catch (const std::exception& e) {
        return makeError(ErrorCode::InvalidData, "Unexpected answer: {}", e.what());
    }
}

Status PlatformClient::serverEnded() {
    auto body = call("POST", "/server/ended", "{}", Auth::Server);
    if (!body) return body.error();
    return {};
}

// --- Player data JSON ---------------------------------------------------------------------

std::string playerDataToJson(const runtime::PlayerData& data) {
    json j = json::object();
    for (const auto& entry : data.values) {
        const std::string& key = entry.first; // (Apple Clang cannot capture structured bindings)
        std::visit(
            [&](const auto& v) {
                using T = std::decay_t<decltype(v)>;
                if constexpr (std::is_same_v<T, Vec2>) {
                    j[key] = {{"x", v.x}, {"y", v.y}};
                } else {
                    j[key] = v;
                }
            },
            entry.second);
    }
    return written(j);
}

Result<runtime::PlayerData> playerDataFromJson(std::string_view text) {
    try {
        const json j = json::parse(text);
        if (!j.is_object()) return makeError(ErrorCode::InvalidData, "saved data must be an object");
        runtime::PlayerData data;
        for (const auto& [key, value] : j.items()) {
            std::optional<scene::ScriptValue> v;
            if (value.is_number()) {
                v = value.get<double>();
            } else if (value.is_boolean()) {
                v = value.get<bool>();
            } else if (value.is_string()) {
                v = value.get<std::string>();
            } else if (value.is_object() && value.size() == 2 && value.contains("x") && value.contains("y")) {
                v = Vec2{value.at("x").get<float>(), value.at("y").get<float>()};
            } else {
                return makeError(ErrorCode::InvalidData, "saved value '{}' has an unsupported type", key);
            }
            if (auto s = data.set(key, std::move(v)); !s) return s.error();
        }
        return data;
    } catch (const std::exception& e) {
        return makeError(ErrorCode::InvalidData, "saved data is not valid JSON: {}", e.what());
    }
}

// --- Package cache ------------------------------------------------------------------------

std::filesystem::path PackageCache::pathFor(const std::string& hash) const { return m_dir / (hash + ".pxpkg"); }

Result<std::vector<std::uint8_t>> PackageCache::get(PlatformClient& client, const std::string& hash) {
    auto expected = crypto::fromHex(hash);
    if (!expected || expected->size() != 32) return makeError(ErrorCode::InvalidArgument, "'{}' is not a package hash", hash);
    const auto file = pathFor(hash);
    std::error_code ec;
    if (std::filesystem::exists(file, ec)) {
        auto bytes = readLocalFile(file);
        if (bytes && crypto::constantTimeEqual(crypto::hash256(bytes.value()), *expected)) return bytes;
        std::filesystem::remove(file, ec); // damaged: download again
    }
    auto bytes = client.downloadPackage(hash);
    if (!bytes) return bytes.error();
    std::filesystem::create_directories(m_dir, ec);
    const auto temp = file.string() + ".part";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(bytes->data()), static_cast<std::streamsize>(bytes->size()));
    }
    std::filesystem::rename(temp, file, ec);
    return bytes;
}

// --- Per-user state -------------------------------------------------------------------------

std::filesystem::path userPlatformDir() {
    if (const char* overridden = std::getenv("PX_PLATFORM_DIR"); overridden != nullptr && *overridden != 0) {
        return overridden;
    }
#if defined(_WIN32)
    if (const char* appData = std::getenv("APPDATA")) return std::filesystem::path(appData) / "ProjectPixel" / "platform";
#elif defined(__APPLE__)
    if (const char* home = std::getenv("HOME")) {
        return std::filesystem::path(home) / "Library" / "Application Support" / "ProjectPixel" / "platform";
    }
#else
    if (const char* config = std::getenv("XDG_CONFIG_HOME"); config != nullptr && *config != 0) {
        return std::filesystem::path(config) / "projectpixel" / "platform";
    }
    if (const char* home = std::getenv("HOME")) return std::filesystem::path(home) / ".config" / "projectpixel" / "platform";
#endif
    return std::filesystem::temp_directory_path() / "projectpixel-platform";
}

std::optional<SavedLogin> loadSavedLogin(const std::filesystem::path& dir) {
    std::ifstream in(dir / "login.json");
    if (!in) return std::nullopt;
    try {
        json j;
        in >> j;
        SavedLogin login;
        login.platformUrl = j.at("platform").get<std::string>();
        login.username = j.at("username").get<std::string>();
        login.token = j.at("token").get<std::string>();
        return login;
    } catch (const std::exception&) {
        return std::nullopt;
    }
}

Status saveLogin(const std::filesystem::path& dir, const SavedLogin& login) {
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    const auto file = dir / "login.json";
    {
        std::ofstream out(file, std::ios::trunc);
        if (!out) return makeError(ErrorCode::IoError, "Cannot write {}", file.string());
    }
    // Owner-only before the token is written.
    std::filesystem::permissions(file, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
                                 std::filesystem::perm_options::replace, ec);
    std::ofstream out(file, std::ios::trunc);
    out << json{{"platform", login.platformUrl}, {"username", login.username}, {"token", login.token}}.dump(2) << "\n";
    if (!out) return makeError(ErrorCode::IoError, "Cannot write {}", file.string());
    return {};
}

void forgetLogin(const std::filesystem::path& dir) {
    std::error_code ec;
    std::filesystem::remove(dir / "login.json", ec);
    std::filesystem::remove(dir / "avatar.txt", ec);
}

std::string loadSavedAvatar(const std::filesystem::path& dir) {
    std::ifstream in(dir / "avatar.txt");
    std::string look;
    if (!in || !std::getline(in, look)) return {};
    while (!look.empty() && (look.back() == '\r' || look.back() == ' ')) look.pop_back();
    return look.size() <= 400 ? look : std::string();
}

void saveAvatar(const std::filesystem::path& dir, std::string_view look) {
    std::error_code ec;
    std::filesystem::create_directories(dir, ec);
    std::ofstream out(dir / "avatar.txt", std::ios::trunc);
    out << look << "\n";
}

} // namespace px::online
