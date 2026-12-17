// Multiplayer in the game session: player templates, joining and leaving,
// per-player input, and the scripting API for players.

#include <doctest.h>

#include "px/runtime/GameSession.hpp"
#include "px/scripting/ScriptLibrary.hpp"

#include <fstream>
#include <limits>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using namespace px;
using namespace px::scene;
using namespace px::runtime;

namespace {

project::ProjectManifest mpProject() {
    project::ProjectManifest m;
    m.name = "MP";
    m.settings.tickRate = 60;
    m.input.actions = {{"move_left", {Key::Left}}, {"move_right", {Key::Right}}, {"jump", {Key::Space}},
                       {"use", {Key::E}}};
    return m;
}

// A floor at y = 160 and one Player template standing at x = 100.
Scene mpScene(int templates = 1) {
    Scene scene;
    const Entity level = scene.createEntity("Level");
    scene.set(level, Transform{});
    Tilemap map;
    map.width = 60;
    map.height = 12;
    map.tiles.assign(60 * 12, -1);
    for (int x = 0; x < 60; ++x) map.tiles[static_cast<std::size_t>(10 * 60 + x)] = 0;
    scene.set(level, map);
    for (int i = 0; i < templates; ++i) {
        const Entity p = scene.createEntity("Player");
        scene.set(p, Transform{{100.0f + 200.0f * static_cast<float>(i), 150.0f}});
        scene.set(p, Sprite{});
        scene.set(p, BoxCollider{{10, 14}, {0, 0}, false});
        scene.set(p, KinematicBody{});
        scene.set(p, PlatformerController{});
        scene.set(p, Player{});
        const Entity hat = scene.createEntity("Hat", p);
        scene.set(hat, Transform{{0, -10}});
    }
    const Entity cam = scene.createEntity("Camera");
    scene.set(cam, Camera{});
    return scene;
}

std::unique_ptr<GameSession> makeServerSession(Scene scene, std::shared_ptr<const scripting::ScriptLibrary> scripts = {}) {
    SessionOptions options;
    options.multiplayer = true;
    auto session = GameSession::create(mpProject(), std::move(scene), std::move(scripts), options);
    if (!session) throw std::runtime_error(session.error().message);
    return std::move(session.value());
}

InputFrame holding(const GameSession& s, std::string_view action, bool pressed = false) {
    const std::uint32_t bit = 1u << s.actions().find(action);
    return {bit, pressed ? bit : 0u};
}

float xOf(const GameSession& s, Entity e) { return s.scene().worldPosition(e).x; }

} // namespace

TEST_CASE("Multiplayer: Player entities become templates; each player gets a copy") {
    Scene scene = mpScene();
    PlayerTemplates templates = extractPlayerTemplates(scene);
    CHECK(templates.entries.size() == 1);
    CHECK(scene.registry().count<Player>() == 0);
    CHECK(scene.findByName("Hat").isNull()); // children go with the template
    CHECK(templates.entries[0].spawn == Vec2{100, 150});

    const Scene original = mpScene();
    auto session = makeServerSession(original);
    GameSession& s = *session;
    CHECK(s.multiplayer());
    CHECK(s.scene().registry().count<Player>() == 0);

    auto a = s.addPlayer(1, "Ada");
    auto b = s.addPlayer(2, "Bo");
    REQUIRE(a);
    REQUIRE(b);
    CHECK(s.players().size() == 2);
    CHECK(s.scene().registry().count<Player>() == 2);
    CHECK(s.scene().get<Player>(a.value()).owner == 1);
    CHECK(s.scene().get<Player>(b.value()).name == "Bo");
    CHECK(s.scene().worldPosition(a.value()) == Vec2{100, 150});
    CHECK(s.scene().children(a.value()).size() == 1); // its own hat
    CHECK(s.characterOf(2) == b.value());

    // Ids are derived, so they are the same in every session of the same scene.
    auto again = makeServerSession(original);
    auto a2 = again->addPlayer(1, "Ada");
    REQUIRE(a2);
    CHECK(again->scene().get<EntityInfo>(a2.value()).id == s.scene().get<EntityInfo>(a.value()).id);
    CHECK(s.scene().get<EntityInfo>(a.value()).id != s.scene().get<EntityInfo>(b.value()).id);

    CHECK_FALSE(s.addPlayer(1, "dup"));      // id in use
    CHECK_FALSE(s.addPlayer(kNoPlayer, "")); // not an id
}

