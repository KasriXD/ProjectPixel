// The physics in a running game (docs/physics.md): bodies that roll, tip over and
// stack; characters of every shape that stand on them, ride them and push them;
// triggers, rays and scripts among turned shapes.
#include <doctest.h>

#include "px/project/Project.hpp"
#include "px/runtime/GameSession.hpp"
#include "px/scene/Colliders.hpp"
#include "px/scene/ComponentInfo.hpp"
#include "px/scripting/ScriptLibrary.hpp"

#include <cmath>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

using namespace px;
using namespace px::scene;
using namespace px::runtime;

namespace {

project::ProjectManifest physicsProject() {
    project::ProjectManifest m;
    m.name = "Physics";
    m.settings.tickRate = 60;
    m.input.actions = {{"move_left", {Key::Left}},
                       {"move_right", {Key::Right}},
                       {"jump", {Key::Space}},
                       {"move_up", {Key::Up}},
                       {"move_down", {Key::Down}}};
    return m;
}

// 80 x 24 tiles of 16 px, solid from row 20 on (the floor's top is y = 320).
Scene floorScene() {
    Scene scene;
    const Entity level = scene.createEntity("Level");
    scene.set(level, Transform{});
    Tilemap map;
    map.width = 80;
    map.height = 24;
    map.tiles.assign(80 * 24, -1);
    for (std::size_t i = 20 * 80; i < map.tiles.size(); ++i)
        map.tiles[i] = 0;
    scene.set(level, map);
    return scene;
}
constexpr float kFloor = 320.0f;

Entity add(Scene& scene, const char* name, Vec2 position, float rotation = 0.0f, Entity parent = kNullEntity) {
    const Entity e = scene.createEntity(name, parent);
    scene.set(e, Transform{position, rotation});
    return e;
}
Entity addCrate(Scene& scene, const char* name, Vec2 position, PhysicsBody body = {}, Vec2 size = {16, 16}) {
    const Entity e = add(scene, name, position);
    scene.set(e, BoxCollider{size});
    scene.set(e, body);
    return e;
}
Entity addBall(Scene& scene, const char* name, Vec2 position, PhysicsBody body = {}, float radius = 8.0f) {
    const Entity e = add(scene, name, position);
    scene.set(e, CircleCollider{radius});
    scene.set(e, body);
    return e;
}
// A solid piece of level in the shape of `points`.
Entity addRock(Scene& scene, const char* name, std::vector<Vec2> points, Vec2 position = {}) {
    const Entity e = add(scene, name, position);
    scene.set(e, PolygonCollider{std::move(points)});
    return e;
}
Entity addHero(Scene& scene, Vec2 position) {
    const Entity e = add(scene, "Hero", position);
    scene.set(e, BoxCollider{{10, 14}});
    scene.set(e, KinematicBody{});
    scene.set(e, PlatformerController{});
    scene.set(e, Player{});
    return e;
}

const assets::AssetId kRules{Guid(0x5CE9E, 1)};

// A session, with an entity "Rules" that runs `source` if there is one.
std::unique_ptr<GameSession> play(Scene scene, const std::string& source = {}) {
    std::shared_ptr<scripting::ScriptLibrary> library;
    if (!source.empty()) {
        library = std::make_shared<scripting::ScriptLibrary>();
        if (auto added = library->add(kRules, "scripts/rules.luau", source); !added) {
            throw std::runtime_error(added.error().message);
        }
        const Entity rules = scene.createEntity("Rules");
        scene.set(rules, Scripts{{AttachedScript{kRules, {}}}});
    }
    auto session = GameSession::create(physicsProject(), std::move(scene), library);
    if (!session) throw std::runtime_error(session.error().message);
    return std::move(session.value());
}

void run(GameSession& s, int ticks, const InputFrame& input = {}) {
    for (int i = 0; i < ticks; ++i)
        s.tick(input);
}

InputFrame holding(const GameSession& s, std::initializer_list<std::string_view> actions) {
    std::uint32_t bits = 0;
    for (const auto a : actions)
        bits |= 1u << s.actions().find(a);
    return InputFrame::fromHeld(bits, 0);
}

Vec2 where(const GameSession& s, Entity e) { return s.scene().worldPosition(e); }
float turnedOf(const GameSession& s, Entity e) { return s.scene().get<Transform>(e).rotation; }
const PhysicsBody& bodyIn(const GameSession& s, Entity e) { return s.scene().get<PhysicsBody>(e); }

// How far it leans from standing on one of a box's sides, in degrees.
float lean(float rotation) {
    const float quarter = std::abs(std::remainder(rotation, 90.0f));
    return quarter;
}

} // namespace

TEST_CASE("Bodies: a ball rolls down a hill, on along the floor, and comes to rest") {
    Scene scene = floorScene();
    addRock(scene, "Hill", {{100, 320}, {100, 240}, {260, 320}});
    const Entity ball = addBall(scene, "Ball", {112, 230});
    auto s = play(std::move(scene));
    run(*s, 60);
    CHECK(where(*s, ball).x > 130.0f);
    CHECK(bodyIn(*s, ball).spin > 90.0f); // clockwise: it rolls to the right
    CHECK(bodyIn(*s, ball).onGround);
    run(*s, 120);
    // Rolling, not sliding: it goes as fast as its rim turns.
    const PhysicsBody& p = bodyIn(*s, ball);
    CHECK(where(*s, ball).x > 260.0f);
    CHECK(p.velocity.x == doctest::Approx(p.spin / 57.29578f * 8.0f).epsilon(0.05));
    CHECK(where(*s, ball).y == doctest::Approx(kFloor - 8.0f).epsilon(0.002));
    run(*s, 60 * 12);
    const Vec2 rest = where(*s, ball);
    const float turned = turnedOf(*s, ball);
    CHECK(rest.x < 1270.0f);
    CHECK(length(bodyIn(*s, ball).velocity) == doctest::Approx(0.0f));
    run(*s, 60);
    CHECK(where(*s, ball) == rest);
    CHECK(turnedOf(*s, ball) == turned);
}

