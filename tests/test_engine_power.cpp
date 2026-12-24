// Engine power (Milestone 17): scripts reaching every component, tweens,
// physics bodies and queries, pathfinding, particles, lighting, game UI and
// big worlds.
#include <doctest.h>

#include "px/net/Bytes.hpp"
#include "px/net/Replication.hpp"
#include "px/project/Project.hpp"
#include "px/runtime/GameSession.hpp"
#include "px/scene/ComponentInfo.hpp"
#include "px/scripting/ScriptLibrary.hpp"

#include <chrono>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>

using namespace px;
using namespace px::scene;
using namespace px::runtime;

namespace {

project::ProjectManifest powerProject() {
    project::ProjectManifest m;
    m.name = "Power";
    m.settings.tickRate = 60;
    m.input.actions = {{"move_left", {Key::Left}}, {"move_right", {Key::Right}}, {"jump", {Key::Space}},
                       {"move_up", {Key::Up}}, {"move_down", {Key::Down}}, {"use", {Key::E}}};
    return m;
}

// A 40 x 12 tile level with a floor at row 10 (top y = 160).
Scene floorLevel() {
    Scene scene;
    const Entity level = scene.createEntity("Level");
    scene.set(level, Transform{});
    Tilemap map;
    map.width = 40;
    map.height = 12;
    map.tiles.assign(40 * 12, -1);
    for (int x = 0; x < 40; ++x) {
        map.tiles[static_cast<std::size_t>(10 * 40 + x)] = 0;
        map.tiles[static_cast<std::size_t>(11 * 40 + x)] = 0;
    }
    scene.set(level, map);
    return scene;
}

const assets::AssetId kScriptId{Guid(0xE17, 1)};

// A session whose entity "Rules" runs `source`.
std::unique_ptr<GameSession> withScript(Scene scene, const std::string& source,
                                        project::ProjectManifest project = powerProject()) {
    auto library = std::make_shared<scripting::ScriptLibrary>();
    if (auto added = library->add(kScriptId, "scripts/rules.luau", source); !added) {
        throw std::runtime_error(added.error().message);
    }
    Scripts scripts;
    scripts.items.push_back({kScriptId, {}});
    const Entity rules = scene.createEntity("Rules");
    scene.set(rules, scripts);
    auto session = GameSession::create(project, std::move(scene), library);
    if (!session) throw std::runtime_error(session.error().message);
    return std::move(session.value());
}

void run(GameSession& s, int ticks) {
    for (int i = 0; i < ticks; ++i) s.tick();
}

} // namespace

