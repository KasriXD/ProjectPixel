#include "px/physics/RigidWorld.hpp"

#include "px/core/Math.hpp"
#include "px/physics/CollisionWorld.hpp"
#include "px/physics/Shapes.hpp"

#include <box2d/box2d.h>

#include <doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

using namespace px;
using namespace px::physics;

namespace {

RigidPiece crate(float w = 16.0f, float h = 16.0f, bool oneWay = false) {
    return {boxShape(Rect{-w / 2.0f, -h / 2.0f, w, h}), oneWay};
}
RigidPiece ball(float radius = 8.0f) { return {circleShape({}, radius), false}; }

// Tiles from a drawing: '#' solid, '-' one-way, '/' and '\' slopes.
SolidGrid tiles(const std::vector<std::string_view>& rows, float cell = 16.0f) {
    SolidGrid g;
    g.cellSize = {cell, cell};
    g.height = static_cast<int>(rows.size());
    g.width = static_cast<int>(rows.front().size());
    for (const std::string_view row : rows) {
        for (const char c : row) {
            const Shape s = c == '#'    ? Shape::Solid
                            : c == '-'  ? Shape::OneWay
                            : c == '/'  ? Shape::SlopeUpRight
                            : c == '\\' ? Shape::SlopeUpLeft
                                        : Shape::Empty;
            g.solid.push_back(static_cast<std::uint8_t>(s));
        }
    }
    return g;
}

// A level floor with its top at y = 160, `width` tiles wide.
SolidGrid floorAt160(int width = 100) {
    SolidGrid g;
    g.width = width;
    g.height = 12;
    g.solid.assign(static_cast<std::size_t>(width * 12), 0);
    std::fill(g.solid.begin() + width * 10, g.solid.end(), std::uint8_t{1});
    return g;
}

// A little game: what is in it is told to the world before every step.
struct Game {
    struct Body {
        SolidOwner owner = 0;
        std::vector<RigidPiece> pieces;
        RigidSettings settings;
        RigidState state;
    };
    struct Placed {
        SolidOwner owner = 0;
        std::vector<RigidPiece> pieces;
        Vec2 position{};
        float rotation = 0.0f;
    };
    CollisionWorld level;
    RigidWorld world;
    std::vector<Body> bodies;
    std::vector<Placed> solids;
    std::vector<Placed> characters;
    bool standing = false;
    float dt = 1.0f / 60.0f;

    std::size_t add(RigidPiece piece, Vec2 position, Vec2 velocity = {}, RigidSettings settings = {}) {
        Body b;
        b.owner = static_cast<SolidOwner>(bodies.size() + 1);
        b.pieces = {piece};
        b.settings = settings;
        b.state.position = position;
        b.state.velocity = velocity;
        bodies.push_back(b);
        return bodies.size() - 1;
    }
    void block(RigidPiece piece, Vec2 position, float rotation = 0.0f) {
        solids.push_back({static_cast<SolidOwner>(1000 + solids.size()), {piece}, position, rotation});
    }
    void step(int times = 1) {
        for (int i = 0; i < times; ++i) {
            for (const Placed& s : solids)
                world.solid(s.owner, s.position, s.rotation, s.pieces);
            for (const Placed& c : characters)
                world.character(c.owner, c.position, c.rotation, c.pieces, standing);
            for (const Body& b : bodies)
                world.body(b.owner, b.settings, b.state, b.pieces);
            world.step(dt, level);
            for (Body& b : bodies)
                b.state = *world.stateOf(b.owner);
        }
    }
    [[nodiscard]] const RigidState& of(std::size_t i) const { return bodies[i].state; }
};

RigidSettings upright(float friction = 600.0f) {
    RigidSettings s;
    s.friction = friction;
    s.turns = false;
    return s;
}

} // namespace

TEST_CASE("RigidWorld: a crate falls, lands and falls asleep") {
    Game g;
    g.level.addGrid(floorAt160());
    g.add(crate(), {200, 52});
    g.step(12);
    CHECK(g.of(0).velocity.y == doctest::Approx(180.0).epsilon(0.001)); // 900 for a fifth of a second
    CHECK_FALSE(g.of(0).onGround);
    g.step(108);
    CHECK(g.of(0).position.x == doctest::Approx(200).epsilon(0.0005));
    CHECK(g.of(0).position.y == doctest::Approx(152).epsilon(0.0001));
    CHECK(std::abs(g.of(0).rotation) < 0.01f);
    CHECK(g.of(0).onGround);
    CHECK(g.of(0).velocity == Vec2{});
    CHECK(g.of(0).spin == 0.0f);
    CHECK_FALSE(g.world.isAwake(1));
    CHECK(g.world.stats().bodies == 1);
    CHECK(g.world.stats().awake == 0);
    // What sleeps does not move at all.
    const Vec2 at = g.of(0).position;
    g.step(60);
    CHECK(g.of(0).position == at);

    // Its speed, place or settings changed: it wakes.
    g.bodies[0].state.velocity = {60, 0};
    g.step();
    CHECK(g.world.isAwake(1));
    CHECK(g.of(0).position.x > at.x + 0.5f);
    g.step(120);
    CHECK_FALSE(g.world.isAwake(1));
    g.bodies[0].state.position = {300, 100};
    g.step(5);
    CHECK(g.of(0).position.x == doctest::Approx(300));
    CHECK(g.of(0).velocity.y == doctest::Approx(75).epsilon(0.01));
    g.step(120);
    CHECK_FALSE(g.world.isAwake(1));
    g.bodies[0].settings.gravity = -900.0f;
    g.step(20);
    CHECK(g.of(0).position.y < 120.0f);
    CHECK_FALSE(g.of(0).onGround);
}

