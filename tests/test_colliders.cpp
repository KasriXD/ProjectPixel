// Where the colliders of entities are: turned, mirrored, upright, on children, in bodies.
#include <doctest.h>

#include "px/scene/Colliders.hpp"
#include "px/scene/Components.hpp"
#include "px/scene/Scene.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <vector>

using namespace px;
using namespace px::scene;

namespace {

bool covers(const std::vector<ColliderPiece>& pieces, Vec2 point) {
    return std::any_of(pieces.begin(), pieces.end(),
                       [&](const ColliderPiece& p) { return physics::containsPoint(p.shape, point); });
}

Rect around(const std::vector<ColliderPiece>& pieces) {
    REQUIRE_FALSE(pieces.empty());
    Rect all = physics::boundsOf(pieces.front().shape);
    for (const ColliderPiece& p : pieces)
        all = unite(all, physics::boundsOf(p.shape));
    return all;
}

void checkRect(const Rect& r, float left, float top, float right, float bottom) {
    CHECK(r.left() == doctest::Approx(left).epsilon(0.0001));
    CHECK(r.top() == doctest::Approx(top).epsilon(0.0001));
    CHECK(r.right() == doctest::Approx(right).epsilon(0.0001));
    CHECK(r.bottom() == doctest::Approx(bottom).epsilon(0.0001));
}

Entity at(Scene& scene, const char* name, Transform t, Entity parent = kNullEntity) {
    const Entity e = parent.isNull() ? scene.createEntity(name) : scene.createEntity(name, parent);
    scene.set(e, t);
    return e;
}

} // namespace

TEST_CASE("Colliders: boxes turn with their entity, unless they are upright") {
    Scene scene;
    const Entity e = at(scene, "Plank", {{100, 50}, 90.0f});
    scene.set(e, BoxCollider{{40, 10}, {10, 0}, false});
    // A quarter turn clockwise: its offset to the right points down.
    checkRect(around(collidersOf(scene, e)), 95, 40, 105, 80);
    CHECK_FALSE(collidersOn(scene, e).allUpright());

    scene.get<BoxCollider>(e).upright = true;
    checkRect(around(collidersOf(scene, e)), 90, 45, 130, 55);
    CHECK(collidersOn(scene, e).allUpright());
    CHECK(collidersOn(scene, e).anyUpright());

    // Any angle: its corners are where they should be.
    scene.get<BoxCollider>(e) = BoxCollider{{20, 20}, {}, false};
    scene.get<Transform>(e).rotation = 45.0f;
    const float corner = 10.0f * std::sqrt(2.0f);
    const auto turned = collidersOf(scene, e);
    checkRect(around(turned), 100 - corner, 50 - corner, 100 + corner, 50 + corner);
    CHECK(covers(turned, {100, 37}));
    CHECK_FALSE(covers(turned, {109, 41})); // where its corner was before it turned
}

TEST_CASE("Colliders: a scale mirrors them, but does not change their size") {
    Scene scene;
    const Entity e = at(scene, "Boot", {{0, 0}, 0.0f, {2.0f, 2.0f}});
    scene.set(e, PolygonCollider{{{0, 0}, {20, 0}, {0, 10}}, {5, 0}});
    checkRect(around(collidersOf(scene, e)), 5, 0, 25, 10);
    scene.get<Transform>(e).scale = {-2.0f, 1.0f};
    const auto mirrored = collidersOf(scene, e);
    checkRect(around(mirrored), -25, 0, -5, 10);
    CHECK(covers(mirrored, {-6, 8}));
    CHECK_FALSE(covers(mirrored, {-24, 8}));
    // Its corners still go round clockwise.
    for (const ColliderPiece& p : mirrored) {
        float twice = 0.0f;
        for (int i = 0; i < p.shape.count; ++i) {
            twice += cross(p.shape.points[static_cast<std::size_t>(i)],
                           p.shape.points[static_cast<std::size_t>((i + 1) % p.shape.count)]);
        }
        CHECK(twice > 0.0f);
    }
    scene.get<Transform>(e).scale = {-1.0f, -1.0f};
    checkRect(around(collidersOf(scene, e)), -25, -10, -5, 0);
    // Mirrored and turned: mirrored first.
    scene.get<Transform>(e) = {{0, 0}, 90.0f, {-1.0f, 1.0f}};
    checkRect(around(collidersOf(scene, e)), -10, -25, 0, -5);
    // Upright ones do neither.
    scene.get<PolygonCollider>(e).upright = true;
    checkRect(around(collidersOf(scene, e)), 5, 0, 25, 10);
}

