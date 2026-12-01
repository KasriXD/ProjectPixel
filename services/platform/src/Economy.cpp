// Pixels, the catalog and avatars (docs/avatars.md, docs/website.md#pixels).
//
// Every change to a balance is one row in pixel_transactions with the
// balance after it, written in the same database transaction as the change
// (the database is used by one writer at a time), so balances cannot go
// below zero, a purchase cannot happen twice, and the history always adds
// up to the balance.
#include "Economy.hpp"

#include "ServiceContext.hpp"
#include "px/avatar/Avatar.hpp"
#include "px/core/Version.hpp"

#include <memory>

namespace px::platform {

namespace {

constexpr std::int64_t kMaxGrant = 1'000'000;
constexpr int kHistoryRows = 50;

std::int64_t today() { return now() / 86400; }

json itemJson(const avatar::Item& item, bool owned) {
    json j = {{"id", item.id},       {"name", item.name},   {"slot", item.slot},
              {"price", item.price}, {"description", item.description}, {"owned", owned}};
    if (item.starter) j["starter"] = true;
    return j;
}

struct Economy {
    PlatformService::Context& c;

    explicit Economy(PlatformService::Context& context) : c(context) {}

    // --- the ledger (with the database locked, inside a transaction) -------------------------
    std::int64_t balance(std::int64_t userId) {
        auto st = c.db().prepare("SELECT pixels FROM users WHERE id = ?1");
        st.bind(1, userId);
        return st.step() ? st.integer(0) : 0;
    }

    std::int64_t change(std::int64_t userId, std::int64_t amount, std::string_view kind, std::string_view detail,
                        std::string_view item = {}, std::int64_t by = 0) {
        const std::int64_t after = balance(userId) + amount;
        if (after < 0) fail(402, "not_enough_pixels", "You do not have enough Pixels");
        auto up = c.db().prepare("UPDATE users SET pixels = ?1 WHERE id = ?2");
        up.bind(1, after).bind(2, userId);
        up.run();
        auto st = c.db().prepare(
            "INSERT INTO pixel_transactions (user_id, amount, balance, kind, detail, item, by_id, created) VALUES "
            "(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8)");
        // (std::string: an empty string_view may have no data, which SQLite takes as NULL.)
        st.bind(1, userId).bind(2, amount).bind(3, after).bind(4, std::string(kind)).bind(5, std::string(detail))
            .bind(6, std::string(item));
        if (by != 0) st.bind(7, by);
        else st.bindNull(7);
        st.bind(8, now());
        st.run();
        return after;
    }

    bool owns(std::int64_t userId, const avatar::Item& item) {
        if (item.starter) return true;
        auto st = c.db().prepare("SELECT 1 FROM owned_items WHERE user_id = ?1 AND item = ?2");
        st.bind(1, userId).bind(2, item.id);
        return st.step();
    }

    std::set<std::string> owned(std::int64_t userId) {
        std::set<std::string> out;
        auto st = c.db().prepare("SELECT item FROM owned_items WHERE user_id = ?1");
        st.bind(1, userId);
        while (st.step()) out.insert(st.text(0));
        for (const auto& item : avatar::Catalog::builtIn().items()) {
            if (item.starter) out.insert(item.id);
        }
        return out;
    }

    // --- Pixels ------------------------------------------------------------------------------
    json wallet(const User& me) {
        std::int64_t claimed = 0;
        {
            auto st = c.db().prepare("SELECT daily_claimed FROM users WHERE id = ?1");
            st.bind(1, me.id);
            if (st.step()) claimed = st.integer(0);
        }
        json history = json::array();
        auto st = c.db().prepare(
            "SELECT t.id, t.amount, t.balance, t.kind, t.detail, t.item, t.created, COALESCE(u.username, '') FROM "
            "pixel_transactions t LEFT JOIN users u ON u.id = t.by_id WHERE t.user_id = ?1 ORDER BY t.id DESC LIMIT ?2");
        st.bind(1, me.id).bind(2, kHistoryRows);
        while (st.step()) {
            json row = {{"id", st.integer(0)},     {"amount", st.integer(1)}, {"balance", st.integer(2)},
                        {"kind", st.text(3)},      {"detail", st.text(4)},    {"created", st.integer(6)}};
            if (!st.text(5).empty()) row["item"] = st.text(5);
            if (!st.text(7).empty()) row["by"] = st.text(7);
            history.push_back(std::move(row));
        }
        const std::int64_t daily = c.config().dailyPixels;
        return {{"balance", balance(me.id)},
                {"daily", daily},
                {"canClaimDaily", daily > 0 && claimed < today()},
                {"nextDaily", (today() + 1) * 86400},
                {"transactions", history}};
    }

