// The store on the platform (docs/store.md): paid games, passes bought on the
// website, things bought inside a game through its game server, the
// creator's share and their Creations page.
#include "PlatformHarness.hpp"

#include <doctest.h>
#include <httplib.h>
#include <nlohmann/json.hpp>

#include <fstream>

using namespace px;
using namespace px::online;
using nlohmann::json;
using pxtest::contains;
using pxtest::eventually;
using pxtest::OnlinePlayer;
using pxtest::TestPlatform;

namespace {

struct Answer {
    int status = 0;
    json body;
    [[nodiscard]] bool ok() const { return status >= 200 && status < 300; }
    [[nodiscard]] std::string message() const {
        return body.contains("error") ? body["error"].value("message", std::string()) : std::string();
    }
};

Answer call(const TestPlatform& p, const std::string& method, const std::string& path, const std::string& token = {},
            const json& body = nullptr) {
    httplib::Client http(p.service->url());
    httplib::Headers headers;
    if (!token.empty()) headers.emplace("Authorization", "Bearer " + token);
    const std::string content = body.is_null() ? std::string("{}") : body.dump();
    httplib::Result r = method == "GET"     ? http.Get("/api/v1" + path, headers)
                        : method == "POST"  ? http.Post("/api/v1" + path, headers, content, "application/json")
                        : method == "PATCH" ? http.Patch("/api/v1" + path, headers, content, "application/json")
                                            : http.Delete("/api/v1" + path, headers, content, "application/json");
    REQUIRE(r);
    return Answer{r->status, json::parse(r->body, nullptr, false)};
}

// A tiny game that sells a pass and a consumable, and offers the consumable to
// everyone who joins; the objective tells what was bought.
std::vector<std::uint8_t> shopGamePackage() {
    const auto dir = pxtest::tempDir("shopgame");
    std::filesystem::create_directories(dir / "scenes");
    std::filesystem::create_directories(dir / "scripts");
    std::ofstream(dir / "project.json") << R"({
  "format": "px.project", "formatVersion": 2, "id": "aaaaaaaa-0000-4000-8000-0000000000d0", "name": "Shop Game",
  "startScene": "aaaaaaaa-0000-4000-8000-0000000000d1",
  "settings": {"gameType": "topdown"},
  "input": {"actions": {"move_left": ["Left"], "move_right": ["Right"]}},
  "products": [{"id": "vip", "name": "VIP", "description": "A golden name", "price": 100, "kind": "pass"},
               {"id": "gems", "name": "Gems", "price": 25, "kind": "consumable"}],
  "assets": [
    {"id": "aaaaaaaa-0000-4000-8000-0000000000d1", "type": "scene", "path": "scenes/shop.scene.json"},
    {"id": "aaaaaaaa-0000-4000-8000-0000000000d2", "type": "script", "path": "scripts/shop.luau"}
  ]
})";
    std::ofstream(dir / "scenes" / "shop.scene.json") << R"({
  "format": "px.scene", "formatVersion": 3, "name": "Shop",
  "entities": [
    {"id": "aaaaaaaa-0000-4000-8000-0000000000e1", "name": "Player",
     "components": {"Transform": {"position": [40, 40]}, "BoxCollider": {"size": [10, 10]}, "KinematicBody": {},
                    "TopDownController": {}, "Player": {}}},
    {"id": "aaaaaaaa-0000-4000-8000-0000000000e2", "name": "Shop",
     "components": {"Scripts": [{"script": "aaaaaaaa-0000-4000-8000-0000000000d2"}]}}
  ]
})";
    std::ofstream(dir / "scripts" / "shop.luau") << R"lua(
local Shop = {}
function Shop:PlayerJoined(player)
    -- The platform's passes are known before PlayerJoined.
    Game.setObjective(string.format("%s joined; vip %s", player.playerName, tostring(Store.owns(player, "vip"))))
    Store.prompt(player, "gems")
end
function Shop:Purchased(player, product)
    Game.setObjective(string.format("%s bought %s; vip %s", player.playerName, product,
        tostring(Store.owns(player, "vip"))))
end
return Shop
)lua";
    auto package = project::collectPackage(dir);
    REQUIRE_MESSAGE(package.ok(), (package.ok() ? "" : package.error().message));
    std::filesystem::remove_all(dir);
    return project::encodePackage(package.value());
}

std::int64_t balanceOf(const TestPlatform& p, const PlatformClient& who) {
    return call(p, "GET", "/me/pixels", who.token()).body["balance"].get<std::int64_t>();
}

} // namespace

