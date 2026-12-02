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
#include "px/online/PackageCheck.hpp"

#include <memory>

namespace px::platform {

namespace {

constexpr std::int64_t kMaxGrant = 1'000'000;
constexpr int kHistoryRows = 50;
constexpr std::int64_t kPlusPeriod = 30 * 86400; // Pixels+ gives its Pixels every 30 days

// Pixels+ (docs/avatars.md#pixels): three tiers, each a monthly gift and a bigger daily reward.
struct PlusTier {
    int id;
    const char* name;
    std::int64_t monthly;
    std::int64_t dailyBonus;
};
constexpr PlusTier kPlusTiers[] = {
    {1, "Pixels+ Basic", 450, 10},
    {2, "Pixels+", 1000, 25},
    {3, "Pixels+ Premium", 2200, 50},
};
const PlusTier* plusTier(std::int64_t id) {
    for (const auto& t : kPlusTiers) {
        if (t.id == id) return &t;
    }
    return nullptr;
}

// Pixel packs (bought with money at the launch; free in the test store).
struct Pack {
    const char* id;
    std::int64_t pixels;
    const char* name;
};
constexpr Pack kPacks[] = {
    {"p400", 400, "A handful"},     {"p800", 800, "A pocketful"},   {"p1700", 1700, "A bagful"},
    {"p4500", 4500, "A chestful"},  {"p10000", 10000, "A vault"},
};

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
                        std::string_view item = {}, std::int64_t by = 0, std::int64_t gameId = 0) {
        const std::int64_t after = balance(userId) + amount;
        if (after < 0) {
            fail(402, "not_enough_pixels", std::format("You need {} more Pixels", -after));
        }
        auto up = c.db().prepare("UPDATE users SET pixels = ?1 WHERE id = ?2");
        up.bind(1, after).bind(2, userId);
        up.run();
        auto st = c.db().prepare(
            "INSERT INTO pixel_transactions (user_id, amount, balance, kind, detail, item, by_id, created, game_id) VALUES "
            "(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9)");
        // (std::string: an empty string_view may have no data, which SQLite takes as NULL.)
        st.bind(1, userId).bind(2, amount).bind(3, after).bind(4, std::string(kind)).bind(5, std::string(detail))
            .bind(6, std::string(item));
        if (by != 0) st.bind(7, by);
        else st.bindNull(7);
        st.bind(8, now()).bind(9, gameId);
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
        json out = summary(me.id);
        out["nextDaily"] = (today() + 1) * 86400;
        out["transactions"] = history;
        return out;
    }

    // --- Pixels+ -----------------------------------------------------------------------------
    struct Membership {
        int tier = 0;    // what they have now (0: none)
        int paid = 0;    // the tier whose Pixels this period has had
        std::int64_t until = 0; // the end of the period (the next monthly gift)
        std::int64_t since = 0;
    };

    Membership membership(std::int64_t userId) {
        auto st = c.db().prepare("SELECT plus_tier, plus_paid, plus_until, plus_since FROM users WHERE id = ?1");
        st.bind(1, userId);
        Membership m;
        if (st.step()) {
            m.tier = static_cast<int>(st.integer(0));
            m.paid = static_cast<int>(st.integer(1));
            m.until = st.integer(2);
            m.since = st.integer(3);
        }
        return m;
    }

    void saveMembership(std::int64_t userId, const Membership& m) {
        auto st = c.db().prepare("UPDATE users SET plus_tier = ?1, plus_paid = ?2, plus_until = ?3, plus_since = ?4 WHERE id = ?5");
        st.bind(1, m.tier).bind(2, m.paid).bind(3, m.until).bind(4, m.since).bind(5, userId);
        st.run();
    }

    // A member whose period is over gets the next month's Pixels (once, however long ago it
    // ended). With the database locked.
    Membership renew(std::int64_t userId) {
        Membership m = membership(userId);
        const PlusTier* tier = plusTier(m.tier);
        if (tier == nullptr || now() < m.until) return m;
        Database::Transaction tx(c.db());
        change(userId, tier->monthly, "plus", std::format("{}: this month's Pixels", tier->name));
        m.paid = m.tier;
        m.until = now() + kPlusPeriod;
        saveMembership(userId, m);
        tx.commit();
        return m;
    }

    std::int64_t dailyFor(const Membership& m) {
        const std::int64_t base = c.config().dailyPixels;
        if (base <= 0) return 0;
        const PlusTier* tier = plusTier(m.tier);
        return base + (tier != nullptr ? tier->dailyBonus : 0);
    }

    json membershipJson(const Membership& m) {
        json j = {{"tier", m.tier}};
        if (const PlusTier* tier = plusTier(m.tier)) {
            j["name"] = tier->name;
            j["until"] = m.until;
            j["since"] = m.since;
        }
        return j;
    }