TEST_CASE("RigidWorld: stacks stand, and fall when one is taken away") {
    Game g;
    g.level.addGrid(floorAt160());
    for (int i = 0; i < 8; ++i)
        g.add(crate(), {200, 152.0f - 16.0f * static_cast<float>(i)});
    g.step(200);
    CHECK_FALSE(g.world.isAwake(1));
    for (int i = 0; i < 8; ++i) {
        CAPTURE(i);
        const RigidState& s = g.of(static_cast<std::size_t>(i));
        CHECK(s.position.x == doctest::Approx(200).epsilon(0.001));
        CHECK(std::abs(s.position.y - (152.0f - 16.0f * static_cast<float>(i))) < 0.6f);
        CHECK(s.onGround);
    }
    g.bodies.erase(g.bodies.begin() + 3);
    g.step(120);
    CHECK(g.bodies.size() == 7);
    CHECK(g.world.stats().bodies == 7);
    CHECK(std::abs(g.of(6).position.y - 56.0f) < 0.6f);

    // Something heavy on something light.
    Game h;
    h.level.addGrid(floorAt160());
    h.add(crate(), {200, 152});
    RigidSettings heavy;
    heavy.mass = 20.0f;
    h.add(crate(32, 32), {200, 128}, {}, heavy);
    h.step(200);
    CHECK(std::abs(h.of(0).position.y - 152.0f) < 0.3f);
    CHECK(std::abs(h.of(1).position.y - 128.0f) < 0.5f);
    CHECK_FALSE(h.world.isAwake(1));
}

TEST_CASE("RigidWorld: sliding, rolling and bouncing follow the numbers") {
    SUBCASE("a crate slides v*v / (2 * friction)") {
        Game g;
        g.level.addGrid(floorAt160(200));
        g.add(crate(), {100, 152}, {300, 0});
        g.bodies[0].state.onGround = true;
        g.step(90);
        CHECK(g.of(0).position.x - 100.0f == doctest::Approx(300.0 * 300.0 / 1200.0).epsilon(0.03));
        CHECK(std::abs(g.of(0).rotation) < 0.1f);
    }
    SUBCASE("a ball starts to roll and is slowed by rolling friction") {
        Game g;
        g.level.addGrid(floorAt160(200));
        RigidSettings s;
        s.rollingFriction = 60.0f;
        g.add(ball(), {100, 152}, {120, 0}, s);
        g.bodies[0].state.spin = 120.0f / 8.0f * 57.29578f; // rolling already
        g.step(30);
        CHECK(g.of(0).velocity.x == doctest::Approx(90).epsilon(0.02));
        CHECK(g.of(0).spin == doctest::Approx(static_cast<double>(g.of(0).velocity.x) / 8.0 * 57.29578).epsilon(0.02));
        g.step(150);
        CHECK(g.of(0).position.x - 100.0f == doctest::Approx(120.0 * 120.0 / 120.0).epsilon(0.02));
        CHECK_FALSE(g.world.isAwake(1));
        // Turned by the way it went: 120 units / 8 in radians, as whole turns do not show.
        const float turned = wrapAngle(120.0f / 8.0f * 57.29578f);
        CHECK(std::abs(wrapAngle(g.of(0).rotation - turned)) < 12.0f);
    }
    SUBCASE("a ball without rolling friction goes on") {
        Game g;
        g.level.addGrid(floorAt160(200));
        RigidSettings s;
        s.rollingFriction = 0.0f;
        g.add(ball(), {100, 152}, {120, 0}, s);
        g.bodies[0].state.spin = 120.0f / 8.0f * 57.29578f;
        g.step(300);
        CHECK(g.of(0).velocity.x == doctest::Approx(120).epsilon(0.02));
        CHECK(g.of(0).position.x == doctest::Approx(700).epsilon(0.01));
    }
    SUBCASE("small balls roll fast") {
        Game g;
        g.level.addGrid(floorAt160(200));
        g.add(ball(3), {100, 157}, {500, 0});
        g.bodies[0].state.spin = 500.0f / 3.0f * 57.29578f;
        g.step(60);
        // Little more than rolling friction, though it turns half round in a tick.
        CHECK(g.of(0).velocity.x > 430.0f);
        CHECK(g.of(0).velocity.x < 461.0f);
        CHECK(g.of(0).spin == doctest::Approx(460.0 / 3.0 * 57.29578).epsilon(0.1));
    }
    SUBCASE("a thrown ball that skids ends up rolling with two thirds of its speed") {
        Game g;
        g.level.addGrid(floorAt160(200));
        RigidSettings s;
        s.rollingFriction = 0.0f;
        g.add(ball(), {100, 152}, {150, 0}, s);
        g.step(60);
        CHECK(g.of(0).velocity.x == doctest::Approx(100).epsilon(0.02));
    }
    SUBCASE("bounce") {
        for (const float bounce : {0.0f, 0.5f, 1.0f}) {
            CAPTURE(bounce);
            Game g;
            g.level.addGrid(floorAt160());
            RigidSettings s;
            s.bounce = bounce;
            g.add(ball(), {200, 52}, {}, s); // 100 above where it lands
            g.step(29);
            float top = 152.0f;
            for (int i = 0; i < 40; ++i) {
                g.step();
                top = std::min(top, g.of(0).position.y);
            }
            CHECK(std::abs((152.0f - top) - 100.0f * bounce * bounce) < 2.0f);
        }
    }
}

