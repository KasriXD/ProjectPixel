// The website (docs/website.md): likes and categories, the word list,
// communities with posts and moderation, the first account as an
// administrator and the example games on a new website.
#include "PlatformHarness.hpp"
#include "TextFilter.hpp"
#include "px/avatar/Avatar.hpp"
#include "px/net/ConnectToken.hpp"

#include <doctest.h>
#include <httplib.h>
#include <nlohmann/json.hpp>

#include <atomic>
#include <fstream>
#include <thread>

using namespace px;
using namespace px::online;
using nlohmann::json;
using pxtest::contains;
using pxtest::TestPlatform;

namespace {

// The HTTP API as the website uses it.
struct Web {
    std::string url;

    struct Answer {
        int status = 0;
        json body;
        [[nodiscard]] bool ok() const { return status >= 200 && status < 300; }
        [[nodiscard]] std::string message() const {
            return body.contains("error") ? body["error"].value("message", std::string()) : std::string();
        }
    };

    Answer call(const std::string& method, const std::string& path, const std::string& token = {},
                const json& body = nullptr) const {
        httplib::Client http(url);
        httplib::Headers headers;
        if (!token.empty()) headers.emplace("Authorization", "Bearer " + token);
        const std::string content = body.is_null() ? std::string() : body.dump();
        httplib::Result r = method == "GET"      ? http.Get("/api/v1" + path, headers)
                            : method == "POST"   ? http.Post("/api/v1" + path, headers, content, "application/json")
                            : method == "PUT"    ? http.Put("/api/v1" + path, headers, content, "application/json")
                            : method == "PATCH"  ? http.Patch("/api/v1" + path, headers, content, "application/json")
                                                 : http.Delete("/api/v1" + path, headers, content, "application/json");
        REQUIRE(r);
        Answer a;
        a.status = r->status;
        a.body = json::parse(r->body, nullptr, false);
        return a;
    }
};

std::int64_t publishExample(PlatformClient& owner, const std::string& title, const char* example) {
    auto game = owner.createGame(title, "", Visibility::Public);
    REQUIRE_MESSAGE(game.ok(), (game.ok() ? "" : game.error().message));
    auto published = owner.publish(game->id, pxtest::examplePackage(example));
    REQUIRE_MESSAGE(published.ok(), (published.ok() ? "" : published.error().message));
    return game->id;
}

std::vector<std::string> names(const json& list, const char* key = "name") {
    std::vector<std::string> out;
    for (const auto& item : list) out.push_back(item.at(key).get<std::string>());
    return out;
}

} // namespace

TEST_CASE("Word list: whole words, word starts, phrases and look-alikes") {
    platform::TextFilter filter;
    filter.add("# a comment\nbad\nworse*\n  kill yourself  \n\n");
    CHECK(filter.size() == 3);
    CHECK(filter.find("this is BAD") == "bad");
    CHECK(filter.find("b4d words") == "bad");          // 4 looks like a
    CHECK(filter.find("b a d") == "bad");              // single letters run together
    CHECK(filter.find("b.a.d") == "bad");
    CHECK(filter.find("you are a b a d one") == "bad"); // spelled out after another single letter
    CHECK(filter.find("so_bad_name") == "bad");        // '_' separates words
    CHECK(filter.find("badminton is fun") == std::nullopt); // only whole words
    CHECK(filter.find("worsening") == "worse*");
    CHECK(filter.find("not worse") == "worse*");
    CHECK(filter.find("go kill yourself") == "kill yourself");
    CHECK(filter.find("kill the boss yourself") == std::nullopt);
    CHECK(filter.find("wow!") == std::nullopt);
    CHECK(filter.find("$tuff and @ll") == std::nullopt);
    CHECK(filter.find("") == std::nullopt);
    CHECK(filter.find("Grüße, bäd") == std::nullopt); // other letters stay what they are
    CHECK(platform::TextFilter::words("H3ll0, w0rld!") == std::vector<std::string>{"hello", "world"});
}

