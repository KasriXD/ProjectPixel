// Selling games and things in games for Pixels (docs/store.md): paid games,
// passes bought on the website or in a game, and consumables bought in a game
// (through its game server), and the creator's page of what they sold.
// Economy.cpp's sell() does the charging; this file has the endpoints.
#include "Sales.hpp"

#include "Economy.hpp"
#include "ServiceContext.hpp"

#include <memory>

namespace px::platform {

namespace {

constexpr int kRecentSales = 30;

json productJson(const project::ProductDef& p, bool owned) {
    return {{"id", p.id},       {"name", p.name}, {"description", p.description},
            {"price", p.price}, {"kind", project::productKindName(p.kind)}, {"owned", owned}};
}

struct Sales {
    PlatformService::Context& c;

    explicit Sales(PlatformService::Context& context) : c(context) {}

    // A game someone may see and buy from, with the database locked.
    GameRow buyableGame(std::int64_t id, const User& user) {
        auto row = c.gameById(id);
        if (!row || !PlatformService::Context::mayView(user, *row)) fail(404, "not_found", "There is no such game");
        if (row->info.hidden) fail(403, "hidden", "This game has been taken down by a moderator");
        if (row->info.latestVersion == 0) fail(409, "not_published", "This game has not been published yet");
        return *row;
    }

    // POST /games/{id}/buy: buy a paid game.
    void buyGame(const httplib::Request& req, httplib::Response& res) {
        const User user = c.requireUser(req);
        c.limit("buy:" + std::to_string(user.id), 60, 3600);
        std::lock_guard lock(c.dbMutex());
        const GameRow row = buyableGame(pathId(req), user);
        if (row.info.price <= 0) fail(409, "free", "This game is free");
        Sale sale{row.info.id, row.info.ownerId, row.info.title, "game", "", row.info.title, row.info.price};
        json out = sell(c, user.id, sale);
        sendJson(res, 200, out);
    }

    // POST /games/{id}/products/{product}/buy: buy a pass on the website (consumables
    // are bought in the game, where the game hands them out).
    void buyPass(const httplib::Request& req, httplib::Response& res) {
        const User user = c.requireUser(req);
        c.limit("buy:" + std::to_string(user.id), 60, 3600);
        std::lock_guard lock(c.dbMutex());
        const GameRow row = buyableGame(pathId(req), user);
        const std::string id = req.matches[2].str();
        for (const auto& p : productsOf(c, row.info.id)) {
            if (p.id != id) continue;
            if (p.kind != project::ProductKind::Pass) {
                fail(409, "in_game_only", std::format("{} can be bought only in the game", p.name));
            }
            if (!c.mayPlay(user, row)) fail(402, "buy_first", "Buy the game first");
            Sale sale{row.info.id, row.info.ownerId, row.info.title, "pass", p.id, p.name, p.price};
            sendJson(res, 200, sell(c, user.id, sale));
            return;
        }
        fail(404, "not_found", "This game does not sell that");
    }

    // --- game servers -------------------------------------------------------------------------
    // The player's account, checked to be in the asking server's game.
    std::int64_t serverPlayer(const httplib::Request& req, const std::string& session) {
        const std::string userId = req.matches[1].str();
        if (!c.fleet().holdsPlayer(session, userId)) fail(403, "not_here", "That player was not sent to this server");
        try {
            return std::stoll(userId);
        } catch (const std::exception&) {
            fail(404, "not_found", "No such player");
        }
    }

    // GET /server/store/{userId}: the passes the player has in this server's game.
    void serverPasses(const httplib::Request& req, httplib::Response& res) {
        const std::string session = c.requireServer(req);
        const std::int64_t user = serverPlayer(req, session);
        const auto game = c.fleet().gameOf(session);
        if (!game) fail(404, "not_found", "Unknown session");
        std::lock_guard lock(c.dbMutex());
        auto row = c.gameById(*game);
        if (!row) fail(404, "not_found", "Unknown game");
        json passes = json::array();
        if (row->info.ownerId == user) {
            // Creators have all their own passes.
            for (const auto& p : productsOf(c, *game, c.fleet().versionOf(session))) {
                if (p.kind == project::ProductKind::Pass) passes.push_back(p.id);
            }
        } else {
            for (const std::string& p : passesOf(c, user, *game)) passes.push_back(p);
        }
        sendJson(res, 200, {{"passes", passes}});
    }

    // POST /server/store/{userId} {product}: the player said yes in the game; charge them
    // the price of the version this server runs.
    void serverBuy(const httplib::Request& req, httplib::Response& res) {
        const std::string session = c.requireServer(req);
        const std::int64_t user = serverPlayer(req, session);
        const auto game = c.fleet().gameOf(session);
        if (!game) fail(404, "not_found", "Unknown session");
        const json body = parseBody(req);
        const std::string id = stringField(body, "product", 32, true, "product");
        c.limit("buy:" + std::to_string(user), 120, 3600);
        std::lock_guard lock(c.dbMutex());
        auto row = c.gameById(*game);
        if (!row) fail(404, "not_found", "Unknown game");
        for (const auto& p : productsOf(c, *game, c.fleet().versionOf(session))) {
            if (p.id != id) continue;
            Sale sale{row->info.id, row->info.ownerId, row->info.title,
                      p.kind == project::ProductKind::Pass ? "pass" : "consumable", p.id, p.name, p.price};
            sendJson(res, 200, sell(c, user, sale));
            return;
        }
        fail(404, "not_found", "This game does not sell that");
    }