TEST_CASE("Bodies: a crate over an edge tips; one that does not turn stays") {
    Scene scene = floorScene();
    const Entity ledge = add(scene, "Ledge", {200, 280});
    scene.set(ledge, BoxCollider{{40, 80}}); // its right edge is x = 220
    const Entity tips = addCrate(scene, "Tips", {222, 231});
    PhysicsBody stiff;
    stiff.turns = false;
    const Entity stays = addCrate(scene, "Stays", {180, 231}, stiff); // over the left edge by half
    const Entity upright = addCrate(scene, "Upright", {200, 200});
    scene.get<BoxCollider>(upright).upright = true;
    auto s = play(std::move(scene));
    float most = 0.0f;
    for (int i = 0; i < 240; ++i) {
        s->tick();
        most = std::max(most, std::abs(turnedOf(*s, tips)));
    }
    CHECK(most > 45.0f); // fell over the edge
    CHECK(where(*s, tips).x > 224.0f);
    CHECK(where(*s, tips).y == doctest::Approx(kFloor - 8.0f).epsilon(0.002));
    CHECK(lean(turnedOf(*s, tips)) < 0.5f); // flat on one of its sides
    CHECK(turnedOf(*s, stays) == 0.0f);
    CHECK(where(*s, stays).y == doctest::Approx(232.0f).epsilon(0.002));
    CHECK(turnedOf(*s, upright) == 0.0f);
    CHECK(where(*s, upright).y == doctest::Approx(232.0f).epsilon(0.002));
}

TEST_CASE("Bodies: crates stack, and a push high up knocks the stack over") {
    Scene scene = floorScene();
    std::vector<Entity> stack;
    for (int i = 0; i < 6; ++i) {
        stack.push_back(addCrate(scene, "Crate", {300, kFloor - 8.0f - 16.0f * static_cast<float>(i)}));
    }
    auto s = play(std::move(scene), R"lua(
        local Rules = {}
        function Rules:Tick()
            if Game.tickCount() == 300 then
                World.find("Top"):applyImpulse(Vec2(500, 0))
            end
        end
        return Rules
    )lua");
    s->scene().get<EntityInfo>(stack.back()).name = "Top";
    run(*s, 290);
    for (std::size_t i = 0; i < stack.size(); ++i) {
        CHECK(where(*s, stack[i]).x == doctest::Approx(300.0f).epsilon(0.001));
        CHECK(where(*s, stack[i]).y == doctest::Approx(kFloor - 8.0f - 16.0f * static_cast<float>(i)).epsilon(0.002));
        CHECK(bodyIn(*s, stack[i]).onGround);
    }
    run(*s, 200);
    REQUIRE(s->state().scriptErrors == 0);
    CHECK(where(*s, stack.back()).x > 330.0f);
    CHECK(where(*s, stack.back()).y == doctest::Approx(kFloor - 8.0f).epsilon(0.01));
}

TEST_CASE("Bodies: colliders of children make one body with their parent's") {
    // A dumbbell: a bar with a ball at each end, held up at one end by a post.
    Scene scene = floorScene();
    const Entity bar = addCrate(scene, "Dumbbell", {300, 250}, {}, {60, 4});
    for (const float x : {-30.0f, 30.0f}) {
        const Entity ball = add(scene, "Ball", {x, 0}, 0.0f, bar);
        scene.set(ball, CircleCollider{8.0f});
    }
    const Entity post = add(scene, "Post", {270, 290});
    scene.set(post, BoxCollider{{10, 60}});
    auto s = play(std::move(scene));
    const Entity left = s->scene().children(bar)[0];
    const Entity right = s->scene().children(bar)[1];
    run(*s, 30);
    CHECK(turnedOf(*s, bar) > 5.0f); // the free end goes down
    run(*s, 400);
    // It lies on its two balls; their distance never changed.
    CHECK(where(*s, right).y == doctest::Approx(kFloor - 8.0f).epsilon(0.002));
    CHECK(length(where(*s, right) - where(*s, left)) == doctest::Approx(60.0f).epsilon(0.0005));
    CHECK(s->scene().get<Transform>(left).position == Vec2{-30, 0});
}

