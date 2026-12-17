// Groups (docs/website.md#groups, ADR 0078): starting one, roles with ranks
// and permissions, joining and join requests, bans, handing a group over,
// the shout (on the group's page and members' home pages), the log, the main
// group and who sees someone's groups, notifications, reports, hiding, and
// what happens to groups when an account is deleted.
#include "PlatformHarness.hpp"

#include <doctest.h>
#include <httplib.h>
#include <nlohmann/json.hpp>

#include <algorithm>

using namespace px;
using namespace px::online;
using nlohmann::json;
using pxtest::TestPlatform;

namespace {

struct Web {
    std::string url;

    struct Answer {
        int status = 0;
        json body;
        [[nodiscard]] bool ok() const { return status >= 200 && status < 300; }
        [[nodiscard]] std::string message() const {
            return body.is_object() && body.contains("error") ? body["error"].value("message", std::string())
                                                              : std::string();
        }
    };

    Answer call(const std::string& method, const std::string& path, const std::string& token = {},
                const json& body = nullptr) const {
        httplib::Client http(url);
        httplib::Headers headers;
        if (!token.empty()) headers.emplace("Authorization", "Bearer " + token);
        const std::string content = body.is_null() ? std::string() : body.dump();
        httplib::Result r = method == "GET"     ? http.Get("/api/v1" + path, headers)
                            : method == "POST"  ? http.Post("/api/v1" + path, headers, content, "application/json")
                            : method == "PUT"   ? http.Put("/api/v1" + path, headers, content, "application/json")
                            : method == "PATCH" ? http.Patch("/api/v1" + path, headers, content, "application/json")
                                                : http.Delete("/api/v1" + path, headers, content, "application/json");
        REQUIRE(r);
        Answer a;
        a.status = r->status;
        a.body = json::parse(r->body, nullptr, false);
        return a;
    }
};

std::int64_t roleId(const json& group, const std::string& name) {
    for (const auto& r : group["roles"]) {
        if (r["name"] == name) return r["id"].get<std::int64_t>();
    }
    FAIL("no role " << name);
    return 0;
}

bool has(const json& list, const std::string& value) {
    return std::any_of(list.begin(), list.end(), [&](const json& v) { return v == value; });
}

std::vector<std::string> names(const json& members) {
    std::vector<std::string> out;
    for (const auto& m : members)
        out.push_back(m["username"].get<std::string>());
    return out;
}

std::vector<std::string> actions(const json& entries) {
    std::vector<std::string> out;
    for (const auto& e : entries)
        out.push_back(e["action"].get<std::string>());
    return out;
}

} // namespace