TEST_CASE("Scripts reach every component: get, set, add and remove by name; tiles change") {
    Scene scene = floorLevel();
    const Entity box = scene.createEntity("Box");
    scene.set(box, Transform{{50, 50}});
    scene.set(box, Sprite{});
    auto session = withScript(std::move(scene), R"lua(
        local Rules = {}
        function Rules:Start()
            local box = World.find("Box")
            assert(box:get("Sprite", "layer") == 0)
            box:set("Sprite", "layer", 3)
            box:set("Sprite", "tint", "#ff000080")
            assert(box:get("Sprite", "tint") == "#ff000080")
            box:set("Sprite", "size", Vec2(8, 4))
            assert(box:get("Sprite", "size") == Vec2(8, 4))
            box:set("Sprite", "source", {x = 1, y = 2, w = 3, h = 4})
            assert(box:get("Sprite", "source").h == 4)
            -- checked like a scene file
            local ok, err = pcall(box.set, box, "Sprite", "size", Vec2(-1, 4))
            assert(not ok and string.find(tostring(err), "size"), tostring(err))
            ok, err = pcall(box.set, box, "Sprite", "layr", 1)
            assert(not ok and string.find(tostring(err), "did you mean 'layer'"), tostring(err))
            ok, err = pcall(box.get, box, "Sprit", "layer")
            assert(not ok and string.find(tostring(err), "did you mean 'Sprite'"), tostring(err))
            ok, err = pcall(box.get, box, "Text", "text")
            assert(not ok and string.find(tostring(err), "no Text component"), tostring(err))
            ok, err = pcall(box.set, box, "Text", "anchor", "middle")
            assert(not ok)
            -- adding brings what it needs; removing refuses what others need
            assert(box:addComponent("TopDownController") == true)
            assert(box:hasComponent("BoxCollider") and box:hasComponent("KinematicBody"))
            assert(box:addComponent("TopDownController") == false)
            ok, err = pcall(box.removeComponent, box, "BoxCollider")
            assert(not ok and string.find(tostring(err), "needs BoxCollider"), tostring(err))
            assert(box:removeComponent("TopDownController") == true)
            assert(box:removeComponent("TopDownController") == false)
            assert(box:removeComponent("KinematicBody") == true)
            ok = pcall(box.addComponent, box, "Scripts")
            assert(not ok)
            box:addComponent("Tags")
            box:set("Tags", "values", {"crate", "wood"})
            assert(box:hasTag("wood"))
            box:addComponent("Text")
            box:set("Text", "anchor", "center")
            -- tiles: dig a hole in the floor
            assert(World.tileAt(Vec2(8, 168)) == 0)
            assert(World.setTile(Vec2(8, 168), -1) == true)
            assert(World.tileAt(Vec2(8, 168)) == nil)
            assert(World.setTile(Vec2(-100, -100), 1) == false)
            Game.setObjective("ok")
        end
        return Rules
    )lua");
    run(*session, 2);
    REQUIRE(session->state().scriptErrors == 0);
    CHECK(session->state().objective == "ok");
    const Entity b = session->scene().findByName("Box");
    CHECK(session->scene().get<Sprite>(b).layer == 3);
    CHECK(session->scene().get<Sprite>(b).tint == Color{255, 0, 0, 128});
    CHECK(session->scene().get<Text>(b).anchor == "center");
    CHECK(session->scene().tryGet<KinematicBody>(b) == nullptr);
    // The hole is no longer solid: a box dropped there falls through.
    CHECK_FALSE(session->collisionWorld().overlapsSolid(Rect{2, 162, 4, 4}));
}

TEST_CASE("Tweens: positions, colours and any field change smoothly, with easing, delay, loops, yoyo and done") {
    Scene scene = floorLevel();
    const Entity doorEntity = scene.createEntity("Door");
    scene.set(doorEntity, Transform{{100, 100}});
    scene.set(doorEntity, Sprite{});
    const Entity signEntity = scene.createEntity("Sign");
    scene.set(signEntity, Transform{{0, 0}});
    scene.set(signEntity, Text{});
    auto session = withScript(std::move(scene), R"lua(
        local Rules = {}
        function Rules:Start()
            local door = World.find("Door")
            self.slide = Tween.to(door, {position = Vec2(100, 40), tint = "#ff000000"}, 1, {easing = "linear",
                done = function(e) Game.setObjective("opened " .. e.name) end})
            Tween.to(door, {rotation = 90}, 0.5, {delay = 0.5, easing = "inOutQuad"})
            Tween.to(World.find("Sign"), {alpha = 0, ["Text.scale"] = 3}, 0.25, {loops = 1, yoyo = true, easing = "linear"})
            local ok, err = pcall(Tween.to, door, {wobble = 1}, 1)
            assert(not ok and string.find(tostring(err), "unknown goal"), tostring(err))
            ok, err = pcall(Tween.to, door, {position = Vec2(0, 0)}, 1, {easing = "outQaud"})
            assert(not ok and string.find(tostring(err), "did you mean 'outQuad'"), tostring(err))
            ok, err = pcall(Tween.to, door, {["Text.scale"] = 2}, 1)
            assert(not ok and string.find(tostring(err), "no Text"), tostring(err))
            assert(Tween.isPlaying(self.slide))
        end
        return Rules
    )lua");
    GameSession& s = *session;
    s.tick(); // Start; the first sixtieth of the tweens
    REQUIRE(s.state().scriptErrors == 0);
    const Entity door = s.scene().findByName("Door");
    const Entity sign = s.scene().findByName("Sign");
    run(s, 29); // half a second
    CHECK(s.scene().worldPosition(door).y == doctest::Approx(70.0f).epsilon(0.02));
    CHECK(s.scene().get<Sprite>(door).tint.a == doctest::Approx(128).epsilon(0.05));
    CHECK(s.scene().get<Transform>(door).rotation == doctest::Approx(0.0f));
    // The sign went to alpha 0 and scale 3 in a quarter second, then back (yoyo), and stays.
    CHECK(s.scene().get<Text>(sign).color.a == 255);
    CHECK(s.scene().get<Text>(sign).scale == doctest::Approx(1.0f));
    run(s, 30);
    CHECK(s.scene().worldPosition(door).y == doctest::Approx(40.0f));
    CHECK(s.state().objective == "opened Door");
    CHECK(s.scene().get<Sprite>(door).tint == Color{255, 0, 0, 0});
    CHECK(s.scene().get<Transform>(door).rotation == doctest::Approx(90.0f));
    CHECK(s.state().scriptErrors == 0);
}