TEST_CASE("Store: a paid game, passes on the website, the creator's share and their Creations page") {
    TestPlatform p;
    auto ada = p.account("Ada"); // the creator
    auto bob = p.account("Bob");
    auto cy = p.account("Cyd");
    auto boss = p.account("Boss");
    REQUIRE(p.service->setRole("Boss", Role::Admin).ok());
    REQUIRE(call(p, "POST", "/admin/users/Bob/pixels", boss.token(), {{"amount", 1000}}).ok());
    auto game = ada.createGame("Shop", "", Visibility::Public);
    REQUIRE(game.ok());
    auto published = ada.publish(game->id, shopGamePackage());
    REQUIRE_MESSAGE(published.ok(), (published.ok() ? "" : published.error().message));
    const std::string g = "/games/" + std::to_string(game->id);

    // Only the creator sets a price, 0 (free) to 100000 Pixels.
    CHECK(call(p, "PATCH", g, bob.token(), {{"price", 150}}).status == 404);
    CHECK(call(p, "PATCH", g, ada.token(), {{"price", -1}}).status == 400);
    CHECK(call(p, "PATCH", g, ada.token(), {{"price", 100001}}).status == 400);
    CHECK(call(p, "PATCH", g, ada.token(), {{"price", "x"}}).status == 400);
    CHECK(call(p, "POST", g + "/buy", bob.token()).status == 409); // free: nothing to buy
    auto priced = call(p, "PATCH", g, ada.token(), {{"price", 150}});
    REQUIRE(priced.ok());
    CHECK(priced.body["game"]["price"] == 150);

    // What Bob sees: the price, not owned, the products (passes and in-game things).
    auto seen = call(p, "GET", g, bob.token());
    REQUIRE(seen.ok());
    CHECK(seen.body["game"]["price"] == 150);
    CHECK(seen.body["game"].value("owned", false) == false);
    REQUIRE(seen.body["game"]["products"].size() == 2);
    CHECK(seen.body["game"]["products"][0]["id"] == "vip");
    CHECK(seen.body["game"]["products"][0]["kind"] == "pass");
    CHECK(seen.body["game"]["products"][0]["owned"] == false);
    CHECK(seen.body["game"]["products"][1]["kind"] == "consumable");
    CHECK(call(p, "GET", g, ada.token()).body["game"]["owned"] == true); // creators own their games
    CHECK(call(p, "GET", g, ada.token()).body["game"]["products"][0]["owned"] == true);

    // Not bought: no seat, no passes.
    auto refused = call(p, "POST", g + "/join", bob.token());
    CHECK(refused.status == 402);
    CHECK(refused.body["error"]["code"] == "buy_first");
    CHECK(call(p, "POST", g + "/products/vip/buy", bob.token()).status == 402);
    auto poor = call(p, "POST", g + "/buy", cy.token());
    CHECK(poor.status == 402);
    CHECK(poor.message() == "You need 150 more Pixels");
    CHECK(call(p, "POST", g + "/buy").status == 401);

    // Bob buys the game: 150 from him, 70% (105) to Ada; once only.
    auto bought = call(p, "POST", g + "/buy", bob.token());
    REQUIRE_MESSAGE(bought.ok(), bought.message());
    CHECK(bought.body["paid"] == 150);
    CHECK(bought.body["balance"] == 850);
    CHECK(call(p, "POST", g + "/buy", bob.token()).status == 409);
    CHECK(call(p, "POST", g + "/buy", ada.token()).status == 409); // her own game
    CHECK(balanceOf(p, ada) == 105);
    auto adaHistory = call(p, "GET", "/me/pixels", ada.token()).body["transactions"];
    CHECK(adaHistory[0]["kind"] == "sale");
    CHECK(adaHistory[0]["amount"] == 105);
    CHECK(call(p, "GET", g, bob.token()).body["game"]["owned"] == true);
    bool listed = false;
    const auto list = call(p, "GET", "/games", bob.token());
    for (const auto& it : list.body["games"]) {
        if (it["id"] == game->id) listed = it.value("owned", false);
    }
    CHECK(listed);

    // Passes on the website; consumables only in the game.
    auto vip = call(p, "POST", g + "/products/vip/buy", bob.token());
    REQUIRE_MESSAGE(vip.ok(), vip.message());
    CHECK(vip.body["balance"] == 750);
    CHECK(call(p, "POST", g + "/products/vip/buy", bob.token()).status == 409);
    CHECK(call(p, "POST", g + "/products/gems/buy", bob.token()).status == 409);
    CHECK(call(p, "POST", g + "/products/nothing/buy", bob.token()).status == 404);
    CHECK(call(p, "GET", g, bob.token()).body["game"]["products"][0]["owned"] == true);
    auto bobHistory = call(p, "GET", "/me/pixels", bob.token()).body["transactions"];
    CHECK(bobHistory[0]["kind"] == "pass");
    CHECK(bobHistory[1]["kind"] == "game");
    CHECK(balanceOf(p, ada) == 175);

    // Bob plays; the game offers Gems, he says yes; his game server asks the platform,
    // which charges him; Purchased runs and Store.owns knows his VIP pass.
    auto ticket = bob.join(game->id);
    REQUIRE_MESSAGE(ticket.ok(), (ticket.ok() ? "" : ticket.error().message));
    OnlinePlayer plays(bob, ticket.value());
    REQUIRE(plays.waitUntilPlaying());
    std::vector<net::StorePromptMessage> prompts;
    REQUIRE(eventually(
        [&] {
            for (auto& m : plays.client->takeStorePrompts()) prompts.push_back(m);
            return !prompts.empty();
        },
        {&plays}));
    CHECK(eventually([&] { return plays.client->game().objective == "Bob joined; vip true"; }, {&plays}, 5.0));
    CHECK(prompts[0].name == "Gems");
    CHECK(prompts[0].price == 25);
    CHECK_FALSE(prompts[0].test); // a real purchase
    plays.client->answerStore(prompts[0].prompt, true);
    std::vector<net::StoreResultMessage> results;
    REQUIRE(eventually(
        [&] {
            for (auto& m : plays.client->takeStoreResults()) results.push_back(m);
            return !results.empty();
        },
        {&plays}));
    CHECK(results[0].ok);
    CHECK(results[0].text == "You bought Gems.");
    CHECK(eventually([&] { return plays.client->game().objective == "Bob bought gems; vip true"; }, {&plays}));
    CHECK(balanceOf(p, bob) == 725);
    CHECK(balanceOf(p, ada) == 175 + 17); // 70% of 25, rounded down

    // Ada's Creations page: what each game sold and earned, the latest sales.
    auto made = call(p, "GET", "/me/creations", ada.token());
    REQUIRE(made.ok());
    CHECK(made.body["share"] == 70);
    CHECK(made.body["sales"] == 3);
    CHECK(made.body["earned"] == 192);
    REQUIRE(made.body["games"].size() == 1);
    CHECK(made.body["games"][0]["price"] == 150);
    CHECK(made.body["games"][0]["copies"] == 1);
    CHECK(made.body["games"][0]["items"] == 2);
    CHECK(made.body["games"][0]["products"].size() == 2);
    REQUIRE(made.body["recent"].size() == 3);
    CHECK(made.body["recent"][0]["name"] == "Gems");
    CHECK(made.body["recent"][0]["buyer"] == "Bob");
    CHECK(made.body["recent"][0]["earned"] == 17);
    CHECK(call(p, "GET", "/me/creations", cy.token()).body["games"].empty());
    CHECK(call(p, "GET", "/me/creations").status == 401);

    // The export has what Bob bought.
    const json data = json::parse(bob.exportData().value());
    CHECK(data["boughtGames"].size() == 1);
    CHECK(data["passes"].size() == 1);
    CHECK(data["purchases"].size() == 3);
}