TEST_CASE("Groups: starting one, joining, join requests, roles and bans") {
    TestPlatform p;
    const Web web{p.service->url()};
    auto ada = p.account("Ada");
    auto bob = p.account("Bob");
    auto cyd = p.account("Cyd");
    auto dan = p.account("Dan");
    auto eve = p.account("Eve");
    const auto A = ada.token();
    const auto B = bob.token();
    const auto C = cyd.token();
    const auto D = dan.token();
    const auto E = eve.token();

    // Starting a group: the owner and three roles.
    auto made =
        web.call("POST", "/groups", A,
                 {{"name", "Pixel Pals"}, {"description", "We make and play games."}, {"emblem", 3}, {"banner", 2}});
    REQUIRE_MESSAGE(made.status == 201, made.message());
    const json group = made.body["group"];
    const std::string g = "/groups/" + std::to_string(group["id"].get<std::int64_t>());
    CHECK(group["members"] == 1);
    CHECK(group["owner"]["username"] == "Ada");
    CHECK(group["joinMode"] == "open");
    REQUIRE(group["roles"].size() == 3);
    CHECK(group["roles"][0]["name"] == "Owner");
    CHECK(group["roles"][0]["rank"] == 255);
    CHECK(group["roles"][1]["name"] == "Admin");
    CHECK(group["roles"][2]["name"] == "Member");
    CHECK(group["roles"][2]["newMembers"] == true);
    CHECK(group["roles"][0]["permissions"].size() == 6);
    CHECK(group["you"]["role"]["name"] == "Owner");
    CHECK(has(group["you"]["may"], "owner"));
    const std::int64_t admin = roleId(group, "Admin");
    const std::int64_t member = roleId(group, "Member");

    // Names are checked and unique, ignoring case.
    CHECK(web.call("POST", "/groups", B, {{"name", "PX"}}).status == 400);
    CHECK(web.call("POST", "/groups", B, {{"name", "pixel pals"}}).status == 409);
    CHECK(web.call("POST", "/groups", B, {{"name", "Pals Two"}, {"emblem", 99}}).status == 400);
    CHECK(web.call("POST", "/groups", B, {{"name", "Pals Two"}, {"joinMode", "maybe"}}).status == 400);
    CHECK(web.call("POST", "/groups", "", {{"name", "Pals Two"}}).status == 401);

    // Joining an open group: the lowest role.
    auto joined = web.call("POST", g + "/members", B);
    REQUIRE_MESSAGE(joined.ok(), joined.message());
    CHECK(joined.body["group"]["members"] == 2);
    CHECK(joined.body["group"]["you"]["role"]["name"] == "Member");
    CHECK(joined.body["group"]["you"]["may"].empty());

    // A member without permissions cannot change the group.
    CHECK(web.call("PATCH", g, B, {{"description", "Mine now"}}).status == 403);
    CHECK(web.call("PUT", g + "/shout", B, {{"text", "Hello"}}).status == 403);
    CHECK(web.call("GET", g + "/log", B).status == 403);
    CHECK(web.call("GET", g + "/requests", B).status == 403);
    CHECK(web.call("DELETE", g + "/members/Ada", B).status == 403);

    // The owner makes Bob an admin; Bob is told.
    auto promoted = web.call("PUT", g + "/members/Bob/role", A, {{"roleId", admin}});
    REQUIRE_MESSAGE(promoted.ok(), promoted.message());
    CHECK(promoted.body["member"]["role"]["name"] == "Admin");
    auto told = web.call("GET", "/me/notifications", B);
    REQUIRE(told.ok());
    REQUIRE(told.body["notifications"].size() == 1);
    CHECK(told.body["notifications"][0]["kind"] == "group_role");
    CHECK(told.body["notifications"][0]["detail"] == "Admin");
    CHECK(told.body["notifications"][0]["group"]["name"] == "Pixel Pals");
    CHECK(told.body["notifications"][0]["from"]["username"] == "Ada");
    CHECK(told.body["unseen"] == 1);

    // Admins edit the page, but only the owner renames the group.
    auto edited = web.call("PATCH", g, B, {{"description", "Games, made together."}, {"joinMode", "approval"}});
    REQUIRE_MESSAGE(edited.ok(), edited.message());
    CHECK(edited.body["group"]["description"] == "Games, made together.");
    CHECK(edited.body["group"]["joinMode"] == "approval");
    CHECK(web.call("PATCH", g, B, {{"name", "Bob's Pals"}}).status == 403);
    CHECK(web.call("PATCH", g, A, {{"name", "Pixel Friends"}}).ok());
    CHECK(web.call("GET", g, "").body["group"]["name"] == "Pixel Friends");

    // Asking to join; managers with "accept" answer.
    auto asked = web.call("POST", g + "/members", C);
    CHECK(asked.status == 202);
    CHECK(asked.body["group"]["you"]["requested"] == true);
    CHECK(web.call("GET", g, A).body["group"]["you"]["requests"] == 1);
    auto waiting = web.call("GET", g + "/requests", B);
    REQUIRE(waiting.ok());
    CHECK(names(waiting.body["requests"]) == std::vector<std::string>{"Cyd"});
    REQUIRE(web.call("POST", g + "/requests/Cyd", B).ok());
    auto cydNotes = web.call("GET", "/me/notifications", C);
    REQUIRE(cydNotes.body["notifications"].size() == 1);
    CHECK(cydNotes.body["notifications"][0]["kind"] == "group_accepted");
    CHECK(cydNotes.body["notifications"][0]["from"]["username"] == "Bob");
    CHECK(web.call("GET", g, C).body["group"]["you"]["role"]["name"] == "Member");

    // Taking back your own request, and a declined one.
    CHECK(web.call("POST", g + "/members", D).status == 202);
    CHECK(web.call("DELETE", g + "/requests/Dan", D).ok());
    CHECK(web.call("GET", g + "/requests", B).body["requests"].empty());
    CHECK(web.call("POST", g + "/members", D).status == 202);
    CHECK(web.call("POST", g + "/requests/Dan", D).status == 403); // only managers accept
    CHECK(web.call("DELETE", g + "/requests/Dan", B).ok());
    CHECK(!web.call("GET", g, D).body["group"]["you"].contains("role"));
    CHECK(web.call("DELETE", g + "/requests/Dan", B).status == 404);

    // Managing members: only people below you, and only roles below yours.
    REQUIRE(web.call("PATCH", g, A, {{"joinMode", "open"}}).ok());
    REQUIRE(web.call("POST", g + "/members", E).ok());
    REQUIRE(web.call("PUT", g + "/members/Eve/role", A, {{"roleId", admin}}).ok());
    CHECK(web.call("DELETE", g + "/members/Eve", B).status == 403);                         // the same rank
    CHECK(web.call("PUT", g + "/members/Cyd/role", B, {{"roleId", admin}}).status == 403);  // not below Bob's
    CHECK(web.call("PUT", g + "/members/Ada/role", B, {{"roleId", member}}).status == 409); // the owner
    CHECK(web.call("PUT", g + "/members/Cyd/role", A, {{"roleId", roleId(group, "Owner")}}).status == 409);
    CHECK(web.call("PUT", g + "/members/Dan/role", A, {{"roleId", admin}}).status == 404); // not a member
    CHECK(web.call("PUT", g + "/members/Cyd/role", A, {{"roleId", 999999}}).status == 404);

    // Banning: out, cannot come back, and listed for managers only.
    REQUIRE(web.call("DELETE", g + "/members/Cyd?ban=1", B).ok());
    auto banned = web.call("POST", g + "/members", C);
    CHECK(banned.status == 403);
    CHECK(web.call("GET", g, C).body["group"]["you"]["banned"] == true);
    auto list = web.call("GET", g + "/members", B);
    REQUIRE(list.ok());
    CHECK(names(list.body["members"]) == std::vector<std::string>{"Ada", "Bob", "Eve"});
    CHECK(list.body["total"] == 3);
    REQUIRE(list.body["banned"].size() == 1);
    CHECK(list.body["banned"][0]["username"] == "Cyd");
    CHECK(list.body["banned"][0]["by"] == "Bob");
    CHECK(!web.call("GET", g + "/members", D).body.contains("banned"));
    CHECK(web.call("GET", g + "/members?role=" + std::to_string(admin), "").body["total"] == 2);
    CHECK(names(web.call("GET", g + "/members?search=ev", "").body["members"]) == std::vector<std::string>{"Eve"});
    // Banning someone who is not in the group keeps them out too.
    REQUIRE(web.call("DELETE", g + "/members/Dan?ban=1", B).ok());
    CHECK(web.call("POST", g + "/members", D).status == 403);
    CHECK(web.call("DELETE", g + "/members/Dan", B).status == 404); // removing a non-member
    // Unbanning.
    REQUIRE(web.call("DELETE", g + "/bans/Cyd", B).ok());
    CHECK(web.call("POST", g + "/members", C).ok());
    CHECK(web.call("DELETE", g + "/bans/Dan", C).status == 403);

    // Leaving; the owner cannot leave.
    CHECK(web.call("DELETE", g + "/members/Ada", A).status == 409);
    REQUIRE(web.call("DELETE", g + "/members/Eve", E).ok());
    CHECK(web.call("GET", g, "").body["group"]["members"] == 3);
    CHECK(web.call("DELETE", g + "/members/Ada?ban=1", A).status == 400);

    // The log has what the managers did, newest first.
    auto history = web.call("GET", g + "/log", A);
    REQUIRE(history.ok());
    const auto done = actions(history.body["entries"]);
    CHECK(done.front() == "leave");
    CHECK(done.back() == "create");
    for (const char* action : {"join", "role", "edit", "rename", "accept", "decline", "ban", "unban"}) {
        CHECK_MESSAGE(std::find(done.begin(), done.end(), action) != done.end(), action);
    }
    const auto renamed = std::find_if(history.body["entries"].begin(), history.body["entries"].end(),
                                      [](const json& e) { return e["action"] == "rename"; });
    CHECK((*renamed)["target"] == "Pixel Friends");
    CHECK((*renamed)["detail"] == "Pixel Pals");
    const auto roleChange = std::find_if(history.body["entries"].begin(), history.body["entries"].end(),
                                         [](const json& e) { return e["action"] == "role"; });
    CHECK((*roleChange)["detail"] == "Member\nAdmin");
    CHECK(history.body["more"] == false);

    // Deleting: the owner only.
    CHECK(web.call("DELETE", g, B).status == 403);
    REQUIRE(web.call("DELETE", g, A).ok());
    CHECK(web.call("GET", g, A).status == 404);
    CHECK(web.call("GET", "/me/notifications", B).body["notifications"].empty()); // about a group that is gone
}

