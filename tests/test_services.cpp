#include <doctest.h>

#include "px/core/Log.hpp"
#include "px/editor/EditorProject.hpp"
#include "px/editor/Library.hpp"
#include "px/editor/SceneDocument.hpp"
#include "px/net/Replication.hpp"
#include "px/project/Prefab.hpp"
#include "px/project/SceneFormat.hpp"
#include "px/runtime/GameSession.hpp"
#include "px/scene/ComponentInfo.hpp"
#include "px/scene/Services.hpp"
#include "px/scripting/ScriptLibrary.hpp"
#include "px/scripting/ScriptSystem.hpp"

#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

// The game tree (docs/game-structure.md): services, module scripts and require,
// what Shared and Server Vault hold while a game runs.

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
    std::vector<std::string> lines;

private:
    int m_sink = 0;
    log::Level m_level = log::Level::Info;
};

std::vector<std::string> topNames(const Scene& scene) {
    std::vector<std::string> out;
    for (const Entity e : scene.children(kNullEntity)) out.push_back(scene.get<EntityInfo>(e).name);
    return out;
}

// A game in memory with its services.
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
        const assets::AssetId id{Guid(0x5e000000u, static_cast<std::uint64_t>(nextScript++))};
        if (auto ok = library->add(id, path, source); !ok) throw std::runtime_error(ok.error().message);
        return id;
    }
    Entity entity(const std::string& name, Entity parent = kNullEntity, std::optional<assets::AssetId> behaviour = {}) {
        const Entity e = scene.createEntity(name, parent);
        if (behaviour) scene.set(e, Scripts{{AttachedScript{*behaviour, {}}}});
        return e;
    }
    Entity module(const std::string& name, assets::AssetId source, Entity parent) {
        const Entity e = scene.createEntity(name, parent);
        scene.set(e, ModuleScript{source});
        return e;
    }
    Entity service(ServiceKind kind) const { return findService(scene, kind); }
    std::unique_ptr<GameSession> start() {
        auto s = GameSession::create(project, scene, library);
        if (!s) throw std::runtime_error(s.error().message);
        return std::move(s.value());
    }
};

} // namespace

TEST_CASE("Services: every scene gets them, in order, after the World's entities") {
    Scene scene;
    scene.createEntity("Hero");
    const Entity group = scene.createEntity("Group");
    scene.createEntity("Child", group);
    CHECK(ensureServices(scene));
    CHECK(topNames(scene) == std::vector<std::string>{"Hero", "Group", "World", "Atmosphere", "Layers",
                                                      "Screen Effects", "Loads First", "Shared", "Server Scripts",
                                                      "Server Vault", "Player Screen", "Player Setup", "Audio", "Teams",
                                                      "Chat"});
    CHECK_FALSE(ensureServices(scene)); // nothing more to do
    CHECK(placeProblems(scene).empty());
    // The same ids in every scene; what each is.
    CHECK(scene.get<EntityInfo>(findService(scene, ServiceKind::Shared)).id == serviceInfo(ServiceKind::Shared).entityId);
    CHECK(serviceKindOf(scene, findService(scene, ServiceKind::ServerVault)) == ServiceKind::ServerVault);
    CHECK(serviceOf(scene, scene.findByName("Child")) == ServiceKind::World);
    CHECK(parseServiceKind("serverScripts") == ServiceKind::ServerScripts);
    CHECK_FALSE(parseServiceKind("Workspace").has_value());

    // An entity made later still comes before the services once they are put in order again,
    // a renamed service gets its name back, and the World entity keeps no children.
    scene.createEntity("Late");
    scene.get<EntityInfo>(findService(scene, ServiceKind::Audio)).name = "Sounds";
    const Entity stray = scene.createEntity("Stray", findService(scene, ServiceKind::World));
    CHECK(ensureServices(scene));
    CHECK(scene.parent(stray).isNull());
    CHECK(topNames(scene) == std::vector<std::string>{"Hero", "Group", "Stray", "Late", "World", "Atmosphere", "Layers",
                                                      "Screen Effects", "Loads First", "Shared", "Server Scripts",
                                                      "Server Vault", "Player Screen", "Player Setup", "Audio", "Teams",
                                                      "Chat"});
}