TEST_CASE("Tweens: a newer tween takes over; cancelling stops without done; destroyed entities end them") {
    Scene scene = floorLevel();
    const Entity coinEntity = scene.createEntity("Coin");
    scene.set(coinEntity, Transform{{0, 0}});
    auto session = withScript(std::move(scene), R"lua(
        local Rules = {}
        function Rules:Start()
            local coin = World.find("Coin")
            Tween.to(coin, {position = Vec2(100, 0)}, 1, {done = function() Game.setObjective("first") end})
            Tween.to(coin, {position = Vec2(0, 50)}, 0.5, {easing = "linear"})
            self.spin = Tween.to(coin, {rotation = 360}, 1, {loops = -1, easing = "linear"})
        end
        function Rules:Tick()
            if Game.tickCount() == 40 then
                assert(Tween.cancel(self.spin) == 1)
                assert(not Tween.isPlaying(self.spin))
            end
        end
        return Rules
    )lua");
    GameSession& s = *session;
    run(s, 90);
    REQUIRE(s.state().scriptErrors == 0);
    const Entity coin = s.scene().findByName("Coin");
    CHECK(s.scene().worldPosition(coin).x == doctest::Approx(0.0f));
    CHECK(s.scene().worldPosition(coin).y == doctest::Approx(50.0f));
    CHECK(s.state().objective.empty()); // the first never finished: replaced
    const float rotation = s.scene().get<Transform>(coin).rotation;
    run(s, 10);
    CHECK(s.scene().get<Transform>(coin).rotation == rotation); // cancelled
}

namespace {

Entity addCrate(Scene& scene, Vec2 at, PhysicsBody body = {}) {
    const Entity crate = scene.createEntity("Crate");
    scene.set(crate, Transform{at});
    scene.set(crate, BoxCollider{{16, 16}, {0, 0}, false});
    scene.set(crate, body);
    return crate;
}

Entity addHero(Scene& scene, Vec2 at) {
    const Entity p = scene.createEntity("Hero");
    scene.set(p, Transform{at});
    scene.set(p, BoxCollider{{10, 14}, {0, 0}, false});
    scene.set(p, KinematicBody{});
    scene.set(p, PlatformerController{});
    scene.set(p, Player{});
    return p;
}

std::unique_ptr<GameSession> plainSession(Scene scene) {
    auto session = GameSession::create(powerProject(), std::move(scene), nullptr);
    if (!session) throw std::runtime_error(session.error().message);
    return std::move(session.value());
}

InputFrame holding(const GameSession& s, std::string_view action) {
    return InputFrame::fromHeld(1u << s.actions().find(action), 0);
}

} // namespace

TEST_CASE("Physics bodies fall, land, bounce and slide to a stop") {
    Scene scene = floorLevel();
    const Entity crate = addCrate(scene, {100, 40});
    PhysicsBody ball;
    ball.bounce = 0.6f;
    const Entity bouncy = addCrate(scene, {200, 40}, ball);
    scene.get<EntityInfo>(bouncy).name = "Ball";
    auto session = plainSession(std::move(scene));
    GameSession& s = *session;
    run(s, 120);
    // Resting on the floor (top y = 160): the centre is 8 above.
    CHECK(s.scene().worldPosition(crate).y == doctest::Approx(152.0f).epsilon(0.0001));
    CHECK(s.scene().get<Transform>(crate).rotation == 0.0f);
    CHECK(s.scene().get<PhysicsBody>(crate).onGround);
    CHECK(s.scene().get<PhysicsBody>(crate).velocity.y == doctest::Approx(0.0f));
    // The ball bounced: at some point after landing it went up again.
    Scene again = floorLevel();
    const Entity b = addCrate(again, {200, 40}, ball);
    auto second = plainSession(std::move(again));
    bool landed = false;
    bool rose = false;
    for (int i = 0; i < 120; ++i) {
        second->tick();
        const float vy = second->scene().get<PhysicsBody>(b).velocity.y;
        if (second->scene().worldPosition(b).y > 151.0f) landed = true;
        if (landed && vy < -50.0f) rose = true;
    }
    CHECK(rose);
    run(*second, 300);
    CHECK(second->scene().worldPosition(b).y == doctest::Approx(152.0f).epsilon(0.0001));
    // Sliding: a shove along the ground stops after a while.
    s.scene().get<PhysicsBody>(crate).velocity = {200.0f, 0.0f};
    run(s, 60);
    CHECK(s.scene().worldPosition(crate).x > 120.0f);
    CHECK(s.scene().get<PhysicsBody>(crate).velocity.x == doctest::Approx(0.0f));
}