    // --- creators -----------------------------------------------------------------------------
    // GET /me/creations: your games with their prices, what each sold and earned, and
    // the latest sales.
    void creations(const httplib::Request& req, httplib::Response& res) {
        const User user = c.requireUser(req);
        std::lock_guard lock(c.dbMutex());
        json games = json::array();
        std::int64_t totalEarned = 0;
        std::int64_t totalSales = 0;
        {
            auto st = c.db().prepare(
                "SELECT g.id, g.title, g.price, g.plays, g.latest_version, g.visibility, "
                "(SELECT COUNT(*) FROM sales s WHERE s.game_id = g.id), "
                "(SELECT COALESCE(SUM(s.earned), 0) FROM sales s WHERE s.game_id = g.id), "
                "(SELECT COUNT(*) FROM sales s WHERE s.game_id = g.id AND s.kind = 'game'), "
                "(SELECT COUNT(*) FROM sales s WHERE s.game_id = g.id AND s.kind <> 'game') "
                "FROM games g WHERE g.owner_id = ?1 ORDER BY g.updated DESC");
            st.bind(1, user.id);
            while (st.step()) {
                json g = {{"id", st.integer(0)},        {"title", st.text(1)},       {"price", st.integer(2)},
                          {"plays", st.integer(3)},     {"published", st.integer(4) > 0},
                          {"visibility", st.text(5)},   {"sales", st.integer(6)},    {"earned", st.integer(7)},
                          {"copies", st.integer(8)},    {"items", st.integer(9)}};
                totalSales += st.integer(6);
                totalEarned += st.integer(7);
                games.push_back(std::move(g));
            }
        }
        for (auto& g : games) {
            json products = json::array();
            for (const auto& p : productsOf(c, g["id"].get<std::int64_t>())) products.push_back(productJson(p, true));
            g["products"] = products;
        }
        json recent = json::array();
        {
            auto st = c.db().prepare(
                "SELECT s.created, s.kind, s.name, s.price, s.earned, g.id, g.title, COALESCE(u.username, '') FROM sales s "
                "JOIN games g ON g.id = s.game_id LEFT JOIN users u ON u.id = s.buyer_id WHERE g.owner_id = ?1 "
                "ORDER BY s.id DESC LIMIT ?2");
            st.bind(1, user.id).bind(2, kRecentSales);
            while (st.step()) {
                std::string buyer = st.text(7);
                if (buyer.starts_with("deleted-")) buyer.clear();
                recent.push_back({{"created", st.integer(0)}, {"kind", st.text(1)},    {"name", st.text(2)},
                                  {"price", st.integer(3)},   {"earned", st.integer(4)}, {"gameId", st.integer(5)},
                                  {"game", st.text(6)},       {"buyer", buyer}});
            }
        }
        sendJson(res, 200, {{"games", games},
                            {"recent", recent},
                            {"sales", totalSales},
                            {"earned", totalEarned},
                            {"share", std::clamp(c.config().creatorShare, 0, 100)}});
    }
};

} // namespace

json storeOfGame(PlatformService::Context& context, const GameRow& row, const std::optional<User>& viewer) {
    const auto products = productsOf(context, row.info.id);
    std::set<std::string> have;
    const bool owner = viewer && viewer->id == row.info.ownerId;
    if (viewer && !owner) have = passesOf(context, viewer->id, row.info.id);
    json out = json::array();
    for (const auto& p : products) {
        const bool owned = p.kind == project::ProductKind::Pass && (owner || have.contains(p.id));
        out.push_back(productJson(p, owned));
    }
    return out;
}

void registerSalesRoutes(httplib::Server& http, PlatformService::Context& context) {
    auto sales = std::make_shared<Sales>(context);
    const auto bind = [&context, sales](void (Sales::*fn)(const httplib::Request&, httplib::Response&)) {
        return context.wrap([sales, fn](const httplib::Request& req, httplib::Response& res) { ((*sales).*fn)(req, res); });
    };
    http.Post(R"(/api/v1/games/(\d{1,18})/buy)", bind(&Sales::buyGame));
    http.Post(R"(/api/v1/games/(\d{1,18})/products/([a-z0-9_]{1,32})/buy)", bind(&Sales::buyPass));
    http.Get(R"(/api/v1/server/store/(\d{1,19}))", bind(&Sales::serverPasses));
    http.Post(R"(/api/v1/server/store/(\d{1,19}))", bind(&Sales::serverBuy));
    http.Get("/api/v1/me/creations", bind(&Sales::creations));
}

} // namespace px::platform