TEST_CASE("Characters of every shape walk, climb and stand alike") {
    for (const char* kind : {"box", "circle", "capsule", "polygon", "two"}) {
        CAPTURE(kind);
        Scene scene = floorScene();
        addRock(scene, "Hill", {{300, 320}, {400, 270}, {500, 270}, {500, 320}}); // about 27 degrees up
        const Entity hero = addHero(scene, {260, 300});
        const std::string shape = kind;
        if (shape != "box") scene.registry().remove<BoxCollider>(hero);
        if (shape == "circle") scene.set(hero, CircleCollider{7.0f});
        if (shape == "capsule") scene.set(hero, CapsuleCollider{{10, 14}});
        if (shape == "polygon") scene.set(hero, PolygonCollider{{{-5, -7}, {5, -7}, {5, 4}, {2, 7}, {-2, 7}, {-5, 4}}});
        if (shape == "two") {
            scene.set(hero, BoxCollider{{8, 10}, {0, -2}});
            scene.set(hero, CircleCollider{4.0f, {0, 3}});
        }
        auto s = play(std::move(scene));
        run(*s, 30);
        CHECK(s->scene().get<KinematicBody>(hero).onGround);
        CHECK(where(*s, hero).y == doctest::Approx(kFloor - 7.0f).epsilon(0.0001));
        run(*s, 110, holding(*s, {"move_right"}));
        CHECK(where(*s, hero).x > 420.0f); // up the hill at full speed
        CHECK(where(*s, hero).y == doctest::Approx(263.0f).epsilon(0.0001));
        CHECK(s->scene().get<KinematicBody>(hero).onGround);
        run(*s, 80, holding(*s, {"move_right"})); // and down the cliff behind it
        CHECK(where(*s, hero).x > 510.0f);
        CHECK(where(*s, hero).y == doctest::Approx(kFloor - 7.0f).epsilon(0.0001));
    }
}

TEST_CASE("Characters ride what they stand on, also when it turns") {
    Scene scene = floorScene();
    // A wheel of 100 px that a script turns, a plank a script tilts, and a lift.
    const Entity wheel = add(scene, "Wheel", {200, 250});
    scene.set(wheel, BoxCollider{{100, 10}});
    const Entity lift = add(scene, "Lift", {500, 280});
    scene.set(lift, BoxCollider{{40, 10}});
    const Entity hero = addHero(scene, {240, 238});
    const Entity guest = addHero(scene, {500, 268});
    scene.registry().remove<Player>(guest);
    auto s = play(std::move(scene), R"lua(
        local Rules = {}
        function Rules:Tick(dt)
            local wheel, lift = World.find("Wheel"), World.find("Lift")
            if Game.tickCount() < 60 then
                wheel.rotation -= 20 * dt
                lift.position += Vec2(30, -30) * dt
            end
        end
        return Rules
    )lua");
    run(*s, 70);
    REQUIRE(s->state().scriptErrors == 0);
    // The end of the plank went up by 40 * sin(20 degrees), and the hero with it.
    const float up = 40.0f * std::sin(turnedOf(*s, wheel) / -57.29578f);
    CHECK(up > 13.0f);
    CHECK(where(*s, hero).y < 238.0f - up + 3.0f);
    CHECK(where(*s, hero).x == doctest::Approx(237.0f).epsilon(0.02));
    CHECK(s->scene().get<KinematicBody>(hero).ground == wheel);
    CHECK(std::abs(where(*s, guest).x - where(*s, lift).x) < 0.6f); // (it lands on it in the first tick)
    CHECK(where(*s, guest).y == doctest::Approx(where(*s, lift).y - 12.0f).epsilon(0.0001));
}

TEST_CASE("Characters stand on bodies and are taken along; they push them and bump them from below") {
    Scene scene = floorScene();
    PhysicsBody ice;
    ice.friction = 0.0f;
    const Entity sled = addCrate(scene, "Sled", {200, kFloor - 5.0f}, ice, {40, 10});
    const Entity hero = addHero(scene, {200, kFloor - 17.0f});
    auto s = play(std::move(scene));
    run(*s, 20);
    CHECK(s->scene().get<KinematicBody>(hero).ground == sled);
    s->scene().get<PhysicsBody>(sled).velocity = {60.0f, 0.0f};
    run(*s, 60);
    CHECK(where(*s, sled).x == doctest::Approx(260.0f).epsilon(0.02));
    CHECK(where(*s, hero).x == doctest::Approx(where(*s, sled).x).epsilon(0.002));
    CHECK(s->scene().get<KinematicBody>(hero).onGround);

    // Pushing: at the hero's own speed, and it stops soon after them.
    Scene second = floorScene();
    const Entity crate = addCrate(second, "Crate", {240, kFloor - 8.0f});
    const Entity walker = addHero(second, {200, kFloor - 7.0f});
    auto t = play(std::move(second));
    run(*t, 10);
    run(*t, 120, holding(*t, {"move_right"}));
    CHECK(where(*t, crate).x > 350.0f);
    CHECK(where(*t, walker).x == doctest::Approx(where(*t, crate).x - 13.0f).epsilon(0.01));
    CHECK(lean(turnedOf(*t, crate)) < 1.0f); // pushed along, not knocked over
    CHECK(t->scene().get<KinematicBody>(walker).velocity.x == doctest::Approx(110.0f));
    const float pushed = where(*t, crate).x;
    run(*t, 60);
    CHECK(where(*t, crate).x < pushed + 25.0f);

    // A crate on a plank overhead jumps when somebody jumps against it.
    Scene third = floorScene();
    PhysicsBody box;
    const Entity shelf = add(third, "Shelf", {285, 290});
    third.set(shelf, BoxCollider{{10, 10}});
    const Entity shelf2 = add(third, "Shelf", {315, 290});
    third.set(shelf2, BoxCollider{{10, 10}});
    const Entity loose = addCrate(third, "Loose", {300, 278}, box, {30, 14});
    addHero(third, {300, kFloor - 7.0f});
    auto u = play(std::move(third));
    run(*u, 30);
    const float before = where(*u, loose).y;
    InputFrame jump = holding(*u, {"jump"});
    jump.pressed = jump.held;
    u->tick(jump);
    float highest = before;
    for (int i = 0; i < 40; ++i) {
        u->tick(holding(*u, {"jump"}));
        highest = std::min(highest, where(*u, loose).y);
    }
    CHECK(highest < before - 3.0f);
}