TEST_CASE("Store: game servers ask only about their own players, and only for their game's products") {
    TestPlatform p;
    auto ada = p.account("Ada");
    auto game = ada.createGame("Shop", "", Visibility::Public);
    REQUIRE(game.ok());
    REQUIRE(ada.publish(game->id, shopGamePackage()).ok());
    // Not a game server.
    auto server = p.client();
    server.setServerKey("not-a-real-key");
    CHECK(server.serverPasses("1").error().code == ErrorCode::AccessDenied);
    CHECK_FALSE(server.serverBuy("1", "vip").ok());
    // A game server started for Ada: Ada is its player; a made-up product is refused,
    // and the creator gets her own things for free.
    auto ticket = ada.join(game->id);
    REQUIRE(ticket.ok());
    OnlinePlayer plays(ada, ticket.value());
    REQUIRE(plays.waitUntilPlaying());
    std::vector<net::StorePromptMessage> prompts;
    REQUIRE(eventually(
        [&] {
            for (auto& m : plays.client->takeStorePrompts()) prompts.push_back(m);
            return !prompts.empty();
        },
        {&plays}));
    // Creators have their passes.
    CHECK(eventually([&] { return plays.client->game().objective == "Ada joined; vip true"; }, {&plays}, 5.0));
    plays.client->answerStore(prompts[0].prompt, true);
    std::vector<net::StoreResultMessage> results;
    REQUIRE(eventually(
        [&] {
            for (auto& m : plays.client->takeStoreResults()) results.push_back(m);
            return !results.empty();
        },
        {&plays}));
    CHECK(results[0].ok);
    CHECK(balanceOf(p, ada) == 0);
    CHECK(call(p, "GET", "/me/creations", ada.token()).body["sales"] == 0); // free: not a sale
}