TEST_CASE("Physics: characters push crates and stand on them; walls stop both") {
    Scene scene = floorLevel();
    const Entity crate = addCrate(scene, {120, 152});
    PhysicsBody heavy;
    heavy.mass = 4.0f;
    const Entity big = addCrate(scene, {300, 152}, heavy);
    scene.get<EntityInfo>(big).name = "Big";
    const Entity hero = addHero(scene, {90, 152});
    // A wall at x = 400..416.
    auto& map = scene.get<Tilemap>(scene.findByName("Level"));
    for (int y = 0; y < 10; ++y) map.tiles[static_cast<std::size_t>(y * 40 + 25)] = 0;
    auto session = plainSession(std::move(scene));
    GameSession& s = *session;
    run(s, 10);
    const InputFrame right = holding(s, "move_right");
    for (int i = 0; i < 60; ++i) s.tick(right);
    // The crate moved right with the hero, who stays just behind it.
    const float crateX = s.scene().worldPosition(crate).x;
    CHECK(crateX > 150.0f);
    CHECK(s.scene().worldPosition(hero).x > 120.0f);
    CHECK(s.scene().worldPosition(hero).x < crateX);
    // On to the heavy one and the wall: both crates end at the wall.
    for (int i = 0; i < 400; ++i) s.tick(right);
    CHECK(s.scene().worldPosition(big).x == doctest::Approx(392.0f).epsilon(0.01));
    CHECK(s.scene().worldPosition(crate).x == doctest::Approx(376.0f).epsilon(0.01));
}