    // Balance, the daily reward and Pixels+ (renewing it if due). With the database locked.
    json summary(std::int64_t userId) {
        const Membership m = renew(userId);
        std::int64_t claimed = 0;
        {
            auto st = c.db().prepare("SELECT daily_claimed FROM users WHERE id = ?1");
            st.bind(1, userId);
            if (st.step()) claimed = st.integer(0);
        }
        const std::int64_t daily = dailyFor(m);
        return {{"balance", balance(userId)},
                {"daily", daily},
                {"canClaimDaily", daily > 0 && claimed < today()},
                {"plus", membershipJson(m)},
                {"store", c.config().testStore ? "test" : "closed"}};
    }

    void requireStore() {
        if (!c.config().testStore) {
            fail(403, "store_closed", "Buying Pixels and Pixels+ come when Project Pixel launches");
        }
    }

    // GET /me/plus: the tiers and yours.
    void getPlus(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        std::lock_guard lock(c.dbMutex());
        const Membership m = renew(me.id);
        json tiers = json::array();
        for (const auto& t : kPlusTiers) {
            tiers.push_back({{"id", t.id}, {"name", t.name}, {"monthly", t.monthly}, {"dailyBonus", t.dailyBonus},
                             {"daily", c.config().dailyPixels > 0 ? c.config().dailyPixels + t.dailyBonus : 0}});
        }
        sendJson(res, 200, {{"plus", membershipJson(m)}, {"tiers", tiers}, {"store", c.config().testStore ? "test" : "closed"},
                            {"balance", balance(me.id)}});
    }

    // POST /me/plus {tier}: join or change tier. A period's Pixels come once: joining
    // again, or switching back and forth, gives nothing more until the period ends;
    // moving up gives the difference.
    void setPlus(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        requireStore();
        c.limit("plus:" + std::to_string(me.id), 20, 3600);
        const json body = parseBody(req);
        if (!body.contains("tier") || !body["tier"].is_number_integer() || plusTier(body["tier"].get<int>()) == nullptr) {
            fail(400, "bad_request", "tier is 1, 2 or 3");
        }
        const PlusTier& tier = *plusTier(body["tier"].get<int>());
        std::lock_guard lock(c.dbMutex());
        Membership m = renew(me.id);
        Database::Transaction tx(c.db());
        if (now() >= m.until) {
            change(me.id, tier.monthly, "plus", std::format("{}: this month's Pixels", tier.name));
            m.paid = tier.id;
            m.until = now() + kPlusPeriod;
        } else {
            const PlusTier* paid = plusTier(m.paid);
            const std::int64_t had = paid != nullptr ? paid->monthly : 0;
            if (tier.monthly > had) {
                change(me.id, tier.monthly - had, "plus", std::format("{}: the rest of this month's Pixels", tier.name));
                m.paid = tier.id;
            }
        }
        if (m.tier == 0) m.since = now();
        m.tier = tier.id;
        saveMembership(me.id, m);
        tx.commit();
        log::info("'{}' has {} now", me.username, tier.name);
        sendJson(res, 200, summary(me.id));
    }

    void cancelPlus(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        std::lock_guard lock(c.dbMutex());
        Membership m = membership(me.id);
        m.tier = 0; // this period's Pixels stay theirs; nothing more comes
        m.since = 0;
        saveMembership(me.id, m);
        sendJson(res, 200, summary(me.id));
    }

    // --- Pixel packs ---------------------------------------------------------------------------
    void packs(const httplib::Request& req, httplib::Response& res) {
        (void)req;
        json out = json::array();
        for (const auto& p : kPacks) out.push_back({{"id", p.id}, {"pixels", p.pixels}, {"name", p.name}});
        sendJson(res, 200, {{"packs", out}, {"store", c.config().testStore ? "test" : "closed"}});
    }

    void buyPack(const httplib::Request& req, httplib::Response& res) {
        const User me = c.requireUser(req);
        requireStore();
        c.limit("pack:" + std::to_string(me.id), 20, 3600);
        const std::string id = req.matches[1].str();
        const Pack* pack = nullptr;
        for (const auto& p : kPacks) {
            if (id == p.id) pack = &p;
        }
        if (pack == nullptr) fail(404, "not_found", "There is no such pack");
        std::lock_guard lock(c.dbMutex());
        Database::Transaction tx(c.db());
        change(me.id, pack->pixels, "pack", std::format("{} Pixels (test store, free)", pack->pixels));
        tx.commit();
        sendJson(res, 200, summary(me.id));
    }

