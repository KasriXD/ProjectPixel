#include <doctest.h>

#include "px/editor/ColliderFit.hpp"
#include "px/editor/Picking.hpp"
#include "px/editor/SceneDocument.hpp"
#include "px/physics/Shapes.hpp"
#include "px/scene/Colliders.hpp"
#include "px/scene/ComponentInfo.hpp"
#include "px/scene/Components.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

using namespace px;
using namespace px::editor;
using namespace px::scene;

namespace {

const ComponentInfo& info(std::string_view name) {
    const ComponentInfo* c = findComponentType(name);
    REQUIRE(c != nullptr);
    return *c;
}

struct Fixture {
    SceneDocument doc{assets::AssetId{}, Scene{}};
    Entity thing;

    explicit Fixture(Vec2 size, Transform at = {}) {
        thing = doc.createEntity(EntityPreset::Sprite, {}, {});
        doc.sceneForEdit().set(thing, at);
        Sprite sprite;
        sprite.size = size;
        doc.sceneForEdit().set(thing, sprite);
    }
    template <class T>
    T& add() {
        REQUIRE(doc.addComponent(thing, info(componentName<T>())));
        return doc.sceneForEdit().get<T>(thing);
    }
    template <class T>
    static std::string_view componentName() {
        if constexpr (std::is_same_v<T, BoxCollider>) return "BoxCollider";
        if constexpr (std::is_same_v<T, CircleCollider>) return "CircleCollider";
        if constexpr (std::is_same_v<T, CapsuleCollider>) return "CapsuleCollider";
        if constexpr (std::is_same_v<T, PolygonCollider>) return "PolygonCollider";
    }
};

using Outlines = std::vector<std::vector<Vec2>>;

// What the collider covers in the world.
Rect covered(const Scene& scene, Entity e) {
    const auto outlines = colliderOutlines(scene, e);
    REQUIRE(outlines.size() == 1);
    return boundsAround(outlines.front().points);
}

void near(Rect a, Rect b, float by = 0.02f) {
    CAPTURE(a.x);
    CAPTURE(a.y);
    CAPTURE(a.w);
    CAPTURE(a.h);
    CHECK(std::abs(a.x - b.x) <= by);
    CHECK(std::abs(a.y - b.y) <= by);
    CHECK(std::abs(a.w - b.w) <= by);
    CHECK(std::abs(a.h - b.h) <= by);
}

} // namespace

TEST_CASE("Colliders fit the solid part of the picture") {
    // Its picture is solid from 1/4 to 3/4 across and from the middle to the bottom.
    const Outlines lower{{{0.25f, 0.5f}, {0.75f, 0.5f}, {0.75f, 1.0f}, {0.25f, 1.0f}}};
    Fixture f({32, 16}, {.position = {100, 50}});

    SUBCASE("a box") {
        f.add<BoxCollider>();
        REQUIRE(fitCollider(f.doc, f.thing, "BoxCollider", lower));
        const auto& c = f.doc.scene().get<BoxCollider>(f.thing);
        CHECK(c.size == Vec2{16, 8});
        CHECK(c.offset == Vec2{0, 4});
        near(covered(f.doc.scene(), f.thing), {92, 50, 16, 8});
        // One step back, and forward again.
        CHECK(f.doc.undoLabel() == "Fit BoxCollider to Picture");
        f.doc.undo();
        CHECK(f.doc.scene().get<BoxCollider>(f.thing).size == BoxCollider{}.size);
        f.doc.redo();
        CHECK(f.doc.scene().get<BoxCollider>(f.thing).size == Vec2{16, 8});
    }
    SUBCASE("a circle and a capsule") {
        f.add<CircleCollider>();
        REQUIRE(fitCollider(f.doc, f.thing, "CircleCollider", lower));
        CHECK(f.doc.scene().get<CircleCollider>(f.thing).radius == doctest::Approx(6)); // between 16 / 2 and 8 / 2
        CHECK(f.doc.scene().get<CircleCollider>(f.thing).offset == Vec2{0, 4});
        f.add<CapsuleCollider>();
        REQUIRE(fitCollider(f.doc, f.thing, "CapsuleCollider", lower));
        CHECK(f.doc.scene().get<CapsuleCollider>(f.thing).size == Vec2{16, 8});
        CHECK(f.doc.scene().get<CapsuleCollider>(f.thing).offset == Vec2{0, 4});
    }
    SUBCASE("an outline") {
        f.add<PolygonCollider>().offset = {3, 3};
        const Outlines arrow{{{0.5f, 0}, {1, 1}, {0.5f, 0.75f}, {0, 1}}};
        REQUIRE(fitCollider(f.doc, f.thing, "PolygonCollider", arrow));
        const auto& c = f.doc.scene().get<PolygonCollider>(f.thing);
        CHECK(c.points == std::vector<Vec2>{{0, -8}, {16, 8}, {0, 4}, {-16, 8}});
        CHECK(c.offset == Vec2{0, 0});
    }
    SUBCASE("several parts: a box takes them all in, an outline is that of the largest") {
        const Outlines two{{{0, 0}, {0.5f, 0}, {0.5f, 1}, {0, 1}}, {{0.75f, 0}, {1, 0}, {1, 0.5f}}};
        f.add<BoxCollider>();
        REQUIRE(fitCollider(f.doc, f.thing, "BoxCollider", two));
        CHECK(f.doc.scene().get<BoxCollider>(f.thing).size == Vec2{32, 16});
        f.add<PolygonCollider>();
        REQUIRE(fitCollider(f.doc, f.thing, "PolygonCollider", two));
        near(boundsAround(f.doc.scene().get<PolygonCollider>(f.thing).points), {-16, -8, 16, 16});
    }
    SUBCASE("no picture yet: the whole of the sprite") {
        f.add<BoxCollider>();
        REQUIRE(fitCollider(f.doc, f.thing, "BoxCollider", {}));
        CHECK(f.doc.scene().get<BoxCollider>(f.thing).size == Vec2{32, 16});
        CHECK(f.doc.scene().get<BoxCollider>(f.thing).offset == Vec2{0, 0});
    }
}