TEST_CASE("Website: likes, categories and the word list") {
    TestPlatform p;
    auto ada = p.account("Ada");
    auto bob = p.account("Bob");
    const Web web{p.service->url()};
    const std::int64_t jumper = publishExample(ada, "Jumper", "platformer");
    const std::int64_t garden = publishExample(ada, "Garden", "topdown");

    // Categories: the game type the package says.
    GameQuery platformers;
    platformers.type = "platformer";
    auto onlyJumper = p.client().games(platformers);
    REQUIRE(onlyJumper.ok());
    REQUIRE(onlyJumper->size() == 1);
    CHECK(onlyJumper->front().id == jumper);
    GameQuery topdown;
    topdown.type = "topdown";
    CHECK(p.client().games(topdown)->front().id == garden);

    // Likes: one per person, counted; the list sorts by them.
    CHECK(bob.setLiked(garden, true).value() == 1);
    CHECK(bob.setLiked(garden, true).value() == 1); // twice is once
    CHECK(ada.setLiked(garden, true).value() == 2);
    CHECK(ada.setLiked(jumper, true).value() == 1);
    CHECK(ada.setLiked(jumper, false).value() == 0);
    CHECK_FALSE(p.client().setLiked(garden, true).ok()); // log in first
    auto seen = bob.game(garden);
    REQUIRE(seen.ok());
    CHECK(seen->likes == 2);
    CHECK(seen->liked);
    CHECK_FALSE(bob.game(jumper)->liked);
    CHECK_FALSE(p.client().game(garden)->liked);
    GameQuery liked;
    liked.sort = "liked";
    auto byLikes = bob.games(liked);
    REQUIRE(byLikes.ok());
    REQUIRE(byLikes->size() == 2);
    CHECK(byLikes->front().id == garden);
    CHECK(byLikes->front().liked);
    CHECK(byLikes->back().likes == 0);

    // The word list: names, titles, descriptions and bios.
    CHECK(web.call("POST", "/accounts", {}, {{"username", "fuckface"}, {"password", "long-enough-1"}}).status == 400);
    CHECK(contains(web.call("POST", "/accounts", {}, {{"username", "Sh1t_happens"}, {"password", "long-enough-1"}}).message(),
                   "not allowed"));
    CHECK(web.call("POST", "/accounts", {}, {{"username", "Scunthorpe_fan"}, {"password", "long-enough-1"}}).ok());
    auto rude = ada.createGame("Bullshit Bingo", "", Visibility::Public);
    REQUIRE_FALSE(rude.ok());
    CHECK(contains(rude.error().message, "The title has a word that is not allowed here"));
    GameUpdate update;
    update.description = "A garden. Kill yourself trying!";
    CHECK_FALSE(ada.updateGame(garden, update).ok());
    update.description = "A calm garden with gems.";
    CHECK(ada.updateGame(garden, update).ok());
    ProfileUpdate bio;
    bio.bio = "I am a b i t c h";
    CHECK_FALSE(ada.updateProfile(bio).ok());

    // The data folder's own list adds words.
    {
        std::ofstream words(p.dir / "blocked-words.txt", std::ios::app);
        words << "\nbroccoli\n";
    }
    p.service->reloadWords(true);
    CHECK(contains(ada.createGame("Broccoli Run", "", Visibility::Public).error().message, "not allowed"));
    CHECK(ada.createGame("Carrot Run", "", Visibility::Public).ok());
}

TEST_CASE("Website: the first account is an administrator when asked") {
    {
        TestPlatform p(false, 0, [](platform::ServiceConfig& c) { c.firstAccountAdmin = true; });
        auto first = p.account("Owner");
        auto second = p.account("Guest");
        CHECK(first.me()->role == Role::Admin);
        CHECK(second.me()->role == Role::User);
    }
    TestPlatform p;
    CHECK(p.account("Owner").me()->role == Role::User);
}