TEST_CASE("Bodies that come at a character stop there, as at a wall") {
    // A heavy boulder that rolls, and a heavy block that slides on ice, against somebody who
    // stands there; a crate that falls on somebody's head.
    for (const bool round : {true, false}) {
        CAPTURE(round);
        Scene scene = floorScene();
        PhysicsBody heavy;
        heavy.mass = 20.0f;
        heavy.friction = round ? 600.0f : 0.0f;
        heavy.velocity = {120.0f, 0.0f};
        const Entity thing = round ? addBall(scene, "Boulder", {200, kFloor - 16.0f}, heavy, 16.0f)
                                   : addCrate(scene, "Block", {200, kFloor - 16.0f}, heavy, {32, 32});
        const Entity hero = addHero(scene, {260, kFloor - 7.0f});
        auto s = play(std::move(scene));
        float nearest = 0.0f;
        for (int i = 0; i < 240; ++i) {
            run(*s, 1);
            nearest = std::max(nearest, where(*s, thing).x);
        }
        CHECK(nearest > 238.0f); // it got there (its middle is 16 from its side, theirs 5)
        CHECK(nearest < 240.5f);
        CHECK(std::abs(where(*s, hero).x - 260.0f) <= 1.0f);
        CHECK(where(*s, hero).y == doctest::Approx(kFloor - 7.0f).epsilon(0.0001));
        CHECK(std::abs(bodyIn(*s, thing).velocity.x) < 25.0f);
    }
    Scene scene = floorScene();
    const Entity crate = addCrate(scene, "Crate", {260, 200});
    const Entity hero = addHero(scene, {260, kFloor - 7.0f});
    auto s = play(std::move(scene));
    run(*s, 180);
    CHECK(where(*s, crate).y == doctest::Approx(kFloor - 14.0f - 8.0f).epsilon(0.002));
    CHECK(where(*s, hero).y == doctest::Approx(kFloor - 7.0f).epsilon(0.0001));
    CHECK(s->scene().get<KinematicBody>(hero).onGround);
}

TEST_CASE("Characters push crates into holes, and on over the ones that are full") {
    // One tile wide (16) and one deep, from x = 320.
    const auto withHole = [] {
        Scene scene = floorScene();
        scene.registry().each<Tilemap>([](Entity, Tilemap& map) { map.tiles[20 * 80 + 20] = -1; });
        return scene;
    };
    const auto heroAt = [](Scene& scene, float x, float speed) {
        const Entity hero = addHero(scene, {x, kFloor - 7});
        scene.get<PlatformerController>(hero).maxSpeed = speed;
        scene.get<PlatformerController>(hero).acceleration = 20.0f * speed;
        return hero;
    };
    PhysicsBody straight;
    straight.turns = false;

    SUBCASE("however fast, if there is a moment in which nothing is under them") {
        for (const float width : {12.0f, 14.0f, 15.0f}) {
            // At 15 it is over the hole for less than a tick when it goes faster than a pixel a tick.
            for (const float speed : {30.0f, 60.0f, width < 15.0f ? 115.0f : 45.0f}) {
                for (int i = 0; i < 4; ++i) {
                    CAPTURE(width);
                    CAPTURE(speed);
                    CAPTURE(i);
                    Scene scene = withHole();
                    const float x = 290.0f + static_cast<float>(i) * speed / 60.0f * 0.26f;
                    const Entity crate = addCrate(scene, "Crate", {x, kFloor - 8}, straight, {width, 16});
                    heroAt(scene, x - 20.0f, speed);
                    auto s = play(std::move(scene));
                    // The hero goes on walking against it: that does not hold it up.
                    int ticks = 0;
                    while (where(*s, crate).y < kFloor && ticks++ < 240)
                        run(*s, 1, holding(*s, {"move_right"}));
                    run(*s, 25);
                    CHECK(where(*s, crate).x == doctest::Approx(328).epsilon(0.013));
                    CHECK(where(*s, crate).y == doctest::Approx(kFloor + 8).epsilon(0.0002));
                }
            }
        }
    }
    SUBCASE("a full one is floor") {
        Scene scene = withHole();
        const Entity first = addCrate(scene, "First", {300, kFloor - 8}, straight, {14, 16});
        const Entity second = addCrate(scene, "Second", {270, kFloor - 8}, straight, {14, 16});
        const Entity hero = heroAt(scene, 250, 80);
        auto s = play(std::move(scene));
        run(*s, 200, holding(*s, {"move_right"}));
        CHECK(where(*s, first).y == doctest::Approx(kFloor + 8).epsilon(0.0002));
        CHECK(where(*s, second).x > 380.0f);
        CHECK(where(*s, second).y == doctest::Approx(kFloor - 8).epsilon(0.0002));
        CHECK(where(*s, hero).x > 350.0f);
    }
    SUBCASE("two abreast fall in one after the other") {
        Scene scene = withHole();
        scene.registry().each<Tilemap>([](Entity, Tilemap& map) { map.tiles[21 * 80 + 20] = -1; });
        const Entity first = addCrate(scene, "First", {300, kFloor - 8}, straight, {14, 16});
        const Entity second = addCrate(scene, "Second", {286, kFloor - 8}, straight, {14, 16});
        heroAt(scene, 260, 60);
        auto s = play(std::move(scene));
        run(*s, 200, holding(*s, {"move_right"}));
        CHECK(where(*s, first).y == doctest::Approx(kFloor + 24).epsilon(0.0002));
        CHECK(where(*s, second).y == doctest::Approx(kFloor + 8).epsilon(0.0002));
    }
}