TEST_CASE("Services: what each may hold, and the rules a scene file must keep") {
    Place place;
    Scene& scene = place.scene;
    const auto script = place.script("scripts/rules.luau", "return {}");
    const Entity crate = scene.createEntity("Crate");
    scene.set(crate, Transform{});
    scene.set(crate, Sprite{});
    const Entity rules = place.entity("Rules", kNullEntity, script);
    const Entity folder = scene.createEntity("Folder");
    std::string why;
    CHECK(canHold(scene, ServiceKind::Shared, crate));
    CHECK(canHold(scene, ServiceKind::ServerVault, crate));
    CHECK_FALSE(canHold(scene, ServiceKind::ServerScripts, crate, &why));
    CHECK(contains(why, "'Crate' has a Transform"));
    CHECK(canHold(scene, ServiceKind::ServerScripts, rules));
    CHECK(canHold(scene, ServiceKind::ServerScripts, folder));
    CHECK_FALSE(canHold(scene, ServiceKind::Audio, folder, &why));
    CHECK(contains(why, "Audio holds settings"));
    CHECK_FALSE(canHold(scene, ServiceKind::Shared, place.service(ServiceKind::Audio), &why));
    CHECK(contains(why, "services stay"));
    CHECK(placeProblems(scene).empty());

    // Broken trees, each found.
    const auto problemWith = [&](std::string_view text) {
        for (const auto& p : placeProblems(scene)) {
            if (contains(p.message, text)) return true;
        }
        return false;
    };
    REQUIRE(scene.setParent(crate, place.service(ServiceKind::ServerScripts)).ok());
    CHECK(problemWith("Server Scripts holds scripts, module scripts and folders: 'Crate' has a Transform"));
    REQUIRE(scene.setParent(crate, place.service(ServiceKind::ServerVault)).ok());
    CHECK(placeProblems(scene).empty());
    REQUIRE(scene.setParent(folder, place.service(ServiceKind::Teams)).ok());
    CHECK(problemWith("Teams holds teams (an item with a Team and nothing else): 'Folder' has no Team"));
    REQUIRE(scene.setParent(folder, place.service(ServiceKind::Audio)).ok());
    CHECK(problemWith("Audio holds settings, not entities"));
    REQUIRE(scene.setParent(folder, kNullEntity).ok());
    scene.set(place.service(ServiceKind::Shared), Sprite{});
    CHECK(problemWith("the Shared service cannot have a Sprite"));
    scene.registry().remove<Sprite>(place.service(ServiceKind::Shared));
    scene.set(place.service(ServiceKind::Atmosphere), Lighting{}); // the darkness belongs there
    CHECK(placeProblems(scene).empty());
    const Entity twin = scene.createEntity("Second Chat");
    scene.set(twin, Service{"chat"});
    CHECK(problemWith("the scene has the Chat service twice"));
    scene.destroyEntity(twin);
    const Entity utils = place.module("Utils", script, place.service(ServiceKind::Shared));
    const Entity utils2 = place.module("Utils", script, place.service(ServiceKind::ServerScripts));
    CHECK(problemWith("two module scripts are called 'Utils'"));
    CHECK_FALSE(moduleScripts(scene).ok());
    scene.get<EntityInfo>(utils2).name = "Tools";
    scene.set(utils, Transform{});
    CHECK(problemWith("module script 'Utils' cannot also have a Transform"));
    scene.registry().remove<Transform>(utils);
    CHECK(placeProblems(scene).empty());
    const auto modules = moduleScripts(scene);
    REQUIRE(modules.ok());
    CHECK(modules->size() == 2);
    CHECK(modules->front().first == "Utils");

    // Which entities the world has (what is drawn): not the services nor what they hold.
    const WorldFilter world(scene);
    CHECK(world.inWorld(rules));
    CHECK_FALSE(world.inWorld(crate));
    CHECK_FALSE(world.inWorld(utils));
    CHECK_FALSE(world.inWorld(place.service(ServiceKind::World)));
}

TEST_CASE("Services: old scene files get them; files keep the rules; prefabs and pastes cannot have them") {
    const std::string version3 = R"({
        "format": "px.scene", "formatVersion": 3, "name": "Old",
        "settings": {"backgroundColor": "#102030"},
        "entities": [
            {"id": "11111111-0000-4000-8000-000000000001", "name": "Hero", "components": {"Transform": {}}},
            {"id": "11111111-0000-4000-8000-000000000002", "name": "Rules", "components": {}}
        ]})";
    auto old = project::parseScene(version3, "old.scene.json");
    REQUIRE_MESSAGE(old.ok(), (old.ok() ? "" : old.error().message));
    CHECK(topNames(old.value()) == std::vector<std::string>{"Hero", "Rules", "World", "Atmosphere", "Layers",
                                                            "Screen Effects", "Loads First", "Shared", "Server Scripts",
                                                            "Server Vault", "Player Screen", "Player Setup", "Audio",
                                                            "Teams", "Chat"});
    const std::string saved = project::serializeScene(old.value());
    CHECK(contains(saved, "\"formatVersion\": 6"));
    auto again = project::parseScene(saved, "saved.scene.json");
    REQUIRE(again.ok());
    CHECK(project::serializeScene(again.value()) == saved);

    // A Sprite in Server Scripts stops the file from loading, with the reason.
    Scene broken = again.value();
    const Entity crate = broken.createEntity("Crate", findService(broken, ServiceKind::ServerScripts));
    broken.set(crate, Transform{});
    auto refused = project::parseScene(project::serializeScene(broken), "broken.scene.json");
    REQUIRE_FALSE(refused.ok());
    CHECK(contains(refused.error().message, "Server Scripts holds scripts"));

    // Services are never copied, pasted or put in prefabs.
    const Entity shared = findService(again.value(), ServiceKind::Shared);
    const std::string copied = project::serializeEntities(again.value(), std::vector<Entity>{shared});
    Scene target;
    auto pasted = project::pasteEntities(target, copied, nullptr);
    REQUIRE_FALSE(pasted.ok());
    CHECK(contains(pasted.error().message, "services cannot be copied"));

    // Music for the Audio service, kept in the file.
    Scene withMusic = again.value();
    withMusic.settings().music = assets::AssetId{*Guid::parse("22222222-0000-4000-8000-000000000001")};
    withMusic.settings().musicVolume = 0.5f;
    auto reread = project::parseScene(project::serializeScene(withMusic), "music.scene.json");
    REQUIRE(reread.ok());
    CHECK(reread->settings().music == withMusic.settings().music);
    CHECK(reread->settings().musicVolume == doctest::Approx(0.5f));
}