TEST_CASE("RigidWorld: slopes and one-way floors") {
    const std::vector<std::string_view> hill{
        "................",  //
        "..............##",  //
        "\\.............##", //
        "#\\............##", //
        "##\\...........##", //
        "###\\..........##", //
        "################",
    };
    SUBCASE("a ball rolls down and on") {
        Game g;
        g.level.addGrid(tiles(hill));
        g.add(ball(6), {10, 20});
        g.step(60);
        CHECK(g.of(0).position.x > 100.0f);
        CHECK(g.of(0).position.y == doctest::Approx(90).epsilon(0.01));
        CHECK(g.of(0).spin > 1000.0f); // clockwise
        g.step(120);
        CHECK(g.of(0).position.x == doctest::Approx(218).epsilon(0.001)); // at the wall
    }
    SUBCASE("a crate slides down unless it grips") {
        Game g;
        g.level.addGrid(tiles(hill));
        g.add(crate(12, 12), {9, 20}, {}, upright(600));
        g.step(60);
        CHECK(g.of(0).position.x > 60.0f);
        CHECK(g.of(0).rotation == 0.0f);
        Game h;
        h.level.addGrid(tiles(hill));
        h.add(crate(12, 12), {24, 38}, {}, upright(1500)); // more than its weight: 45 degrees hold
        h.step(60);
        CHECK(std::abs(h.of(0).position.x - 24.0f) < 1.5f);
        CHECK_FALSE(h.world.isAwake(1));
        CHECK(h.of(0).onGround);
    }
    SUBCASE("one-way tiles let things through from below") {
        Game g;
        g.level.addGrid(tiles({
            "................", //
            "................", //
            "................", //
            "................", //
            "....--------....", //
            "................", //
            "................", //
            "################",
        }));
        g.add(crate(12, 12), {100, 100}, {0, -360}, upright()); // comes to rest on it
        g.add(crate(12, 12), {140, 10}, {}, upright());         // falls on it
        g.add(crate(12, 12), {170, 100}, {0, -250}, upright()); // not high enough: falls back
        g.step(20);
        CHECK(g.of(0).position.y < 58.0f);
        g.step(80);
        CHECK(g.of(0).position.y == doctest::Approx(58).epsilon(0.001));
        CHECK(g.of(0).onGround);
        CHECK(g.of(1).position.y == doctest::Approx(58).epsilon(0.001));
        CHECK(g.of(2).position.y == doctest::Approx(106).epsilon(0.001));
        // What sleeps on it is still on it when it wakes.
        CHECK_FALSE(g.world.isAwake(1));
        g.bodies[0].state.velocity = {30, 0};
        g.step(60);
        CHECK(g.of(0).position.y == doctest::Approx(58).epsilon(0.001));
    }
    SUBCASE("one-way blocks too, also under a heavy load and at high speed") {
        Game g;
        g.level.addGrid(floorAt160());
        g.block(crate(64, 8, true), {120, 100});
        g.add(crate(12, 12), {100, 140}, {0, -400}, upright());
        g.add(crate(), {130, -400});
        g.step(100);
        RigidSettings heavy;
        heavy.mass = 50.0f;
        g.add(crate(), {130, 70}, {}, heavy);
        g.step(100);
        CHECK(g.of(0).position.y == doctest::Approx(90).epsilon(0.001));
        CHECK(std::abs(g.of(1).position.y - 88.0f) < 1.0f);
        CHECK(std::abs(g.of(2).position.y - 72.0f) < 1.5f);
        CHECK_FALSE(g.world.isAwake(2));
        g.bodies[2].state.velocity = {1, 0};
        g.step(30);
        CHECK(std::abs(g.of(1).position.y - 88.0f) < 1.0f);
    }
}

TEST_CASE("RigidWorld: nothing catches where tiles and blocks meet") {
    // How much speed is lost at most in a tick beyond what friction takes.
    const auto extraLoss = [](Game& g, float friction) {
        float worst = 0.0f;
        float before = g.of(0).velocity.x;
        const float height = g.of(0).position.y;
        for (int i = 0; i < 60; ++i) {
            g.step();
            const float now = g.of(0).velocity.x;
            if (now > 1.0f) {
                worst = std::max(worst, before - now - friction / 60.0f);
                CHECK(std::abs(g.of(0).position.y - height) < 0.9f); // fast balls sink in a little
            }
            before = now;
        }
        return worst;
    };
    for (const bool round : {false, true}) {
        for (const float speed : {60.0f, 300.0f, 900.0f}) {
            CAPTURE(round);
            CAPTURE(speed);
            const float most = round ? 0.3f + speed / 900.0f : 0.1f;
            RigidSettings s;
            s.friction = 60.0f;
            s.rollingFriction = 60.0f;
            s.maxSpeed = 2000.0f;
            const auto start = [&](Game& g, Vec2 at) {
                g.add(round ? ball() : crate(), at, {speed, 0}, s);
                if (round) g.bodies[0].state.spin = speed / 8.0f * 57.29578f;
            };
            {
                Game g;
                g.level.addGrid(floorAt160(200));
                start(g, {100, 152});
                CHECK(extraLoss(g, 60.0f) < most);
            }
            {
                Game g; // one-way and solid tiles in one floor
                std::string floor;
                for (int i = 0; i < 12; ++i)
                    floor += "###--#-####";
                const std::string empty(floor.size(), '.');
                g.level.addGrid(tiles({empty, empty, floor}));
                start(g, {20, 24});
                CHECK(extraLoss(g, 60.0f) < most);
            }
            {
                Game g; // blocks side by side, and tiles after them
                for (int i = 0; i < 20; ++i)
                    g.block(crate(), {8.0f + 16.0f * static_cast<float>(i), 40});
                SolidGrid more = tiles({std::string(60, '#')});
                more.origin = {320, 32};
                g.level.addGrid(more);
                start(g, {20, 24});
                CHECK(extraLoss(g, 60.0f) < most);
            }
        }
    }
    // Real corners stop things as ever.
    Game g;
    g.level.addGrid(floorAt160());
    g.block(crate(16, 6), {200, 157}); // a step of 6 units
    g.add(crate(), {150, 152}, {200, 0}, upright(60));
    g.step(60);
    CHECK(g.of(0).position.x < 184.1f);
}