TEST_CASE("Website: communities, posts, roles and moderators") {
    TestPlatform p;
    auto ada = p.account("Ada");
    auto bob = p.account("Bob");
    auto cyd = p.account("Cyd");
    auto dan = p.account("Dan");
    const Web web{p.service->url()};
    const auto A = ada.token();
    const auto B = bob.token();
    const auto C = cyd.token();
    const auto D = dan.token();

    // Starting one: the starter owns it.
    auto made = web.call("POST", "/communities", A, {{"name", "Speedrunners"}, {"description", "Fast  \nfaster\n"}, {"emblem", 3}});
    REQUIRE_MESSAGE(made.ok(), made.message());
    const std::int64_t id = made.body["community"]["id"].get<std::int64_t>();
    const std::string at = "/communities/" + std::to_string(id);
    CHECK(made.body["community"]["role"] == "owner");
    CHECK(made.body["community"]["members"] == 1);
    CHECK(made.body["community"]["description"] == "Fast  \nfaster");
    CHECK(made.body["community"]["owner"]["username"] == "Ada");
    CHECK(web.call("POST", "/communities", B, {{"name", "speedrunners"}}).status == 409); // names ignore case
    CHECK(web.call("POST", "/communities", B, {{"name", "ab"}}).status == 400);
    CHECK(web.call("POST", "/communities", B, {{"name", "Fuck Fans"}}).status == 400);
    CHECK(web.call("POST", "/communities", {}, {{"name", "Nobody"}}).status == 401);
    CHECK(web.call("POST", "/communities", B, {{"name", "Line\nbreak"}}).status == 400);

    // Anyone can look; members post.
    CHECK(web.call("GET", at).body["community"]["name"] == "Speedrunners");
    CHECK(web.call("GET", at).body["community"].value("role", std::string("none")) == "none");
    CHECK(web.call("POST", at + "/posts", B, {{"body", "Hi!"}}).status == 403); // join first
    REQUIRE(web.call("POST", at + "/members", B).ok());
    REQUIRE(web.call("POST", at + "/members", C).ok());
    REQUIRE(web.call("POST", at + "/members", C).ok()); // twice is once
    CHECK(web.call("GET", at, B).body["community"]["role"] == "member");
    CHECK(web.call("GET", at).body["community"]["members"] == 3);
    REQUIRE(web.call("POST", at + "/posts", A, {{"body", "Welcome, runners"}}).ok());
    auto bobsPost = web.call("POST", at + "/posts", B, {{"body", "My best time is 1:02"}});
    REQUIRE(bobsPost.ok());
    const std::int64_t bobsId = bobsPost.body["post"]["id"].get<std::int64_t>();
    REQUIRE(web.call("POST", at + "/posts", C, {{"body", "Hello from Cyd"}}).ok());
    CHECK(web.call("POST", at + "/posts", C, {{"body", "   \n "}}).status == 400);
    CHECK(web.call("POST", at + "/posts", C, {{"body", std::string(1001, 'x')}}).status == 400);
    CHECK(web.call("POST", at + "/posts", C, {{"body", "you are a b1tch"}}).status == 400);

    auto wall = web.call("GET", at + "/posts");
    REQUIRE(wall.ok());
    REQUIRE(wall.body["posts"].size() == 3);
    CHECK(wall.body["posts"][0]["body"] == "Hello from Cyd"); // newest first
    CHECK(wall.body["posts"][2]["author"]["role"] == "owner");
    CHECK(wall.body["posts"][0]["canDelete"] == false); // nobody logged in
    CHECK(wall.body["more"] == false);
    auto page = web.call("GET", at + "/posts?limit=2");
    CHECK(page.body["posts"].size() == 2);
    CHECK(page.body["more"] == true);
    auto rest = web.call("GET", at + "/posts?limit=2&before=" + std::to_string(page.body["posts"][1]["id"].get<std::int64_t>()));
    CHECK(rest.body["posts"].size() == 1);
    CHECK(rest.body["more"] == false);

    // Blocking hides posts both ways.
    REQUIRE(dan.block("Bob").ok());
    const auto forDan = web.call("GET", at + "/posts", D);
    REQUIRE_MESSAGE(forDan.ok(), forDan.message());
    std::vector<std::string> danSees;
    for (const auto& post : forDan.body["posts"]) danSees.push_back(post["author"]["username"]);
    CHECK(danSees == std::vector<std::string>{"Cyd", "Ada"});
    const auto forBob = web.call("GET", at + "/posts", B);
    std::vector<std::string> bobSees;
    for (const auto& post : forBob.body["posts"]) bobSees.push_back(post["author"]["username"]);
    CHECK(bobSees.size() == 3); // Dan wrote nothing

    // Removing posts: authors and moderators.
    CHECK(web.call("DELETE", at + "/posts/" + std::to_string(bobsId), C).status == 403);
    REQUIRE(web.call("PUT", at + "/members/Cyd/role", A, {{"role", "moderator"}}).ok());
    CHECK(web.call("PUT", at + "/members/Bob/role", C, {{"role", "moderator"}}).status == 403); // only the owner
    CHECK(web.call("GET", at + "/posts", C).body["posts"][1]["canDelete"] == true);
    REQUIRE(web.call("DELETE", at + "/posts/" + std::to_string(bobsId), C).ok());
    CHECK(web.call("GET", at + "/posts").body["posts"].size() == 2);

    // Members: owner, moderators, members; moderators see bans.
    auto list = web.call("GET", at + "/members", B);
    CHECK(names(list.body["members"], "username") == std::vector<std::string>{"Ada", "Cyd", "Bob"});
    CHECK_FALSE(list.body.contains("banned"));

    // Removing and banning: moderators remove members, not the owner or each other.
    CHECK(web.call("DELETE", at + "/members/Ada", C).status == 403);
    REQUIRE(web.call("DELETE", at + "/members/Bob?ban=1", C).ok());
    CHECK(web.call("GET", at, B).body["community"]["banned"] == true);
    CHECK(web.call("POST", at + "/members", B).status == 403);
    CHECK(names(web.call("GET", at + "/members", C).body["banned"], "username") == std::vector<std::string>{"Bob"});
    REQUIRE(web.call("DELETE", at + "/bans/Bob", C).ok());
    REQUIRE(web.call("POST", at + "/members", B).ok());

    // Leaving; owners hand over first.
    CHECK(web.call("DELETE", at + "/members/Ada", A).status == 409);
    REQUIRE(web.call("PUT", at + "/members/Cyd/role", A, {{"role", "owner"}}).ok());
    CHECK(web.call("GET", at, C).body["community"]["role"] == "owner");
    CHECK(web.call("GET", at, A).body["community"]["role"] == "moderator");
    REQUIRE(web.call("DELETE", at + "/members/Bob", B).ok());
    CHECK(web.call("GET", at).body["community"]["members"] == 2);

    // Listing, searching and the communities someone is in.
    REQUIRE(web.call("POST", "/communities", B, {{"name", "Pixel Artists"}, {"description", "Draw small"}}).ok());
    CHECK(names(web.call("GET", "/communities").body["communities"]) == std::vector<std::string>{"Speedrunners", "Pixel Artists"});
    CHECK(names(web.call("GET", "/communities?search=draw").body["communities"]) == std::vector<std::string>{"Pixel Artists"});
    CHECK(names(web.call("GET", "/communities?sort=new").body["communities"]).front() == "Pixel Artists");
    auto adas = web.call("GET", "/users/Ada/communities");
    REQUIRE(adas.body["communities"].size() == 1);
    CHECK(adas.body["communities"][0]["theirRole"] == "moderator");

    // The owner edits it; others cannot. Deleting removes everything.
    CHECK(web.call("PATCH", at, A, {{"description", "x"}}).status == 403);
    auto edited = web.call("PATCH", at, C, {{"name", "Speed Runners"}, {"description", "Go fast"}, {"emblem", 7}});
    REQUIRE(edited.ok());
    CHECK(edited.body["community"]["name"] == "Speed Runners");
    CHECK(edited.body["community"]["emblem"] == 7);
    CHECK(web.call("DELETE", at, A).status == 403);
    REQUIRE(web.call("DELETE", at, C).ok());
    CHECK(web.call("GET", at).status == 404);
    CHECK(web.call("GET", "/users/Ada/communities").body["communities"].empty());
}