TEST_CASE("Colliders fit pictures that are turned, mirrored, scaled and held elsewhere") {
    // Solid in the top left quarter of the picture.
    const Outlines corner{{{0, 0}, {0.5f, 0}, {0.5f, 0.5f}, {0, 0.5f}}};

    SUBCASE("scaled: colliders do not grow with the scale, so their size does") {
        Fixture f({16, 16}, {.position = {10, 20}, .scale = {3, 2}});
        f.add<BoxCollider>();
        REQUIRE(fitCollider(f.doc, f.thing, "BoxCollider", corner));
        CHECK(f.doc.scene().get<BoxCollider>(f.thing).size == Vec2{24, 16});
        near(covered(f.doc.scene(), f.thing), {10 - 24, 20 - 16, 24, 16});
    }
    SUBCASE("mirrored by a negative scale, which mirrors the collider too") {
        Fixture f({16, 16}, {.position = {10, 20}, .scale = {-1, 1}});
        f.add<BoxCollider>();
        REQUIRE(fitCollider(f.doc, f.thing, "BoxCollider", corner));
        CHECK(f.doc.scene().get<BoxCollider>(f.thing).offset == Vec2{-4, -4});
        near(covered(f.doc.scene(), f.thing), {10, 12, 8, 8}); // drawn on the right
    }
    SUBCASE("mirrored by the sprite alone") {
        Fixture f({16, 16}, {.position = {10, 20}});
        f.doc.sceneForEdit().get<Sprite>(f.thing).flipX = true;
        f.doc.sceneForEdit().get<Sprite>(f.thing).flipY = true;
        f.add<PolygonCollider>();
        REQUIRE(fitCollider(f.doc, f.thing, "PolygonCollider", corner));
        near(covered(f.doc.scene(), f.thing), {10, 20, 8, 8});
    }
    SUBCASE("turned: it turns with the entity") {
        Fixture f({32, 16}, {.position = {0, 0}, .rotation = 90});
        f.add<BoxCollider>();
        REQUIRE(fitCollider(f.doc, f.thing, "BoxCollider", {}));
        CHECK(f.doc.scene().get<BoxCollider>(f.thing).size == Vec2{32, 16});
        near(covered(f.doc.scene(), f.thing), {-8, -16, 16, 32});
    }
    SUBCASE("turned, but the collider stays upright: around the turned picture") {
        Fixture f({32, 16}, {.position = {0, 0}, .rotation = 90});
        f.add<BoxCollider>().upright = true;
        REQUIRE(fitCollider(f.doc, f.thing, "BoxCollider", corner));
        CHECK(f.doc.scene().get<BoxCollider>(f.thing).size == Vec2{8, 16});
        near(covered(f.doc.scene(), f.thing), {0, -16, 8, 16});
    }
    SUBCASE("hung from another point") {
        Fixture f({48, 24}, {.position = {100, 100}});
        f.doc.sceneForEdit().get<Sprite>(f.thing).pivot = {0.5f, 0.75f};
        f.add<BoxCollider>();
        REQUIRE(fitCollider(f.doc, f.thing, "BoxCollider", {}));
        near(covered(f.doc.scene(), f.thing), {76, 82, 48, 24});
    }
    SUBCASE("held by something turned and mirrored") {
        Fixture f({16, 16}, {.position = {10, 0}});
        const Entity arm = f.doc.createEntity(EntityPreset::Empty, {}, {});
        f.doc.sceneForEdit().set(arm, Transform{.position = {200, 100}, .rotation = 180, .scale = {1, -1}});
        REQUIRE(f.doc.setParent(f.thing, arm));
        f.add<PolygonCollider>();
        REQUIRE(fitCollider(f.doc, f.thing, "PolygonCollider", corner));
        // Drawn: the same place as the sprite's own corner.
        const Transform world = f.doc.scene().worldTransform(f.thing);
        const Turn turn = turnOf(static_cast<double>(world.rotation));
        const Vec2 middle =
            world.position + turn.apply({world.scale.x < 0 ? 4.0f : -4.0f, world.scale.y < 0 ? 4.0f : -4.0f});
        const Rect r = covered(f.doc.scene(), f.thing);
        CHECK(r.center().x == doctest::Approx(middle.x));
        CHECK(r.center().y == doctest::Approx(middle.y));
        CHECK(r.w == doctest::Approx(8).epsilon(0.01));
    }
}

