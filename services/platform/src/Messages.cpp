// Messages between people (docs/website.md#messages).
//
// A message goes from one account to another, only between friends (and
// only if the receiver lets friends message them), never between people who
// blocked each other either way. Text goes through the word list; the
// receiver can report a message to the website's administrators, who see a
// copy and can remove it or ban its author, as with posts (Communities.cpp).
#include "Messages.hpp"

#include "Economy.hpp"
#include "ServiceContext.hpp"

#include <algorithm>
#include <memory>

namespace px::platform {

namespace {

constexpr std::size_t kMaxLength = 1000; // characters
constexpr std::size_t kMaxLines = 20;
constexpr int kMaxPage = 50;
constexpr int kMaxConversations = 100;

std::size_t characters(std::string_view text) {
    return static_cast<std::size_t>(
        std::count_if(text.begin(), text.end(), [](char ch) { return (static_cast<unsigned char>(ch) & 0xC0) != 0x80; }));
}

bool exists(Database& db, const char* sql, std::int64_t a, std::int64_t b) {
    auto st = db.prepare(sql);
    st.bind(1, a).bind(2, b);
    return st.step();
}

struct Messages {
    PlatformService::Context& c;

    explicit Messages(PlatformService::Context& context) : c(context) {}

    // Someone other people may see, by name (with the database locked).
    User person(std::string_view name) {
        auto user = c.userByName(name);
        if (!user || user->banned) fail(404, "not_found", std::format("There is no account named '{}'", name));
        return *user;
    }

    json personJson(const User& u) {
        auto st = c.db().prepare("SELECT avatar FROM users WHERE id = ?1");
        st.bind(1, u.id);
        const std::int64_t portrait = st.step() ? st.integer(0) : 0;
        return {{"username", u.username}, {"avatar", portrait}, {"look", accountLook(c, u.id)}, {"plus", plusTierOf(c, u.id)}};
    }

    // GET /messages: conversations, newest first, with the last message and how many are unread.
    void conversations(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        std::lock_guard lock(c.dbMutex());
        auto st = c.db().prepare(
            "SELECT other, MAX(id), SUM(unread) FROM (SELECT CASE WHEN from_id = ?1 THEN to_id ELSE from_id END AS other, id, "
            "CASE WHEN to_id = ?1 AND read_at = 0 THEN 1 ELSE 0 END AS unread FROM messages WHERE from_id = ?1 OR to_id = ?1) "
            "GROUP BY other ORDER BY MAX(id) DESC LIMIT ?2");
        st.bind(1, me.id).bind(2, kMaxConversations);
        std::vector<std::tuple<std::int64_t, std::int64_t, std::int64_t>> rows;
        while (st.step()) rows.emplace_back(st.integer(0), st.integer(1), st.integer(2));
        json out = json::array();
        std::int64_t unread = 0;
        for (const auto& [other, last, count] : rows) {
            auto them = c.userById(other);
            if (!them || them->banned || blockedEitherWay(me.id, other)) continue;
            auto msg = c.db().prepare("SELECT from_id, body, created FROM messages WHERE id = ?1");
            msg.bind(1, last);
            if (!msg.step()) continue;
            json j = personJson(*them);
            j["last"] = {{"body", msg.text(1).substr(0, 200)}, {"created", msg.integer(2)}, {"mine", msg.integer(0) == me.id}};
            j["unread"] = count;
            unread += count;
            out.push_back(std::move(j));
        }
        sendJson(res, 200, {{"conversations", out}, {"unread", unread}});
    }

    bool blockedEitherWay(std::int64_t a, std::int64_t b) {
        return exists(c.db(), "SELECT 1 FROM blocks WHERE (user_id = ?1 AND blocked_id = ?2) OR (user_id = ?2 AND blocked_id = ?1)", a, b);
    }

    // GET /messages/{name}?before=ID: a conversation, newest first; what they sent is read now.
    void thread(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        std::int64_t before = 0;
        int limit = 30;
        try {
            if (req.has_param("before")) before = std::stoll(req.get_param_value("before"));
            if (req.has_param("limit")) limit = std::clamp(std::stoi(req.get_param_value("limit")), 1, kMaxPage);
        } catch (const std::exception&) {
            fail(400, "bad_request", "before and limit must be numbers");
        }
        std::lock_guard lock(c.dbMutex());
        const User them = person(req.matches[1].str());
        if (them.id == me.id) fail(400, "bad_request", "That is you");
        if (blockedEitherWay(me.id, them.id)) fail(404, "not_found", std::format("There is no account named '{}'", them.username));
        auto st = c.db().prepare(
            "SELECT id, from_id, body, created FROM messages WHERE ((from_id = ?1 AND to_id = ?2) OR (from_id = ?2 AND to_id = ?1)) "
            "AND (?3 = 0 OR id < ?3) ORDER BY id DESC LIMIT ?4");
        st.bind(1, me.id).bind(2, them.id).bind(3, before).bind(4, limit + 1);
        json out = json::array();
        bool more = false;
        while (st.step()) {
            if (static_cast<int>(out.size()) == limit) {
                more = true;
                break;
            }
            out.push_back({{"id", st.integer(0)}, {"mine", st.integer(1) == me.id}, {"body", st.text(2)}, {"created", st.integer(3)}});
        }
        auto read = c.db().prepare("UPDATE messages SET read_at = ?1 WHERE to_id = ?2 AND from_id = ?3 AND read_at = 0");
        read.bind(1, now()).bind(2, me.id).bind(3, them.id);
        read.run();
        std::string why;
        json with = personJson(them);
        with["canMessage"] = mayMessage(c, me.id, them.id, &why);
        if (!why.empty()) with["why"] = why;
        sendJson(res, 200, {{"with", with}, {"messages", out}, {"more", more}});
    }

