#include <doctest.h>

#include "px/core/Log.hpp"
#include "px/project/SceneFormat.hpp"
#include "px/runtime/ClientScripts.hpp"
#include "px/runtime/GameSession.hpp"
#include "px/scene/Services.hpp"
#include "px/scripting/ScriptLibrary.hpp"

#include <fstream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

// Client scripts and teams (docs/client-scripts.md, docs/teams.md): Loads
// First, Player Setup and Player Screen run on the player's computer; the
// server and the players' computers talk with messages.

using namespace px;
using namespace px::scene;
using namespace px::runtime;

namespace {

bool contains(const std::string& text, std::string_view part) { return text.find(part) != std::string::npos; }

class LogLines {
public:
    LogLines() {
        m_level = log::minLevel();
        log::setMinLevel(log::Level::Info);
        log::setConsoleOutput(false);
        m_sink = log::addSink([this](log::Level, std::string_view line) { lines.emplace_back(line); });
    }
    ~LogLines() {
        log::removeSink(m_sink);
        log::setConsoleOutput(true);
        log::setMinLevel(m_level);
    }
    LogLines(const LogLines&) = delete;
    LogLines& operator=(const LogLines&) = delete;
    [[nodiscard]] bool has(std::string_view part) const {
        for (const auto& l : lines) {
            if (contains(l, part)) return true;
        }
        return false;
    }
    // Index of the first line containing `part` (lines.size() when none does).
    [[nodiscard]] std::size_t find(std::string_view part) const {
        for (std::size_t i = 0; i < lines.size(); ++i) {
            if (contains(lines[i], part)) return i;
        }
        return lines.size();
    }
    std::vector<std::string> lines;

private:
    int m_sink = 0;
    log::Level m_level = log::Level::Info;
};

struct Place {
    project::ProjectManifest project;
    std::shared_ptr<scripting::ScriptLibrary> library = std::make_shared<scripting::ScriptLibrary>();
    Scene scene;
    int nextScript = 1;

    Place() {
        project.name = "Place";
        project.settings.tickRate = 60;
        ensureServices(scene);
    }
    assets::AssetId script(const std::string& path, std::string_view source) {
        const assets::AssetId id{Guid(0x5c000000u, static_cast<std::uint64_t>(nextScript++))};
        if (auto ok = library->add(id, path, source); !ok) throw std::runtime_error(ok.error().message);
        return id;
    }
    Entity service(ServiceKind kind) const { return findService(scene, kind); }
    // A script item (an entity with only the script) inside `parent`.
    Entity scriptItem(const std::string& name, Entity parent, std::string_view source) {
        const Entity e = scene.createEntity(name, parent);
        scene.set(e, Scripts{{AttachedScript{script("scripts/" + name + ".luau", source), {}}}});
        return e;
    }
    Entity hero(const std::string& name = "Hero", const std::string& team = {}) {
        const Entity e = scene.createEntity(name);
        scene.set(e, Transform{{10, 10}});
        Player player;
        player.team = team;
        scene.set(e, player);
        return e;
    }
    Entity team(const std::string& name, bool autoAssign = true) {
        const Entity e = scene.createEntity(name, service(ServiceKind::Teams));
        Team t;
        t.autoAssign = autoAssign;
        scene.set(e, t);
        return e;
    }
    std::unique_ptr<GameSession> start(bool multiplayer = false) {
        SessionOptions options;
        options.multiplayer = multiplayer;
        auto s = GameSession::create(project, scene, library, options);
        if (!s) throw std::runtime_error(s.error().message);
        return std::move(s.value());
    }
};

void run(GameSession& session, int ticks) {
    for (int i = 0; i < ticks; ++i) session.tick({});
}

} // namespace