TEST_CASE("Module scripts: require runs a module once and shares what it returns") {
    LogLines logs;
    Place place;
    const auto counter = place.script("scripts/counter.luau", R"lua(
        print("counter loaded")
        local Counter = { count = 0 }
        function Counter.add() Counter.count += 1; return Counter.count end
        return Counter
    )lua");
    const auto shapes = place.script("scripts/shapes.luau", R"lua(
        local Counter = require("Counter") -- modules use modules
        return { area = function(w, h) Counter.add(); return w * h end }
    )lua");
    const auto user = place.script("scripts/user.luau", R"lua(
        local Counter = require("Counter")
        local Shapes = require("Shapes")
        local U = {}
        function U:Start()
            print("area", Shapes.area(2, 3), "count", Counter.add(), require("Counter") == Counter)
        end
        return U
    )lua");
    place.module("Counter", counter, place.service(ServiceKind::Shared));
    place.module("Shapes", shapes, place.service(ServiceKind::ServerScripts));
    place.entity("A", kNullEntity, user);
    place.entity("B", kNullEntity, user);
    auto session = place.start();
    session->tick({});
    int loaded = 0;
    for (const auto& l : logs.lines) loaded += contains(l, "counter loaded") ? 1 : 0;
    CHECK(loaded == 1);
    CHECK(logs.has("[scripts/counter.luau] counter loaded")); // a module's print names the module
    CHECK(logs.has("area\t6\tcount\t2\ttrue"));
    CHECK(logs.has("area\t6\tcount\t4\ttrue")); // the second user shares the same table
    CHECK(session->state().scriptErrors == 0);
}