TEST_CASE("Colliders: circles, capsules and polygons that bend inwards") {
    Scene scene;
    const Entity ball = at(scene, "Ball", {{10, 10}, 180.0f});
    scene.set(ball, CircleCollider{6.0f, {4, 0}, false});
    checkRect(around(collidersOf(scene, ball)), 0, 4, 12, 16);

    const Entity pill = at(scene, "Pill", {{0, 0}, 90.0f});
    scene.set(pill, CapsuleCollider{{10, 30}});
    const auto lying = collidersOf(scene, pill);
    checkRect(around(lying), -15, -5, 15, 5);
    CHECK_FALSE(covers(lying, {14.5f, 4})); // round ends

    // An L: two arms, and nothing between them.
    const Entity corner = at(scene, "L", {{100, 100}});
    scene.set(corner, PolygonCollider{{{0, 0}, {10, 0}, {10, 30}, {40, 30}, {40, 40}, {0, 40}}});
    const auto pieces = collidersOf(scene, corner);
    CHECK(pieces.size() >= 2);
    CHECK(covers(pieces, {105, 105}));
    CHECK(covers(pieces, {135, 135}));
    CHECK_FALSE(covers(pieces, {130, 110}));

    // Several on one entity are one shape together.
    scene.set(corner, CircleCollider{5.0f, {30, 10}, true});
    const auto both = collidersOf(scene, corner);
    CHECK(both.size() == pieces.size() + 1);
    CHECK(std::count_if(both.begin(), both.end(), [](const ColliderPiece& p) { return p.isTrigger; }) == 1);
    CHECK(collidersOn(scene, corner).anySolid());
}

TEST_CASE("Colliders: nothing comes of sizes and places that are no numbers") {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    Scene scene;
    const Entity e = at(scene, "Odd", {{0, 0}});
    scene.set(e, BoxCollider{{0, 10}});
    scene.set(e, CircleCollider{-1.0f});
    scene.set(e, CapsuleCollider{{nan, 10}});
    scene.set(e, PolygonCollider{{{0, 0}, {1, 1}}});
    CHECK(collidersOf(scene, e).empty());
    scene.get<BoxCollider>(e).size = {10, 10};
    CHECK(collidersOf(scene, e).size() == 1);
    scene.get<Transform>(e).position.x = nan;
    CHECK(collidersOf(scene, e).empty());
    scene.get<Transform>(e) = {{0, 0}, std::numeric_limits<float>::infinity()};
    CHECK(collidersOf(scene, e).empty());
    scene.registry().remove<Transform>(e);
    CHECK(collidersOf(scene, e).empty());
}

TEST_CASE("Colliders: a body is made of its own and of its children's") {
    Scene scene;
    const Entity cart = at(scene, "Cart", {{200, 100}, 30.0f});
    scene.set(cart, PhysicsBody{});
    scene.set(cart, BoxCollider{{40, 10}});
    const Entity group = scene.createEntity("Wheels", cart); // no Transform: just a folder
    const Entity wheel = at(scene, "Wheel", {{-15, 8}}, group);
    scene.set(wheel, CircleCollider{5.0f});
    const Entity sensor = at(scene, "Sensor", {{0, -20}}, cart);
    scene.set(sensor, BoxCollider{{10, 10}, {}, true});
    const Entity rider = at(scene, "Rider", {{0, -12}}, cart);
    scene.set(rider, KinematicBody{});
    scene.set(rider, BoxCollider{{10, 14}});
    const Entity hat = at(scene, "Hat", {{0, -10}}, rider);
    scene.set(hat, BoxCollider{{8, 4}});
    const Entity load = at(scene, "Load", {{15, -20}}, cart);
    scene.set(load, PhysicsBody{});
    scene.set(load, BoxCollider{{8, 8}});
    const Entity ribbon = at(scene, "Ribbon", {{0, -6}}, load);
    scene.set(ribbon, BoxCollider{{2, 2}});

    CHECK(bodyOf(scene, cart) == cart);
    CHECK(bodyOf(scene, wheel) == cart);
    CHECK(bodyOf(scene, sensor) == cart);
    CHECK(bodyOf(scene, rider).isNull()); // moves on its own...
    CHECK(bodyOf(scene, hat).isNull());   // ...with what it wears
    CHECK(bodyOf(scene, load) == load);
    CHECK(bodyOf(scene, ribbon) == load);

    const BodyShape shape = bodyShape(scene, cart);
    REQUIRE(shape.pieces.size() == 2); // the box and the wheel: triggers are not part of it
    CHECK_FALSE(shape.upright);
    // Around the cart, before it turns.
    checkRect(physics::boundsOf(shape.pieces[0].shape), -20, -5, 20, 5);
    checkRect(physics::boundsOf(shape.pieces[1].shape), -20, 3, -10, 13);
    CHECK(bodyShape(scene, load).pieces.size() == 2);

    // Its shape is the same to the last digit wherever it is.
    for (int i = 1; i < 50; ++i) {
        scene.get<Transform>(cart) = {{200.0f + 7.3f * static_cast<float>(i), 100.0f - 3.1f * static_cast<float>(i)},
                                      static_cast<float>(i) * 17.7f - 180.0f};
        const BodyShape now = bodyShape(scene, cart);
        REQUIRE(now.pieces == shape.pieces);
        // ...and in the world it is where the entity's own collider is.
        const auto piece = collidersOf(scene, wheel);
        REQUIRE(piece.size() == 1);
        const Transform world = scene.worldTransform(cart);
        const physics::Convex placed =
            physics::placedAt(now.pieces[1].shape, world.position, turnOf(static_cast<double>(world.rotation)));
        CHECK(length(physics::middleOf(placed) - physics::middleOf(piece[0].shape)) < 0.001f);
    }

    // One upright part keeps the whole from turning.
    scene.get<Transform>(cart) = {{0, 0}, 90.0f};
    scene.get<BoxCollider>(cart).upright = true;
    const BodyShape upright = bodyShape(scene, cart);
    CHECK(upright.upright);
    // It is given so that it stands upright once the body is turned.
    checkRect(physics::boundsOf(physics::placedAt(upright.pieces[0].shape, {0, 0}, turnOf(90.0))), -20, -5, 20, 5);
}