    // POST /messages/{name} {body}
    void send(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        c.limit("message:" + std::to_string(me.id), 60, 600);
        const json body = parseBody(req);
        std::string text = cleanText(stringField(body, "body", kMaxLength * 4, true, "The message"), "The message");
        const auto first = text.find_first_not_of(" \n");
        text = first == std::string::npos ? std::string() : text.substr(first, text.find_last_not_of(" \n") - first + 1);
        if (text.empty()) fail(400, "bad_request", "Write something first");
        if (characters(text) > kMaxLength) fail(400, "bad_request", std::format("Messages are at most {} characters", kMaxLength));
        if (static_cast<std::size_t>(std::count(text.begin(), text.end(), '\n')) >= kMaxLines) {
            fail(400, "bad_request", std::format("Messages have at most {} lines", kMaxLines));
        }
        c.checkWords(text, "The message");
        std::lock_guard lock(c.dbMutex());
        const User them = person(req.matches[1].str());
        std::string why;
        if (!mayMessage(c, me.id, them.id, &why)) fail(403, "cannot_message", why);
        auto st = c.db().prepare("INSERT INTO messages (from_id, to_id, body, created) VALUES (?1, ?2, ?3, ?4)");
        st.bind(1, me.id).bind(2, them.id).bind(3, text).bind(4, now());
        st.run();
        const std::int64_t id = c.db().lastInsertId();
        sendJson(res, 201, {{"message", {{"id", id}, {"mine", true}, {"body", text}, {"created", now()}}}});
    }

    // POST /messages/{id}/reports {reason}: the receiver reports a message.
    void report(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        c.limit("report:" + std::to_string(me.id), 10, 3600);
        const json body = parseBody(req);
        const std::string reason =
            cleanText(stringField(body, "reason", online::kMaxReportLength, true, "The reason"), "The reason");
        if (reason.empty()) fail(400, "bad_request", "Say what is wrong");
        std::lock_guard lock(c.dbMutex());
        auto st = c.db().prepare("SELECT from_id, body FROM messages WHERE id = ?1 AND to_id = ?2");
        st.bind(1, pathId(req)).bind(2, me.id);
        if (!st.step()) fail(404, "not_found", "There is no such message");
        auto add = c.db().prepare(
            "INSERT INTO content_reports (kind, target_id, community_id, author_id, excerpt, reporter_id, reason, created) "
            "VALUES ('message', ?1, 0, ?2, ?3, ?4, ?5, ?6)");
        add.bind(1, pathId(req)).bind(2, st.integer(0)).bind(3, st.text(1)).bind(4, me.id).bind(5, reason).bind(6, now());
        add.run();
        sendJson(res, 201, json::object());
    }
};

} // namespace

std::int64_t unreadMessages(PlatformService::Context& context, std::int64_t userId) {
    auto st = context.db().prepare(
        "SELECT COUNT(*) FROM messages m JOIN users u ON u.id = m.from_id WHERE m.to_id = ?1 AND m.read_at = 0 AND u.banned = 0 "
        "AND NOT EXISTS (SELECT 1 FROM blocks b WHERE (b.user_id = ?1 AND b.blocked_id = m.from_id) OR (b.user_id = m.from_id "
        "AND b.blocked_id = ?1))");
    st.bind(1, userId);
    return st.step() ? st.integer(0) : 0;
}

bool mayMessage(PlatformService::Context& context, std::int64_t from, std::int64_t to, std::string* why) {
    const auto no = [&](const char* text) {
        if (why != nullptr) *why = text;
        return false;
    };
    if (from == to) return no("You cannot message yourself");
    Database& db = context.db();
    if (exists(db, "SELECT 1 FROM blocks WHERE (user_id = ?1 AND blocked_id = ?2) OR (user_id = ?2 AND blocked_id = ?1)", from, to)) {
        return no("You cannot message each other");
    }
    if (!exists(db, "SELECT 1 FROM friends WHERE user_id = ?1 AND friend_id = ?2", from, to)) {
        return no("You can message friends only");
    }
    auto st = db.prepare("SELECT message_policy, banned FROM users WHERE id = ?1");
    st.bind(1, to);
    if (!st.step() || st.integer(1) != 0) return no("There is no such account");
    if (st.text(0) == "nobody") return no("They do not take messages");
    return true;
}

void forgetMessages(PlatformService::Context& context, std::int64_t userId) {
    auto st = context.db().prepare("DELETE FROM messages WHERE from_id = ?1 OR to_id = ?1");
    st.bind(1, userId);
    st.run();
}

void registerMessageRoutes(httplib::Server& http, PlatformService::Context& context) {
    auto messages = std::make_shared<Messages>(context);
    const auto bind = [&context, messages](void (Messages::*fn)(const httplib::Request&, httplib::Response&)) {
        return context.wrap([messages, fn](const httplib::Request& req, httplib::Response& res) { ((*messages).*fn)(req, res); });
    };
    http.Get("/api/v1/messages", bind(&Messages::conversations));
    http.Get("/api/v1/messages/([A-Za-z0-9_]{1,32})", bind(&Messages::thread));
    http.Post("/api/v1/messages/([A-Za-z0-9_]{1,32})", bind(&Messages::send));
    http.Post(R"(/api/v1/messages/(\d{1,18})/reports)", bind(&Messages::report));
}

} // namespace px::platform