TEST_CASE("Website: reports about posts and communities, and what administrators do") {
    TestPlatform p;
    auto owner = p.account("Owner");
    auto troll = p.account("Troll");
    auto kind = p.account("Kind");
    auto admin = p.account("Admin");
    REQUIRE(p.service->setRole("Admin", Role::Admin).ok());
    const Web web{p.service->url()};
    auto made = web.call("POST", "/communities", owner.token(), {{"name", "Cozy Corner"}});
    REQUIRE(made.ok());
    const std::string at = "/communities/" + std::to_string(made.body["community"]["id"].get<std::int64_t>());
    REQUIRE(web.call("POST", at + "/members", troll.token()).ok());
    auto post = web.call("POST", at + "/posts", troll.token(), {{"body", "Everyone here is dumb"}});
    REQUIRE(post.ok());
    const std::string postId = std::to_string(post.body["post"]["id"].get<std::int64_t>());

    // Reports go to administrators, with a copy of what was reported.
    CHECK(web.call("POST", at + "/posts/" + postId + "/reports", {}, {{"reason", "x"}}).status == 401);
    CHECK(web.call("POST", at + "/posts/" + postId + "/reports", kind.token(), {{"reason", ""}}).status == 400);
    REQUIRE(web.call("POST", at + "/posts/" + postId + "/reports", kind.token(), {{"reason", "Insults"}}).ok());
    REQUIRE(web.call("POST", at + "/posts/" + postId + "/reports", owner.token(), {{"reason", "Rude"}}).ok());
    CHECK(web.call("GET", "/admin/content-reports", kind.token()).status == 403);
    auto reports = web.call("GET", "/admin/content-reports", admin.token());
    REQUIRE(reports.body["reports"].size() == 2);
    const auto& r = reports.body["reports"][1];
    CHECK(r["kind"] == "post");
    CHECK(r["author"] == "Troll");
    CHECK(r["reporter"] == "Kind");
    CHECK(r["excerpt"] == "Everyone here is dumb");
    CHECK(r["community"] == "Cozy Corner");
    CHECK(r["present"] == true);

    // Removing it answers both reports; banning the author logs them out.
    const std::string reportId = std::to_string(r["id"].get<std::int64_t>());
    REQUIRE(web.call("POST", "/admin/content-reports/" + reportId + "/resolve", admin.token(),
                     {{"action", "ban_author"}, {"note", "insults"}})
                .ok());
    CHECK(web.call("GET", at + "/posts").body["posts"].empty());
    CHECK(web.call("GET", "/admin/content-reports", admin.token()).body["reports"].empty());
    auto all = web.call("GET", "/admin/content-reports?state=all", admin.token());
    REQUIRE(all.body["reports"].size() == 2);
    CHECK(all.body["reports"][0]["present"] == false);
    CHECK(contains(all.body["reports"][0]["resolution"].get<std::string>(), "ban_author: insults"));
    CHECK_FALSE(troll.me().ok());

    // A reported community: hidden from everyone but administrators.
    REQUIRE(web.call("POST", at + "/reports", kind.token(), {{"reason", "Spam"}}).ok());
    auto open = web.call("GET", "/admin/content-reports", admin.token());
    REQUIRE(open.body["reports"].size() == 1);
    CHECK(open.body["reports"][0]["kind"] == "community");
    REQUIRE(web.call("POST", "/admin/content-reports/" + std::to_string(open.body["reports"][0]["id"].get<std::int64_t>()) +
                         "/resolve",
                     admin.token(), {{"action", "remove"}, {"note", "spam"}})
                .ok());
    CHECK(web.call("GET", at, kind.token()).status == 404);
    CHECK(web.call("GET", "/communities").body["communities"].empty());
    auto seenByAdmin = web.call("GET", at, admin.token());
    REQUIRE(seenByAdmin.ok());
    CHECK(seenByAdmin.body["community"]["hidden"] == true);
    REQUIRE(web.call("POST", at.substr(0, 0) + "/admin" + at + "/hide", admin.token(), {{"hidden", false}}).ok());
    CHECK(web.call("GET", at, kind.token()).ok());

    bool sawRemove = false;
    const auto audit = admin.audit();
    REQUIRE(audit.ok());
    for (const auto& e : audit.value()) sawRemove = sawRemove || e.action == "remove_post";
    CHECK(sawRemove);
}