TEST_CASE("Groups: roles of their own, the shout, handing over and limits") {
    TestPlatform p;
    const Web web{p.service->url()};
    auto ada = p.account("Ada");
    auto bob = p.account("Bob");
    auto cyd = p.account("Cyd");
    const auto A = ada.token();
    const auto B = bob.token();
    const auto C = cyd.token();
    auto made = web.call("POST", "/groups", A, {{"name", "Night Owls"}});
    REQUIRE(made.status == 201);
    const std::string g = "/groups/" + std::to_string(made.body["group"]["id"].get<std::int64_t>());
    REQUIRE(web.call("POST", g + "/members", B).ok());
    REQUIRE(web.call("POST", g + "/members", C).ok());

    // A role of the owner's own: a rank (unique) and permissions.
    auto added = web.call("POST", g + "/roles", A, {{"name", "Tester"}, {"rank", 50}, {"permissions", {"shout"}}});
    REQUIRE_MESSAGE(added.status == 201, added.message());
    REQUIRE(added.body["roles"].size() == 4);
    CHECK(added.body["roles"][2]["name"] == "Tester");
    CHECK(added.body["roles"][2]["permissions"] == json{"shout"});
    const std::int64_t tester = added.body["role"].get<std::int64_t>();
    CHECK(web.call("POST", g + "/roles", A, {{"name", "Twin"}, {"rank", 50}}).status == 409);
    CHECK(web.call("POST", g + "/roles", A, {{"name", "King"}, {"rank", 255}}).status == 400);
    CHECK(web.call("POST", g + "/roles", A, {{"name", "Odd"}, {"rank", 60}, {"permissions", {"fly"}}}).status == 400);
    CHECK(web.call("POST", g + "/roles", A, {{"name", ""}, {"rank", 60}}).status == 400);
    CHECK(web.call("POST", g + "/roles", B, {{"name", "Mine"}, {"rank", 60}}).status == 403);
    CHECK(web.call("GET", g + "/roles", "").body["roles"].size() == 4);

    // A tester posts the shout: on the group's page and members' home pages.
    REQUIRE(web.call("PUT", g + "/members/Bob/role", A, {{"roleId", tester}}).ok());
    CHECK(web.call("PUT", g + "/shout", B, {{"text", ""}}).status == 400);
    auto shouted = web.call("PUT", g + "/shout", B, {{"text", "Game night on Friday!"}});
    REQUIRE_MESSAGE(shouted.ok(), shouted.message());
    CHECK(shouted.body["group"]["shout"]["text"] == "Game night on Friday!");
    CHECK(shouted.body["group"]["shout"]["by"]["username"] == "Bob");
    auto home = web.call("GET", "/home", C);
    REQUIRE(home.ok());
    REQUIRE(home.body["shouts"].size() == 1);
    CHECK(home.body["shouts"][0]["text"] == "Game night on Friday!");
    CHECK(home.body["shouts"][0]["group"]["name"] == "Night Owls");
    // Not for people who blocked the shouter (or whom they blocked).
    REQUIRE(web.call("POST", "/blocks", C, {{"username", "Bob"}}).ok());
    CHECK(web.call("GET", "/home", C).body["shouts"].empty());
    CHECK(!web.call("GET", g, C).body["group"].contains("shout"));
    REQUIRE(web.call("DELETE", "/blocks/Bob", C).ok());
    CHECK(web.call("GET", g, C).body["group"].contains("shout"));

    // Changing a role: name, rank and permissions; the owner's keeps its rank.
    auto changed = web.call("PATCH", g + "/roles/" + std::to_string(tester), A,
                            {{"name", "Helper"}, {"rank", 60}, {"permissions", {"shout", "log"}}});
    REQUIRE_MESSAGE(changed.ok(), changed.message());
    CHECK(web.call("GET", g + "/log", B).ok());
    const std::int64_t owner = roleId(changed.body, "Owner");
    CHECK(web.call("PATCH", g + "/roles/" + std::to_string(owner), A, {{"rank", 100}}).status == 409);
    CHECK(web.call("PATCH", g + "/roles/" + std::to_string(owner), A, {{"permissions", json::array()}}).status == 409);
    CHECK(web.call("PATCH", g + "/roles/" + std::to_string(owner), A, {{"name", "Chief"}}).ok());
    CHECK(web.call("PATCH", g + "/roles/" + std::to_string(tester), A, {{"rank", 200}}).status == 409); // Admin's

    // Deleting a role moves its members down, never up; the lowest stays.
    auto removed = web.call("DELETE", g + "/roles/" + std::to_string(tester), A);
    REQUIRE_MESSAGE(removed.ok(), removed.message());
    CHECK(removed.body["roles"].size() == 3);
    CHECK(web.call("GET", g, B).body["group"]["you"]["role"]["name"] == "Member");
    CHECK(web.call("DELETE", g + "/roles/" + std::to_string(roleId(removed.body, "Member")), A).status == 409);
    CHECK(web.call("DELETE", g + "/roles/" + std::to_string(owner), A).status == 409);

    // Clearing the shout.
    REQUIRE(web.call("DELETE", g + "/shout", A).ok());
    CHECK(!web.call("GET", g, "").body["group"].contains("shout"));
    CHECK(web.call("GET", "/home", C).body["shouts"].empty());

    // Handing the group over: the old owner takes the highest other role.
    CHECK(web.call("PUT", g + "/owner", B, {{"username", "Cyd"}}).status == 403);
    CHECK(web.call("PUT", g + "/owner", A, {{"username", "Nobody"}}).status == 404);
    auto handed = web.call("PUT", g + "/owner", A, {{"username", "Cyd"}});
    REQUIRE_MESSAGE(handed.ok(), handed.message());
    CHECK(handed.body["group"]["owner"]["username"] == "Cyd");
    CHECK(handed.body["group"]["you"]["role"]["name"] == "Admin");
    CHECK(web.call("GET", g, C).body["group"]["you"]["role"]["name"] == "Chief");
    auto cydNotes = web.call("GET", "/me/notifications", C);
    REQUIRE(!cydNotes.body["notifications"].empty());
    CHECK(cydNotes.body["notifications"][0]["kind"] == "group_owner");
    CHECK(web.call("DELETE", g, A).status == 403);
    CHECK(web.call("DELETE", g + "/members/Ada", A).ok()); // she may leave now
    CHECK(web.call("DELETE", g + "/members/Cyd", C).status == 409);

    // Limits: five groups owned, twenty roles.
    for (int i = 0; i < 5; ++i) {
        CHECK(web.call("POST", "/groups", A, {{"name", "Ada's Group " + std::to_string(i)}}).status == 201);
    }
    CHECK(web.call("POST", "/groups", A, {{"name", "One Too Many"}}).status == 409);
    REQUIRE(web.call("POST", g + "/members", A).ok());
    CHECK(web.call("PUT", g + "/owner", C, {{"username", "Ada"}}).status == 409); // she owns five
    for (int i = 0; i < 17; ++i) {
        CHECK(web.call("POST", g + "/roles", C, {{"name", "Role " + std::to_string(i)}, {"rank", 2 + i}}).status ==
              201);
    }
    CHECK(web.call("POST", g + "/roles", C, {{"name", "Role 21"}, {"rank", 100}}).status == 409);
}