    void getWallet(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        std::lock_guard lock(c.dbMutex());
        sendJson(res, 200, wallet(me));
    }

    void claimDaily(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        const std::int64_t daily = c.config().dailyPixels;
        if (daily <= 0) fail(404, "no_daily", "This website has no daily reward");
        std::lock_guard lock(c.dbMutex());
        Database::Transaction tx(c.db());
        auto st = c.db().prepare("SELECT daily_claimed FROM users WHERE id = ?1");
        st.bind(1, me.id);
        if (st.step() && st.integer(0) >= today()) fail(409, "claimed", "You have had today's reward; come back tomorrow");
        auto mark = c.db().prepare("UPDATE users SET daily_claimed = ?1 WHERE id = ?2");
        mark.bind(1, today()).bind(2, me.id);
        mark.run();
        change(me.id, daily, "daily", "Daily reward");
        tx.commit();
        sendJson(res, 200, wallet(me));
    }

    // Administrators give (or, negative, take) Pixels.
    void grant(const httplib::Request& req, httplib::Response& res) {
        const User admin = c.requireAdmin(req);
        const json body = parseBody(req);
        if (!body.contains("amount") || !body["amount"].is_number_integer()) {
            fail(400, "bad_request", "amount must be a whole number");
        }
        const std::int64_t amount = body["amount"].get<std::int64_t>();
        if (amount == 0 || amount > kMaxGrant || amount < -kMaxGrant) {
            fail(400, "bad_request", std::format("amount must be -{0} to {0}, not 0", kMaxGrant));
        }
        const std::string note = cleanLine(stringField(body, "note", 200, false, "The note"), "The note");
        std::lock_guard lock(c.dbMutex());
        auto target = c.userByName(req.matches[1].str());
        if (!target) fail(404, "not_found", "There is no such account");
        Database::Transaction tx(c.db());
        const std::int64_t after = change(target->id, amount, amount > 0 ? "gift" : "taken",
                                          note.empty() ? (amount > 0 ? "From the administrators" : "Taken by the administrators")
                                                       : note,
                                          {}, admin.id);
        c.audit(admin, amount > 0 ? "give_pixels" : "take_pixels", "user " + target->username,
                std::format("{} ({})", amount, note));
        tx.commit();
        sendJson(res, 200, {{"username", target->username}, {"balance", after}});
    }

    // --- the catalog ---------------------------------------------------------------------------
    void catalog(const httplib::Request& req, httplib::Response& res) {
        const auto viewer = c.currentUser(req);
        const auto& cat = avatar::Catalog::builtIn();
        std::set<std::string> mine;
        std::optional<std::int64_t> money;
        if (viewer) {
            std::lock_guard lock(c.dbMutex());
            mine = owned(viewer->id);
            money = balance(viewer->id);
        }
        json items = json::array();
        for (const auto& item : cat.items()) items.push_back(itemJson(item, mine.contains(item.id)));
        json skins = json::array();
        for (const auto& s : cat.skins()) skins.push_back({{"id", s.id}, {"name", s.name}, {"color", s.color.toHex()}});
        json out = {{"items", items}, {"skins", skins}, {"slots", cat.slots()}, {"default", cat.defaultLook()},
                    {"currency", "Pixels"}};
        if (money) out["balance"] = *money;
        sendJson(res, 200, out);
    }

    void buy(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        c.limit("buy:" + std::to_string(me.id), 120, 3600);
        const avatar::Item* item = avatar::Catalog::builtIn().find(req.matches[1].str());
        if (item == nullptr) fail(404, "not_found", "There is no such item");
        std::lock_guard lock(c.dbMutex());
        if (owns(me.id, *item)) fail(409, "owned", std::format("You already have {}", item->name));
        Database::Transaction tx(c.db());
        std::int64_t after = balance(me.id);
        if (item->price > 0) after = change(me.id, -item->price, "purchase", "Bought " + item->name, item->id);
        auto st = c.db().prepare("INSERT INTO owned_items (user_id, item, price, acquired) VALUES (?1, ?2, ?3, ?4)");
        st.bind(1, me.id).bind(2, item->id).bind(3, item->price).bind(4, now());
        st.run();
        tx.commit();
        log::info("'{}' got {} for {} Pixels", me.username, item->id, item->price);
        sendJson(res, 200, {{"item", itemJson(*item, true)}, {"balance", after}});
    }

    // --- avatars -------------------------------------------------------------------------------
    void getAvatar(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        std::lock_guard lock(c.dbMutex());
        json owned_ = json::array();
        for (const auto& id : owned(me.id)) owned_.push_back(id);
        sendJson(res, 200, {{"look", accountLook(c, me.id)}, {"owned", owned_}});
    }