TEST_CASE("Website: deleting an account hands its communities over and forgets its likes") {
    TestPlatform p;
    auto ada = p.account("Ada");
    auto bob = p.account("Bob");
    auto cyd = p.account("Cyd");
    const Web web{p.service->url()};
    const std::int64_t game = publishExample(bob, "Jumper", "platformer");
    REQUIRE(ada.setLiked(game, true).ok());
    auto first = web.call("POST", "/communities", ada.token(), {{"name", "First"}});
    auto lonely = web.call("POST", "/communities", ada.token(), {{"name", "Lonely"}});
    REQUIRE(first.ok());
    REQUIRE(lonely.ok());
    const std::string at = "/communities/" + std::to_string(first.body["community"]["id"].get<std::int64_t>());
    REQUIRE(web.call("POST", at + "/members", bob.token()).ok());
    REQUIRE(web.call("POST", at + "/members", cyd.token()).ok());
    REQUIRE(web.call("PUT", at + "/members/Cyd/role", ada.token(), {{"role", "moderator"}}).ok());
    REQUIRE(web.call("POST", at + "/posts", ada.token(), {{"body", "Bye soon"}}).ok());
    REQUIRE(web.call("POST", at + "/posts", bob.token(), {{"body", "Stay!"}}).ok());

    auto exported = ada.exportData();
    REQUIRE(exported.ok());
    const json data = json::parse(exported.value());
    CHECK(data["likes"].size() == 1);
    CHECK(data["communities"].size() == 2);
    CHECK(data["posts"][0]["body"] == "Bye soon");

    REQUIRE(ada.deleteAccount("password-Ada").ok());
    CHECK(bob.game(game)->likes == 0);
    auto community = web.call("GET", at);
    REQUIRE(community.ok());
    CHECK(community.body["community"]["owner"]["username"] == "Cyd"); // the moderator, not the older member
    CHECK(community.body["community"]["members"] == 2);
    CHECK(names(web.call("GET", at + "/posts").body["posts"], "body") == std::vector<std::string>{"Stay!"});
    CHECK(names(web.call("GET", "/communities").body["communities"]) == std::vector<std::string>{"First"});
}