TEST_CASE("Groups: the main group, who sees someone's groups, search and the log's pages") {
    TestPlatform p;
    const Web web{p.service->url()};
    auto ada = p.account("Ada");
    auto bob = p.account("Bob");
    const auto A = ada.token();
    const auto B = bob.token();
    const auto start = [&](const std::string& token, const std::string& name) {
        auto made = web.call("POST", "/groups", token, {{"name", name}, {"description", "About " + name}});
        REQUIRE(made.status == 201);
        return made.body["group"]["id"].get<std::int64_t>();
    };
    const std::int64_t first = start(A, "Speedrunners");
    const std::int64_t second = start(B, "Puzzle Club");
    REQUIRE(web.call("POST", "/groups/" + std::to_string(second) + "/members", A).ok());

    // The main group: one you are in.
    CHECK(web.call("PATCH", "/me", B, {{"mainGroup", first}}).status == 400);
    auto set = web.call("PATCH", "/me", A, {{"mainGroup", second}});
    REQUIRE_MESSAGE(set.ok(), set.message());
    CHECK(set.body["profile"]["mainGroup"]["name"] == "Puzzle Club");
    CHECK(set.body["profile"]["mainGroup"]["role"]["name"] == "Member");
    CHECK(set.body["profile"]["showGroups"] == true);
    auto seen = web.call("GET", "/users/Ada", B);
    CHECK(seen.body["profile"]["mainGroup"]["id"] == second);
    CHECK(seen.body["profile"]["stats"]["groups"] == 2);
    CHECK(web.call("GET", "/groups/" + std::to_string(second), A).body["group"]["you"]["main"] == true);
    auto theirs = web.call("GET", "/users/Ada/groups", "");
    REQUIRE(theirs.ok());
    REQUIRE(theirs.body["groups"].size() == 2);
    CHECK(theirs.body["groups"][0]["name"] == "Puzzle Club"); // the main one first
    CHECK(theirs.body["groups"][0]["main"] == true);
    CHECK(theirs.body["groups"][1]["theirRole"]["name"] == "Owner");

    // Not showing them: others see only the main group.
    REQUIRE(web.call("PATCH", "/me", A, {{"showGroups", false}}).ok());
    auto hiddenList = web.call("GET", "/users/Ada/groups", B);
    REQUIRE(hiddenList.body["groups"].size() == 1);
    CHECK(hiddenList.body["onlyMain"] == true);
    CHECK(!web.call("GET", "/users/Ada", B).body["profile"]["stats"].contains("groups"));
    CHECK(web.call("GET", "/users/Ada/groups", A).body["groups"].size() == 2);
    CHECK(web.call("GET", "/users/Ada", B).body["profile"]["mainGroup"]["id"] == second);

    // Leaving the main group clears it.
    REQUIRE(web.call("DELETE", "/groups/" + std::to_string(second) + "/members/Ada", A).ok());
    CHECK(!web.call("GET", "/users/Ada", B).body["profile"].contains("mainGroup"));
    CHECK(web.call("GET", "/users/Ada/groups", B).body["groups"].empty());
    CHECK(web.call("PATCH", "/me", A, {{"mainGroup", nullptr}}).ok());

    // Searching and sorting.
    auto found = web.call("GET", "/groups?search=puzzle", "");
    REQUIRE(found.ok());
    REQUIRE(found.body["groups"].size() == 1);
    CHECK(found.body["groups"][0]["name"] == "Puzzle Club");
    CHECK(!found.body["groups"][0].contains("roles")); // lists stay small
    auto newest = web.call("GET", "/groups?sort=new", "");
    REQUIRE(newest.body["groups"].size() == 2);
    CHECK(newest.body["groups"][0]["name"] == "Puzzle Club");
    CHECK(web.call("GET", "/groups?search=about%20speed", "").body["groups"].size() == 1); // descriptions too

    // The log comes in pages of 50.
    const std::string g = "/groups/" + std::to_string(first);
    for (int i = 0; i < 60; ++i)
        REQUIRE(web.call("PUT", g + "/shout", A, {{"text", "Shout " + std::to_string(i)}}).ok());
    auto page = web.call("GET", g + "/log", A);
    REQUIRE(page.body["entries"].size() == 50);
    CHECK(page.body["more"] == true);
    CHECK(page.body["entries"][0]["detail"] == "Shout 59");
    const auto last = page.body["entries"].back()["id"].get<std::int64_t>();
    auto next = web.call("GET", g + "/log?before=" + std::to_string(last), A);
    CHECK(next.body["entries"].size() == 11); // ten shouts and "create"
    CHECK(next.body["more"] == false);
}

