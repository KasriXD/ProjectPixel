// Finding games (docs/website.md#home-and-charts): the Continue row (what
// someone played lately), recommendations and the charts.
//
// Recommendations are worked out on each request from what is in the
// database: no model, no tracking beyond the games people played and liked
// here. A game scores for each person who liked one of the same games (or,
// less, played one of the same games), for each friend who likes it, for
// being of the kinds the person plays, and a little for being popular.
#include "Discover.hpp"

#include "ServiceContext.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <set>

namespace px::platform {

namespace {

constexpr int kMaxRow = 50;            // games in one row or chart
constexpr std::int64_t kTrendingDays = 7;
constexpr int kCandidates = 500;       // most played games considered for recommendations

// Public games anyone may see, as SQL on games g joined with users u.
constexpr const char* kListed =
    "g.visibility = 'public' AND g.hidden = 0 AND u.banned = 0 AND g.latest_version > 0";

int intParam(const httplib::Request& req, const char* name, int fallback, int lo, int hi) {
    if (!req.has_param(name)) return fallback;
    try {
        return std::clamp(std::stoi(req.get_param_value(name)), lo, hi);
    } catch (const std::exception&) {
        fail(400, "bad_request", std::format("{} must be a number", name));
    }
}

std::string typeName(const std::string& type) {
    if (type == "platformer") return "platformers";
    if (type == "topdown") return "top-down games";
    return "games like these";
}

struct Discover {
    PlatformService::Context& c;

    explicit Discover(PlatformService::Context& context) : c(context) {}

    // The games a statement returns (kGameColumns first), with `extra` reading what follows.
    template <typename Extra>
    std::vector<std::pair<GameRow, std::int64_t>> rows(Statement& st, Extra extra) {
        std::vector<std::pair<GameRow, std::int64_t>> out;
        while (st.step()) out.emplace_back(readGame(st), extra(st));
        return out;
    }

    json gamesJson(const std::vector<std::pair<GameRow, std::int64_t>>& rows, const std::optional<User>& viewer,
                   const char* valueName) {
        std::vector<GameRow> plain;
        for (const auto& r : rows) plain.push_back(r.first);
        const std::set<std::int64_t> liked = c.likedGames(viewer, plain);
        const std::set<std::int64_t> owned = c.ownedGames(viewer, plain);
        json out = json::array();
        for (const auto& [row, value] : rows) {
            json g = c.gameJson(row, viewer, liked.contains(row.info.id), owned.contains(row.info.id));
            if (valueName != nullptr) g[valueName] = value;
            out.push_back(std::move(g));
        }
        return out;
    }

    // --- the charts ----------------------------------------------------------------------------
    // One chart: its games in order, each with its rank and the number it is ranked by.
    json chart(const std::string& id, const std::string& type, int limit, const std::optional<User>& viewer) {
        const std::int64_t since = now() / 86400 - (kTrendingDays - 1);
        std::string value;
        std::string order;
        std::string title;
        std::string about;
        if (id == "trending") {
            value = std::format("COALESCE((SELECT SUM(d.plays) FROM game_days d WHERE d.game_id = g.id AND d.day >= {}), 0)",
                                since);
            order = "chart_value DESC, g.plays DESC";
            title = "Trending";
            about = "Played the most in the last 7 days";
        } else if (id == "played") {
            value = "g.plays";
            order = "g.plays DESC, g.likes DESC";
            title = "Most played";
            about = "Played the most of all time";
        } else if (id == "liked") {
            value = "g.likes";
            order = "g.likes DESC, g.plays DESC";
            title = "Most liked";
            about = "The most hearts";
        } else if (id == "new") {
            value = "g.created";
            order = "g.created DESC, g.id DESC";
            title = "New";
            about = "Published lately";
        } else if (id == "playing") {
            value = "0";
            order = "g.plays DESC";
            title = "Playing now";
            about = "The most people in them right now";
        } else {
            fail(404, "not_found", "There is no such chart");
        }
        const int fetch = id == "playing" ? kCandidates : limit;
        auto st = c.db().prepare(std::format(
            "SELECT {}, {} AS chart_value FROM games g JOIN users u ON u.id = g.owner_id WHERE {} AND "
            "(?1 = '' OR g.game_type = ?1) ORDER BY {} LIMIT ?2",
            kGameColumns, value, kListed, order));
        st.bind(1, type).bind(2, fetch);
        auto found = rows(st, [](const Statement& s) { return s.integer(kGameColumnCount); });
        if (id == "playing") {
            for (auto& [row, v] : found) v = c.fleet().playing(row.info.id);
            std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
        }
        // Trending, liked and playing now only rank games that have some.
        if (id == "trending" || id == "liked" || id == "playing") {
            std::erase_if(found, [](const auto& r) { return r.second <= 0; });
        }
        if (static_cast<int>(found.size()) > limit) found.resize(static_cast<std::size_t>(limit));
        json games = gamesJson(found, viewer, "value");
        for (std::size_t i = 0; i < games.size(); ++i) games[i]["rank"] = i + 1;
        return {{"id", id}, {"title", title}, {"about", about}, {"games", games}};
    }