TEST_CASE("Website: a new website gets the example games") {
    TestPlatform p(false, 0, [](platform::ServiceConfig& c) {
        c.examplesDir = PX_EXAMPLES_DIR;
        c.firstAccountAdmin = true;
    });
    p.service->waitForExamples();
    GameQuery recent;
    recent.sort = "recent";
    auto games = p.client().games(recent);
    REQUIRE(games.ok());
    REQUIRE(games->size() == 2);
    std::vector<std::string> titles;
    for (const auto& g : games.value()) {
        titles.push_back(g.title);
        CHECK(g.ownerName == "Pixel_Examples");
        CHECK(g.latestVersion == 1);
        CHECK_FALSE(g.description.empty());
        CHECK_FALSE(g.thumbnail.empty());
    }
    std::sort(titles.begin(), titles.end());
    CHECK(titles == std::vector<std::string>{"Example Platformer", "Example Top-down"});
    // Nobody can log in as the examples' account.
    CHECK_FALSE(p.client().login("Pixel_Examples", "").ok());
    auto profile = p.client().profile("Pixel_Examples");
    REQUIRE(profile.ok());
    CHECK(profile->games.size() == 2);
    // The examples' account is no administrator: the first real account is.
    CHECK(p.client().info().ok());
    const Web web{p.service->url()};
    CHECK(web.call("GET", "/platform").body["firstAccountAdmin"] == true);
    CHECK(p.account("Maker").me()->role == Role::Admin);
    CHECK(web.call("GET", "/platform").body["firstAccountAdmin"] == false);

    // Only once: a website with games is left alone the next time.
    p.service->stop();
    platform::ServiceConfig config;
    config.dataDir = p.dir;
    config.port = 0;
    config.passwordHashing = {64, 1};
    config.headlessExe = PX_HEADLESS_EXE;
    config.serverExe = PX_SERVER_EXE;
    config.examplesDir = PX_EXAMPLES_DIR;
    config.backupHours = 0;
    auto again = platform::PlatformService::create(config);
    REQUIRE(again.ok());
    REQUIRE((*again)->start().ok());
    (*again)->waitForExamples();
    CHECK(PlatformClient((*again)->url()).games()->size() == 2);
    (*again)->stop();
}