TEST_CASE("Multiplayer: each character follows its own player's input") {
    auto session = makeServerSession(mpScene());
    GameSession& s = *session;
    const Entity a = s.addPlayer(1, "A").value();
    const Entity b = s.addPlayer(2, "B").value();
    for (int i = 0; i < 30; ++i) s.tick(); // land
    const float ax = xOf(s, a);
    const float bx = xOf(s, b);
    for (int i = 0; i < 30; ++i) {
        s.setPlayerInput(1, holding(s, "move_right"));
        s.setPlayerInput(2, holding(s, "move_left"));
        s.tick();
    }
    CHECK(xOf(s, a) > ax + 20.0f);
    CHECK(xOf(s, b) < bx - 20.0f);
    CHECK(s.scene().get<Sprite>(b).flipX);
    CHECK_FALSE(s.scene().get<Sprite>(a).flipX);

    // A player who leaves stops moving and their character is removed next tick.
    s.removePlayer(2);
    CHECK(s.players().size() == 1);
    s.tick();
    CHECK_FALSE(s.scene().isAlive(b));
    CHECK(s.scene().registry().count<Player>() == 1);
}

TEST_CASE("Multiplayer: several Player entities are several spawn points") {
    auto session = makeServerSession(mpScene(2));
    GameSession& s = *session;
    const Entity a = s.addPlayer(1, "A").value();
    const Entity b = s.addPlayer(2, "B").value();
    const Entity c = s.addPlayer(3, "C").value();
    CHECK(xOf(s, a) == doctest::Approx(100));
    CHECK(xOf(s, b) == doctest::Approx(300));
    // The third shares the first spawn point and stands next to the first player.
    CHECK(xOf(s, c) == doctest::Approx(120));
    CHECK(s.scene().get<Player>(c).spawnPoint.x == doctest::Approx(120));
}