TEST_CASE("Outlines fitted to pictures have few corners and are always shapes") {
    Fixture f({64, 64});
    f.add<PolygonCollider>();
    // A round picture, in steps of a pixel as pictures' outlines are.
    std::vector<Vec2> round;
    for (int i = 0; i < 256; ++i) {
        const double a = i * std::numbers::pi / 128.0;
        const Vec2 p{static_cast<float>(std::round(32 + 31 * std::cos(a)) / 64),
                     static_cast<float>(std::round(32 + 31 * std::sin(a)) / 64)};
        if (round.empty() || !(round.back() == p)) round.push_back(p);
    }
    REQUIRE(fitCollider(f.doc, f.thing, "PolygonCollider", Outlines{round}));
    const auto& points = f.doc.scene().get<PolygonCollider>(f.thing).points;
    CHECK(points.size() <= 32);
    CHECK(points.size() >= 8);
    CHECK(physics::polygonProblem(points).empty());
    near(boundsAround(points), {-31, -31, 62, 62}, 1.1f);

    // Outlines that touch themselves in a corner become the shape around them.
    const Outlines knot{{{0, 0}, {0.5f, 0.5f}, {1, 0}, {1, 1}, {0.5f, 0.5f}, {0, 1}}};
    REQUIRE(fitCollider(f.doc, f.thing, "PolygonCollider", knot));
    CHECK(physics::polygonProblem(f.doc.scene().get<PolygonCollider>(f.thing).points).empty());

    // What cannot be fitted says why, and changes nothing.
    const auto before = f.doc.scene().get<PolygonCollider>(f.thing).points;
    const std::string undo = f.doc.undoLabel();
    const auto flat = fitCollider(f.doc, f.thing, "PolygonCollider", Outlines{{{0, 0}, {1, 0}, {0.5f, 0}}});
    REQUIRE_FALSE(flat);
    CHECK(flat.error().message.find("too thin") != std::string::npos);
    CHECK(f.doc.scene().get<PolygonCollider>(f.thing).points == before);
    CHECK_FALSE(fitCollider(f.doc, f.thing, "Sprite", {}));
    CHECK_FALSE(fitCollider(f.doc, f.thing, "BoxCollider", {})); // it has none
    CHECK(f.doc.undoLabel() == undo);
    const Entity bare = f.doc.createEntity(EntityPreset::Trigger, {}, {});
    const auto noPicture = fitCollider(f.doc, bare, "BoxCollider", {});
    REQUIRE_FALSE(noPicture);
    CHECK(noPicture.error().message.find("no Sprite") != std::string::npos);
    CHECK(canFitCollider("CapsuleCollider"));
    CHECK_FALSE(canFitCollider("KinematicBody"));
}

TEST_CASE("Colliders are clicked where they are: round and turned ones too") {
    SceneDocument doc{assets::AssetId{}, Scene{}};
    Scene& scene = doc.sceneForEdit();
    const auto thing = [&](const char* name, Vec2 at, auto collider, float rotation = 0) {
        const Entity e = scene.createEntity(name);
        scene.set(e, Transform{.position = at, .rotation = rotation});
        scene.set(e, collider);
        return e;
    };
    const Entity ball = thing("Ball", {0, 0}, CircleCollider{.radius = 10});
    const Entity board = thing("Board", {100, 0}, BoxCollider{.size = {40, 4}}, 45);
    const Entity ramp = thing("Ramp", {200, 0}, PolygonCollider{.points = {{20, -20}, {20, 20}, {-20, 20}}});
    const auto at = [&](Vec2 p) { return pick(scene, p, 1.0f); };
    CHECK(at({0, 9}) == ball);
    CHECK(at({8, 8}).isNull()); // the corner of the box around it
    CHECK(at({112, 12}) == board);
    CHECK(at({112, -12}).isNull());
    CHECK(at({210, 10}) == ramp);
    CHECK(at({190, -10}).isNull());
    // What is framed and outlined: all of it, no more.
    near(entityBounds(scene, board, 1.0f), {100 - 15.556f, -15.556f, 31.112f, 31.112f}, 0.01f);
    near(entityBounds(scene, ball, 1.0f), {-10, -10, 20, 20}, 0.01f);
}