TEST_CASE("Pixels: a daily reward, gifts, buying items and wearing them") {
    TestPlatform p;
    auto ada = p.account("Ada");
    auto admin = p.account("Boss");
    REQUIRE(p.service->setRole("Boss", Role::Admin).ok());
    const Web web{p.service->url()};
    const auto A = ada.token();

    // A new account starts with nothing (no welcome gift by default).
    auto wallet = web.call("GET", "/me/pixels", A);
    REQUIRE(wallet.ok());
    CHECK(wallet.body["balance"] == 0);
    CHECK(wallet.body["transactions"].empty());
    CHECK(wallet.body["canClaimDaily"] == true);
    CHECK(web.call("GET", "/me/pixels").status == 401);

    // The daily reward, once a day.
    auto daily = web.call("POST", "/me/pixels/daily", A);
    REQUIRE(daily.ok());
    CHECK(daily.body["balance"] == 50);
    CHECK(daily.body["canClaimDaily"] == false);
    CHECK(web.call("POST", "/me/pixels/daily", A).status == 409);

    // The catalog: starters are everyone's; prices in Pixels.
    auto catalog = web.call("GET", "/catalog", A);
    REQUIRE(catalog.ok());
    CHECK(catalog.body["items"].size() >= 80);
    CHECK(catalog.body["balance"] == 50);
    CHECK(catalog.body["currency"] == "Pixels");
    int ownedAtStart = 0;
    for (const auto& item : catalog.body["items"]) ownedAtStart += item["owned"].get<bool>() ? 1 : 0;
    CHECK(ownedAtStart >= 5);
    CHECK(web.call("GET", "/catalog").ok()); // visitors see it too
    CHECK(web.call("POST", "/catalog/hat_crown/buy", A).status == 402); // 500 > 50

    // Administrators give and take Pixels; the log says who.
    CHECK(web.call("POST", "/admin/users/Ada/pixels", A, {{"amount", 100}}).status == 403);
    auto gift = web.call("POST", "/admin/users/Ada/pixels", admin.token(), {{"amount", 1000}, {"note", "Prize"}});
    REQUIRE(gift.ok());
    CHECK(gift.body["balance"] == 1050);
    CHECK(web.call("POST", "/admin/users/Ada/pixels", admin.token(), {{"amount", -5000}}).status == 402);
    CHECK(web.call("POST", "/admin/users/Ada/pixels", admin.token(), {{"amount", 0}}).status == 400);
    auto last = web.call("GET", "/me/pixels", A).body["transactions"][0];
    CHECK(last["kind"] == "gift");
    CHECK(last["detail"] == "Prize");
    CHECK(last["by"] == "Boss");

    // Buying: the balance and the history follow, never below zero, never twice.
    auto crown = web.call("POST", "/catalog/hat_crown/buy", A);
    REQUIRE_MESSAGE(crown.ok(), crown.message());
    CHECK(crown.body["balance"] == 550);
    CHECK(web.call("POST", "/catalog/hat_crown/buy", A).status == 409);
    CHECK(web.call("POST", "/catalog/face_smile/buy", A).status == 409); // a starter: had it already
    CHECK(web.call("POST", "/catalog/no_such_thing/buy", A).status == 404);
    auto history = web.call("GET", "/me/pixels", A).body["transactions"];
    CHECK(history[0]["kind"] == "purchase");
    CHECK(history[0]["amount"] == -500);
    CHECK(history[0]["item"] == "hat_crown");
    CHECK(history[0]["balance"] == 550);

    // Wearing: only what you have.
    CHECK(web.call("PUT", "/me/avatar", A, {{"look", "s4;hat_tophat"}}).status == 403);
    CHECK(web.call("PUT", "/me/avatar", A, {{"look", "s4;made_up"}}).status == 400);
    auto worn = web.call("PUT", "/me/avatar", A, {{"look", "s4;shirt_tee_blue;hat_crown;face_smile"}});
    REQUIRE(worn.ok());
    CHECK(worn.body["look"] == "s4;face_smile;hat_crown;shirt_tee_blue");
    CHECK(ada.avatar().value() == "s4;face_smile;hat_crown;shirt_tee_blue");
    CHECK(web.call("GET", "/users/Ada/avatar").body["look"] == "s4;face_smile;hat_crown;shirt_tee_blue");
    CHECK(web.call("GET", "/users/Boss/avatar").body["look"] == avatar::Catalog::builtIn().defaultLook());

    // Many purchases at once: exactly one of each goes through.
    std::vector<std::thread> buyers;
    std::atomic<int> bought{0};
    for (int i = 0; i < 8; ++i) {
        buyers.emplace_back([&] {
            if (web.call("POST", "/catalog/hat_tophat/buy", A).ok()) ++bought;
        });
    }
    for (auto& t : buyers) t.join();
    CHECK(bought == 1);
    CHECK(web.call("GET", "/me/pixels", A).body["balance"] == 400);

    // The export has it all; deleting the account forgets it.
    const json data = json::parse(ada.exportData().value());
    CHECK(data["pixels"][0] == 400);
    CHECK(data["items"].size() == 2);
    CHECK(data["pixelHistory"].size() == 4);
    CHECK(data["avatar"][0] == "s4;face_smile;hat_crown;shirt_tee_blue");
}

TEST_CASE("Pixels: a website can give new accounts a welcome gift") {
    TestPlatform p(false, 0, [](platform::ServiceConfig& c) { c.welcomePixels = 250; });
    auto ada = p.account("Ada");
    const Web web{p.service->url()};
    auto wallet = web.call("GET", "/me/pixels", ada.token());
    REQUIRE(wallet.ok());
    CHECK(wallet.body["balance"] == 250);
    REQUIRE(wallet.body["transactions"].size() == 1);
    CHECK(wallet.body["transactions"][0]["kind"] == "welcome");
}

TEST_CASE("Pixels: join tickets carry the player's look") {
    TestPlatform p;
    auto ada = p.account("Ada");
    const std::int64_t game = publishExample(ada, "Jumper", "platformer");
    REQUIRE(ada.setAvatar("s2;hair_long_black").ok());
    auto ticket = ada.join(game);
    REQUIRE_MESSAGE(ticket.ok(), (ticket.ok() ? "" : ticket.error().message));
    auto token = net::verifyConnectToken(ticket->token, p.service->publicKey(), net::unixTimeNow());
    REQUIRE(token.ok());
    CHECK(token->avatar == "s2;hair_long_black");
    CHECK(token->username == "Ada");
}