TEST_CASE("Multiplayer: scripts see players join and leave, and per-player input") {
    auto library = std::make_shared<scripting::ScriptLibrary>();
    const assets::AssetId rulesId{Guid(7, 1)};
    REQUIRE(library->add(rulesId, "scripts/rules.luau", R"lua(
        local Rules = {}
        function Rules:Start()
            self.joined = 0
        end
        function Rules:PlayerJoined(player)
            self.joined += 1
            Game.setObjective("WELCOME " .. player.playerName .. " #" .. player.playerId)
            Game.addScore(1)
        end
        function Rules:PlayerLeft(player)
            Game.setObjective("BYE " .. player.playerName .. " LEFT " .. (Players.count() - 1))
        end
        function Rules:Tick()
            for _, p in Players.getAll() do
                if Input.wasPressed("use", p) then
                    Game.addScore(100 * p.playerId)
                end
            end
            if Input.isDown("jump") then
                Game.addScore(1000)
            end
        end
        return Rules
    )lua"));
    Scene scene = mpScene();
    const Entity rules = scene.createEntity("Rules");
    Scripts scripts;
    scripts.items.push_back({rulesId, {}});
    scene.set(rules, scripts);

    auto session = makeServerSession(std::move(scene), library);
    GameSession& s = *session;
    s.tick();
    CHECK(s.state().objective.empty());
    (void)s.addPlayer(1, "Ada");
    s.tick();
    CHECK(s.state().objective == "WELCOME Ada #1");
    CHECK(s.state().score == 1);
    (void)s.addPlayer(2, "Bo");
    s.tick();
    CHECK(s.state().objective == "WELCOME Bo #2");
    CHECK(s.state().score == 2);

    // Only player 2 presses "use": +200. Then player 1 holds jump: "any player" input.
    s.setPlayerInput(2, holding(s, "use", true));
    s.tick();
    CHECK(s.state().score == 202);
    s.setPlayerInput(2, {});
    s.setPlayerInput(1, holding(s, "jump"));
    s.tick();
    CHECK(s.state().score == 1202);
    s.setPlayerInput(1, {});

    s.removePlayer(1);
    s.tick();
    CHECK(s.state().objective == "BYE Ada LEFT 1");
    CHECK(s.state().scriptErrors == 0);
}

TEST_CASE("Multiplayer: away players stand still; scripts hear PlayerAway and PlayerBack") {
    auto library = std::make_shared<scripting::ScriptLibrary>();
    const assets::AssetId rulesId{Guid(7, 2)};
    REQUIRE(library->add(rulesId, "scripts/away.luau", R"lua(
        local Rules = {}
        function Rules:PlayerAway(player)
            Game.setObjective("AWAY " .. player.playerName .. " " .. tostring(player:get("Player", "away")))
        end
        function Rules:PlayerBack(player)
            Game.setObjective("BACK " .. player.playerName .. " " .. tostring(player:get("Player", "away")))
        end
        return Rules
    )lua"));
    Scene scene = mpScene();
    const Entity rules = scene.createEntity("Rules");
    Scripts scripts;
    scripts.items.push_back({rulesId, {}});
    scene.set(rules, scripts);
    auto session = makeServerSession(std::move(scene), library);
    GameSession& s = *session;
    const Entity ada = s.addPlayer(1, "Ada").value();
    s.tick();
    s.setPlayerAway(1, true);
    CHECK(s.findPlayer(1)->away);
    CHECK(s.scene().get<Player>(ada).away);
    s.tick();
    CHECK(s.state().objective == "AWAY Ada true");
    // While away, input does nothing.
    const float x = xOf(s, ada);
    s.setPlayerInput(1, holding(s, "move_right"));
    for (int i = 0; i < 20; ++i) s.tick();
    CHECK(xOf(s, ada) == doctest::Approx(x));
    s.setPlayerAway(1, true); // no change: no second event
    s.setPlayerAway(1, false);
    s.tick();
    CHECK(s.state().objective == "BACK Ada false");
    CHECK_FALSE(s.scene().get<Player>(ada).away);
    s.setPlayerAway(9, true); // unknown: ignored
    CHECK(s.state().scriptErrors == 0);
}

TEST_CASE("Playing alone: PlayerJoined runs once at the start, input needs no player") {
    auto library = std::make_shared<scripting::ScriptLibrary>();
    const assets::AssetId id{Guid(7, 2)};
    REQUIRE(library->add(id, "scripts/hello.luau", R"lua(
        local Hello = {}
        function Hello:PlayerJoined(player)
            Game.setObjective("HELLO " .. player.playerName .. " " .. player.playerId .. " " .. Players.count())
        end
        function Hello:Tick()
            local p = Players.getAll()[1]
            if Input.isDown("move_right", p) and Input.isDown("move_right") then
                Game.addScore(1)
            end
        end
        return Hello
    )lua"));
    Scene scene = mpScene();
    const Entity e = scene.createEntity("Hello");
    Scripts scripts;
    scripts.items.push_back({id, {}});
    scene.set(e, scripts);
    auto created = GameSession::create(mpProject(), std::move(scene), library);
    REQUIRE(created);
    GameSession& s = *created.value();
    CHECK_FALSE(s.multiplayer());
    CHECK_FALSE(s.addPlayer(1, "x"));
    s.tick(holding(s, "move_right"));
    CHECK(s.state().objective == "HELLO Player 0 1");
    CHECK(s.state().score == 1);
    s.tick(holding(s, "move_right"));
    CHECK(s.state().score == 2);
    CHECK(s.state().scriptErrors == 0);
}

namespace {

// The Lua blocks of docs/multiplayer.md, in order.
std::vector<std::string> guideScripts() {
    std::ifstream in(std::string(PX_DOCS_DIR) + "/multiplayer.md");
    std::stringstream text;
    text << in.rdbuf();
    const std::string doc = text.str();
    std::vector<std::string> blocks;
    for (std::size_t at = doc.find("```lua\n"); at != std::string::npos; at = doc.find("```lua\n", at)) {
        const std::size_t begin = at + 7;
        const std::size_t end = doc.find("```", begin);
        blocks.push_back(doc.substr(begin, end - begin));
        at = end;
    }
    return blocks;
}

} // namespace

TEST_CASE("Multiplayer: the examples in docs/multiplayer.md work") {
    const auto blocks = guideScripts();
    REQUIRE(blocks.size() == 3);
    const auto find = [&](const char* text) {
        for (const auto& b : blocks) {
            if (b.find(text) != std::string::npos) return b;
        }
        FAIL("no example with " << text);
        return std::string();
    };
    const std::vector<std::string> scripts{find("local Lobby"), find("local Chest")};
    auto library = std::make_shared<scripting::ScriptLibrary>();
    const assets::AssetId lobbyId{Guid(9, 1)};
    const assets::AssetId chestId{Guid(9, 2)};
    const assets::AssetId awayId{Guid(9, 3)};
    REQUIRE(library->add(lobbyId, "scripts/lobby.luau", scripts[0]));
    REQUIRE(library->add(chestId, "scripts/chest.luau", scripts[1]));
    REQUIRE(library->add(awayId, "scripts/away.luau", find("local Away")));

    Scene scene = mpScene();
    const Entity lobby = scene.createEntity("Lobby");
    Scripts lobbyScripts;
    lobbyScripts.items.push_back({lobbyId, {}});
    lobbyScripts.items.push_back({awayId, {}});
    scene.set(lobby, lobbyScripts);
    const Entity chest = scene.createEntity("Chest");
    scene.set(chest, Transform{{100, 150}}); // where the first player spawns
    scene.set(chest, BoxCollider{{8, 8}, {0, 0}, true});
    Scripts chestScripts;
    chestScripts.items.push_back({chestId, {}});
    scene.set(chest, chestScripts);

    auto session = makeServerSession(std::move(scene), library);
    GameSession& s = *session;
    (void)s.addPlayer(1, "Ada");
    (void)s.addPlayer(2, "Bo"); // spawns next to Ada, away from the chest
    for (int i = 0; i < 3; ++i) s.tick();
    CHECK(s.state().objective == "Bo JOINED - 2 PLAYING");

    // Bo is not at the chest: nothing happens. Ada is: it opens.
    s.setPlayerInput(2, holding(s, "use", true));
    s.tick();
    s.setPlayerInput(2, {});
    CHECK(s.state().score == 0);
    CHECK(s.scene().isAlive(s.scene().findByName("Chest")));
    s.setPlayerInput(1, holding(s, "use", true));
    s.tick();
    CHECK(s.state().score == 10);
    CHECK(s.scene().findByName("Chest").isNull());

    s.removePlayer(2);
    s.tick();
    CHECK(s.state().objective == "Bo LEFT");

    // The staying-connected example: the chat says who stepped away and who is back.
    (void)s.takeChat();
    s.setPlayerAway(1, true);
    s.tick();
    s.setPlayerAway(1, false);
    s.tick();
    std::vector<std::string> said;
    for (const auto& d : s.takeChat()) said.push_back(d.line.text);
    CHECK(said == std::vector<std::string>{"Ada stepped away", "Ada is back"});
    CHECK(s.state().scriptErrors == 0);
}

TEST_CASE("Saved data: scripts keep values per player, with limits") {
    auto library = std::make_shared<scripting::ScriptLibrary>();
    const assets::AssetId saverId{Guid(7, 2)};
    REQUIRE(library->add(saverId, "scripts/saver.luau", R"lua(
        local Saver = {}
        function Saver:PlayerJoined(player)
            local visits = Data.increment(player, "visits")
            Data.set(player, "name", player.playerName)
            Game.setObjective(player.playerName .. " visit " .. visits)
        end
        function Saver:Tick()
            for _, p in Players.getAll() do
                if Input.wasPressed("use", p) then
                    Data.set(p, "spot", Vec2(1, 2))
                    Data.set(p, "visits", nil)
                    Game.setObjective(tostring(Data.get(p, "spot")) .. " " .. tostring(Data.get(p, "visits")))
                end
                if Input.wasPressed("jump", p) then
                    local _, a = pcall(Data.set, p, "bad key!", 1)
                    local _, b = pcall(Data.get, self.entity, "x")
                    local _, c = pcall(Data.set, p, "big", string.rep("x", 2000))
                    local _, d = pcall(Data.increment, p, "name")
                    local function has(text, part)
                        return string.find(text, part, 1, true) and "y" or "n"
                    end
                    Game.setObjective(has(a, "cannot be a data key") .. has(b, "not a player's character")
                        .. has(c, "longer than 1000") .. has(d, "'name' does not hold a number"))
                end
            end
        end
        return Saver
    )lua"));
    Scene scene = mpScene();
    const Entity saver = scene.createEntity("Saver");
    Scripts scripts;
    scripts.items.push_back({saverId, {}});
    scene.set(saver, scripts);
    auto session = makeServerSession(std::move(scene), library);
    GameSession& s = *session;

    PlayerData loaded;
    REQUIRE(loaded.set("visits", 2.0).ok());
    REQUIRE(s.addPlayer(1, "Ada", loaded).ok());
    s.tick();
    CHECK(s.state().objective == "Ada visit 3");
    const PlayerData& data = s.findPlayer(1)->data;
    CHECK(std::get<double>(*data.get("visits")) == 3.0);
    CHECK(std::get<std::string>(*data.get("name")) == "Ada");
    CHECK(s.takeChangedPlayerData() == std::vector<PlayerId>{1});
    CHECK(s.takeChangedPlayerData().empty());

    s.setPlayerInput(1, holding(s, "use", true));
    s.tick();
    CHECK(s.state().objective == "1, 2, 0 nil");
    CHECK(data.get("visits") == nullptr);
    CHECK(std::get<Vec2>(*data.get("spot")) == Vec2{1, 2});

    s.setPlayerInput(1, holding(s, "jump", true));
    s.tick();
    CHECK(s.state().objective == "yyyy"); // each misuse raised the expected error
    CHECK(s.state().scriptErrors == 0);
}

TEST_CASE("Saved data: playing alone, sessions can share it (Studio keeps it between plays)") {
    auto library = std::make_shared<scripting::ScriptLibrary>();
    const assets::AssetId id{Guid(7, 3)};
    REQUIRE(library->add(id, "scripts/count.luau", R"lua(
        local Count = {}
        function Count:PlayerJoined(player)
            Game.setObjective("PLAYS " .. Data.increment(player, "plays"))
        end
        return Count
    )lua"));
    const auto play = [&](std::shared_ptr<PlayerData> shared) {
        Scene scene = mpScene();
        Scripts scripts;
        scripts.items.push_back({id, {}});
        scene.set(scene.createEntity("Count"), scripts);
        SessionOptions options;
        options.localData = std::move(shared);
        auto session = GameSession::create(mpProject(), std::move(scene), library, options);
        REQUIRE(session.ok());
        (*session)->tick();
        return (*session)->state().objective;
    };
    auto shared = std::make_shared<PlayerData>();
    CHECK(play(shared) == "PLAYS 1");
    CHECK(play(shared) == "PLAYS 2");
    CHECK(play(nullptr) == "PLAYS 1");
}

TEST_CASE("Groups: scripts read a player's groups and roles; test groups when playing alone") {
    auto library = std::make_shared<scripting::ScriptLibrary>();
    const assets::AssetId id{Guid(7, 9)};
    REQUIRE(library->add(id, "scripts/groups.luau", R"lua(
        local G = {}
        function G:PlayerJoined(player)
            local names = {}
            for _, g in Groups.of(player) do
                table.insert(names, `{g.id}:{g.name}:{g.role}:{g.rank}`)
            end
            local role = Groups.roleIn(player, 7)
            local _, bad = pcall(Groups.rankIn, player, 0)
            local _, notPlayer = pcall(Groups.of, self.entity)
            Game.setObjective(table.concat(names, ",") .. " | " .. tostring(role) .. " "
                .. Groups.rankIn(player, 7) .. " " .. tostring(Groups.isIn(player, 7)) .. " "
                .. tostring(Groups.isIn(player, 8)) .. " " .. Groups.rankIn(player, 8)
                .. (string.find(bad, "whole number, 1 or more", 1, true) and " bad" or " ?")
                .. (string.find(notPlayer, "player", 1, true) and " notPlayer" or " ?"))
        end
        return G
    )lua"));
    const auto session = [&](bool multiplayer) {
        Scene scene = mpScene();
        Scripts scripts;
        scripts.items.push_back({id, {}});
        scene.set(scene.createEntity("Groups"), scripts);
        project::ProjectManifest m = mpProject();
        m.testGroups = {{7, "Makers", "Tester", 50}, {9, "Fans", "Member", 1}};
        SessionOptions options;
        options.multiplayer = multiplayer;
        auto s = GameSession::create(m, std::move(scene), library, options);
        if (!s) throw std::runtime_error(s.error().message);
        return std::move(s.value());
    };
    // Playing alone (Studio, this computer): the project's test groups.
    auto alone = session(false);
    alone->tick();
    CHECK(alone->state().objective == "7:Makers:Tester:50,9:Fans:Member:1 | Tester 50 true false 0 bad notPlayer");
    CHECK(alone->state().scriptErrors == 0);

    // With players: each their own. A game server sets them from the
    // platform as the player joins (before PlayerJoined runs); without an
    // answer from a platform, the test groups.
    auto server = session(true);
    REQUIRE(server->addPlayer(1, "Ada").ok());
    server->setPlayerGroups(1, {{7, "Makers", "Owner", 255}});
    server->tick();
    CHECK(server->state().objective == "7:Makers:Owner:255 | Owner 255 true false 0 bad notPlayer");
    REQUIRE(server->addPlayer(2, "Bob").ok());
    server->setPlayerGroups(2, {});
    server->tick();
    CHECK(server->state().objective == " | nil 0 false false 0 bad notPlayer");
    REQUIRE(server->addPlayer(3, "Cyd").ok());
    server->tick();
    CHECK(server->state().objective == "7:Makers:Tester:50,9:Fans:Member:1 | Tester 50 true false 0 bad notPlayer");
    CHECK(server->state().scriptErrors == 0);
}

TEST_CASE("Leaderboards: scripts submit and read scores, alone and with players") {
    auto library = std::make_shared<scripting::ScriptLibrary>();
    const assets::AssetId id{Guid(7, 9)};
    REQUIRE(library->add(id, "scripts/board.luau", R"lua(
        local Board = {}
        function Board:PlayerJoined(player)
            local first = Leaderboard.submit(player, "best", 10 + player.playerId)
            local again = Leaderboard.submit(player, "best", 1)
            local top = Leaderboard.top("best", 5)
            Game.setObjective(string.format("%s %s %d %s %d %s", tostring(first), tostring(again), #top, top[1].name,
                top[1].score, tostring(Leaderboard.rank(player, "best"))))
            assert(Leaderboard.best(player, "best") == 10 + player.playerId)
            local ok, err = pcall(Leaderboard.submit, player, "missing", 1)
            assert(not ok and string.find(tostring(err), "no leaderboard 'missing'"))
            ok, err = pcall(Leaderboard.top, "best", 500)
            assert(not ok)
        end
        return Board
    )lua"));
    project::ProjectManifest project = mpProject();
    project.leaderboards = {{"best", "Best", project::LeaderboardOrder::Highest, project::ScoreFormat::Number}};
    const auto withScript = [&] {
        Scene scene = mpScene();
        Scripts scripts;
        scripts.items.push_back({id, {}});
        scene.set(scene.createEntity("Board"), scripts);
        return scene;
    };

    // Alone: the scores are the local player's.
    {
        auto store = std::make_shared<MemoryLeaderboardStore>();
        SessionOptions options;
        options.leaderboards = store;
        options.localPlayerName = "Ada";
        auto session = GameSession::create(project, withScript(), library, options);
        REQUIRE(session.ok());
        (*session)->tick();
        CHECK((*session)->state().objective == "true false 1 Ada 10 1");
        CHECK((*session)->state().scriptErrors == 0);
        CHECK(store->entry(project.leaderboards[0], "local")->name == "Ada");
    }
    // Multiplayer: each player under their account.
    {
        auto store = std::make_shared<MemoryLeaderboardStore>();
        SessionOptions options;
        options.multiplayer = true;
        options.leaderboards = store;
        auto session = GameSession::create(project, withScript(), library, options);
        REQUIRE(session.ok());
        REQUIRE((*session)->addPlayer(1, "Ada", {}, "101").ok());
        REQUIRE((*session)->addPlayer(2, "Bob", {}, "102").ok());
        (*session)->tick();
        // Bob joined second with 12: first place, with Ada (11) second.
        CHECK((*session)->state().objective == "true false 2 Bob 12 1");
        CHECK((*session)->state().scriptErrors == 0);
        CHECK(store->entry(project.leaderboards[0], "101")->rank == 2);
        CHECK(store->entry(project.leaderboards[0], "102")->name == "Bob");
    }
}

TEST_CASE("Saved data: values, keys and limits") {
    PlayerData d;
    CHECK(d.set("a.b-c_1", 1.0).ok());
    CHECK_FALSE(d.set("", 1.0).ok());
    CHECK_FALSE(d.set(std::string(51, 'k'), 1.0).ok());
    CHECK_FALSE(d.set("x", std::numeric_limits<double>::infinity()).ok());
    CHECK_FALSE(d.set("x", std::string(1001, 'x')).ok());
    for (int i = 0; i < 199; ++i) REQUIRE(d.set("k" + std::to_string(i), static_cast<double>(i)).ok());
    CHECK(d.values.size() == 200);
    CHECK_FALSE(d.set("one-more", 1.0).ok());
    CHECK(d.set("k1", 5.0).ok()); // replacing is fine
    CHECK(d.set("k1", std::nullopt).ok());
    CHECK(d.values.size() == 199);
}

TEST_CASE("Store: scripts sell a pass and a consumable; the player answers; Purchased gives them") {
    auto library = std::make_shared<scripting::ScriptLibrary>();
    const assets::AssetId id{Guid(7, 11)};
    REQUIRE(library->add(id, "scripts/shop.luau", R"lua(
        local Shop = {}
        function Shop:PlayerJoined(player)
            assert(Store.price("vip") == 100 and Store.price("coins") == 5)
            assert(not Store.owns(player, "vip"))
            assert(Store.prompt(player, "vip") == true)
            assert(Store.prompt(player, "coins") == false) -- one question at a time
            local ok, err = pcall(Store.prompt, player, "missing")
            assert(not ok and string.find(tostring(err), "no product 'missing'"))
            ok = pcall(Store.owns, self.entity, "vip")
            assert(not ok) -- not a player
        end
        function Shop:Purchased(player, product)
            Data.increment(player, product)
            Game.setObjective(product .. " " .. tostring(Store.owns(player, product)) .. " " .. Data.get(player, product))
            if product == "vip" then Store.prompt(player, "coins") end
        end
        return Shop
    )lua"));
    project::ProjectManifest project = mpProject();
    project.products = {{"vip", "VIP", "A golden name", 100, project::ProductKind::Pass},
                        {"coins", "50 coins", "", 5, project::ProductKind::Consumable}};
    const auto withScript = [&] {
        Scene scene = mpScene();
        Scripts scripts;
        scripts.items.push_back({id, {}});
        scene.set(scene.createEntity("Shop"), scripts);
        return scene;
    };

    // Alone: the question, a yes, the pass; then a consumable twice.
    auto store = std::make_shared<MemoryStore>();
    SessionOptions options;
    options.store = store;
    auto session = GameSession::create(project, withScript(), library, options);
    REQUIRE(session.ok());
    GameSession& s = **session;
    s.tick();
    CHECK(s.state().scriptErrors == 0);
    auto prompts = s.takePurchasePrompts();
    REQUIRE(prompts.size() == 1);
    CHECK(prompts[0].product == "vip");
    CHECK(prompts[0].name == "VIP");
    CHECK(prompts[0].price == 100);
    CHECK(prompts[0].test);
    CHECK(prompts[0].player == kNoPlayer);
    CHECK_FALSE(s.answerPurchase(kNoPlayer, prompts[0].id + 99, true)); // no such question
    CHECK(s.answerPurchase(kNoPlayer, prompts[0].id, true));
    CHECK_FALSE(s.answerPurchase(kNoPlayer, prompts[0].id, true)); // answered already
    s.tick();
    CHECK(s.state().objective == "vip true 1");
    auto notices = s.takePurchaseNotices();
    REQUIRE(notices.size() == 1);
    CHECK(notices[0].ok);
    CHECK(notices[0].text == "Test purchase: VIP (nothing was charged).");
    CHECK(store->owns("local", "vip"));
    // Purchased asked about the coins (a consumable): buy them; they are not "owned".
    prompts = s.takePurchasePrompts();
    REQUIRE(prompts.size() == 1);
    CHECK(prompts[0].product == "coins");
    CHECK(prompts[0].kind == project::ProductKind::Consumable);
    REQUIRE(s.answerPurchase(kNoPlayer, prompts[0].id, true));
    s.tick();
    CHECK(s.state().objective == "coins false 1");
    CHECK(s.takePurchaseNotices().size() == 1);
    CHECK(store->purchases() == 2);

    // Multiplayer: each player answers their own question; a "no" changes nothing.
    auto mpStore = std::make_shared<MemoryStore>();
    mpStore->grant("102", "vip"); // Bob has the pass already: no question for him
    SessionOptions mp;
    mp.multiplayer = true;
    mp.store = mpStore;
    auto server = GameSession::create(project, withScript(), library, mp);
    REQUIRE(server.ok());
    GameSession& m = **server;
    REQUIRE(m.addPlayer(1, "Ada", {}, "101").ok());
    REQUIRE(m.addPlayer(2, "Bob", {}, "102").ok());
    m.tick();
    CHECK(m.state().scriptErrors == 1); // Bob's assert(not Store.owns(...)) fails: he owns it
    prompts = m.takePurchasePrompts();
    REQUIRE(prompts.size() == 1);
    CHECK(prompts[0].player == 1);
    CHECK_FALSE(m.answerPurchase(2, prompts[0].id, true)); // not Bob's question
    CHECK(m.answerPurchase(1, prompts[0].id, false));
    m.tick();
    CHECK(m.takePurchaseNotices().empty());
    CHECK(mpStore->purchases() == 0);
    CHECK_FALSE(mpStore->owns("101", "vip"));
}