TEST_CASE("Groups: reports, hiding and deleted accounts") {
    TestPlatform p;
    const Web web{p.service->url()};
    auto ada = p.account("Ada");
    auto bob = p.account("Bob");
    auto cyd = p.account("Cyd");
    auto boss = p.account("Boss");
    REQUIRE(p.service->setRole("Boss", Role::Admin).ok());
    const auto A = ada.token();
    const auto B = bob.token();
    const auto C = cyd.token();
    const auto M = boss.token();
    auto made = web.call("POST", "/groups", A, {{"name", "Loud Crew"}, {"description", "Rude words here"}});
    REQUIRE(made.status == 201);
    const std::int64_t id = made.body["group"]["id"].get<std::int64_t>();
    const std::string g = "/groups/" + std::to_string(id);
    REQUIRE(web.call("POST", g + "/members", B).ok());
    REQUIRE(web.call("PUT", g + "/shout", A, {{"text", "Shout!"}}).ok());

    // A report keeps what the group said.
    CHECK(web.call("POST", g + "/reports", C, {{"reason", ""}}).status == 400);
    REQUIRE(web.call("POST", g + "/reports", C, {{"reason", "Rude"}}).status == 201);
    auto reports = web.call("GET", "/admin/content-reports", M);
    REQUIRE(reports.ok());
    REQUIRE(reports.body["reports"].size() == 1);
    const json report = reports.body["reports"][0];
    CHECK(report["kind"] == "group");
    CHECK(report["targetId"] == id);
    CHECK(report["group"] == "Loud Crew");
    CHECK(report["author"] == "Ada");
    CHECK(report["present"] == true);
    CHECK(report["excerpt"] == "Loud Crew\nRude words here\nAda: Shout!");
    CHECK(web.call("GET", "/admin/content-reports", B).status == 403);

    // Removing it hides the group: gone for everyone but administrators.
    REQUIRE(web.call("POST", "/admin/content-reports/" + std::to_string(report["id"].get<std::int64_t>()) + "/resolve",
                     M, {{"action", "remove"}, {"note", "Rude"}})
                .ok());
    CHECK(web.call("GET", g, B).status == 404);
    CHECK(web.call("POST", g + "/members", C).status == 404);
    CHECK(web.call("GET", "/groups", B).body["groups"].empty());
    CHECK(web.call("GET", "/home", B).body["shouts"].empty());
    auto seen = web.call("GET", g, M);
    REQUIRE(seen.ok());
    CHECK(seen.body["group"]["hidden"] == true);
    CHECK(seen.body["group"]["moderationNote"] == "Rude");
    CHECK(web.call("GET", g, A).status == 404); // the owner too
    CHECK(web.call("GET", "/admin/content-reports?state=all", M).body["reports"][0]["hidden"] == true);
    // And back.
    CHECK(web.call("POST", "/admin/groups/" + std::to_string(id) + "/hide", B, {{"hidden", false}}).status == 403);
    REQUIRE(web.call("POST", "/admin/groups/" + std::to_string(id) + "/hide", M, {{"hidden", false}}).ok());
    CHECK(web.call("GET", g, B).ok());

    // Administrators can do what an owner can.
    REQUIRE(web.call("PATCH", g, M, {{"description", "Kind words"}}).ok());
    CHECK(web.call("DELETE", g + "/members/Bob", M).ok());
    REQUIRE(web.call("POST", g + "/members", B).ok());

    // A deleted owner's group passes to the member with the highest role.
    auto other = web.call("POST", "/groups", A, {{"name", "Only Ada"}});
    REQUIRE(other.status == 201);
    const std::string lonely = "/groups/" + std::to_string(other.body["group"]["id"].get<std::int64_t>());
    REQUIRE(web.call("PATCH", "/me", B, {{"mainGroup", id}}).ok());
    auto exported = web.call("GET", "/me/export", A);
    REQUIRE(exported.ok());
    CHECK(exported.body["groups"].size() == 2);
    CHECK(exported.body["groupShouts"].size() == 1);
    REQUIRE(ada.deleteAccount("password-Ada").ok());
    auto inherited = web.call("GET", g, B);
    REQUIRE(inherited.ok());
    CHECK(inherited.body["group"]["owner"]["username"] == "Bob");
    CHECK(inherited.body["group"]["you"]["role"]["name"] == "Owner");
    CHECK(inherited.body["group"]["members"] == 1);
    CHECK(!inherited.body["group"].contains("shout")); // hers went
    CHECK(web.call("GET", lonely, B).status == 404);   // nobody was left
    CHECK(web.call("GET", "/users/Bob", C).body["profile"]["mainGroup"]["id"] == id);
}