TEST_CASE("Module scripts: unknown names, loops, missing return values and errors inside") {
    const auto failure = [](std::string_view moduleSource, std::string_view userSource) {
        Place place;
        const auto a = place.script("scripts/a.luau", moduleSource);
        const auto b = place.script("scripts/b.luau", "return require('A')");
        place.module("A", a, place.service(ServiceKind::Shared));
        place.module("B", b, place.service(ServiceKind::ServerVault));
        place.entity("User", kNullEntity, place.script("scripts/user.luau", userSource));
        auto s = GameSession::create(place.project, place.scene, place.library);
        return s.ok() ? std::string() : s.error().message;
    };
    CHECK(contains(failure("return {}", "local X = require('Utilz') return {}"),
                   "no module script is called 'Utilz'"));
    CHECK(contains(failure("return {}", "local X = require('a') return {}"), "did you mean 'A'?"));
    CHECK(contains(failure("return require('B')", "local X = require('A') return {}"),
                   "module scripts require each other in a loop: scripts/a.luau -> scripts/b.luau -> scripts/a.luau"));
    CHECK(contains(failure("local x = 1", "local X = require('A') return {}"),
                   "module script 'A' (scripts/a.luau) must end with `return` and one value"));
    CHECK(contains(failure("return 1, 2", "local X = require('A') return {}"), "it returned 2"));
    CHECK(contains(failure("error('broken module')", "local X = require('A') return {}"),
                   "scripts/a.luau:1: broken module"));
    // An error inside a module during a callback disables only that instance.
    LogLines logs;
    Place place;
    const auto bad = place.script("scripts/bad.luau", "error('late')");
    place.module("Bad", bad, place.service(ServiceKind::Shared));
    place.entity("User", kNullEntity, place.script("scripts/user.luau", R"lua(
        local U = {}
        function U:Start() require("Bad") end
        return U
    )lua"));
    auto session = place.start();
    session->tick({});
    CHECK(session->state().scriptErrors == 1);
    CHECK(contains(session->state().lastScriptError, "scripts/bad.luau:1: late"));
}

TEST_CASE("Module scripts: Studio describes a behaviour that requires one") {
    auto library = std::make_shared<scripting::ScriptLibrary>();
    const assets::AssetId utils{Guid(1, 1)};
    const assets::AssetId coin{Guid(1, 2)};
    REQUIRE(library->add(utils, "scripts/utils.luau", "return { value = 5 }").ok());
    REQUIRE(library->add(coin, "scripts/coin.luau", R"lua(
        local Utils = require("Utils")
        return { properties = { value = Utils.value }, Start = function() end }
    )lua").ok());
    const auto without = scripting::ScriptSystem::describe(library, coin);
    REQUIRE_FALSE(without.ok());
    CHECK(contains(without.error().message, "no module script is called 'Utils'"));
    const auto with = scripting::ScriptSystem::describe(library, coin, {}, {{"Utils", utils}});
    REQUIRE_MESSAGE(with.ok(), (with.ok() ? "" : with.error().message));
    REQUIRE(with->properties.size() == 1);
    CHECK(std::get<double>(with->properties.front().second) == 5.0);
}

TEST_CASE("Services while playing: storage, server scripts, spawning copies, music, hidden from scripts") {
    LogLines logs;
    Place place;
    const auto enemyScript = place.script("scripts/enemy.luau", R"lua(
        local E = { properties = { speed = 1 } }
        function E:Start() print("enemy", self.entity.name, self.entity.position.x, self.speed) end
        return E
    )lua");
    const auto rules = place.script("scripts/rules.luau", R"lua(
        local R = {}
        function R:Start()
            print("rules start", self.entity.parent == nil, World.find("Shared") == nil, World.find("Enemy") == nil)
            local copy = World.spawn("Enemy", Vec2(40, 8))
            local secret = World.spawn("Secret", Vec2(1, 2))
            print("spawned", copy.name, copy:getChildren()[1].name, secret.name)
            print("follows its own eye", copy:get("Camera", "follow") == copy:getChildren()[1])
        end
        return R
    )lua");
    const auto worldScript = place.script("scripts/coin.luau", R"lua(
        local C = {}
        function C:Start() print("world first") end
        return C
    )lua");
    // An enemy in Shared, with a child it refers to; a secret in Server Vault.
    const Entity enemy = place.entity("Enemy", place.service(ServiceKind::Shared), enemyScript);
    place.scene.set(enemy, Transform{});
    const Entity eye = place.scene.createEntity("Eye", enemy);
    place.scene.set(eye, Transform{});
    Camera camera;
    camera.follow = place.scene.get<EntityInfo>(eye).id;
    place.scene.set(enemy, camera);
    const Entity secret = place.entity("Secret", place.service(ServiceKind::ServerVault));
    place.scene.set(secret, Transform{});
    place.entity("Game Rules", place.service(ServiceKind::ServerScripts), rules);
    place.entity("Coin", kNullEntity, worldScript); // made after the services: still starts first
    place.scene.settings().music = assets::AssetId{Guid(9, 9)};
    place.scene.settings().musicVolume = 0.4f;

    auto session = place.start();
    const Scene& live = session->scene();
    CHECK(live.findByName("Enemy").isNull()); // not in the world while the game runs
    CHECK(live.findByName("Secret").isNull());
    CHECK_FALSE(live.findByName("Game Rules").isNull());
    CHECK(session->state().music.sound == assets::AssetId{Guid(9, 9)});
    CHECK(session->state().music.volume == doctest::Approx(0.4f));
    session->tick({});
    session->tick({});
    CHECK(session->state().scriptErrors == 0);
    CHECK(logs.has("rules start\ttrue\ttrue\ttrue"));
    CHECK(logs.has("spawned\tEnemy\tEye\tSecret"));
    CHECK(logs.has("follows its own eye\ttrue"));
    CHECK(logs.has("enemy\tEnemy\t40\t1")); // the copy's script runs, at the spawn point
    // The World's scripts start before Server Scripts'.
    std::size_t worldAt = 0;
    std::size_t rulesAt = 0;
    for (std::size_t i = 0; i < logs.lines.size(); ++i) {
        if (contains(logs.lines[i], "world first")) worldAt = i;
        if (contains(logs.lines[i], "rules start")) rulesAt = i;
    }
    CHECK(worldAt < rulesAt);
    // Copies get the same ids every run.
    auto second = place.start();
    second->tick({});
    CHECK(session->scene().get<EntityInfo>(session->scene().findByName("Enemy")).id ==
          second->scene().get<EntityInfo>(second->scene().findByName("Enemy")).id);

    // Server Scripts' contents are not in what players are sent.
    Scene prepared = place.scene;
    (void)takeStorage(prepared);
    net::NetIdMap ids;
    const net::WorldState world = net::captureWorld(prepared, ids, 0);
    bool sendsRules = false;
    bool sendsShared = false;
    for (const auto& e : world.entities) {
        sendsRules = sendsRules || e.name == "Game Rules";
        sendsShared = sendsShared || e.name == "Enemy";
    }
    CHECK_FALSE(sendsRules);
    CHECK_FALSE(sendsShared);
}

TEST_CASE("Services: scenes without them play as before") {
    Scene scene;
    const Entity hero = scene.createEntity("Hero");
    scene.set(hero, Transform{});
    project::ProjectManifest project;
    auto session = GameSession::create(project, scene, std::make_shared<scripting::ScriptLibrary>());
    REQUIRE(session.ok());
    CHECK(session.value()->scene().entityCount() == 1);
    CHECK(takeStorage(scene).objects.empty());
}

namespace {

class TempDir {
public:
    TempDir() : m_path(std::filesystem::temp_directory_path() / ("px-services-" + Guid::generate().toString())) {
        std::filesystem::create_directories(m_path);
    }
    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(m_path, ec);
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;
    [[nodiscard]] const std::filesystem::path& path() const { return m_path; }

private:
    std::filesystem::path m_path;
};

template <class T>
T must(Result<T> r) {
    if (!r) throw std::runtime_error(r.error().message);
    return std::move(r.value());
}

} // namespace

TEST_CASE("Services in Studio: they stay put, and each holds only what it may") {
    Scene start;
    ensureServices(start);
    editor::SceneDocument doc(assets::AssetId{Guid(7, 7)}, start);
    const auto service = [&](ServiceKind kind) { return findService(doc.scene(), kind); };
    const Entity crate = doc.createEntity(editor::EntityPreset::SolidBlock, "Crate", kNullEntity, {16, 16});
    CHECK(serviceOf(doc.scene(), crate) == ServiceKind::World);

    // Services are never deleted, renamed, moved, copied or given components.
    doc.setSelection({service(ServiceKind::Shared), crate});
    CHECK(doc.copySelection().find("\"Service\"") == std::string::npos);
    doc.deleteSelection();
    CHECK_FALSE(service(ServiceKind::Shared).isNull());
    CHECK(doc.scene().findByName("Crate").isNull());
    doc.undo();
    const Entity crateAgain = doc.scene().findByName("Crate");
    doc.rename(service(ServiceKind::Audio), "Sounds");
    CHECK(doc.scene().get<EntityInfo>(service(ServiceKind::Audio)).name == "Audio");
    CHECK_FALSE(doc.setParent(service(ServiceKind::Teams), service(ServiceKind::Shared)).ok());
    CHECK_FALSE(doc.addComponent(service(ServiceKind::Shared), *findComponentType("Sprite")).ok());
    CHECK(doc.addComponent(service(ServiceKind::Atmosphere), *findComponentType("Lighting")).ok());
    CHECK_FALSE(doc.removeComponent(service(ServiceKind::Atmosphere), *findComponentType("Service")).ok());

    // Moving between services: objects into Shared and Server Vault, not Server Scripts.
    const auto refused = doc.setParent(crateAgain, service(ServiceKind::ServerScripts));
    REQUIRE_FALSE(refused.ok());
    CHECK(contains(refused.error().message, "Server Scripts holds scripts"));
    REQUIRE(doc.setParent(crateAgain, service(ServiceKind::ServerVault)).ok());
    CHECK(serviceOf(doc.scene(), crateAgain) == ServiceKind::ServerVault);
    REQUIRE(doc.setParent(crateAgain, service(ServiceKind::World)).ok()); // into the World: the top level
    CHECK(doc.scene().parent(crateAgain).isNull());
    CHECK_FALSE(doc.setParent(crateAgain, service(ServiceKind::Chat)).ok());

    // Scripts and module scripts as items of the tree.
    const assets::AssetId rulesScript{Guid(8, 1)};
    const assets::AssetId utilsScript{Guid(8, 2)};
    const Entity rules = doc.createScriptItem(rulesScript, "Game Rules", service(ServiceKind::ServerScripts), false);
    const Entity utils = doc.createScriptItem(utilsScript, "Utils", service(ServiceKind::Shared), true);
    REQUIRE_FALSE(rules.isNull());
    REQUIRE_FALSE(utils.isNull());
    CHECK(doc.createScriptItem(utilsScript, "Nope", service(ServiceKind::Audio), true).isNull());
    CHECK(doc.createScriptItem(utilsScript, "Utils", service(ServiceKind::ServerVault), true) != utils);
    CHECK(doc.scene().get<EntityInfo>(doc.primarySelection()).name == "Utils 2"); // module names stay unique
    CHECK_FALSE(doc.addComponent(utils, *findComponentType("Transform")).ok());
    CHECK_FALSE(doc.addComponent(rules, *findComponentType("Sprite")).ok());
    CHECK(doc.attachScript(rules, rulesScript).ok());
    CHECK_FALSE(doc.attachScript(utils, rulesScript).ok());
    // Something asked for in a service that cannot hold it goes into the World.
    const Entity sprite = doc.createEntity(editor::EntityPreset::Sprite, "Picture", service(ServiceKind::ServerScripts));
    CHECK(doc.scene().parent(sprite).isNull());
    // Pasting objects into Server Scripts is refused, into Shared fine.
    doc.select(crateAgain);
    const std::string copied = doc.copySelection();
    CHECK_FALSE(doc.paste(copied, nullptr, service(ServiceKind::ServerScripts)).ok());
    CHECK(doc.paste(copied, nullptr, service(ServiceKind::Shared)).ok());
    CHECK(placeProblems(doc.scene()).empty()); // (the picture has no image yet: that is its own problem)
}

TEST_CASE("Services in Studio: rules from the Toolbox go into Server Scripts; modules are checked as modules") {
    TempDir temp;
    auto project = must(editor::EditorProject::create(temp.path() / "p", "P"));
    editor::SceneDocument doc(project->manifest().startScene, must(project->loadScene(project->manifest().startScene)));
    const auto library = must(editor::Library::load(std::filesystem::path(PX_LIBRARY_DIR)));
    std::size_t rulesIndex = 0;
    for (std::size_t i = 0; i < library.manifest().objects.size(); ++i) {
        if (library.manifest().objects[i].name == "Collect-All Rules") rulesIndex = i;
    }
    const auto inserted = must(editor::insertLibraryObject(*project, doc, library, rulesIndex, {0, 0}));
    REQUIRE(inserted.size() == 1);
    CHECK(serviceOf(doc.scene(), inserted.front()) == ServiceKind::ServerScripts);
    // The Darkness object becomes the Atmosphere's darkness.
    std::size_t darknessIndex = 0;
    for (std::size_t i = 0; i < library.manifest().objects.size(); ++i) {
        if (library.manifest().objects[i].name == "Darkness") darknessIndex = i;
    }
    const auto dark = must(editor::insertLibraryObject(*project, doc, library, darknessIndex, {0, 0}));
    REQUIRE(dark.size() == 1);
    CHECK(dark.front() == findService(doc.scene(), ServiceKind::Atmosphere));
    CHECK(doc.scene().tryGet<Lighting>(dark.front()) != nullptr);
    CHECK(doc.scene().findByName("Darkness").isNull());

    // A module script made from its template, and a behaviour that requires it.
    const auto utils = must(project->createScript("Utils", editor::ScriptTemplate::Module));
    const auto user = must(project->createScript("User"));
    project->setScriptBuffer(user, "local Utils = require(\"Utils\")\nreturn { properties = { n = #Utils.greet(\"a\") } }\n");
    const Entity item = doc.createScriptItem(utils, "Utils", findService(doc.scene(), ServiceKind::Shared), true);
    REQUIRE_FALSE(item.isNull());
    const editor::ScriptInfo* before = project->scriptInfo(user);
    REQUIRE(before != nullptr);
    CHECK(contains(before->error, "no module script is called 'Utils'")); // the project does not know the scene's yet
    project->setModules(must(moduleScripts(doc.scene())));
    const editor::ScriptInfo* info = project->scriptInfo(user);
    REQUIRE(info != nullptr);
    CHECK_MESSAGE(info->error.empty(), info->error);
    REQUIRE(info->behaviour.properties.size() == 1);
    CHECK(std::get<double>(info->behaviour.properties.front().second) == 8.0); // #"Hello, a"
    const editor::ScriptInfo* moduleInfo = project->scriptInfo(utils);
    REQUIRE(moduleInfo != nullptr);
    CHECK(moduleInfo->module);
    CHECK_MESSAGE(moduleInfo->error.empty(), moduleInfo->error);
    project->setScriptBuffer(utils, "local x = 1\n");
    const editor::ScriptInfo* broken = project->scriptInfo(utils);
    REQUIRE(broken != nullptr);
    CHECK(contains(broken->error, "must end with `return` and one value"));
}

TEST_CASE("Module scripts: the guide's example runs") {
    // docs/game-structure.md#module-scripts-and-require
    LogLines logs;
    Place place;
    const auto maths = place.script("scripts/maths.luau", R"lua(
        local Maths = {}
        function Maths.clamp(value, low, high)
            return math.max(low, math.min(high, value))
        end
        function Maths.distance(a, b)
            return vector.magnitude(a - b)
        end
        return Maths
    )lua");
    const auto speed = place.script("scripts/speed.luau", R"lua(
        local Maths = require("Maths")
        local Speed = { properties = { speed = 80 } }
        function Speed:Tick(dt)
            self.speed = Maths.clamp(self.speed + 10 * dt, 0, 200)
        end
        function Speed:Start()
            print("distance", Maths.distance(Vec2(0, 0), Vec2(3, 4)), "clamped", Maths.clamp(500, 0, 200))
        end
        return Speed
    )lua");
    place.module("Maths", maths, place.service(ServiceKind::Shared));
    place.entity("Runner", kNullEntity, speed);
    auto session = place.start();
    for (int i = 0; i < 10; ++i) session->tick({});
    CHECK(session->state().scriptErrors == 0);
    CHECK(logs.has("distance\t5\tclamped\t200"));
}

TEST_CASE("Services: scripts change the darkness through World.atmosphere, and nothing else of it") {
    LogLines logs;
    Place place;
    place.scene.set(place.service(ServiceKind::Atmosphere), Lighting{});
    place.entity("Sky", kNullEntity, place.script("scripts/sky.luau", R"lua(
        local Sky = {}
        function Sky:Start()
            local air = World.atmosphere()
            print("atmosphere", air.name, air.parent == nil)
            air:set("Lighting", "ambient", "#202040")
            print("destroy", pcall(function() air:destroy() end))
            print("sprite", pcall(function() air:addComponent("Sprite") end))
            print("move", pcall(function() self.entity:setParent(air) end))
        end
        return Sky
    )lua"));
    auto session = place.start();
    session->tick({});
    const Entity air = findService(session->scene(), ServiceKind::Atmosphere);
    REQUIRE_FALSE(air.isNull());
    CHECK(session->scene().get<Lighting>(air).ambient == Color{0x20, 0x20, 0x40, 0xff});
    CHECK(logs.has("atmosphere\tAtmosphere\ttrue"));
    CHECK(logs.has("destroy\tfalse"));
    CHECK(logs.has("services cannot be destroyed"));
    CHECK(logs.has("the Atmosphere has only its darkness"));
    CHECK(logs.has("services stay where they are"));
    CHECK(session->state().scriptErrors == 0);
}

TEST_CASE("Client services: what Player Screen, Player Setup, Loads First and Teams hold") {
    Place place;
    Scene& scene = place.scene;
    CHECK(isClientService(ServiceKind::PlayerScreen));
    CHECK(isClientService(ServiceKind::PlayerSetup));
    CHECK(isClientService(ServiceKind::LoadsFirst));
    CHECK_FALSE(isClientService(ServiceKind::Shared));
    CHECK(isServerOnly(ServiceKind::ServerScripts));
    CHECK(isServerOnly(ServiceKind::ServerVault));
    CHECK_FALSE(isServerOnly(ServiceKind::Shared));
    CHECK(parseServiceKind("playerScreen") == ServiceKind::PlayerScreen);
    CHECK(serviceInfo(ServiceKind::LoadsFirst).label == "Loads First");

    // Screen items, scripts and folders go on the player's screen; sprites do not.
    const Entity label = scene.createEntity("Coins");
    scene.set(label, Transform{});
    scene.set(label, Text{});
    const Entity bar = scene.createEntity("Health");
    scene.set(bar, Transform{});
    scene.set(bar, Bar{});
    const Entity crate = scene.createEntity("Crate");
    scene.set(crate, Transform{});
    scene.set(crate, Sprite{});
    const Entity folder = scene.createEntity("Folder");
    std::string why;
    CHECK(canHold(scene, ServiceKind::PlayerScreen, label));
    CHECK(canHold(scene, ServiceKind::LoadsFirst, bar));
    CHECK(canHold(scene, ServiceKind::PlayerScreen, folder));
    CHECK_FALSE(canHold(scene, ServiceKind::PlayerScreen, crate, &why));
    CHECK(why == "Player Screen holds screen items (texts, panels, bars, buttons), scripts and folders: 'Crate' has "
                 "a Sprite");
    CHECK_FALSE(canHold(scene, ServiceKind::PlayerSetup, label, &why));
    CHECK(why == "Player Setup holds client scripts, module scripts and folders: 'Coins' has a Transform");
    CHECK(canHold(scene, ServiceKind::PlayerSetup, folder));

    // Teams take teams only, with nothing inside, and teams go nowhere else.
    const Entity red = scene.createEntity("Red");
    scene.set(red, Team{});
    CHECK(canHold(scene, ServiceKind::Teams, red));
    CHECK_FALSE(canHold(scene, ServiceKind::Teams, folder, &why));
    CHECK(why == "Teams holds teams (an item with a Team and nothing else): 'Folder' has no Team");
    CHECK_FALSE(canHold(scene, ServiceKind::World, red, &why));
    CHECK(why == "'Red' is a team: teams go in Teams");
    const auto problemWith = [&](std::string_view text) {
        for (const auto& p : placeProblems(scene)) {
            if (p.message == text) return true;
        }
        return false;
    };
    CHECK(problemWith("'Red' has a Team: teams go in Teams"));
    REQUIRE(scene.setParent(red, place.service(ServiceKind::Teams)).ok());
    CHECK_FALSE(problemWith("'Red' has a Team: teams go in Teams"));
    const Entity twin = scene.createEntity("Red", place.service(ServiceKind::Teams));
    scene.set(twin, Team{});
    CHECK(problemWith("two teams are called 'Red'; rename one"));
    scene.get<EntityInfo>(twin).name = "Blue";
    scene.get<Team>(twin).autoAssign = false;
    REQUIRE(scene.setParent(label, place.service(ServiceKind::PlayerScreen)).ok());
    REQUIRE(scene.setParent(bar, place.service(ServiceKind::LoadsFirst)).ok());
    REQUIRE(scene.setParent(folder, place.service(ServiceKind::PlayerSetup)).ok());
    CHECK(placeProblems(scene).empty());
    REQUIRE(scene.setParent(crate, place.service(ServiceKind::PlayerScreen)).ok());
    CHECK(problemWith("Player Screen holds screen items (texts, panels, bars, buttons), scripts and folders: 'Crate' "
                      "has a Sprite"));
    scene.destroyEntity(crate);

    // The teams, in order, and who a new player joins.
    const auto list = teams(scene);
    REQUIRE(list.size() == 2);
    CHECK(list[0].name == "Red");
    CHECK(list[1].name == "Blue");
    CHECK_FALSE(list[1].autoAssign);
    CHECK(pickTeam(list, {3, 0}) == "Red"); // Blue does not take players by itself
    scene.get<Team>(twin).autoAssign = true;
    CHECK(pickTeam(teams(scene), {3, 0}) == "Blue");
    CHECK(pickTeam(teams(scene), {1, 1}) == "Red"); // a tie goes to the first
    CHECK(pickTeam({}, {}).empty());

    // Which service each entity is in; what is drawn as well as the world.
    const ServiceIndex index(scene);
    CHECK(index.serviceOf(label) == ServiceKind::PlayerScreen);
    CHECK(index.inside(label, ServiceKind::PlayerScreen));
    CHECK(index.isService(place.service(ServiceKind::PlayerScreen)));
    CHECK_FALSE(index.inside(place.service(ServiceKind::PlayerScreen), ServiceKind::PlayerScreen));
    const Entity hero = scene.createEntity("Hero");
    CHECK(index.serviceOf(red) == ServiceKind::Teams);
    CHECK_FALSE(WorldFilter(scene).inWorld(label));
    CHECK(WorldFilter(scene, ScreenItems::PlayerScreen).inWorld(label));
    CHECK_FALSE(WorldFilter(scene, ScreenItems::PlayerScreen).inWorld(bar));
    CHECK(WorldFilter(scene, ScreenItems::LoadingScreen).inWorld(bar));
    CHECK_FALSE(WorldFilter(scene, ScreenItems::LoadingScreen).inWorld(label));
    CHECK_FALSE(WorldFilter(scene, ScreenItems::PlayerScreen).inWorld(place.service(ServiceKind::PlayerScreen)));
    CHECK(WorldFilter(scene, ScreenItems::PlayerScreen).inWorld(hero));
    CHECK(ServiceIndex(scene).serviceOf(hero) == ServiceKind::World);

    // Module scripts each side can require.
    const auto source = place.script("m.luau", "return {}");
    place.module("Both", source, place.service(ServiceKind::Shared));
    place.module("ServerOnly", source, place.service(ServiceKind::ServerScripts));
    place.module("ClientOnly", source, place.service(ServiceKind::PlayerSetup));
    const auto names = [&](ModuleScope scope) {
        std::vector<std::string> out;
        const auto table = moduleScripts(scene, scope);
        for (const auto& [name, id] : table.value()) out.push_back(name);
        return out;
    };
    CHECK(names(ModuleScope::All) == std::vector<std::string>{"Both", "ServerOnly", "ClientOnly"});
    CHECK(names(ModuleScope::Server) == std::vector<std::string>{"Both", "ServerOnly"});
    CHECK(names(ModuleScope::Client) == std::vector<std::string>{"Both", "ClientOnly"});

    // The file keeps all of it.
    ensureServices(scene); // puts Hero before the services, as reading a file does
    const std::string saved = project::serializeScene(scene);
    auto loaded = project::parseScene(saved, "teams.scene.json");
    REQUIRE_MESSAGE(loaded.ok(), (loaded.ok() ? "" : loaded.error().message));
    CHECK(project::serializeScene(loaded.value()) == saved);
    CHECK(teams(loaded.value()).size() == 2);
}

TEST_CASE("Client services in Studio: new items, teams and client scripts go where they belong") {
    Place place;
    editor::SceneDocument doc(assets::AssetId{Guid(1, 2)}, std::move(place.scene));
    const Scene& scene = doc.scene();
    const Entity screen = findService(scene, ServiceKind::PlayerScreen);
    const Entity text = doc.createEntity(editor::EntityPreset::Text, {}, screen, {500.0f, 300.0f});
    REQUIRE_FALSE(text.isNull());
    CHECK(scene.get<Text>(text).screen);
    CHECK(scene.get<Transform>(text).position == Vec2{8.0f, 8.0f});
    const Entity button = doc.createEntity(editor::EntityPreset::Button, {}, screen);
    CHECK(scene.tryGet<Button>(button) != nullptr);
    // A team goes into Teams wherever it was asked for, named after a free colour.
    const Entity first = doc.createEntity(editor::EntityPreset::Team);
    const Entity second = doc.createEntity(editor::EntityPreset::Team, {}, screen);
    CHECK(scene.parent(first) == findService(scene, ServiceKind::Teams));
    CHECK(scene.parent(second) == findService(scene, ServiceKind::Teams));
    CHECK(scene.get<EntityInfo>(first).name == "Red");
    CHECK(scene.get<EntityInfo>(second).name == "Blue");
    CHECK(scene.get<Team>(second).color == Color{70, 130, 235, 255});
    CHECK(placeProblems(scene).empty());
    // Sprites cannot be moved onto the player's screen, nor added there; teams are made only in Teams.
    const Entity sprite = doc.createEntity(editor::EntityPreset::Sprite);
    CHECK_FALSE(doc.setParent(sprite, screen).ok());
    CHECK_FALSE(doc.canAddComponent(text, *findComponentType("Sprite")).ok());
    CHECK(doc.canAddComponent(text, *findComponentType("Tags")).ok());
    CHECK_FALSE(doc.canAddComponent(sprite, *findComponentType("Team")).ok());
    CHECK_FALSE(doc.canAddComponent(first, *findComponentType("Transform")).ok());
    const Entity setup = findService(scene, ServiceKind::PlayerSetup);
    const Entity folder = doc.createEntity(editor::EntityPreset::Group, {}, setup);
    CHECK(scene.parent(folder) == setup);
    CHECK_FALSE(doc.canAddComponent(folder, *findComponentType("Transform")).ok());
    CHECK(doc.canAddComponent(folder, *findComponentType("Scripts")).ok());
}

TEST_CASE("Editor: whatever is added, taken away or grouped, the game tree can hold it") {
    // A level with a thing its service does not take is not saved (it would not load again), so no button may make one.
    Place place;
    editor::SceneDocument doc(assets::AssetId{Guid(1, 2)}, std::move(place.scene));
    const Scene& scene = doc.scene();
    for (std::size_t kind = 0; kind < kServiceCount; ++kind) {
        const auto where = static_cast<ServiceKind>(kind);
        const Entity service = findService(scene, where);
        REQUIRE_FALSE(service.isNull());
        for (int preset = 0; preset <= static_cast<int>(editor::EntityPreset::ScreenShader); ++preset) {
            const Entity e = doc.createEntity(static_cast<editor::EntityPreset>(preset), {}, service);
            if (serviceOf(scene, e) != where) doc.undo(); // it went where it belongs, and there is one there already
        }
    }
    REQUIRE(placeProblems(scene).empty());

    int added = 0;
    int removed = 0;
    int grouped = 0;
    const std::vector<Entity> all = scene.entities();
    for (const Entity e : all) {
        CAPTURE(scene.get<EntityInfo>(e).name);
        CAPTURE(serviceInfo(serviceOf(scene, e)).label);
        for (const ComponentInfo& c : componentTypes()) {
            CAPTURE(c.name);
            if (c.has(scene, e)) {
                if (!doc.removeComponent(e, c)) continue;
                ++removed;
            } else {
                // Properties lists only what can be added.
                if (!doc.canAddComponent(e, c)) continue;
                CHECK(doc.addComponent(e, c).ok());
                ++added;
            }
            const auto problems = placeProblems(scene);
            CHECK_MESSAGE(problems.empty(), (problems.empty() ? std::string() : problems.front().message));
            doc.undo();
        }
        doc.setSelection({e});
        if (doc.groupSelection()) {
            ++grouped;
            const auto problems = placeProblems(scene);
            CHECK_MESSAGE(problems.empty(), (problems.empty() ? std::string() : problems.front().message));
            doc.undo();
        }
    }
    // (Most of it can be done.)
    CHECK(added > 1000);
    CHECK(removed > 50);
    CHECK(grouped > 40);

    // What cannot says why.
    const Entity layer = scene.children(findService(scene, ServiceKind::Layers)).front();
    doc.setSelection({layer});
    const auto group = doc.groupSelection();
    REQUIRE_FALSE(group.ok());
    CHECK(group.error().message == "No group can be made there: Layers holds layers (an item with a Layer and nothing "
                                   "else): 'Group' has no Layer");
    const auto kept = doc.removeComponent(layer, *findComponentType("Layer"));
    REQUIRE_FALSE(kept.ok());
    CHECK(kept.error().message.starts_with("Layer stays (delete the whole thing instead): Layers holds layers"));
    CHECK_FALSE(doc.canAddComponent(layer, *findComponentType("Sprite")).ok());
}