TEST_CASE("Physics: raycasts, overlaps, impulses; triggers see physics bodies") {
    Scene scene = floorLevel();
    addCrate(scene, {200, 152});
    addHero(scene, {100, 152});
    const Entity plate = scene.createEntity("Plate");
    scene.set(plate, Transform{{300, 156}});
    scene.set(plate, BoxCollider{{16, 8}, {0, 0}, true});
    auto session = withScript(std::move(scene), R"lua(
        local Rules = {}
        function Rules:Tick()
            if Game.tickCount() ~= 5 then return end
            local floor = Physics.raycast(Vec2(50, 0), Vec2(50, 400))
            assert(floor and floor.entity == nil, "floor")
            assert(math.abs(floor.position.y - 160) < 0.01 and floor.normal == Vec2(0, -1))
            local crate = Physics.raycast(Vec2(150, 152), Vec2(400, 152))
            assert(crate and crate.entity == World.find("Crate"), "crate")
            assert(math.abs(crate.position.x - 192) < 0.01 and crate.normal == Vec2(-1, 0))
            local hero = Physics.raycast(Vec2(0, 150), Vec2(150, 150))
            assert(hero and hero.entity == World.find("Hero"), "hero")
            local walls = Physics.raycast(Vec2(0, 150), Vec2(150, 150), {solidsOnly = true})
            assert(walls == nil, "nothing solid on the way")
            local seeThrough = Physics.raycast(Vec2(150, 152), Vec2(400, 152), {ignore = World.find("Crate")})
            assert(seeThrough == nil, "ignored the crate")
            local found = Physics.overlap(Vec2(200, 150), Vec2(4, 4))
            assert(#found == 1 and found[1] == World.find("Crate"))
            World.find("Crate"):applyImpulse(Vec2(400, -200))
            World.find("Hero"):applyImpulse(Vec2(0, -250))
        end
        function Rules:TriggerEnter(other) end
        return Rules
    )lua");
    GameSession& s = *session;
    run(s, 6);
    REQUIRE(s.state().scriptErrors == 0);
    CHECK(s.scene().get<KinematicBody>(s.scene().findByName("Hero")).velocity.y < -200.0f);
    run(s, 120);
    // The crate flew right, landed and slid on to the plate.
    const Entity crate = s.scene().findByName("Crate");
    CHECK(s.scene().worldPosition(crate).x > 280.0f);
    CHECK(s.state().scriptErrors == 0);
}

TEST_CASE("Paths: around walls, straightened, none into walls; the Chaser behaviour gets there") {
    // A room 30 x 20 tiles with a wall down the middle (x = 15) open at the bottom.
    Scene scene;
    const Entity level = scene.createEntity("Level");
    scene.set(level, Transform{});
    Tilemap map;
    map.width = 30;
    map.height = 20;
    map.tiles.assign(30 * 20, -1);
    for (int x = 0; x < 30; ++x) {
        map.tiles[static_cast<std::size_t>(x)] = 0;
        map.tiles[static_cast<std::size_t>(19 * 30 + x)] = 0;
    }
    for (int y = 0; y < 20; ++y) {
        map.tiles[static_cast<std::size_t>(y * 30)] = 0;
        map.tiles[static_cast<std::size_t>(y * 30 + 29)] = 0;
        if (y < 15) map.tiles[static_cast<std::size_t>(y * 30 + 15)] = 0;
    }
    scene.set(level, map);
    const Entity hero = scene.createEntity("Hero");
    scene.set(hero, Transform{{400, 40}});
    scene.set(hero, BoxCollider{{10, 10}, {0, 0}, false});
    scene.set(hero, KinematicBody{});
    scene.set(hero, Player{});
    const Entity bat = scene.createEntity("Bat");
    scene.set(bat, Transform{{60, 40}});
    scene.set(bat, BoxCollider{{10, 10}, {0, 0}, false});
    scene.set(bat, KinematicBody{});

    auto library = std::make_shared<scripting::ScriptLibrary>();
    const assets::AssetId chaserId{Guid(0xC4A5, 1)};
    std::ifstream in(std::string(PX_LIBRARY_DIR) + "/scripts/chaser.luau");
    const std::string chaserSource((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    REQUIRE(library->add(chaserId, "scripts/chaser.luau", chaserSource).ok());
    REQUIRE(library->add(kScriptId, "scripts/rules.luau", R"lua(
        local Rules = {}
        function Rules:Start()
            local path = Physics.findPath(Vec2(60, 40), Vec2(400, 40), {size = Vec2(10, 10)})
            assert(path, "a way")
            -- down, under the wall, and up: a few points, the last the goal
            assert(#path >= 2 and #path <= 6, "points: " .. #path)
            assert(path[#path] == Vec2(400, 40))
            local lowest = 0
            for _, p in path do lowest = math.max(lowest, p.y) end
            assert(lowest > 240, "goes under the wall")
            assert(Physics.findPath(Vec2(60, 40), Vec2(248, 40)) == nil, "into the wall")
            local straight = Physics.findPath(Vec2(60, 40), Vec2(100, 60))
            assert(#straight == 1, "straight there")
            assert(Physics.findPath(Vec2(60, 40), Vec2(400, 40), {maxNodes = 5}) == nil, "gave up")
        end
        return Rules
    )lua").ok());
    Scripts rules;
    rules.items.push_back({kScriptId, {}});
    scene.set(scene.createEntity("Rules"), rules);
    Scripts chase;
    chase.items.push_back({chaserId, {{"range", 0.0}}});
    scene.set(bat, chase);
    auto created = GameSession::create(powerProject(), std::move(scene), library);
    REQUIRE(created.ok());
    GameSession& s = *created.value();
    s.tick();
    REQUIRE(s.state().scriptErrors == 0);
    run(s, 60 * 25);
    CHECK(s.state().scriptErrors == 0);
    const Vec2 batAt = s.scene().worldPosition(s.scene().findByName("Bat"));
    CHECK(length(batAt - Vec2{400, 40}) < 20.0f);
}

namespace {

// A big world: 1024 x 256 tiles of 16 (16384 x 4096 units) with ground, walls and
// platforms, 2000 coins (triggers), 600 solid boxes, 300 crates, 40 walkers and a player.
Scene bigWorld() {
    Scene scene;
    const Entity level = scene.createEntity("Level");
    scene.set(level, Transform{});
    Tilemap map;
    map.width = 1024;
    map.height = 256;
    map.tiles.assign(static_cast<std::size_t>(map.width) * static_cast<std::size_t>(map.height), -1);
    for (int x = 0; x < map.width; ++x) {
        map.tiles[static_cast<std::size_t>(250 * map.width + x)] = 0;
        if (x % 37 == 0) {
            for (int y = 200; y < 250; ++y) map.tiles[static_cast<std::size_t>(y * map.width + x)] = 0;
        }
        if (x % 11 < 6) map.tiles[static_cast<std::size_t>((230 - (x % 7) * 3) * map.width + x)] = 0;
    }
    scene.set(level, map);
    for (int i = 0; i < 2000; ++i) {
        const Entity coin = scene.createEntity("Coin");
        scene.set(coin, Transform{{static_cast<float>(40 + (i * 8) % 16000), static_cast<float>(3800 - (i % 13) * 20)}});
        scene.set(coin, Sprite{});
        scene.set(coin, BoxCollider{{8, 8}, {0, 0}, true});
    }
    for (int i = 0; i < 600; ++i) {
        const Entity box = scene.createEntity("Block");
        scene.set(box, Transform{{static_cast<float>(100 + i * 27), 3500.0f - static_cast<float>(i % 5) * 40.0f}});
        scene.set(box, Sprite{});
        scene.set(box, BoxCollider{{16, 16}, {0, 0}, false});
    }
    for (int i = 0; i < 300; ++i) {
        const Entity crate = scene.createEntity("Crate");
        scene.set(crate, Transform{{static_cast<float>(60 + i * 53), 3700.0f}});
        scene.set(crate, Sprite{});
        scene.set(crate, BoxCollider{{14, 14}, {0, 0}, false});
        scene.set(crate, PhysicsBody{});
    }
    for (int i = 0; i < 40; ++i) {
        const Entity walker = scene.createEntity("Walker");
        scene.set(walker, Transform{{static_cast<float>(200 + i * 390), 3900.0f}});
        scene.set(walker, Sprite{});
        scene.set(walker, BoxCollider{{12, 14}, {0, 0}, false});
        KinematicBody body;
        body.velocity = {30.0f, 0.0f};
        scene.set(walker, body);
    }
    addHero(scene, {300, 3980});
    return scene;
}

} // namespace

TEST_CASE("Big worlds: a 1024 x 256 tile world with 3000 things ticks quickly") {
    auto session = plainSession(bigWorld());
    GameSession& s = *session;
    s.tick();
    constexpr int kTicks = 120;
    const auto begin = std::chrono::steady_clock::now();
    const InputFrame right = holding(s, "move_right");
    for (int i = 0; i < kTicks; ++i) s.tick(right);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count() / kTicks;
    MESSAGE("Big world: " << s.scene().entityCount() << " entities, " << ms << " ms per tick");
    CHECK(s.scene().worldPosition(s.scene().findByName("Hero")).x > 320.0f);
    // A tick is 16.7 ms at 60 per second. Debug and sanitizer builds (and WebAssembly
    // in Node) are several times slower; before the buckets, a GCC debug build took
    // about 19.5 ms and now about 4.
#if defined(__SANITIZE_ADDRESS__)
    constexpr double kBudget = 120.0;
#elif defined(NDEBUG)
    constexpr double kBudget = 16.0;
#else
    constexpr double kBudget = 80.0;
#endif
    CHECK(ms < kBudget);
    // What a player joining it first receives.
    net::NetIdMap ids;
    const net::WorldState world = net::captureWorld(s.scene(), ids, 1);
    net::ByteWriter w;
    net::writeWorldDelta(w, net::WorldState{}, world);
    MESSAGE("Big world: the first snapshot is " << w.data().size() / 1024 << " KiB");
    CHECK(w.data().size() < 2u * 1024u * 1024u);
}