TEST_CASE("Groups: games of a group, the games permission, and moving games") {
    TestPlatform p;
    const Web web{p.service->url()};
    auto ada = p.account("Ada"); // the owner
    auto bob = p.account("Bob"); // a maker
    auto cyd = p.account("Cyd"); // a member
    auto boss = p.account("Boss");
    REQUIRE(p.service->setRole("Boss", Role::Admin).ok());
    const auto A = ada.token();
    const auto B = bob.token();
    const auto C = cyd.token();
    auto made = web.call("POST", "/groups", A, {{"name", "Pixel Makers"}});
    REQUIRE(made.status == 201);
    const std::int64_t id = made.body["group"]["id"].get<std::int64_t>();
    const std::string g = "/groups/" + std::to_string(id);
    REQUIRE(web.call("POST", g + "/members", B).ok());
    REQUIRE(web.call("POST", g + "/members", C).ok());
    // The new permission: the Admin role has it, Member not.
    CHECK(has(made.body["group"]["roles"][1]["permissions"], "games"));
    auto maker = web.call("POST", g + "/roles", A, {{"name", "Maker"}, {"rank", 100}, {"permissions", {"games"}}});
    REQUIRE_MESSAGE(maker.status == 201, maker.message());
    REQUIRE(web.call("PUT", g + "/members/Bob/role", A, {{"roleId", maker.body["role"]}}).ok());

    // Making a game for the group needs the games permission.
    auto refused = web.call("POST", "/games", C, {{"title", "Cyd's Try"}, {"group", id}});
    CHECK(refused.status == 403);
    CHECK(refused.message() ==
          "Your role in Pixel Makers does not let you make its games (it needs the games permission)");
    CHECK(web.call("POST", "/games", B, {{"title", "X"}, {"group", 999}}).status == 404);
    CHECK(web.call("POST", "/games", B, {{"title", "X"}, {"group", "one"}}).status == 400);
    auto game = bob.createGame("Makers' Garden", "", Visibility::Public, id);
    REQUIRE_MESSAGE(game.ok(), (game.ok() ? "" : game.error().message));
    CHECK(game->groupId == id);
    CHECK(game->groupName == "Pixel Makers");
    CHECK(game->ownerName == "Ada"); // the group's owner: earnings go there
    CHECK(game->canEdit);
    const std::string path = "/games/" + std::to_string(game->id);
    // Makers publish it and change it; members cannot.
    REQUIRE(bob.publish(game->id, pxtest::examplePackage("topdown")).ok());
    CHECK_FALSE(cyd.publish(game->id, pxtest::examplePackage("topdown")).ok());
    CHECK(web.call("PATCH", path, B, {{"description", "Made together"}}).ok());
    CHECK(web.call("PATCH", path, C, {{"description", "Mine now"}}).status == 404);
    CHECK(web.call("GET", path + "/versions", B).ok());
    // Everyone sees it is the group's; only makers may edit it.
    auto seen = web.call("GET", path, C);
    REQUIRE(seen.ok());
    CHECK(seen.body["game"]["group"]["name"] == "Pixel Makers");
    CHECK(!seen.body["game"].contains("canEdit"));
    CHECK(web.call("GET", path, B).body["game"]["canEdit"] == true);
    // Listed by group, among the makers' games, and in the group's log.
    auto listed = web.call("GET", "/games?group=" + std::to_string(id));
    REQUIRE(listed.body["games"].size() == 1);
    CHECK(listed.body["games"][0]["title"] == "Makers' Garden");
    auto mine = bob.myGames();
    REQUIRE(mine.ok());
    REQUIRE(mine->size() == 1);
    CHECK(mine->front().canEdit);
    CHECK(cyd.myGames()->empty());
    auto log = web.call("GET", g + "/log", A);
    CHECK(log.body["entries"][0]["action"] == "game");
    CHECK(log.body["entries"][0]["target"] == "Makers' Garden");
    // Bob's own list of groups says where he may make games.
    auto bobs = bob.groupsOf("Bob");
    REQUIRE(bobs.ok());
    REQUIRE(bobs->size() == 1);
    CHECK(bobs->front().mayMakeGames);
    CHECK(bobs->front().role == "Maker");
    CHECK_FALSE(cyd.groupsOf("Cyd")->front().mayMakeGames);

    // Only the one who gets the earnings moves a game in or out.
    auto own = bob.createGame("Bob's Own", "", Visibility::Public);
    REQUIRE(own.ok());
    CHECK(own->groupId == 0);
    CHECK(web.call("PATCH", path, B, {{"group", 0}}).status == 403);
    auto moved = web.call("PATCH", "/games/" + std::to_string(own->id), B, {{"group", id}});
    REQUIRE_MESSAGE(moved.ok(), moved.message());
    CHECK(moved.body["game"]["group"]["id"] == id);
    CHECK(moved.body["game"]["owner"]["username"] == "Ada");
    CHECK(web.call("PATCH", "/games/" + std::to_string(own->id), C, {{"group", 0}}).status == 404);
    auto out = web.call("PATCH", "/games/" + std::to_string(own->id), A, {{"group", 0}});
    REQUIRE_MESSAGE(out.ok(), out.message());
    CHECK(!out.body["game"].contains("group"));
    CHECK(out.body["game"]["owner"]["username"] == "Ada");
    CHECK(web.call("GET", g + "/log", A).body["entries"][0]["action"] == "game_out");

    // Handing the group over hands its games (and their earnings) over too.
    REQUIRE(web.call("PUT", g + "/owner", A, {{"username", "Cyd"}}).ok());
    CHECK(web.call("GET", path, C).body["game"]["owner"]["username"] == "Cyd");
    CHECK(web.call("GET", path, C).body["game"]["canEdit"] == true);
    CHECK(web.call("GET", path, A).body["game"]["canEdit"] == true); // Admin has the permission
    // A deleted owner's group passes on, and so do its games.
    REQUIRE(cyd.deleteAccount("password-Cyd").ok());
    auto inherited = web.call("GET", path, B);
    REQUIRE(inherited.ok());
    CHECK(inherited.body["game"]["owner"]["username"] == "Ada");
    CHECK(inherited.body["game"]["group"]["id"] == id);
    // Deleting the group leaves its games with their owner.
    REQUIRE(web.call("DELETE", g, A).ok());
    auto left = web.call("GET", path, A);
    REQUIRE(left.ok());
    CHECK(!left.body["game"].contains("group"));
    CHECK(left.body["game"]["owner"]["username"] == "Ada");
    CHECK(web.call("PATCH", path, B, {{"description", "Still mine?"}}).status == 404);
}