TEST_CASE("RigidWorld: edges hold a body from the side it came from") {
    // Ledges on both sides of a shaft from x = 160 to 208.
    Game g;
    g.level.addGrid(tiles({
        "....................",
        "....................",
        "....................",
        "....................",
        "##########...#######",
        "##########...#######",
        "##########...#######",
        "##########...#######",
        "####################",
    }));
    SUBCASE("falling onto a ledge, only just") {
        // A good 8 pixels a step, and only 3 of the ledge under it.
        const std::size_t box = g.add(crate(), {165, 10}, {0, 500}, upright());
        g.step(60);
        CHECK(g.of(box).position.x == doctest::Approx(165).epsilon(0.001));
        CHECK(g.of(box).position.y == doctest::Approx(56).epsilon(0.001));
        CHECK(g.of(box).onGround);
    }
    SUBCASE("falling past one, close by") {
        const std::size_t box = g.add(crate(), {168.2f, 10}, {0, 500}, upright());
        g.step(60);
        CHECK(g.of(box).position.x == doctest::Approx(168.2).epsilon(0.001));
        CHECK(g.of(box).position.y == doctest::Approx(120).epsilon(0.001));
    }
    SUBCASE("thrown at the far wall just below its edge") {
        // It gets there 2 pixels below the edge, at 6 a step.
        const std::size_t box = g.add(crate(), {184, 56}, {360, 60}, upright());
        g.step(60);
        CHECK(g.of(box).position.x < 200.01f);
        CHECK(g.of(box).position.y == doctest::Approx(120).epsilon(0.001));
    }
    SUBCASE("thrown over it just above") {
        const std::size_t box = g.add(crate(), {184, 54}, {360, 0}, upright());
        g.step(60);
        CHECK(g.of(box).position.x > 230.0f);
        CHECK(g.of(box).position.y == doctest::Approx(56).epsilon(0.001));
    }
    SUBCASE("the same with blocks for tiles, also when they move") {
        g.block(crate(48, 48), {420, 200});
        const std::size_t box = g.add(crate(), {392, 100}, {0, 500}, upright()); // 4 pixels over the block
        for (int i = 0; i < 60; ++i) {
            g.solids[0].position.y -= 1.0f;
            g.step();
        }
        CHECK(g.of(box).position.x == doctest::Approx(392).epsilon(0.001));
        CHECK(g.of(box).position.y == doctest::Approx(g.solids[0].position.y - 32.0f).epsilon(0.005));
    }
    SUBCASE("walls do not hold what gets into them: it goes on falling beside them") {
        const std::size_t box = g.add(crate(), {184, 76}, {300, 0}, upright());
        g.step(3); // on the way to the wall at x = 208
        CHECK(g.of(box).position.x < 200.0f);
        for (int i = 0; i < 20 && g.of(box).velocity.x > 0.0f; ++i)
            g.step();
        // Rubbing against the wall it bumped into took some of its speed, but only then.
        const float speed = g.of(box).velocity.y;
        CHECK(g.of(box).position.x == doctest::Approx(200).epsilon(0.00001));
        g.step(6);
        CHECK(g.of(box).velocity.y == doctest::Approx(speed + 90.0f).epsilon(0.001));
        CHECK(g.of(box).position.x == doctest::Approx(200).epsilon(0.00001));
    }
    SUBCASE("nor with something behind them") {
        const std::size_t box = g.add(crate(), {190, 60}, {300, 0}, upright());
        const std::size_t other = g.add(crate(), {173, 60}, {400, 0}, upright());
        g.step(60);
        CHECK(g.of(box).position.y == doctest::Approx(120).epsilon(0.001));
        CHECK(g.of(other).position.y == doctest::Approx(120).epsilon(0.001));
        CHECK(g.of(other).position.x <= g.of(box).position.x - 15.99f);
    }
    SUBCASE("a low step does not stop what slides, a higher one does") {
        for (const float high : {0.2f, 0.3f, 1.0f, 2.0f}) {
            CAPTURE(high);
            Game h;
            h.level.addGrid(floorAt160());
            h.block(crate(64, 16), {300, 168.0f - high});
            const std::size_t box = h.add(crate(), {200, 152}, {240, 0}, upright(100));
            h.step(90);
            if (high < 0.35f) {
                CHECK(h.of(box).position.x > 340.0f);
            } else {
                CHECK(h.of(box).position.x < 260.01f);
                CHECK(h.of(box).position.y == doctest::Approx(152).epsilon(0.001));
            }
        }
    }
}

TEST_CASE("RigidWorld: solids move bodies") {
    SUBCASE("a platform carries what stands on it") {
        Game g;
        g.block(crate(64, 8), {120, 200});
        g.add(crate(), {120, 188});
        g.add(crate(), {120, 172});
        g.step(60);
        CHECK_FALSE(g.world.isAwake(1));
        for (int i = 0; i < 90; ++i) {
            g.solids[0].position.x += 1.0f;
            g.step();
        }
        for (int i = 0; i < 40; ++i) {
            g.solids[0].position.y -= 1.0f;
            g.step();
        }
        g.step(60);
        CHECK(g.of(0).position.x == doctest::Approx(210).epsilon(0.02));
        CHECK(g.of(0).position.y == doctest::Approx(148).epsilon(0.002));
        CHECK(g.of(1).position.y == doctest::Approx(132).epsilon(0.002));
        CHECK_FALSE(g.world.isAwake(1));
    }
    SUBCASE("a turning board tips it off") {
        Game g;
        g.level.addGrid(floorAt160());
        g.block(crate(80, 6), {200, 100});
        g.add(crate(), {200, 89});
        for (int i = 0; i < 80; ++i) {
            g.solids[0].rotation += 0.5f;
            g.step();
        }
        g.step(100);
        CHECK(g.of(0).position.x > 220.0f);
        CHECK(g.of(0).position.y > 145.0f);
    }
    SUBCASE("a door pushes a sleeping crate") {
        Game g;
        g.level.addGrid(floorAt160());
        g.block(crate(20, 60), {300, 130});
        g.add(crate(), {200, 152});
        g.step(80);
        CHECK_FALSE(g.world.isAwake(1));
        for (int i = 0; i < 120; ++i) {
            g.solids[0].position.x -= 1.0f;
            g.step();
        }
        CHECK(g.solids[0].position.x == doctest::Approx(180));
        CHECK(g.of(0).position.x == doctest::Approx(162).epsilon(0.002));
    }
    SUBCASE("what goes away or is put somewhere else wakes what lay on it") {
        Game g;
        g.level.addGrid(floorAt160());
        g.block(crate(32, 8), {100, 100});
        g.block(crate(32, 8), {200, 100});
        g.add(crate(), {100, 88});
        g.add(crate(), {200, 88});
        g.step(80);
        CHECK(g.world.stats().awake == 0);
        CHECK(g.world.stats().solids == 2);
        g.solids[0].position = {400, 20}; // a jump, not a push
        g.solids.pop_back();
        g.step(80);
        CHECK(g.world.stats().solids == 1);
        CHECK(g.of(0).position.x == doctest::Approx(100).epsilon(0.001));
        CHECK(g.of(0).position.y == doctest::Approx(152).epsilon(0.001));
        CHECK(g.of(1).position.y == doctest::Approx(152).epsilon(0.001));
        // A block put where a crate sleeps pushes it out.
        g.block(crate(20, 20), {110, 150});
        g.step(120);
        CHECK(g.of(0).position.x < 92.2f);
    }
    SUBCASE("changed tiles") {
        Game g;
        g.level.addGrid(floorAt160());
        g.add(crate(), {200, 152});
        g.step(80);
        CHECK_FALSE(g.world.isAwake(1));
        const int shapes = g.world.stats().tileShapes;
        CHECK(shapes > 0);
        SolidGrid hole = floorAt160();
        for (int y = 10; y < 11; ++y) {
            for (int x = 10; x < 15; ++x)
                hole.solid[static_cast<std::size_t>(y * hole.width + x)] = 0;
        }
        g.level.clear();
        g.level.addGrid(hole);
        g.step(80);
        CHECK(g.of(0).position.y == doctest::Approx(168).epsilon(0.001));
        CHECK(g.world.stats().tileShapes > shapes);
        // The same tiles again: nothing is made anew, nothing wakes.
        CHECK_FALSE(g.world.isAwake(1));
        g.level.clear();
        g.level.addGrid(hole);
        g.step();
        CHECK_FALSE(g.world.isAwake(1));
    }
}