    void setAvatar(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        c.limit("avatar:" + std::to_string(me.id), 120, 3600);
        const json body = parseBody(req);
        const std::string text = stringField(body, "look", avatar::kMaxLookLength, true, "The look");
        const auto& cat = avatar::Catalog::builtIn();
        // Every item must be known and yours.
        const avatar::Look look = avatar::parseLook(text, cat);
        std::size_t asked = 0;
        for (std::size_t start = 0; start <= text.size();) {
            auto end = text.find(';', start);
            if (end == std::string::npos) end = text.size();
            const std::string token = text.substr(start, end - start);
            if (!token.empty() && !(asked == 0 && token[0] == 's' && token.size() <= 3)) {
                const avatar::Item* item = cat.find(token);
                if (item == nullptr) fail(400, "bad_look", std::format("There is no item '{}'", token));
            }
            ++asked;
            start = end + 1;
        }
        std::lock_guard lock(c.dbMutex());
        for (const auto& [slot, id] : look.items) {
            const avatar::Item* item = cat.find(id);
            if (item != nullptr && !owns(me.id, *item)) {
                fail(403, "not_owned", std::format("You do not have {} yet", item->name));
            }
        }
        const std::string normalized = look.toString(cat);
        auto st = c.db().prepare("UPDATE users SET avatar_look = ?1 WHERE id = ?2");
        st.bind(1, normalized).bind(2, me.id);
        st.run();
        sendJson(res, 200, {{"look", normalized}});
    }

    void personAvatar(const httplib::Request& req, httplib::Response& res) {
        const auto viewer = c.currentUser(req);
        std::lock_guard lock(c.dbMutex());
        auto user = c.userByName(req.matches[1].str());
        if (!user || (user->banned && !(viewer && viewer->admin()))) fail(404, "not_found", "There is no such account");
        sendJson(res, 200, {{"username", user->username}, {"look", accountLook(c, user->id)}});
    }
};

} // namespace

std::string accountLook(PlatformService::Context& context, std::int64_t userId) {
    auto st = context.db().prepare("SELECT avatar_look FROM users WHERE id = ?1");
    st.bind(1, userId);
    std::string look = st.step() ? st.text(0) : std::string();
    return avatar::normalizeLook(look); // empty: the default look
}

void giveWelcomePixels(PlatformService::Context& context, std::int64_t userId) {
    const std::int64_t gift = context.config().welcomePixels;
    if (gift <= 0) return;
    Economy economy(context);
    economy.change(userId, gift, "welcome", "Welcome to Pixels");
}

void registerEconomyRoutes(httplib::Server& http, PlatformService::Context& context) {
    auto economy = std::make_shared<Economy>(context);
    const auto bind = [&context, economy](void (Economy::*fn)(const httplib::Request&, httplib::Response&)) {
        return context.wrap([economy, fn](const httplib::Request& req, httplib::Response& res) { ((*economy).*fn)(req, res); });
    };
    constexpr const char* kName = "([A-Za-z0-9_]{1,32})";
    http.Get("/api/v1/me/pixels", bind(&Economy::getWallet));
    http.Post("/api/v1/me/pixels/daily", bind(&Economy::claimDaily));
    http.Post(std::format("/api/v1/admin/users/{}/pixels", kName), bind(&Economy::grant));
    http.Get("/api/v1/catalog", bind(&Economy::catalog));
    http.Post(R"(/api/v1/catalog/([a-z0-9_]{1,64})/buy)", bind(&Economy::buy));
    http.Get("/api/v1/me/avatar", bind(&Economy::getAvatar));
    http.Put("/api/v1/me/avatar", bind(&Economy::setAvatar));
    http.Get(std::format("/api/v1/users/{}/avatar", kName), bind(&Economy::personAvatar));
    // The art and catalog for the website's avatar pages (the same as the engine's).
    const auto file = [&context](std::string_view content, const char* type) {
        return context.wrap([content, type](const httplib::Request& req, httplib::Response& res) {
            const std::string etag = std::format("\"{}-{}\"", version::string, content.size());
            res.set_header("ETag", etag);
            res.set_header("Cache-Control", "no-cache");
            if (req.get_header_value("If-None-Match") == etag) {
                res.status = 304;
                return;
            }
            res.set_content(std::string(content), type);
        });
    };
    http.Get("/play/avatar/atlas.png", file(avatar::atlasPng(), "image/png"));
    http.Get("/play/avatar/catalog.json", file(avatar::catalogJson(), "application/json"));
}

} // namespace px::platform