TEST_CASE("Colliders: their outlines, as Studio and shadows draw them") {
    Scene scene;
    const auto boundsOf = [](const ColliderOutline& line) { return boundsAround(line.points); };

    // A box: four corners, clockwise; upright ones say where they are to the last digit.
    const Entity crate = at(scene, "Crate", {{100, 50}});
    scene.set(crate, BoxCollider{{20, 10}, {5, 0}, true});
    auto lines = colliderOutlines(scene, crate);
    REQUIRE(lines.size() == 1);
    REQUIRE(lines[0].box.has_value());
    CHECK(*lines[0].box == Rect{95, 45, 20, 10});
    CHECK(lines[0].points.size() == 4);
    CHECK(lines[0].isTrigger);
    CHECK_FALSE(lines[0].oneWay);
    scene.get<Transform>(crate).rotation = 30.0f;
    lines = colliderOutlines(scene, crate);
    REQUIRE(lines.size() == 1);
    CHECK_FALSE(lines[0].box.has_value());
    CHECK(lines[0].points.size() == 4);

    // A ball: round, from the point it has turned to.
    const Entity ball = at(scene, "Ball", {{200, 100}, 90.0f});
    scene.set(ball, CircleCollider{12.0f});
    lines = colliderOutlines(scene, ball);
    REQUIRE(lines.size() == 1);
    REQUIRE(lines[0].middle.has_value());
    CHECK(*lines[0].middle == Vec2{200, 100});
    CHECK(length(lines[0].points.front() - Vec2{200, 112}) < 0.001f); // a quarter turn clockwise: down
    for (const Vec2 p : lines[0].points)
        CHECK(length(p - Vec2{200, 100}) == doctest::Approx(12.0f));
    CHECK(length(lines[0].points.back() - lines[0].points.front()) > 1.0f); // no corner twice

    // A capsule, lying down after its quarter turn.
    const Entity pill = at(scene, "Pill", {{0, 0}, 90.0f});
    scene.set(pill, CapsuleCollider{{10, 30}});
    lines = colliderOutlines(scene, pill);
    REQUIRE(lines.size() == 1);
    checkRect(boundsOf(lines[0]), -15, -5, 15, 5);
    CHECK_FALSE(lines[0].middle.has_value());

    // A polygon is one line however many parts it is made of; a mirrored one is mirrored.
    const Entity arrow = at(scene, "Arrow", {{0, 0}, 0.0f, {-1, 1}});
    PolygonCollider shape;
    shape.points = {{0, -10}, {20, 10}, {0, 4}, {-10, 10}};
    shape.oneWay = true;
    scene.set(arrow, shape);
    CHECK(collidersOf(scene, arrow).size() > 1);
    lines = colliderOutlines(scene, arrow);
    REQUIRE(lines.size() == 1);
    CHECK(lines[0].points.size() == 4);
    CHECK(lines[0].oneWay);
    checkRect(boundsOf(lines[0]), -20, -10, 10, 10);

    // Several kinds on one thing: a line each. Nothing, or no place in the world: none.
    scene.set(arrow, CircleCollider{});
    scene.set(arrow, BoxCollider{});
    CHECK(colliderOutlines(scene, arrow).size() == 3);
    CHECK(colliderOutlines(scene, at(scene, "Empty", {})).empty());
    const Entity folder = scene.createEntity("Folder");
    scene.set(folder, BoxCollider{});
    CHECK(colliderOutlines(scene, folder).empty());
}