TEST_CASE("RigidWorld: characters") {
    SUBCASE("things rest against them") {
        Game g;
        g.level.addGrid(floorAt160());
        g.characters.push_back({500, {crate(12, 24)}, {200, 148}, 0.0f});
        g.add(crate(), {200, 60});
        g.add(ball(), {100, 152}, {250, 0});
        g.step(100);
        CHECK(g.of(0).position.y == doctest::Approx(128).epsilon(0.001)); // on its head
        CHECK(g.of(1).position.x < 186.1f);                               // stopped by its side
        for (int i = 0; i < 30; ++i) {
            g.characters[0].position.x += 1.5f;
            g.step();
        }
        g.step(60);
        CHECK(g.of(0).position.y == doctest::Approx(152).epsilon(0.001)); // it walked away
        CHECK(std::abs(g.of(0).position.x - 200.0f) < 10.0f);             // without taking it along
    }
    SUBCASE("who stands on a body does not hold it down") {
        for (const bool standing : {true, false}) {
            CAPTURE(standing);
            Game g;
            g.standing = standing;
            g.block(crate(64, 8), {120, 300});
            g.add(crate(), {120, 288});
            g.characters.push_back({500, {crate(12, 24)}, {120, 268}, 0.0f});
            g.step(20);
            for (int i = 0; i < 30; ++i) {
                g.solids[0].position.y -= 1.0f;
                g.step();
                if (standing) g.characters[0].position.y = g.of(0).position.y - 20.0f;
            }
            if (standing) {
                CHECK(g.of(0).position.y == doctest::Approx(258).epsilon(0.002));
                CHECK(std::abs(g.of(0).position.x - 120.0f) < 0.1f);
            } else {
                CHECK(g.of(0).position.y > 265.0f); // squeezed between the two
            }
        }
    }
    SUBCASE("pushing") {
        const auto pushed = [](float mass, float friction, int ticks) {
            Game g;
            g.level.addGrid(floorAt160(200));
            RigidSettings s;
            s.mass = mass;
            s.friction = friction;
            g.add(crate(), {100, 152}, {}, s);
            g.step(40);
            for (int i = 0; i < ticks; ++i) {
                g.world.push(1, {g.of(0).position.x - 8.0f, g.of(0).position.y}, {1, 0}, 110.0f);
                g.step();
            }
            CHECK(std::abs(g.of(0).rotation) < 0.5f);
            return (g.of(0).position.x - 100.0f) * 60.0f / static_cast<float>(ticks);
        };
        // Units a second.
        CHECK(pushed(1.0f, 600.0f, 60) == doctest::Approx(104.5).epsilon(0.02));
        CHECK(pushed(1.0f, 100.0f, 60) == doctest::Approx(104.5).epsilon(0.02));
        CHECK(pushed(0.2f, 600.0f, 60) == doctest::Approx(104.5).epsilon(0.02));
        CHECK(pushed(4.0f, 600.0f, 60) == doctest::Approx(26.1).epsilon(0.05));
        // Off the middle, in a game seen from above: it turns.
        Game g;
        RigidSettings s;
        s.gravity = 0.0f;
        g.add(crate(32, 16), {100, 100}, {}, s);
        for (int i = 0; i < 10; ++i) {
            g.world.push(1, {108, g.of(0).position.y - 8.0f}, {0, 1}, 60.0f);
            g.step();
        }
        CHECK(g.of(0).rotation > 5.0f);
        CHECK(g.of(0).position.y > 103.0f);
        // Pushes at things that are not there do nothing.
        g.world.push(77, {}, {1, 0}, 100.0f);
        g.world.push(1, {}, {1, 0}, std::numeric_limits<float>::quiet_NaN());
        g.step();
    }
}

TEST_CASE("RigidWorld: what stands on a body weighs it down") {
    Game g;
    g.level.addGrid(floorAt160());
    // A plank on a round stone: a seesaw.
    g.block(ball(8.0f), {200, 152});
    const std::size_t plank = g.add(crate(100, 8), {200, 140});
    g.step(60);
    const SolidOwner owner = g.bodies[plank].owner;
    const auto stand = [&](Vec2 at, float mass, int ticks) {
        for (int i = 0; i < ticks; ++i) {
            g.world.weighDown(owner, at, mass);
            g.step();
        }
    };
    stand({170, 136}, 1.0f, 60);
    CHECK(g.of(plank).rotation < -5.0f); // its left end is down
    CHECK(g.of(plank).position.y < 160.0f);
    // While the same stands at the same place it lies still, and sleeps.
    stand({170, 136}, 1.0f, 120);
    CHECK_FALSE(g.world.isAwake(owner));
    const float lying = g.of(plank).rotation;
    // Twice as much on the other side.
    stand({230, 136}, 2.0f, 60);
    CHECK(g.of(plank).rotation > 5.0f);
    CHECK(std::abs(g.of(plank).rotation + lying) < 1.0f);
    stand({230, 136}, 2.0f, 120);
    CHECK_FALSE(g.world.isAwake(owner));
    // Whoever leaves wakes it.
    g.step();
    CHECK(g.world.isAwake(owner));

    // Several at once: with as much on both sides it stays level.
    Game level;
    level.level.addGrid(floorAt160());
    level.block(crate(10, 10), {200, 155});
    const std::size_t board = level.add(crate(100, 8), {200, 146});
    for (int i = 0; i < 120; ++i) {
        level.world.weighDown(level.bodies[board].owner, {160, 142}, 3.0f);
        level.world.weighDown(level.bodies[board].owner, {240, 142}, 3.0f);
        level.step();
    }
    CHECK(std::abs(level.of(board).rotation) < 0.2f);

    // What floats does not sink, a ball does not roll away under somebody's feet, and what
    // falls does not fall faster.
    Game other;
    other.level.addGrid(floorAt160());
    RigidSettings floating;
    floating.gravity = 0.0f;
    const std::size_t raft = other.add(crate(40, 8), {100, 100}, {}, floating);
    const std::size_t round = other.add(ball(12.0f), {300, 148});
    const std::size_t falling = other.add(crate(), {500, -400});
    const std::size_t alone = other.add(crate(), {600, -400});
    other.step(10);
    for (int i = 0; i < 30; ++i) {
        other.world.weighDown(other.bodies[raft].owner, {115, 96}, 5.0f);
        other.world.weighDown(other.bodies[round].owner, {305, 137}, 5.0f);
        other.world.weighDown(other.bodies[falling].owner, other.of(falling).position, 5.0f);
        other.step();
    }
    CHECK(other.of(raft).position == Vec2{100, 100});
    CHECK(other.of(raft).rotation == 0.0f);
    CHECK(std::abs(other.of(round).position.x - 300.0f) < 0.1f);
    CHECK(other.of(falling).position.y == other.of(alone).position.y); // (both still in the air)
    CHECK(other.of(alone).position.y < 0.0f);
    // Numbers that are none, and bodies there are not, do no harm.
    other.world.weighDown(other.bodies[round].owner, {std::numeric_limits<float>::quiet_NaN(), 0}, 1.0f);
    other.world.weighDown(other.bodies[round].owner, {300, 140}, std::numeric_limits<float>::infinity());
    other.world.weighDown(other.bodies[round].owner, {300, 140}, -1.0f);
    other.world.weighDown(77, {300, 140}, 1.0f);
    other.step(5);
    CHECK(std::abs(other.of(round).position.x - 300.0f) < 0.1f);
}