TEST_CASE("Characters weigh on what they stand on: seesaws swing") {
    Scene scene = floorScene();
    const Entity stone = add(scene, "Stone", {200, kFloor - 8.0f});
    scene.set(stone, CircleCollider{8.0f});
    const Entity seesaw = addCrate(scene, "Seesaw", {200, kFloor - 20.0f}, {}, {120, 8});
    const Entity hero = addHero(scene, {160, kFloor - 40.0f});
    // Beside it: a ball somebody stands on, not quite in the middle, and a raft that floats.
    const Entity ball = addBall(scene, "Ball", {500, kFloor - 12.0f}, {}, 12.0f);
    PhysicsBody floating;
    floating.gravity = 0.0f;
    const Entity raft = addCrate(scene, "Raft", {700, 200}, floating, {40, 8});
    // (The keys move every controller: these two only stand there.)
    const Entity acrobat = addHero(scene, {502, kFloor - 31.0f});
    scene.get<PlatformerController>(acrobat).maxSpeed = 0.0f;
    const Entity sailor = addHero(scene, {712, 180});
    scene.get<PlatformerController>(sailor).maxSpeed = 0.0f;
    auto s = play(std::move(scene));
    run(*s, 90);
    CHECK(turnedOf(*s, seesaw) < -10.0f); // the end the hero is on is down...
    CHECK(s->scene().get<KinematicBody>(hero).ground == seesaw);
    for (int i = 0; i < 120 && where(*s, hero).x < 240.0f; ++i)
        s->tick(holding(*s, {"move_right"}));
    run(*s, 60);
    CHECK(turnedOf(*s, seesaw) > 10.0f); // ...and now the other one
    CHECK(s->scene().get<KinematicBody>(hero).ground == seesaw);
    CHECK(where(*s, hero).x < 262.0f);
    run(*s, 60);
    CHECK(std::abs(where(*s, seesaw).x - 200.0f) < 20.0f);

    CHECK(s->scene().get<KinematicBody>(acrobat).ground == ball);
    CHECK(std::abs(where(*s, ball).x - 500.0f) < 1.0f);
    CHECK(s->scene().get<KinematicBody>(sailor).ground == raft);
    CHECK(where(*s, raft) == Vec2{700, 200});
}

TEST_CASE("Seen from above: a turned collider, sliding along walls, pushing in every direction") {
    project::ProjectManifest project = physicsProject();
    project.settings.gameType = project::GameType::TopDown;
    const auto start = [&](Scene scene) {
        auto session = GameSession::create(project, std::move(scene), nullptr);
        if (!session) throw std::runtime_error(session.error().message);
        return std::move(session.value());
    };
    const auto addTank = [](Scene& scene, Vec2 position, float rotation) {
        const Entity e = add(scene, "Tank", position, rotation);
        scene.set(e, BoxCollider{{30, 10}});
        scene.set(e, KinematicBody{});
        scene.set(e, TopDownController{});
        scene.set(e, Player{});
        return e;
    };
    // Lengthways it stops 15 px from the wall, sideways 5 px.
    for (const float rotation : {0.0f, 90.0f}) {
        Scene scene;
        const Entity wall = add(scene, "Wall", {300, 100});
        scene.set(wall, BoxCollider{{20, 400}});
        const Entity tank = addTank(scene, {200, 100}, rotation);
        auto s = start(std::move(scene));
        run(*s, 120, holding(*s, {"move_right"}));
        CHECK(where(*s, tank).x == doctest::Approx(290.0f - (rotation == 0.0f ? 15.0f : 5.0f)).epsilon(0.0001));
        CHECK(s->scene().get<KinematicBody>(tank).hitWall);
    }
    // Along a slanted wall it slides.
    {
        Scene scene;
        addRock(scene, "Slant", {{250, 300}, {450, 0}, {450, 300}});
        const Entity tank = addTank(scene, {200, 200}, 0.0f);
        auto s = start(std::move(scene));
        run(*s, 150, holding(*s, {"move_right"}));
        CHECK(where(*s, tank).x > 285.0f);
        CHECK(where(*s, tank).y < 170.0f);
        // Steered, it keeps the speed it wants...
        CHECK(s->scene().get<KinematicBody>(tank).velocity == Vec2{80.0f, 0.0f});
        CHECK(s->scene().get<KinematicBody>(tank).hitWall);
        const Vec2 before = where(*s, tank);
        s->tick(holding(*s, {"move_right"}));
        const Vec2 along = (where(*s, tank) - before) * 60.0f;
        CHECK(along.x == doctest::Approx(80.0f * 4.0f / 13.0f).epsilon(0.02)); // the wall goes (2, -3)
        CHECK(along.y == doctest::Approx(-80.0f * 6.0f / 13.0f).epsilon(0.02));
    }
    // ...and one that nobody steers goes on along the wall.
    {
        Scene scene;
        addRock(scene, "Slant", {{250, 300}, {450, 0}, {450, 300}});
        const Entity puck = add(scene, "Puck", {200, 200});
        scene.set(puck, CircleCollider{5.0f});
        KinematicBody sliding;
        sliding.floating = true;
        sliding.velocity = {90.0f, 0.0f};
        scene.set(puck, sliding);
        auto s = start(std::move(scene));
        run(*s, 120);
        const Vec2 v = s->scene().get<KinematicBody>(puck).velocity;
        CHECK(v.x == doctest::Approx(90.0f * 4.0f / 13.0f).epsilon(0.02));
        CHECK(v.y == doctest::Approx(-90.0f * 6.0f / 13.0f).epsilon(0.02));
        CHECK(where(*s, puck).y < 185.0f);
    }
    // A crate goes the way it is pushed.
    for (const auto& [action, way] : {std::pair{"move_right", Vec2{1, 0}}, std::pair{"move_left", Vec2{-1, 0}},
                                      std::pair{"move_up", Vec2{0, -1}}, std::pair{"move_down", Vec2{0, 1}}}) {
        CAPTURE(action);
        Scene scene;
        PhysicsBody flat;
        flat.gravity = 0.0f;
        const Entity crate = addCrate(scene, "Crate", Vec2{200, 200} + way * 40.0f, flat);
        const Entity tank = addTank(scene, {200, 200}, way.y != 0.0f ? 90.0f : 0.0f);
        auto s = start(std::move(scene));
        run(*s, 90, holding(*s, {action}));
        const float gone = dot(where(*s, crate) - (Vec2{200, 200} + way * 40.0f), way);
        CHECK(gone > 30.0f);
        CHECK(dot(where(*s, tank) - Vec2{200, 200}, way) == doctest::Approx(gone + 17.0f).epsilon(0.03));
        run(*s, 120); // let go: it slides to a stop
        CHECK(length(bodyIn(*s, crate).velocity) == doctest::Approx(0.0f));
    }
}