    void charts(const httplib::Request& req, httplib::Response& res) {
        const auto viewer = c.currentUser(req);
        const std::string type = req.get_param_value("type").substr(0, 40);
        const int limit = intParam(req, "limit", 10, 1, kMaxRow);
        const std::string only = req.get_param_value("chart");
        json out = json::array();
        std::lock_guard lock(c.dbMutex());
        if (!only.empty()) {
            out.push_back(chart(only, type, limit, viewer));
        } else {
            for (const char* id : {"trending", "playing", "played", "liked", "new"}) out.push_back(chart(id, type, limit, viewer));
        }
        sendJson(res, 200, {{"charts", out}});
    }

    void recent(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        const int limit = intParam(req, "limit", 12, 1, kMaxRow);
        std::lock_guard lock(c.dbMutex());
        sendJson(res, 200, {{"games", recentGames(c, me, limit)}});
    }

    void recommended(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        const int limit = intParam(req, "limit", 12, 1, kMaxRow);
        std::lock_guard lock(c.dbMutex());
        sendJson(res, 200, {{"games", recommendedGames(c, me, limit)}});
    }
};

std::set<std::int64_t> ids(Database& db, const char* sql, std::int64_t id) {
    auto st = db.prepare(sql);
    st.bind(1, id);
    std::set<std::int64_t> out;
    while (st.step()) out.insert(st.integer(0));
    return out;
}

std::map<std::int64_t, std::int64_t> counts(Database& db, const char* sql, std::int64_t id) {
    auto st = db.prepare(sql);
    st.bind(1, id);
    std::map<std::int64_t, std::int64_t> out;
    while (st.step()) out[st.integer(0)] = st.integer(1);
    return out;
}

} // namespace

json recentGames(PlatformService::Context& c, const User& me, int limit) {
    auto st = c.db().prepare(std::format(
        "SELECT {}, h.last_played FROM play_history h JOIN games g ON g.id = h.game_id JOIN users u ON u.id = g.owner_id "
        "WHERE h.user_id = ?1 AND g.latest_version > 0 ORDER BY h.last_played DESC LIMIT ?2",
        kGameColumns));
    st.bind(1, me.id).bind(2, limit);
    std::vector<std::pair<GameRow, std::int64_t>> found;
    while (st.step()) {
        GameRow row = readGame(st);
        if (PlatformService::Context::mayView(me, row)) found.emplace_back(std::move(row), st.integer(kGameColumnCount));
    }
    Discover d{c};
    return d.gamesJson(found, me, "lastPlayed");
}

json recommendedGames(PlatformService::Context& c, const User& me, int limit) {
    Database& db = c.db();
    const std::set<std::int64_t> liked = ids(db, "SELECT game_id FROM game_likes WHERE user_id = ?1", me.id);
    const std::set<std::int64_t> played = ids(db, "SELECT game_id FROM play_history WHERE user_id = ?1", me.id);
    // People who liked (played) what I liked (played): what else they liked (played).
    const auto coLikes = counts(db,
                                "SELECT b.game_id, COUNT(DISTINCT b.user_id) FROM game_likes a JOIN game_likes b ON "
                                "b.user_id = a.user_id AND b.game_id <> a.game_id WHERE a.user_id <> ?1 AND a.game_id IN "
                                "(SELECT game_id FROM game_likes WHERE user_id = ?1) GROUP BY b.game_id",
                                me.id);
    const auto coPlays = counts(db,
                                "SELECT b.game_id, COUNT(DISTINCT b.user_id) FROM play_history a JOIN play_history b ON "
                                "b.user_id = a.user_id AND b.game_id <> a.game_id WHERE a.user_id <> ?1 AND a.game_id IN "
                                "(SELECT game_id FROM play_history WHERE user_id = ?1) GROUP BY b.game_id",
                                me.id);
    const auto friendLikes = counts(db,
                                    "SELECT game_id, COUNT(*) FROM game_likes WHERE user_id IN (SELECT friend_id FROM "
                                    "friends WHERE user_id = ?1) GROUP BY game_id",
                                    me.id);
    // The kinds of games I like and play.
    std::map<std::string, double> kinds;
    double kindTotal = 0;
    {
        auto st = db.prepare(
            "SELECT game_type FROM games WHERE id IN (SELECT game_id FROM game_likes WHERE user_id = ?1) OR id IN "
            "(SELECT game_id FROM play_history WHERE user_id = ?1)");
        st.bind(1, me.id);
        while (st.step()) {
            kinds[st.text(0)] += 1;
            kindTotal += 1;
        }
    }
    struct Candidate {
        GameRow row;
        double score = 0;
        std::string reason;
    };
    std::vector<Candidate> candidates;
    auto st = db.prepare(std::format("SELECT {} FROM games g JOIN users u ON u.id = g.owner_id WHERE {} AND g.owner_id <> ?1 "
                                     "ORDER BY g.plays DESC LIMIT ?2",
                                     kGameColumns, kListed));
    st.bind(1, me.id).bind(2, kCandidates);
    while (st.step()) {
        GameRow row = readGame(st);
        const std::int64_t id = row.info.id;
        if (liked.contains(id) || played.contains(id)) continue;
        const auto get = [id](const std::map<std::int64_t, std::int64_t>& m) {
            const auto it = m.find(id);
            return it == m.end() ? 0.0 : static_cast<double>(it->second);
        };
        const double co = get(coLikes);
        const double coPlay = get(coPlays);
        const double friends = get(friendLikes);
        const double kind = kindTotal > 0 && kinds.contains(row.info.gameType) ? kinds[row.info.gameType] / kindTotal : 0.0;
        Candidate cand;
        cand.score = 3.0 * co + 1.0 * coPlay + 2.0 * friends + 1.5 * kind +
                     0.3 * std::log1p(static_cast<double>(row.info.plays)) + 0.2 * std::log1p(static_cast<double>(row.info.likes));
        cand.reason = friends > 0  ? (friends == 1 ? "A friend of yours likes it" : "Friends of yours like it")
                      : co > 0     ? "Liked by people who like what you like"
                      : coPlay > 0 ? "Played by people who play what you play"
                      : kind > 0   ? "More " + typeName(row.info.gameType)
                                   : "Popular here";
        cand.row = std::move(row);
        candidates.push_back(std::move(cand));
    }
    std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) { return a.score > b.score; });
    if (static_cast<int>(candidates.size()) > limit) candidates.resize(static_cast<std::size_t>(limit));
    json out = json::array();
    for (auto& cand : candidates) {
        json g = c.gameJson(cand.row, me, false, c.mayPlay(me, cand.row));
        g["reason"] = cand.reason;
        out.push_back(std::move(g));
    }
    return out;
}

void registerDiscoverRoutes(httplib::Server& http, PlatformService::Context& context) {
    auto discover = std::make_shared<Discover>(context);
    const auto bind = [&context, discover](void (Discover::*fn)(const httplib::Request&, httplib::Response&)) {
        return context.wrap([discover, fn](const httplib::Request& req, httplib::Response& res) { ((*discover).*fn)(req, res); });
    };
    http.Get("/api/v1/charts", bind(&Discover::charts));
    http.Get("/api/v1/me/recent", bind(&Discover::recent));
    http.Get("/api/v1/me/recommended", bind(&Discover::recommended));
}

} // namespace px::platform