TEST_CASE("RigidWorld: what is put into a character goes through it until they part") {
    Game g;
    g.level.addGrid(floorAt160());
    g.characters.push_back({500, {crate(12, 24)}, {200, 148}});
    std::vector<SolidOwner> through;
    const auto passes = [&] {
        through.clear();
        g.world.passingThrough(500, through);
        return through;
    };
    SUBCASE("thrown sideways from the hand") {
        const std::size_t thrown = g.add(crate(8, 8), {203, 148}, {300, -100});
        const std::size_t other = g.add(ball(4), {240, 156});
        g.step();
        CHECK(passes() == std::vector<SolidOwner>{1});
        CHECK(g.of(thrown).position.x == doctest::Approx(208).epsilon(1e-3)); // nothing slowed it
        CHECK(g.of(thrown).velocity.x == doctest::Approx(300).epsilon(1e-3));
        g.step(3);
        CHECK(passes().empty());
        g.step(60);
        CHECK(g.of(thrown).position.x > 260.0f);
        // It is as solid as any other when it comes back.
        g.bodies[thrown].state = {{260, 156}, 0.0f, {-300, 0}, 0.0f, false};
        g.bodies[other].state.position = {300, 156};
        g.step(60);
        CHECK(passes().empty());
        CHECK(g.of(thrown).position.x > 209.9f);
    }
    SUBCASE("straight up: it comes down on the head") {
        const std::size_t up = g.add(crate(8, 8), {200, 148}, {0, -260});
        g.step(120);
        CHECK(passes().empty());
        CHECK(g.of(up).position.y == doctest::Approx(132).epsilon(1e-3));
        CHECK(g.of(up).onGround);
    }
    SUBCASE("someone who appears in a crate can walk out of it, and not back in") {
        const std::size_t box = g.add(crate(), {100, 152});
        g.step(120);
        CHECK_FALSE(g.world.isAwake(1));
        g.characters[0].position = {104, 148};
        for (int i = 0; i < 30; ++i) {
            g.step();
            CHECK(passes() == std::vector<SolidOwner>{1});
            CHECK(g.of(box).position.x == doctest::Approx(100).epsilon(1e-3));
        }
        while (g.characters[0].position.x < 116.0f) {
            g.characters[0].position.x += 2.0f;
            g.step();
            CHECK(g.of(box).position.x == doctest::Approx(100).epsilon(1e-3));
        }
        CHECK(passes().empty());
        g.characters[0].position.x -= 4.0f; // small steps push it away
        g.step(20);
        CHECK(passes().empty());
        CHECK(g.of(box).position.x < 98.5f);
    }
}

TEST_CASE("RigidWorld: another thing of the same owner starts anew") {
    Game g;
    g.level.addGrid(floorAt160());
    const std::size_t box = g.add(crate(), {100, 60}, {}, upright());
    g.step(120);
    REQUIRE(g.of(box).onGround);
    REQUIRE_FALSE(g.world.isAwake(1));
    g.world.forget(1);
    g.world.forget(77); // never heard of
    CHECK(g.world.stateOf(1) == nullptr);
    CHECK(g.world.stats().bodies == 0);
    g.bodies[box].state = {{100, 100}, 0.0f, {50, 0}, 0.0f, false};
    g.step();
    CHECK(g.world.isAwake(1));
    CHECK(g.of(box).velocity.x == doctest::Approx(50).epsilon(1e-3));
    CHECK(g.of(box).velocity.y > 10.0f);
}

TEST_CASE("RigidWorld: fast things do not go through walls") {
    RigidSettings s;
    s.maxSpeed = 6000.0f;
    s.gravity = 0.0f;
    s.friction = 0.0f;
    for (const bool ofTiles : {false, true}) {
        CAPTURE(ofTiles);
        Game g;
        if (ofTiles) {
            SolidGrid wall = tiles({"#", "#", "#", "#", "#", "#", "#", "#"}, 4.0f);
            wall.origin = {398, 84};
            g.level.addGrid(wall);
        } else {
            g.block(crate(4, 32), {400, 100});
        }
        g.add(ball(3), {100, 100}, {6000, 0}, s);
        g.add(crate(6, 6), {80, 92}, {5000, 0}, s);
        g.step(30);
        CHECK(g.of(0).position.x < 396.0f);
        CHECK(g.of(1).position.x < 396.0f);
    }
    // Nor through other bodies or moving doors.
    Game g;
    RigidSettings heavy = s;
    heavy.mass = 1000.0f;
    g.add(ball(3), {100, 100}, {6000, 0}, s);
    g.add(crate(6, 32), {300, 100}, {}, heavy);
    g.block(crate(4, 32), {80, 100});
    g.step();
    for (int i = 0; i < 10; ++i) {
        g.solids[0].position.x -= 1.0f;
        g.step();
    }
    CHECK(g.of(0).position.x < 298.0f);
    CHECK(g.of(0).position.x > 60.0f);
}