namespace {

// The triggers' overlaps, asked the way the game asks: by a second look at the same scene.
std::vector<TriggerOverlap> overlapsIn(GameSession& session) {
    ScenePhysics physics(session.scene());
    physics.placeSolids();
    return physics.triggerOverlaps();
}

} // namespace

TEST_CASE("Triggers go by the shapes: circles, turned boxes, bodies of several colliders") {
    Scene scene = floorScene();
    const Entity zone = add(scene, "Zone", {300, kFloor});
    scene.set(zone, CircleCollider{40.0f, {}, true});
    const Entity bar = add(scene, "Bar", {500, 200}, 45.0f);
    scene.set(bar, BoxCollider{{100, 2}, {}, true});
    // Inside the circle's box, but outside the circle.
    PhysicsBody still;
    still.gravity = 0.0f;
    const Entity corner = addCrate(scene, "Corner", {333, kFloor - 35.0f}, still, {4, 4});
    const Entity inside = addCrate(scene, "Inside", {320, kFloor - 20.0f}, still, {4, 4});
    // Beside the turned bar, but inside its box.
    const Entity beside = addCrate(scene, "Beside", {520, 180}, still, {8, 8});
    const Entity across = addCrate(scene, "Across", {520, 220}, still, {8, 8});
    // A body whose child is in the zone: the body is what entered.
    const Entity big = add(scene, "Big", {300, 200});
    scene.set(big, still);
    const Entity foot = add(scene, "Foot", {0, 90}, 0.0f, big);
    scene.set(foot, CircleCollider{5.0f});
    auto s = play(std::move(scene));
    s->tick();
    const auto overlaps = overlapsIn(*s);
    const auto overlapping = [&](Entity trigger, Entity other) {
        return std::ranges::find(overlaps, TriggerOverlap{trigger, other}) != overlaps.end();
    };
    CHECK(overlapping(zone, inside));
    CHECK_FALSE(overlapping(zone, corner));
    CHECK(overlapping(zone, big));
    CHECK_FALSE(overlapping(zone, foot));
    CHECK(overlapping(bar, across));
    CHECK_FALSE(overlapping(bar, beside));
}

TEST_CASE("Triggers of any size: one under a whole level notices whoever falls into it") {
    Scene scene;
    const Entity pit = add(scene, "Pit", {0, 500});
    scene.set(pit, BoxCollider{{40000, 200}, {}, true});
    const Entity left = addCrate(scene, "Left", {-19000, 380});
    const Entity right = addBall(scene, "Right", {19000, 380});
    const Entity high = addCrate(scene, "High", {15000, -5000});
    // ...and something very large that moves.
    const Entity coin = add(scene, "Coin", {-12000, 300});
    scene.set(coin, CircleCollider{8.0f, {}, true});
    PhysicsBody floating;
    floating.gravity = 0.0f;
    const Entity moon = addBall(scene, "Moon", {-9000, 300}, floating, 3000.0f);
    auto s = play(std::move(scene));
    run(*s, 20);
    const auto overlaps = overlapsIn(*s);
    const auto has = [&](Entity trigger, Entity other) {
        return std::ranges::find(overlaps, TriggerOverlap{trigger, other}) != overlaps.end();
    };
    CHECK(has(pit, left));
    CHECK(has(pit, right));
    CHECK_FALSE(has(pit, high));
    CHECK(has(coin, moon));
    CHECK(overlaps.size() == 4); // (the moon is in the pit as well)
}