TEST_CASE("Client scripts playing alone: Loads First, Player Setup and Player Screen run, and talk to the server") {
    LogLines log;
    Place place;
    place.hero();
    place.scriptItem("Rules", place.service(ServiceKind::ServerScripts), R"lua(
        local R = {}
        function R:Start()
            Events.onPlayer("hello", function(player, text)
                print("server got " .. text .. " from " .. player.name)
                Events.toPlayer(player, "coins", 5)
            end)
        end
        return R
    )lua");
    place.scriptItem("Loader", place.service(ServiceKind::LoadsFirst), R"lua(
        local L = {}
        function L:Start() print("loads first", Game.isLoaded()) end
        return L
    )lua");
    place.scriptItem("Setup", place.service(ServiceKind::PlayerSetup), R"lua(
        local S = {}
        function S:Start() print("setup sees " .. Players.localPlayer().name) end
        return S
    )lua");
    const Entity label = place.scene.createEntity("Coins", place.service(ServiceKind::PlayerScreen));
    place.scene.set(label, Transform{{8, 8}});
    Text text;
    text.screen = true;
    place.scene.set(label, text);
    place.scene.set(label, Scripts{{AttachedScript{place.script("scripts/coins.luau", R"lua(
        local C = {}
        function C:Start()
            Events.onServer("coins", function(n) self.entity.text = "Coins: " .. n end)
            Events.toServer("hello", "hi")
            print("screen", World.find("Rules") == nil)
        end
        return C
    )lua"), {}}}});

    auto session = place.start();
    REQUIRE(session->clientScripts() != nullptr);
    run(*session, 1);
    // The client scripts start in order after the world's first tick.
    CHECK(log.find("loads first\ttrue") < log.find("setup sees Hero"));
    CHECK(log.find("setup sees Hero") < log.find("screen\ttrue"));
    CHECK_FALSE(log.has("server got"));
    run(*session, 1); // the server gets the message, and answers
    CHECK(log.has("server got hi from Hero"));
    const Entity shown = session->scene().findByName("Coins");
    REQUIRE_FALSE(shown.isNull());
    CHECK(session->scene().get<Text>(shown).text == "Coins: 5");
    CHECK(session->state().scriptErrors == 0);
}

TEST_CASE("Client scripts playing alone: errors count; they cannot change the world; players join them too") {
    LogLines log;
    Place place;
    const Entity hero = place.hero();
    place.scriptItem("Meddler", place.service(ServiceKind::PlayerSetup), R"lua(
        local M = {}
        function M:PlayerJoined(player) print("joined " .. player.name) end
        function M:Tick(dt)
            if Game.tickCount() == 1 then
                Players.localPlayer().position = Vec2(0, 0)
            end
        end
        return M
    )lua");
    const Entity popup = place.scene.createEntity("Popup", place.service(ServiceKind::PlayerScreen));
    place.scene.set(popup, Transform{});
    place.scene.set(popup, Panel{});
    place.scene.set(popup, Scripts{{AttachedScript{place.script("scripts/popup.luau", R"lua(
        local P = {}
        function P:Tick(dt) if Game.time() > 0.05 then self.entity:destroy() end end
        return P
    )lua"), {}}}});
    auto session = place.start();
    run(*session, 6);
    CHECK(log.has("joined Hero"));
    CHECK(session->state().scriptErrors == 1);
    CHECK(contains(session->state().lastScriptError, "client scripts change only their own items"));
    CHECK(session->scene().get<Transform>(hero).position == Vec2{10, 10});
    CHECK(session->scene().findByName("Popup").isNull()); // its own item, destroyed by its script
}

TEST_CASE("Client scripts: a player's computer sends at most 30 messages a second") {
    LogLines log;
    Place place;
    place.hero();
    place.scriptItem("Chatty", place.service(ServiceKind::PlayerSetup), R"lua(
        local C = {}
        function C:Start()
            for i = 1, 30 do Events.toServer("ping", i) end
            print(pcall(function() Events.toServer("ping", 31) end))
            print(pcall(function() Events.toServer("ping", string.rep("x", 1001)) end))
            print(pcall(function() Events.toServer("ping", World.find("Hero")) end))
        end
        return C
    )lua");
    place.scriptItem("Counter", place.service(ServiceKind::ServerScripts), R"lua(
        local C = {}
        local count = 0
        function C:Start() Events.onPlayer("ping", function(player, n) count = count + 1 end) end
        function C:Tick() if Game.tickCount() == 2 then print("server got", count) end end
        return C
    )lua");
    auto session = place.start();
    run(*session, 3);
    CHECK(log.has("at most 30 messages a second"));
    CHECK(log.has("a message's text is at most 1000 bytes"));
    CHECK(log.has("send its id and use World.findById"));
    CHECK(log.has("server got\t30"));
}

TEST_CASE("Teams playing alone: characters join the auto-assign team with the fewest; scripts read them") {
    LogLines log;
    Place place;
    place.team("Red");
    place.team("Blue");
    place.team("Referees", false);
    place.hero("One");
    place.hero("Two");
    place.hero("Three", "Referees");
    place.scriptItem("Rules", place.service(ServiceKind::ServerScripts), R"lua(
        local R = {}
        function R:Start()
            print(table.concat(Teams.getAll(), ","), Teams.color("Blue"), #Teams.players("Red"))
            local one = World.find("One")
            print(one.team, World.find("Two").team, World.find("Three").team)
            one.team = "Blue"
            print(#Teams.players("Blue"), pcall(function() one.team = "Green" end))
        end
        return R
    )lua");
    place.scriptItem("Screen", place.service(ServiceKind::PlayerSetup), R"lua(
        local S = {}
        function S:Start() print("client", Players.localPlayer().team, #Teams.players("Blue")) end
        return S
    )lua");
    auto session = place.start();
    run(*session, 1);
    CHECK(log.has("Red,Blue,Referees\t#e64646ff\t1"));
    CHECK(log.has("Red\tBlue\tReferees"));
    CHECK(log.has("2\tfalse\t") );
    CHECK(log.has("there is no team called 'Green'"));
    CHECK(log.has("client\tBlue\t2"));
}

TEST_CASE("Teams and client scripts on a server: teams, team starts, messages, no player's own items") {
    LogLines log;
    Place place;
    place.team("Red");
    place.team("Blue");
    const Entity redStart = place.hero("Red Start", "Red");
    place.scene.get<Transform>(redStart).position = {100, 10};
    const Entity blueStart = place.hero("Blue Start", "Blue");
    place.scene.get<Transform>(blueStart).position = {500, 10};
    place.scriptItem("Screen", place.service(ServiceKind::PlayerScreen), "return {}");
    place.scriptItem("Rules", place.service(ServiceKind::ServerScripts), R"lua(
        local R = {}
        function R:Start()
            Events.onPlayer("ready", function(player, value)
                print("ready " .. player.playerName .. " " .. tostring(value))
                Events.toPlayer(player, "welcome", player.team)
                Events.toAllPlayers("count", Players.count())
            end)
            Events.onPlayer("switch", function(player)
                player.team = "Blue"
                player:respawn()
            end)
        end
        return R
    )lua");
    auto session = place.start(true);
    // The server has none of a player's own items.
    CHECK_FALSE(session->scene().hasChildren(findService(session->scene(), ServiceKind::PlayerScreen)));
    CHECK(session->clientScripts() == nullptr);
    const auto ada = session->addPlayer(1, "Ada", {});
    const auto bo = session->addPlayer(2, "Bo", {});
    const auto cy = session->addPlayer(3, "Cy", {});
    REQUIRE(ada.ok());
    REQUIRE(bo.ok());
    REQUIRE(cy.ok());
    const Scene& sc = session->scene();
    CHECK(sc.get<Player>(ada.value()).team == "Red");
    CHECK(sc.get<Player>(bo.value()).team == "Blue");
    CHECK(sc.get<Player>(cy.value()).team == "Red");
    CHECK(sc.worldPosition(ada.value()).x < 300.0f);
    CHECK(sc.worldPosition(bo.value()).x > 300.0f);
    run(*session, 1);

    session->receiveFromPlayer(2, {"ready", scene::ScriptValue{true}});
    session->receiveFromPlayer(2, {std::string(65, 'x'), std::nullopt}); // a name too long: dropped
    run(*session, 1);
    CHECK(log.has("ready Bo true"));
    CHECK(log.has("cannot take: message names are 1 to 64 characters"));
    const auto messages = session->takeMessagesToPlayers();
    REQUIRE(messages.size() == 2);
    CHECK(messages[0].to == 2);
    CHECK(messages[0].message.name == "welcome");
    CHECK(std::get<std::string>(*messages[0].message.value) == "Blue");
    CHECK(messages[1].to == kNoPlayer);
    CHECK(std::get<double>(*messages[1].message.value) == 3.0);

    // Changing teams: the next respawn is at the new team's start.
    session->receiveFromPlayer(1, {"switch", std::nullopt});
    run(*session, 1);
    CHECK(sc.get<Player>(ada.value()).team == "Blue");
    CHECK(sc.worldPosition(ada.value()).x > 300.0f);
}

TEST_CASE("Client scripts: the guide's shop example runs (docs/client-scripts.md)") {
    LogLines log;
    Place place;
    place.project.input.actions = {project::InputAction{"jump", {}}};
    // The guide's two scripts, as written there.
    const auto guide = [](std::string_view marker) {
        std::ifstream in(std::string(PX_DOCS_DIR) + "/client-scripts.md");
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const std::size_t at = text.find(marker);
        REQUIRE(at != std::string::npos);
        const std::size_t start = text.rfind("```lua\n", at) + 7;
        return text.substr(start, text.find("```", at) - start);
    };
    place.hero();
    place.scriptItem("Shop", place.service(ServiceKind::ServerScripts), guide("-- In Server Scripts: the server's side."));
    const Entity label = place.scene.createEntity("Shop Text", place.service(ServiceKind::PlayerScreen));
    place.scene.set(label, Transform{});
    place.scene.set(label, Text{});
    place.scene.set(label, Scripts{{AttachedScript{
                               place.script("scripts/shop_text.luau", guide("-- A client script on a Text in Player Screen")), {}}}});
    const Entity loading = place.scene.createEntity("Loading", place.service(ServiceKind::LoadsFirst));
    place.scene.set(loading, Transform{});
    place.scene.set(loading, Text{});
    place.scene.set(loading, Scripts{{AttachedScript{
                                 place.script("scripts/loading.luau", guide("-- A client script on a Text in Loads First.")), {}}}});
    auto session = place.start();
    run(*session, 2);
    session->tick(InputFrame{1, 1}); // jump: the player asks to buy
    run(*session, 3);
    CHECK(session->scene().get<Text>(session->scene().findByName("Shop Text")).text == "You cannot buy that");
    CHECK(contains(session->scene().get<Text>(session->scene().findByName("Loading")).text, "LOADING"));
    CHECK(session->state().scriptErrors == 0);
}

TEST_CASE("Teams: the guide's flag example runs (docs/teams.md)") {
    LogLines log;
    Place place;
    std::ifstream in(std::string(PX_DOCS_DIR) + "/teams.md");
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const std::size_t at = text.find("-- On a flag in the World");
    REQUIRE(at != std::string::npos);
    const std::string source = text.substr(at, text.find("```", at) - at);
    place.team("Red");
    place.team("Blue");
    const Entity hero = place.hero();
    place.scene.set(hero, BoxCollider{});
    place.scene.set(hero, KinematicBody{}); // bodies set off triggers
    const Entity flag = place.scene.createEntity("Flag");
    place.scene.set(flag, Transform{{12, 10}});
    BoxCollider trigger;
    trigger.isTrigger = true;
    place.scene.set(flag, trigger);
    place.scene.set(flag, Scripts{{AttachedScript{place.script("scripts/flag.luau", source), {}}}});
    place.scriptItem("Board", place.service(ServiceKind::PlayerScreen), R"lua(
        local B = {}
        function B:Start() Events.onServer("points", function(text) print("board " .. text) end) end
        return B
    )lua");
    auto session = place.start();
    run(*session, 4);
    CHECK(log.has("board Red 1"));
    CHECK(session->state().scriptErrors == 0);
}