TEST_CASE("RigidWorld: seen from above, and other settings") {
    SUBCASE("friction works against every movement when there is no gravity") {
        Game g;
        RigidSettings s;
        s.gravity = 0.0f;
        g.add(crate(), {100, 100}, {180, 240}, s);
        g.bodies[0].state.spin = 720.0f;
        g.step(120);
        CHECK(g.of(0).position.x - 100.0f == doctest::Approx(0.6 * 75.0).epsilon(0.05)); // 300 * 300 / 1200 = 75
        CHECK(g.of(0).position.y - 100.0f == doctest::Approx(0.8 * 75.0).epsilon(0.05));
        CHECK_FALSE(g.world.isAwake(1));
        CHECK_FALSE(g.of(0).onGround);
        CHECK(g.of(0).rotation != 0.0f);
    }
    SUBCASE("drag only in the air, and top speeds") {
        Game g;
        RigidSettings s;
        s.drag = 3.0f;
        s.maxSpeed = 250.0f;
        g.add(crate(), {100, 100}, {400, 0}, s);
        g.step();
        CHECK(g.of(0).velocity.x == doctest::Approx(250.0 / 1.05).epsilon(0.001));
        g.step(600);
        CHECK(std::abs(g.of(0).velocity.x) < 0.1f);
        CHECK(g.of(0).velocity.y == doctest::Approx(250).epsilon(0.001)); // it would reach 285
    }
    SUBCASE("gravity upwards: the ceiling is the ground") {
        Game g;
        g.level.addGrid(tiles({"##########", "..........", "..........", ".........."}));
        RigidSettings s;
        s.gravity = -900.0f;
        g.add(crate(), {80, 50}, {}, s);
        g.step(100);
        CHECK(g.of(0).position.y == doctest::Approx(24).epsilon(0.001));
        CHECK(g.of(0).onGround);
    }
    SUBCASE("a body that does not turn keeps its angle") {
        Game g;
        g.level.addGrid(floorAt160());
        g.add(crate(24, 8), {100, 60}, {50, 0}, upright());
        g.bodies[0].state.rotation = 30.0f;
        g.bodies[0].state.spin = 90.0f;
        g.step(120);
        CHECK(g.of(0).rotation == 30.0f);
        CHECK(g.of(0).spin == 0.0f);
    }
}

TEST_CASE("RigidWorld: strange numbers do no harm") {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    Game g;
    g.level.addGrid(floorAt160());
    RigidSettings bad;
    bad.gravity = inf;
    bad.bounce = nan;
    bad.friction = -5.0f;
    bad.drag = inf;
    bad.mass = 0.0f;
    bad.maxSpeed = nan;
    bad.rollingFriction = nan;
    g.add(crate(), {100, 100}, {nan, inf}, bad);
    g.add(crate(), {nan, 100});
    g.add(crate(), {200, 100});
    g.add(ball(0.0f), {220, 100});
    g.add(crate(0.001f, 40.0f), {240, 100});
    g.bodies.push_back({9, {}, {}, {}}); // no shape at all
    g.block(crate(), {nan, 0});
    g.block(crate(), {0, 0}, inf);
    g.block({Convex{}, false}, {50, 50});
    g.characters.push_back({500, {crate()}, {0, -inf}, 0.0f});
    g.step(60);
    for (const auto& b : g.bodies) {
        CHECK(std::isfinite(b.state.velocity.x));
        CHECK(std::isfinite(b.state.velocity.y));
        CHECK(std::isfinite(b.state.rotation));
    }
    CHECK(g.of(2).position.y == doctest::Approx(152).epsilon(0.001));

    // Lost far away; a script brings it back.
    g.bodies[2].state.position = {5.0e6f, 0};
    g.step(5);
    CHECK(g.of(2).position.x == 5.0e6f);
    CHECK_FALSE(g.world.isAwake(3));
    g.bodies[2].state.position = {200, 100};
    g.step(60);
    CHECK(g.of(2).position.y == doctest::Approx(152).epsilon(0.001));
    // One that falls for ever is stopped in the end.
    Game h;
    RigidSettings fast;
    fast.gravity = 10000.0f;
    fast.maxSpeed = 100000.0f;
    h.add(crate(), {0, 900000}, {0, 100000}, fast);
    h.step(200);
    CHECK(h.of(0).position.y <= 1.0e6f);
    CHECK_FALSE(h.world.isAwake(1));
    CHECK(h.of(0).velocity == Vec2{});
}

TEST_CASE("RigidWorld: owners change what they are, and clear() forgets everything") {
    Game g;
    g.level.addGrid(floorAt160());
    g.world.solid(1, {200, 100}, 0.0f, std::vector{crate(64, 8)});
    g.world.step(g.dt, g.level);
    CHECK(g.world.stats().solids == 1);
    CHECK(g.world.stateOf(1) == nullptr);
    g.add(crate(), {200, 52}); // owner 1 becomes a body
    g.step(60);
    CHECK(g.world.stats().solids == 0);
    CHECK(g.of(0).position.y == doctest::Approx(152).epsilon(0.001));
    CHECK(g.world.stateOf(2) == nullptr);
    CHECK_FALSE(g.world.isAwake(2));
    // Another shape for the same body.
    g.bodies[0].pieces = {crate(16, 32)};
    g.step(90);
    CHECK(g.of(0).position.y == doctest::Approx(144).epsilon(0.002));
    g.world.clear();
    CHECK(g.world.stateOf(1) == nullptr);
    CHECK(g.world.stats().bodies == 0);
    CHECK(g.world.stats().tileShapes == 0);
    g.step(5);
    CHECK(g.world.stats().bodies == 1);
}