TEST_CASE("Triggers tell scripts about every kind of body, once") {
    Scene scene = floorScene();
    const Entity goal = add(scene, "Goal", {400, kFloor - 10.0f});
    scene.set(goal, CircleCollider{20.0f, {}, true});
    scene.set(goal, Scripts{{AttachedScript{kRules, {}}}});
    addRock(scene, "Hill", {{100, 320}, {100, 240}, {260, 320}});
    addBall(scene, "Ball", {112, 230});
    addHero(scene, {470, kFloor - 7.0f});
    auto s = play(std::move(scene), R"lua(
        local Goal = {}
        function Goal:Start()
            self.seen = ""
        end
        function Goal:TriggerEnter(other)
            self.seen ..= "+" .. other.name
            Game.setObjective(self.seen)
        end
        function Goal:TriggerExit(other)
            self.seen ..= "-" .. other.name
            Game.setObjective(self.seen)
        end
        return Goal
    )lua");
    run(*s, 20);
    run(*s, 40, holding(*s, {"move_left"})); // the hero walks into it, and out again before the ball comes
    run(*s, 100, holding(*s, {"move_right"}));
    run(*s, 400);
    REQUIRE(s->state().scriptErrors == 0);
    const std::string seen = s->state().objective;
    CAPTURE(seen);
    CHECK(seen == "+Hero-Hero+Ball-Ball");
}