    // GET /admin/users/{name}/pixels: someone's balance and history, for administrators.
    void adminWallet(const httplib::Request& req, httplib::Response& res) {
        (void)c.requireAdmin(req);
        std::lock_guard lock(c.dbMutex());
        auto target = c.userByName(req.matches[1].str());
        if (!target) fail(404, "not_found", "There is no such account");
        json out = wallet(*target);
        out["username"] = target->username;
        sendJson(res, 200, out);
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
        const Membership m = membership(me.id);
        const PlusTier* tier = plusTier(m.tier);
        change(me.id, dailyFor(m), "daily", tier != nullptr ? std::format("Daily reward ({})", tier->name) : "Daily reward");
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

std::vector<project::ProductDef> productsOf(PlatformService::Context& c, std::int64_t gameId, int version) {
    auto st = c.db().prepare(version > 0 ? "SELECT products FROM versions WHERE game_id = ?1 AND number = ?2"
                                         : "SELECT v.products FROM versions v JOIN games g ON g.id = v.game_id AND "
                                           "v.number = g.latest_version WHERE v.game_id = ?1");
    st.bind(1, gameId);
    if (version > 0) st.bind(2, version);
    if (!st.step()) return {};
    auto products = online::productsFromJson(st.text(0));
    return products ? std::move(products.value()) : std::vector<project::ProductDef>{};
}

std::set<std::string> passesOf(PlatformService::Context& c, std::int64_t userId, std::int64_t gameId) {
    auto st = c.db().prepare("SELECT product FROM game_passes WHERE user_id = ?1 AND game_id = ?2");
    st.bind(1, userId).bind(2, gameId);
    std::set<std::string> out;
    while (st.step()) out.insert(st.text(0));
    return out;
}

json sell(PlatformService::Context& c, std::int64_t buyerId, const Sale& sale) {
    Economy economy(c);
    Database::Transaction tx(c.db());
    const bool own = buyerId == sale.ownerId; // creators get their own things for free
    if (sale.kind == "game") {
        auto have = c.db().prepare("SELECT 1 FROM game_access WHERE user_id = ?1 AND game_id = ?2");
        have.bind(1, buyerId).bind(2, sale.gameId);
        if (have.step() || own) fail(409, "owned", "You can play this game already");
    } else if (sale.kind == "pass") {
        if (passesOf(c, buyerId, sale.gameId).contains(sale.product)) fail(409, "owned", "You have this pass already");
    }
    std::int64_t paid = own ? 0 : sale.price;
    std::int64_t earned = 0;
    const std::string what = sale.kind == "game" ? sale.game : std::format("{} in {}", sale.name, sale.game);
    if (paid > 0) {
        economy.change(buyerId, -paid, sale.kind == "game" ? "game" : sale.kind == "pass" ? "pass" : "product",
                       "Bought " + what, sale.product, 0, sale.gameId);
        earned = paid * std::clamp(c.config().creatorShare, 0, 100) / 100;
        if (earned > 0) {
            economy.change(sale.ownerId, earned, "sale", std::format("Sold {}", what), sale.product, 0, sale.gameId);
        }
        auto st = c.db().prepare("INSERT INTO sales (game_id, buyer_id, kind, product, name, price, earned, created) "
                                 "VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8)");
        st.bind(1, sale.gameId).bind(2, buyerId).bind(3, sale.kind).bind(4, sale.product)
            .bind(5, sale.kind == "game" ? sale.game : sale.name).bind(6, paid).bind(7, earned).bind(8, now());
        st.run();
    }
    if (sale.kind == "game") {
        auto st = c.db().prepare("INSERT OR IGNORE INTO game_access (user_id, game_id, price, created) VALUES (?1, ?2, ?3, ?4)");
        st.bind(1, buyerId).bind(2, sale.gameId).bind(3, paid).bind(4, now());
        st.run();
    } else if (sale.kind == "pass") {
        auto st = c.db().prepare(
            "INSERT OR IGNORE INTO game_passes (user_id, game_id, product, price, created) VALUES (?1, ?2, ?3, ?4, ?5)");
        st.bind(1, buyerId).bind(2, sale.gameId).bind(3, sale.product).bind(4, paid).bind(5, now());
        st.run();
    }
    tx.commit();
    log::info("Sold {} ({}) to user {} for {} Pixels; {} to its creator", what, sale.kind, buyerId, paid, earned);
    return {{"paid", paid}, {"balance", economy.balance(buyerId)}, {"free", own}};
}

json pixelsSummary(PlatformService::Context& context, std::int64_t userId) {
    Economy economy(context);
    return economy.summary(userId);
}

int plusTierOf(PlatformService::Context& context, std::int64_t userId) {
    auto st = context.db().prepare("SELECT plus_tier FROM users WHERE id = ?1");
    st.bind(1, userId);
    return st.step() ? static_cast<int>(st.integer(0)) : 0;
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
    http.Get(std::format("/api/v1/admin/users/{}/pixels", kName), bind(&Economy::adminWallet));
    http.Get("/api/v1/me/plus", bind(&Economy::getPlus));
    http.Post("/api/v1/me/plus", bind(&Economy::setPlus));
    http.Delete("/api/v1/me/plus", bind(&Economy::cancelPlus));
    http.Get("/api/v1/pixel-packs", bind(&Economy::packs));
    http.Post(R"(/api/v1/pixel-packs/([a-z0-9]{1,16})/buy)", bind(&Economy::buyPack));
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