TEST_CASE("RigidWorld: the mass of shapes") {
    const auto same = [](const RigidMass& ours, const b2MassData& theirs) {
        CHECK(ours.centre.x == doctest::Approx(static_cast<double>(theirs.center.x)).epsilon(0.001));
        CHECK(ours.centre.y == doctest::Approx(static_cast<double>(theirs.center.y)).epsilon(0.001));
        const double inertia = static_cast<double>(theirs.rotationalInertia) / static_cast<double>(theirs.mass);
        CHECK(ours.inertia == doctest::Approx(inertia).epsilon(0.001));
    };
    const b2Circle circle{{3, 4}, 5};
    const RigidPiece disc{circleShape({3, 4}, 5), false};
    same(massOf(std::vector{disc}), b2ComputeCircleMass(&circle, 1.0f));

    const Convex pill = capsuleShape({2, 1}, {30, 10}, turnOf(25));
    const b2Capsule capsule{{pill.points[0].x, pill.points[0].y}, {pill.points[1].x, pill.points[1].y}, pill.radius};
    same(massOf(std::vector{RigidPiece{pill, false}}), b2ComputeCapsuleMass(&capsule, 1.0f));

    const Convex shape = boxShape({5, -3}, {20, 6}, turnOf(40));
    std::vector<b2Vec2> corners;
    for (const Vec2 p : shape.corners())
        corners.push_back({p.x, p.y});
    const b2Hull hull = b2ComputeHull(corners.data(), static_cast<int>(corners.size()));
    const b2Polygon polygon = b2MakePolygon(&hull, 0.0f);
    same(massOf(std::vector{RigidPiece{shape, false}}), b2ComputePolygonMass(&polygon, 1.0f));

    // Two crates side by side weigh like one long one.
    const RigidMass both = massOf(
        std::vector{RigidPiece{boxShape(Rect{0, 0, 10, 10}), false}, RigidPiece{boxShape(Rect{10, 0, 10, 10}), false}});
    const RigidMass one = massOf(std::vector{RigidPiece{boxShape(Rect{0, 0, 20, 10}), false}});
    CHECK(both.centre.x == doctest::Approx(10));
    CHECK(both.centre.y == doctest::Approx(5));
    CHECK(both.inertia == doctest::Approx(static_cast<double>(one.inertia)));
    CHECK(massOf({}).inertia > 0.0f);

    // A hammer: heavy at one end, so it lands on its head.
    Game g;
    g.level.addGrid(floorAt160());
    Game::Body hammer;
    hammer.owner = 1;
    hammer.pieces = {{boxShape(Rect{-20, -2, 30, 4}), false}, {boxShape(Rect{10, -9, 12, 18}), false}};
    hammer.state.position = {200, 100};
    g.bodies.push_back(hammer);
    g.step(200);
    CHECK_FALSE(g.world.isAwake(1));
    CHECK(g.of(0).position.y > 145.0f);
}

TEST_CASE("RigidWorld: the same whatever the tick rate") {
    std::vector<Vec2> ends;
    for (const float rate : {20.0f, 30.0f, 60.0f}) {
        CAPTURE(rate);
        Game g;
        g.dt = 1.0f / rate;
        g.level.addGrid(floorAt160(200));
        for (int i = 0; i < 6; ++i)
            g.add(crate(), {200, 152.0f - 16.0f * static_cast<float>(i)});
        g.add(ball(), {400, 100}, {150, 0});
        g.step(static_cast<int>(rate * 6.0f));
        CHECK(std::abs(g.of(5).position.y - 72.0f) < 0.6f);
        ends.push_back(g.of(6).position);
    }
    CHECK(std::abs(ends[0].x - ends[2].x) < 0.5f);
    CHECK(std::abs(ends[1].x - ends[2].x) < 0.5f);
}

// Replays, multiplayer and the recorded playthroughs of the test games need
// the same result on every computer, phone and server, to the last bit.
// The number below was worked out on Linux (x64); it only changes when Box2D
// or our use of it changes (tools/update_box2d.py).
TEST_CASE("RigidWorld: the same everywhere") {
    Game g;
    std::vector<std::string> rows(40, std::string(60, '.'));
    rows[39] = std::string(60, '#');
    for (std::size_t y = 0; y < 39; ++y)
        rows[y].front() = rows[y].back() = '#';
    for (std::size_t i = 0; i < 6; ++i) {
        rows[33 + i][1 + i] = '\\';
        for (std::size_t x = 1; x < 1 + i; ++x)
            rows[33 + i][x] = '#';
        rows[33 + i][58 - i] = '/';
        for (std::size_t x = 59 - i; x < 59; ++x)
            rows[33 + i][x] = '#';
    }
    for (std::size_t x = 20; x < 30; ++x)
        rows[24][x] = x % 4 == 3 ? '#' : '-';
    g.level.addGrid(tiles(std::vector<std::string_view>(rows.begin(), rows.end())));
    g.block(crate(160, 10), {300, 330}, 20.0f);
    g.block(ball(20), {520, 420});
    g.block(crate(96, 8, true), {700, 400});
    g.characters.push_back({500, {{capsuleShape({}, {12, 24}, {}), false}}, {600, 612}, 0.0f});
    const std::vector<Vec2> kite{{0, -14}, {9, 0}, {0, 8}, {-9, 0}};
    Convex kiteShape;
    kiteShape.count = 4;
    std::copy(kite.begin(), kite.end(), kiteShape.points.begin());
    for (int i = 0; i < 80; ++i) {
        const RigidPiece pieces[] = {
            crate(14, 14), ball(7), {capsuleShape({}, {10, 22}, {}), false}, {kiteShape, false}};
        RigidSettings s;
        s.bounce = static_cast<float>(i % 5) * 0.2f;
        s.friction = 200.0f * static_cast<float>(1 + i % 4);
        s.mass = i % 7 == 0 ? 5.0f : 1.0f;
        s.drag = i % 6 == 0 ? 0.5f : 0.0f;
        s.turns = i % 11 != 0;
        if (i % 20 == 19) s.gravity = i % 40 == 39 ? 0.0f : -300.0f;
        g.add(pieces[i % 4], {200.0f + 30.0f * static_cast<float>(i % 18), 260.0f - 28.0f * static_cast<float>(i / 18)},
              {static_cast<float>(i % 9) * 20.0f - 80.0f, 0}, s);
        g.bodies.back().state.rotation = static_cast<float>(i * 17 % 90);
    }
    for (int tick = 0; tick < 480; ++tick) {
        const Turn swing = turnOf(tick * 3.0);
        g.solids[0].rotation = 20.0f * swing.c;
        g.solids[2].position = {700.0f + 60.0f * swing.s, 400.0f};
        g.characters[0].position.x = 600.0f - static_cast<float>(tick % 240);
        for (std::size_t i = 0; i < 4; ++i) {
            const RigidState& s = g.of(i * 9);
            g.world.push(g.bodies[i * 9].owner, s.position - Vec2{7, 2}, {1, 0}, 60.0f);
        }
        g.step();
    }
    std::uint64_t hash = 14695981039346656037ull;
    for (const auto& b : g.bodies) {
        for (const float value : {b.state.position.x, b.state.position.y, b.state.rotation, b.state.velocity.x,
                                  b.state.velocity.y, b.state.spin}) {
            CHECK(std::isfinite(value));
            std::uint32_t bits = 0;
            std::memcpy(&bits, &value, sizeof bits);
            for (int k = 0; k < 4; ++k) {
                hash ^= (bits >> (8 * k)) & 0xff;
                hash *= 1099511628211ull;
            }
        }
    }
    CHECK(hash == 8447147113046892603ull);
}