TEST_CASE("Scripts: how bodies move, pushes beside their middle, looking for turned shapes") {
    Scene scene = floorScene();
    PhysicsBody floating;
    floating.gravity = 0.0f;
    floating.friction = 0.0f;
    addCrate(scene, "Plank", {200, 100}, floating, {60, 12});
    PhysicsBody stiff = floating;
    stiff.turns = false;
    addCrate(scene, "Stiff", {200, 160}, stiff, {60, 12});
    const Entity slab = add(scene, "Slab", {500, 100}, 45.0f);
    scene.set(slab, BoxCollider{{100, 10}});
    addBall(scene, "Ball", {700, 100}, floating, 20.0f);
    addCrate(scene, "Fallen", {900, kFloor - 8.0f});
    auto s = play(std::move(scene), R"lua(
        local Rules = {}
        local function near(a, b, by) return math.abs(a - b) <= (by or 0.01) end
        function Rules:Tick()
            local plank, stiff = World.find("Plank"), World.find("Stiff")
            if Game.tickCount() == 5 then
                assert(World.find("Fallen").onGround and not plank.onGround)
                assert(plank.velocity == Vec2(0, 0) and plank.spin == 0)
                -- A push at its right end turns it clockwise when it goes down.
                plank:applyImpulse(Vec2(0, 60), plank.position + Vec2(30, 0))
                assert(near(plank.velocity.y, 60))
                -- 60 * 30 / ((60^2 + 12^2) / 12) = 5.77 radians a second
                assert(near(plank.spin, math.deg(60 * 30 / ((3600 + 144) / 12)), 0.5), tostring(plank.spin))
                stiff:applyImpulse(Vec2(0, 60), stiff.position + Vec2(30, 0))
                assert(stiff.spin == 0)
                World.find("Ball").velocity = Vec2(-120, 0)
                World.find("Ball").spin = 90
            elseif Game.tickCount() == 35 then
                assert(near(plank.velocity.y, 60, 0.5), tostring(plank.velocity))
                assert(plank.rotation ~= 0 and stiff.rotation == 0)
                assert(near(World.find("Ball").position.x, 640, 0.5))
                assert(near(World.find("Ball").rotation, 45, 0.5), tostring(World.find("Ball").rotation))
                World.find("Ball").velocity = Vec2(0, 0)
                World.find("Ball").spin = 0
                plank.velocity, plank.spin = Vec2(0, 0), 0
            elseif Game.tickCount() == 37 then
                local ball = World.find("Ball")
                -- Rays stop at the shapes, not at the boxes around them.
                local hit = Physics.raycast(Vec2(500, 0), Vec2(500, 300))
                assert(hit and hit.entity == World.find("Slab"))
                assert(near(hit.position.y, 100 - 5 * math.sqrt(2)), tostring(hit.position))
                assert(near(hit.normal.x, math.sqrt(0.5)) and near(hit.normal.y, -math.sqrt(0.5)))
                assert(Physics.raycast(Vec2(530, 0), Vec2(530, 100)) == nil)
                local side = Physics.raycast(ball.position + Vec2(100, 14), ball.position + Vec2(-100, 14))
                assert(side and side.entity == ball and side.normal.x > 0.5 and side.normal.y > 0.5)
                assert(Physics.raycast(ball.position + Vec2(100, 14), ball.position, {ignore = ball}) == nil)
                -- So do overlaps, also of a line and of a point.
                assert(#Physics.overlap(Vec2(470, 70), Vec2(20, 20)) == 1)
                assert(#Physics.overlap(Vec2(530, 70), Vec2(20, 20)) == 0)
                assert(#Physics.overlap(Vec2(500, 100), Vec2(0, 0)) == 1)
                assert(#Physics.overlap(Vec2(530, 85), Vec2(40, 0)) == 0)
                assert(#Physics.overlap(Vec2(515, 85), Vec2(60, 0)) == 1)
                assert(#Physics.overlap(ball.position + Vec2(17, 17), Vec2(4, 4)) == 0)
                Game.setObjective("done")
            end
        end
        return Rules
    )lua");
    run(*s, 40);
    REQUIRE(s->state().scriptErrors == 0);
    CHECK(s->state().objective == "done");
}

TEST_CASE("Scripts put bodies elsewhere, and what holds them takes them along") {
    Scene scene = floorScene();
    const Entity crate = addCrate(scene, "Crate", {100, kFloor - 8.0f});
    PhysicsBody floating;
    floating.gravity = 0.0f;
    const Entity truck = add(scene, "Truck", {300, 100});
    const Entity load = scene.createEntity("Load", truck);
    scene.set(load, Transform{{0, -20}});
    scene.set(load, BoxCollider{{16, 16}});
    scene.set(load, floating);
    const Entity mill = add(scene, "Mill", {600, 100});
    const Entity sail = scene.createEntity("Sail", mill);
    scene.set(sail, Transform{{40, 0}});
    scene.set(sail, BoxCollider{{16, 16}});
    scene.set(sail, floating);
    auto s = play(std::move(scene), R"lua(
        local Rules = {}
        function Rules:Tick(dt)
            World.find("Truck").position += Vec2(60 * dt, 0)
            World.find("Mill").rotation += 45 * dt
            if Game.tickCount() == 60 then
                World.find("Crate").position = Vec2(200, 200)
                World.find("Crate").rotation = 90
            end
        end
        return Rules
    )lua");
    run(*s, 60);
    CHECK(where(*s, crate).x == doctest::Approx(100.0f));
    CHECK_FALSE(bodyIn(*s, load).onGround);
    CHECK(where(*s, load).x == doctest::Approx(360.0f).epsilon(0.001));
    CHECK(s->scene().get<Transform>(load).position.x == doctest::Approx(0.0f).epsilon(0.05));
    CHECK(bodyIn(*s, load).velocity.x == doctest::Approx(0.0f)); // not its own speed
    const Vec2 round = where(*s, sail) - where(*s, mill);
    CHECK(length(round) == doctest::Approx(40.0f).epsilon(0.02));
    CHECK(angleOf(static_cast<double>(round.x), static_cast<double>(round.y)) == doctest::Approx(45.0f).epsilon(0.03));
    s->tick();
    CHECK(where(*s, crate).x == doctest::Approx(200.0f));
    CHECK(where(*s, crate).y < 202.0f);
    CHECK(turnedOf(*s, crate) == doctest::Approx(90.0f));
    run(*s, 60);
    REQUIRE(s->state().scriptErrors == 0);
    CHECK(where(*s, crate).y == doctest::Approx(kFloor - 8.0f).epsilon(0.0001));
}

TEST_CASE("Bodies that come and go: a new one is never mistaken for an old one") {
    Scene scene = floorScene();
    const Entity crate = addCrate(scene, "Crate", {100, 100});
    addCrate(scene, "Other", {140, 100});
    auto s = play(std::move(scene));
    run(*s, 20);
    CHECK(bodyIn(*s, crate).velocity.y > 200.0f);
    // The next entity gets the number of the one that went.
    s->scene().destroyEntity(crate);
    const Entity ball = addBall(s->scene(), "Ball", {100, 100});
    REQUIRE(ball.index == crate.index);
    REQUIRE(ball != crate);
    s->tick();
    CHECK(bodyIn(*s, ball).velocity.y == doctest::Approx(15.0f)); // one tick of falling
    // The last ones go, others come.
    s->scene().destroyEntity(ball);
    s->scene().destroyEntity(s->scene().findByName("Other"));
    run(*s, 3);
    const Entity again = addCrate(s->scene(), "Again", {100, 100});
    run(*s, 120);
    CHECK(where(*s, again).y == doctest::Approx(kFloor - 8.0f).epsilon(0.0001));
}

TEST_CASE("Bodies move the same every time") {
    const auto once = [] {
        Scene scene = floorScene();
        addRock(scene, "Hill", {{100, 320}, {100, 240}, {260, 320}});
        addHero(scene, {600, kFloor - 7.0f});
        for (int i = 0; i < 40; ++i) {
            const auto f = static_cast<float>(i);
            const Vec2 at{60.0f + 13.0f * f, 60.0f + 37.0f * static_cast<float>(i % 5)};
            if (i % 3 == 0) {
                addBall(scene, "Ball", at, {}, 5.0f + static_cast<float>(i % 4));
            } else if (i % 3 == 1) {
                addCrate(scene, "Crate", at);
            } else {
                const Entity e = add(scene, "Rock", at, 10.0f * f);
                scene.set(e, PolygonCollider{{{-8, 6}, {0, -9}, {9, 4}, {4, 8}}});
                scene.set(e, PhysicsBody{});
            }
        }
        auto s = play(std::move(scene));
        run(*s, 150);
        run(*s, 250, holding(*s, {"move_left"}));
        std::vector<float> numbers;
        for (const Entity e : s->scene().entities()) {
            if (const auto* t = s->scene().tryGet<Transform>(e)) {
                numbers.insert(numbers.end(), {t->position.x, t->position.y, t->rotation});
            }
        }
        return numbers;
    };
    const auto first = once();
    CHECK(first == once());
    CHECK(first.size() > 120);
}