using pxtest::eventually;
using pxtest::OnlinePlayer;

TEST_CASE("Groups: scripts in an online game read players' groups and roles") {
    TestPlatform p;
    const Web web{p.service->url()};
    auto ada = p.account("Ada");
    auto bob = p.account("Bob");
    auto cyd = p.account("Cyd");
    const auto A = ada.token();
    // The top-down example greets members of group 1 by their role; Testers
    // (rank 50 and above) hear a line more.
    auto made = web.call("POST", "/groups", A, {{"name", "Garden Club"}});
    REQUIRE(made.status == 201);
    REQUIRE(made.body["group"]["id"] == 1);
    REQUIRE(web.call("POST", "/groups/1/members", bob.token()).ok());
    auto tester = web.call("POST", "/groups/1/roles", A, {{"name", "Tester"}, {"rank", 50}});
    REQUIRE(tester.status == 201);
    REQUIRE(web.call("PUT", "/groups/1/members/Bob/role", A, {{"roleId", tester.body["role"]}}).ok());
    // Bob hides his groups: a game still sees its own group.
    REQUIRE(web.call("PATCH", "/me", bob.token(), {{"showGroups", false}}).ok());
    auto game = ada.createGame("Garden", "", Visibility::Public, 1);
    REQUIRE(game.ok());
    REQUIRE(ada.publish(game->id, pxtest::examplePackage("topdown")).ok());

    const auto chatOf = [](OnlinePlayer& player) {
        std::vector<std::string> lines;
        for (const auto& line : player.client->takeChat())
            lines.push_back(line.text);
        return lines;
    };
    auto bobTicket = bob.join(game->id);
    REQUIRE_MESSAGE(bobTicket.ok(), (bobTicket.ok() ? "" : bobTicket.error().message));
    OnlinePlayer bobPlays(bob, bobTicket.value());
    REQUIRE(bobPlays.waitUntilPlaying());
    std::vector<std::string> bobHeard;
    CHECK(eventually(
        [&] {
            for (auto& l : chatOf(bobPlays))
                bobHeard.push_back(l);
            return bobHeard.size() >= 2;
        },
        {&bobPlays}));
    CHECK(std::find(bobHeard.begin(), bobHeard.end(), "Welcome, Tester of Garden Club!") != bobHeard.end());
    CHECK(std::find(bobHeard.begin(), bobHeard.end(), "Your rank lets you try new parts of the garden first.") !=
          bobHeard.end());

    // Someone in no group hears nothing of it.
    auto cydTicket = cyd.join(game->id);
    REQUIRE(cydTicket.ok());
    OnlinePlayer cydPlays(cyd, cydTicket.value());
    REQUIRE(cydPlays.waitUntilPlaying());
    cydPlays.play(1.5);
    for (const auto& line : chatOf(cydPlays))
        CHECK(line.find("Welcome,") == std::string::npos);
}
