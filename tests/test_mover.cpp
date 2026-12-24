// Characters of every shape among solids of every shape (CollisionWorld::moveShape).
#include "px/core/Math.hpp"
#include "px/physics/CollisionWorld.hpp"

#include <doctest.h>

#include <cmath>
#include <cstdint>
#include <string_view>
#include <vector>

using namespace px;
using namespace px::physics;

namespace {

struct Dice {
    std::uint32_t state = 1;
    std::uint32_t next() {
        state = state * 1664525u + 1013904223u;
        return state >> 8;
    }
    float between(float lo, float hi) { return lo + (hi - lo) * static_cast<float>(next() % 100000) / 99999.0f; }
    int below(int n) { return static_cast<int>(next() % static_cast<std::uint32_t>(n)); }
};

// 16-pixel tiles from a drawing: # solid, = one-way, / and \ slopes.
SolidGrid tiles(std::initializer_list<std::string_view> rows) {
    SolidGrid g;
    g.height = static_cast<int>(rows.size());
    g.width = static_cast<int>(rows.begin()->size());
    for (const std::string_view row : rows) {
        for (const char c : row) {
            const Shape s = c == '#'    ? Shape::Solid
                            : c == '='  ? Shape::OneWay
                            : c == '/'  ? Shape::SlopeUpRight
                            : c == '\\' ? Shape::SlopeUpLeft
                                        : Shape::Empty;
            g.solid.push_back(static_cast<std::uint8_t>(s));
        }
    }
    return g;
}

// Something that walks: gravity, a wanted speed, jumps.
struct Walker {
    const CollisionWorld& world;
    std::vector<Convex> pieces;
    Vec2 velocity{};
    bool ground = false;
    MoveResult last{};
    bool floating = false;

    Walker(const CollisionWorld& w, const Convex& shape) : world(w), pieces{shape} {}

    void tick(float speed, float gravity = 900.0f) {
        velocity.x = speed;
        if (!floating) velocity.y = std::min(velocity.y + gravity / 60.0f, 500.0f);
        const Vec2 delta = velocity * (1.0f / 60.0f);
        const float snap = ground && velocity.y >= 0.0f ? std::abs(delta.x) + 1.0f : 0.0f;
        last = world.moveShape(pieces, delta, {snap, {}, floating});
        for (Convex& p : pieces)
            p = movedBy(p, last.moved);
        ground = last.hitBottom;
        if (last.hitBottom && velocity.y > 0.0f) velocity.y = 0.0f;
        if (last.hitTop && velocity.y < 0.0f) velocity.y = 0.0f;
    }
    void ticks(int count, float speed) {
        for (int i = 0; i < count; ++i)
            tick(speed);
    }
    void jump(float speed) {
        velocity.y = -speed;
        ground = false;
    }
    [[nodiscard]] Rect box() const {
        Rect b = boundsOf(pieces.front());
        for (const Convex& p : pieces)
            b = unite(b, boundsOf(p));
        return b;
    }
};

Convex anyShape(Dice& dice, Vec2 at, float smallest, float largest) {
    const Vec2 size{dice.between(smallest, largest), dice.between(smallest, largest)};
    const Turn turn = turnOf(static_cast<double>(dice.between(-180.0f, 180.0f)));
    switch (dice.below(5)) {
    case 0: return boxShape(at, size, turn);
    case 1: return circleShape(at, size.x * 0.5f);
    case 2: return capsuleShape(at, size, turn);
    case 3: return boxShape(Rect::fromCenter(at, size));
    default: {
        std::vector<Vec2> cloud;
        for (int i = 0; i < 6; ++i)
            cloud.push_back(at + Vec2{dice.between(-size.x, size.x), dice.between(-size.y, size.y)} * 0.6f);
        const auto pieces = convexPieces(convexHull(cloud));
        return pieces.empty() ? circleShape(at, size.x * 0.5f) : pieces.front();
    }
    }
}

} // namespace

TEST_CASE("Moving shapes: a box among boxes moves as it always did") {
    // The same box twice goes by the shapes; once, by the old arithmetic.
    Dice dice;
    int different = 0;
    int stood = 0;
    for (int world = 0; world < 60; ++world) {
        CollisionWorld w;
        SolidGrid g;
        g.width = 16;
        g.height = 12;
        for (int i = 0; i < g.width * g.height; ++i) {
            const int r = dice.below(100);
            g.solid.push_back(
                static_cast<std::uint8_t>(r < 22 ? Shape::Solid : (r < 30 ? Shape::OneWay : Shape::Empty)));
        }
        w.addGrid(g);
        for (int i = 0; i < 4; ++i) {
            const Rect box{static_cast<float>(dice.below(240)), static_cast<float>(dice.below(180)),
                           static_cast<float>(4 + dice.below(40)), static_cast<float>(4 + dice.below(20))};
            w.addBox(box, static_cast<SolidOwner>(5 + i), dice.below(3) == 0 ? Shape::OneWay : Shape::Solid);
        }
        Rect box{dice.between(0, 230), dice.between(0, 150), static_cast<float>(4 + dice.below(20)),
                 static_cast<float>(4 + dice.below(24))};
        Vec2 v{};
        bool ground = false;
        for (int step = 0; step < 200; ++step) {
            if (dice.below(20) == 0) v.x = dice.between(-300, 300);
            v.y = std::min(v.y + 15.0f, 500.0f);
            if (ground && dice.below(15) == 0) {
                v.y = -300.0f;
                ground = false;
            }
            const Vec2 delta = v * (1.0f / 60.0f);
            const float snap = ground && v.y >= 0.0f ? std::abs(delta.x) + 1.0f : 0.0f;
            const MoveResult a = w.moveBox(box, delta, snap);
            const Convex twice[] = {boxShape(box), boxShape(box)};
            const MoveResult b = w.moveShape(twice, delta, {snap, {}, false});
            const bool same = std::abs(a.moved.x - b.moved.x) < 0.001f && std::abs(a.moved.y - b.moved.y) < 0.001f;
            // Falling exactly as far as the floor may count as landing now or in the next tick.
            const bool flags = a.hitLeft == b.hitLeft && a.hitRight == b.hitRight && a.hitTop == b.hitTop &&
                               a.hitBottom == b.hitBottom && a.groundOwner == b.groundOwner &&
                               a.wallOwner == b.wallOwner;
            const bool justThere = std::abs(a.moved.y - delta.y) < 0.001f;
            if (!same || (!flags && !justThere)) ++different;
            stood += a.hitBottom ? 1 : 0;
            box = a.box;
            ground = a.hitBottom;
            if ((a.hitBottom && v.y > 0.0f) || (a.hitTop && v.y < 0.0f)) v.y = 0.0f;
            if (a.hitLeft || a.hitRight) v.x = 0.0f;
            if (box.y > 300.0f) {
                box = {dice.between(0, 230), dice.between(0, 100), box.w, box.h};
                v = {};
            }
        }
    }
    CHECK(different == 0);
    CHECK(stood > 2000);
}

TEST_CASE("Moving shapes: nothing gets into anything, whatever its shape") {
    Dice dice{5};
    int moves = 0;
    int stood = 0;
    int walls = 0;
    int ceilings = 0;
    float worst = 0.0f;
    for (int world = 0; world < 120; ++world) {
        CollisionWorld w;
        SolidGrid g;
        g.width = 20;
        g.height = 14;
        std::vector<Convex> solid; // what must not be entered (one-way floors may be)
        for (int y = 0; y < g.height; ++y) {
            for (int x = 0; x < g.width; ++x) {
                const int r = dice.below(100);
                Shape s = Shape::Empty;
                if (r < 14 || y == g.height - 1)
                    s = Shape::Solid;
                else if (r < 18)
                    s = Shape::OneWay;
                else if (r < 21)
                    s = Shape::SlopeUpRight;
                else if (r < 24)
                    s = Shape::SlopeUpLeft;
                g.solid.push_back(static_cast<std::uint8_t>(s));
                if (s == Shape::Solid) {
                    solid.push_back(
                        boxShape(Rect{static_cast<float>(x) * 16.0f, static_cast<float>(y) * 16.0f, 16, 16}));
                }
            }
        }
        w.addGrid(g);
        for (int i = 0; i < 10; ++i) {
            const Convex c = anyShape(dice, {dice.between(0, 320), dice.between(0, 220)}, 6, 50);
            const bool oneWay = dice.below(5) == 0;
            const auto owner = static_cast<SolidOwner>(5 + i);
            w.addShape(c, owner, oneWay, !oneWay && dice.below(3) == 0 ? owner : kNoOwner);
            if (!oneWay) solid.push_back(c);
        }
        const auto deepest = [&](const std::vector<Convex>& pieces) {
            float d = 0.0f;
            for (const Convex& p : pieces) {
                const Rect b = boundsOf(p);
                for (const Convex& s : solid) {
                    if (b.intersects(boundsOf(s))) d = std::max(d, -gapBetween(p, s).distance);
                }
            }
            return d;
        };
        std::vector<Convex> pieces;
        const auto place = [&] {
            for (int tries = 0; tries < 200; ++tries) {
                const Vec2 at{dice.between(20, 300), dice.between(0, 180)};
                pieces = {anyShape(dice, at, 5, 20)};
                if (dice.below(3) == 0) {
                    pieces.push_back(anyShape(dice, at + Vec2{dice.between(-8, 8), dice.between(-8, 8)}, 5, 16));
                }
                // (Upright boxes among tiles only have the old rules, which let slopes lift them into a ceiling.)
                if ((pieces.size() > 1 || !uprightBox(pieces.front())) && deepest(pieces) <= 0.0f) return true;
            }
            return false;
        };
        if (!place()) continue;
        Vec2 v{};
        bool ground = false;
        const bool floating = world % 4 == 3;
        for (int step = 0; step < 150; ++step) {
            if (dice.below(20) == 0) v = {dice.between(-400, 400), floating ? dice.between(-400, 400) : v.y};
            if (!floating) v.y = std::min(v.y + 15.0f, 500.0f);
            if (!floating && ground && dice.below(15) == 0) {
                v.y = -300.0f;
                ground = false;
            }
            const Vec2 delta = v * (1.0f / 60.0f);
            const float snap = ground && !floating && v.y >= 0.0f ? std::abs(delta.x) + 1.0f : 0.0f;
            const MoveResult r = w.moveShape(pieces, delta, {snap, {}, floating});
            ++moves;
            for (Convex& p : pieces)
                p = movedBy(p, r.moved);
            worst = std::max(worst, deepest(pieces));
            // No further than it wanted to go, but for hills, sliding and steps.
            const float far = std::abs(delta.x) + std::abs(delta.y);
            REQUIRE(std::abs(r.moved.x) <= far + 0.1f);
            REQUIRE(std::abs(r.moved.y) <= std::abs(delta.y) + 2.4f * std::abs(delta.x) + snap + 0.6f);
            stood += r.hitBottom ? 1 : 0;
            walls += r.hitLeft || r.hitRight ? 1 : 0;
            ceilings += r.hitTop ? 1 : 0;
            ground = r.hitBottom;
            if ((r.hitBottom && v.y > 0.0f) || (r.hitTop && v.y < 0.0f)) v.y = 0.0f;
            if ((r.hitLeft && v.x < 0.0f) || (r.hitRight && v.x > 0.0f)) v.x = 0.0f;
            const Rect b = boundsOf(pieces.front());
            if (b.y > 260.0f || b.y < -500.0f || std::abs(b.x) > 600.0f) {
                if (!place()) break;
                v = {};
                ground = false;
            }
        }
    }
    CHECK(moves > 10000);
    CHECK(stood > 2000);
    CHECK(walls > 200);
    CHECK(ceilings > 100);
    CHECK(worst < 0.021f);
}

TEST_CASE("Moving shapes: round and tall characters on tiles") {
    CollisionWorld w;
    w.addGrid(tiles({
        "....................",
        "....................",
        "...............====.",
        "....................",
        "#........../##\\....#",
        "#........./####\\...#",
        "####################",
    }));
    SUBCASE("a ball lands, runs over the seams at full speed and stops at the wall") {
        Walker p(w, circleShape({30, 60}, 8));
        p.ticks(60, 0);
        CHECK(p.ground);
        CHECK(p.box().bottom() == doctest::Approx(96).epsilon(1e-5));
        for (int i = 0; i < 50; ++i) {
            const float before = p.box().x;
            p.tick(120);
            REQUIRE(p.ground);
            REQUIRE(p.box().x - before == doctest::Approx(2).epsilon(1e-4));
            REQUIRE(std::abs(p.box().bottom() - 96.0f) < 0.02f);
        }
        p.ticks(120, -120);
        CHECK(p.last.hitLeft);
        CHECK(p.box().left() == doctest::Approx(16).epsilon(1e-4));
        CHECK(p.last.hitCount == 1);
        CHECK(p.last.hits[0].normal == Vec2{1, 0});
        CHECK(p.last.hits[0].point.x == doctest::Approx(16).epsilon(1e-4));
        CHECK(p.last.hits[0].point.y == doctest::Approx(88).epsilon(1e-3));
    }
    SUBCASE("a capsule goes over the hill without losing speed or leaving the ground") {
        Walker p(w, capsuleShape({120, 84}, {12, 24}));
        p.ticks(20, 0);
        CHECK(p.ground);
        float highest = 200.0f;
        for (int i = 0; i < 80; ++i) {
            const float before = p.box().x;
            p.tick(120);
            REQUIRE(p.ground);
            REQUIRE(p.box().x - before == doctest::Approx(2).epsilon(1e-3));
            highest = std::min(highest, p.box().bottom());
        }
        CHECK(highest == doctest::Approx(64).epsilon(1e-3)); // the top of the hill
        CHECK(p.box().x > 250.0f);
        CHECK(p.box().bottom() == doctest::Approx(96).epsilon(1e-3));
    }
    SUBCASE("they jump up through a thin floor, stand on it and fall off its end") {
        for (const Convex& shape : {circleShape({272, 88}, 8), capsuleShape({272, 84}, {12, 24}),
                                    boxShape({272, 84}, {14, 14}, turnOf(30))}) {
            Walker p(w, shape);
            p.ticks(30, 0);
            REQUIRE(p.ground);
            p.jump(420);
            p.ticks(90, 0);
            CHECK(p.ground);
            CHECK(p.box().bottom() == doctest::Approx(32).epsilon(1e-3));
            p.ticks(60, 100);
            CHECK_FALSE(p.ground);
        }
    }
    SUBCASE("a head start on a slope does not make a jump higher") {
        const auto height = [&](float speed) {
            Walker p(w, circleShape({186, 70}, 6));
            p.ticks(30, 0);
            REQUIRE(p.ground);
            const float from = p.box().bottom();
            p.jump(200);
            p.tick(speed);
            return from - p.box().bottom();
        };
        CHECK(height(200) == doctest::Approx(height(0)).epsilon(0.01));
    }
}

TEST_CASE("Moving shapes: hills, steep sides and hollows") {
    const auto ramp = [](float degrees) { // rising to the right, its surface through (100, 200)
        const Turn t = turnOf(static_cast<double>(-degrees));
        return boxShape(Vec2{100, 200} + t.apply({0, 100}), {2000, 200}, t);
    };
    SUBCASE("ground up to 50 degrees is walked up at full speed, and down without leaving it") {
        for (const float degrees : {10.0f, 30.0f, 45.0f, 49.0f}) {
            CAPTURE(degrees);
            CollisionWorld w;
            w.addShape(ramp(degrees), 7);
            for (const Convex& shape : {boxShape(Rect{94, 170, 12, 20}), circleShape({100, 180}, 8)}) {
                Walker p(w, shape);
                p.ticks(60, 0);
                REQUIRE(p.ground);
                CHECK(p.last.groundOwner == 7);
                const Rect rest = p.box();
                p.ticks(60, 0);
                CHECK(p.box().x == doctest::Approx(rest.x).epsilon(1e-6)); // it stays where it is
                CHECK(p.box().y == doctest::Approx(rest.y).epsilon(1e-4));
                const Rect from = p.box();
                p.ticks(30, 180);
                CHECK(p.box().x - from.x == doctest::Approx(90).epsilon(1e-3));
                const float rise = 90.0f * std::tan(degrees * 0.0174532925f);
                CHECK(from.y - p.box().y == doctest::Approx(rise).epsilon(1e-2));
                for (int i = 0; i < 30; ++i) {
                    p.tick(-180);
                    REQUIRE(p.ground);
                }
                CHECK(p.box().y == doctest::Approx(from.y).epsilon(1e-3));
            }
        }
    }
    SUBCASE("steeper is a wall from below and a slide from above") {
        CollisionWorld w;
        w.addShape(ramp(65), 7);
        w.addBox({-300, 200, 400, 40}, 8);
        Walker p(w, boxShape(Rect{0, 180, 12, 20}));
        p.ticks(60, 100);
        CHECK(p.ground);
        CHECK(p.last.hitRight);
        CHECK(p.last.wallOwner == 7);
        CHECK(p.box().bottom() == doctest::Approx(200));
        Walker q(w, circleShape({160, 0}, 8));
        q.ticks(120, 0);
        CHECK(q.ground);
        CHECK(q.box().right() < 110.0f); // down at the foot of it
        CHECK(q.box().bottom() == doctest::Approx(200).epsilon(1e-3));
    }
    SUBCASE("between two steep sides it stands") {
        CollisionWorld w;
        w.addShape(boxShape({0, 100}, {40, 200}, turnOf(-25)), 7);
        w.addShape(boxShape({100, 100}, {40, 200}, turnOf(25)), 8);
        Walker p(w, circleShape({52, 20}, 12));
        p.ticks(240, 0);
        CHECK(p.ground);
        const Rect rest = p.box();
        p.ticks(30, 0);
        CHECK(p.box().y == doctest::Approx(rest.y).epsilon(1e-3));
        p.jump(300);
        p.ticks(5, 0);
        CHECK(p.box().y < rest.y - 10.0f);
    }
    SUBCASE("the crest of a hill of slope tiles holds what is round") {
        CollisionWorld w;
        w.addGrid(tiles({"......", "../\\..", "./##\\.", "######"}));
        Walker p(w, circleShape({8, 40}, 7));
        for (int i = 0; i < 90; ++i) {
            p.tick(50);
            REQUIRE(p.box().bottom() < 48.1f);
        }
        CHECK(p.box().x > 64.0f);
    }
}

TEST_CASE("Moving shapes: ceilings") {
    CollisionWorld w;
    w.addBox({0, 0, 100, 20});
    SUBCASE("a flat one stops a jump") {
        for (const Convex& shape : {boxShape(Rect{40, 40, 10, 10}), circleShape({45, 45}, 5)}) {
            const MoveResult r = w.moveShape({&shape, 1}, {0, -50});
            CHECK(r.hitTop);
            CHECK(r.moved.y == doctest::Approx(-20).epsilon(1e-5));
            CHECK(r.moved.x == 0.0f);
        }
    }
    SUBCASE("a round head slips past its corner, a square one does not") {
        const Convex round = circleShape({105, 45}, 8);
        const MoveResult r = w.moveShape({&round, 1}, {0, -50});
        CHECK_FALSE(r.hitTop);
        CHECK(r.moved.y < -35.0f);
        CHECK(r.moved.x > 2.9f);
        CHECK(r.moved.x < 5.0f);
        const Convex square = boxShape(Rect{95, 37, 16, 16});
        CHECK(w.moveShape({&square, 1}, {0, -50}).hitTop);
    }
    SUBCASE("a low slanting one stops who walks under it") {
        CollisionWorld low;
        low.addBox({-100, 100, 400, 20});
        low.addShape(boxShape({100, 60}, {120, 10}, turnOf(30)), 5); // comes down to the right
        Walker p(low, capsuleShape({40, 88}, {12, 24}));
        p.ticks(120, 90);
        CHECK(p.ground);
        CHECK(p.last.hitRight);
        CHECK(p.last.wallOwner == 5);
        CHECK(p.box().bottom() == doctest::Approx(100).epsilon(1e-3));
    }
}

TEST_CASE("Moving shapes: thin floors of any shape") {
    CollisionWorld w;
    w.addShape(boxShape({100, 100}, {120, 8}, turnOf(-20)), 5, true); // a plank, leaning up to the right
    w.addBox({-100, 200, 500, 20});
    for (const Convex& shape : {boxShape(Rect{94, 176, 12, 20}), circleShape({100, 188}, 8)}) {
        Walker p(w, shape);
        p.ticks(20, 0);
        REQUIRE(p.ground);
        CHECK(p.last.groundOwner == kNoOwner);
        p.ticks(20, 100); // under it, freely
        p.ticks(20, -100);
        CHECK(p.box().center().x == doctest::Approx(100).epsilon(1e-3));
        p.jump(500);
        p.ticks(80, 0);
        CHECK(p.ground);
        CHECK(p.last.groundOwner == 5); // up through it and onto it
        const float y = p.box().y;
        p.ticks(10, 120);
        CHECK(p.ground);
        CHECK(p.box().y < y - 6.0f); // up along it
    }
}

TEST_CASE("Moving shapes: things that rest on each other are never level to the last digit") {
    CollisionWorld w;
    w.addBox({0, 100, 200, 20});
    SUBCASE("a crate that sank in a little is stood on, and walked up to") {
        w.addBox({60, 84.06f, 16, 16}, 5, Shape::Solid, 5);
        Walker p(w, boxShape(Rect{64, 70.0f, 10, 14.09f})); // its feet a hair inside the crate
        p.tick(0);
        CHECK(p.ground);
        CHECK(p.last.groundOwner == 5);
        CHECK(p.box().bottom() == doctest::Approx(84.06f).epsilon(1e-6));
        Walker q(w, boxShape(Rect{50.04f, 86, 10, 14}));
        q.tick(60);
        CHECK(q.last.hitRight);
        CHECK(q.last.wallOwner == 5);
        CHECK(q.last.hits[0].body == 5);
        CHECK(q.last.hits[0].normal.x == doctest::Approx(-1));
        CHECK(q.last.hits[0].point.x == doctest::Approx(60).epsilon(1e-2));
        CHECK(q.last.moved.x == 0.0f);
        // Standing still, it is not pushed about by what leans on it.
        for (int i = 0; i < 60; ++i)
            q.tick(0);
        CHECK(q.box().x == doctest::Approx(50.04f).epsilon(1e-6));
    }
    SUBCASE("one that got far into it makes it give way") {
        w.addBox({60, 84, 16, 16}, 5, Shape::Solid, 5);
        Walker p(w, boxShape(Rect{53, 86, 10, 14}));
        p.tick(0);
        CHECK(p.box().right() == doctest::Approx(60.5f).epsilon(1e-3));
        // But not into a wall behind it.
        w.addBox({40, 60, 12.5f, 40});
        Walker q(w, boxShape(Rect{53, 86, 10, 14}));
        q.tick(0);
        CHECK(q.box().left() == doctest::Approx(52.5f).epsilon(1e-3));
    }
    SUBCASE("a ledge of a third of a pixel does not stop anyone, one of a pixel does") {
        w.addBox({60, 84, 16, 16}, 5, Shape::Solid, 5);
        w.addBox({76, 83.7f, 16, 16}, 6, Shape::Solid, 6);
        w.addBox({92, 82.7f, 16, 16}, 7, Shape::Solid, 7);
        for (const Convex& shape : {boxShape(Rect{62, 70, 10, 14}), capsuleShape({67, 72}, {10, 24})}) {
            Walker p(w, shape);
            p.ticks(20, 60);
            CHECK(p.ground);
            CHECK(p.box().right() == doctest::Approx(92).epsilon(1e-2));
            CHECK(p.box().bottom() == doctest::Approx(83.7f).epsilon(1e-3));
        }
    }
    SUBCASE("a board that turns into someone pushes them out of the way") {
        CollisionWorld turning;
        turning.addBox({-200, 100, 600, 20});
        Walker p(turning, boxShape(Rect{40, 80, 12, 20}));
        for (int i = 0; i <= 70; ++i) { // a gate coming down from upright to the right
            turning.clearBoxes();
            turning.addBox({-200, 100, 600, 20});
            const Turn t = turnOf(static_cast<double>(i));
            turning.addShape(boxShape(Vec2{20, 95} + t.apply({0, -40}), {6, 80}, t), 5);
            p.tick(0);
            REQUIRE(p.box().bottom() < 100.01f);
        }
        CHECK(p.box().x > 65.0f);
        CHECK(p.ground);
    }
}

TEST_CASE("Moving shapes: what turns never gets through a wall") {
    // Closed rooms with pillars, and things that drive, jump and turn in them.
    Dice dice{9};
    int steps = 0;
    int tight = 0; // steps that end with it still in something
    for (int world = 0; world < 90; ++world) {
        CollisionWorld w;
        SolidGrid g;
        g.width = 20;
        g.height = 14;
        std::vector<Rect> walls;
        for (int y = 0; y < g.height; ++y) {
            for (int x = 0; x < g.width; ++x) {
                const bool edge = x == 0 || y == 0 || x == g.width - 1 || y == g.height - 1;
                const bool wall = edge || dice.below(100) < (world % 5 == 0 ? 0 : 8);
                g.solid.push_back(static_cast<std::uint8_t>(wall ? Shape::Solid : Shape::Empty));
                if (wall) walls.push_back({static_cast<float>(x) * 16.0f, static_cast<float>(y) * 16.0f, 16, 16});
            }
        }
        if (world % 3 == 1) {
            for (std::size_t i = 0; i < walls.size(); ++i)
                w.addBox(walls[i], static_cast<SolidOwner>(5 + i));
        } else {
            w.addGrid(g);
        }
        const Vec2 size{dice.between(6, 30), dice.between(6, 30)};
        const auto shape = [&, kind = world % 4](Vec2 at, double degrees) {
            const Turn t = turnOf(degrees);
            if (kind == 0) return capsuleShape(at, size, t);
            if (kind == 1) return boxShape(at, size, t);
            const Vec2 h = size * 0.5f;
            const Vec2 arrow[] = {{h.x, 0}, {-h.x, h.y}, {-h.x, -h.y}};
            return placedAt(convexPieces(arrow).front(), at, t);
        };
        const auto deepest = [&](const Convex& c) {
            float d = 0.0f;
            for (const Rect& r : walls) {
                if (r.intersects(boundsOf(c))) d = std::max(d, -gapBetween(c, boxShape(r)).distance);
            }
            return d;
        };
        Vec2 at{};
        double degrees = 0.0;
        do {
            at = {dice.between(16, 300), dice.between(16, 200)};
            degrees = static_cast<double>(dice.between(-180, 180));
        } while (deepest(shape(at, degrees)) > 0.0f);
        const bool floating = world % 2 == 0;
        Vec2 v{};
        double spin = 0.0;
        bool ground = false;
        for (int step = 0; step < 300; ++step) {
            if (dice.below(25) == 0) v = {dice.between(-300, 300), floating ? dice.between(-300, 300) : v.y};
            if (dice.below(30) == 0) spin = static_cast<double>(dice.between(-6, 6));
            // (Every now and then to an exact quarter turn, where a box is upright.)
            degrees = dice.below(40) == 0 ? std::round(degrees / 90.0) * 90.0 : degrees + spin;
            if (!floating) v.y = std::min(v.y + 15.0f, 500.0f);
            if (!floating && ground && dice.below(20) == 0) v.y = -300.0f;
            const Convex now = shape(at, degrees);
            const Vec2 delta = v * (1.0f / 60.0f);
            const float snap = !floating && ground && v.y >= 0.0f ? std::abs(delta.x) + 1.0f : 0.0f;
            const MoveResult r = w.moveShape({&now, 1}, delta, {snap, {}, floating});
            at += r.moved;
            ground = r.hitBottom;
            if (!floating && ((r.hitBottom && v.y > 0.0f) || (r.hitTop && v.y < 0.0f))) v.y = 0.0f;
            ++steps;
            tight += deepest(shape(at, degrees)) > 0.03f ? 1 : 0;
            // Its middle never gets into a wall.
            for (const Rect& wall : walls)
                REQUIRE_FALSE(wall.contains(middleOf(shape(at, degrees))));
            REQUIRE(Rect{8, 8, 304, 208}.contains(at));
        }
    }
    CHECK(steps == 27000);
    CHECK(tight < steps / 20); // in passages narrower than it is long
}

TEST_CASE("Moving shapes: out of what came at them") {
    const auto alone = [](const CollisionWorld& w, Rect box, Vec2 delta = {}, bool floating = true) {
        return w.moveShape(std::vector<Convex>{boxShape(box)}, delta, {0, {}, floating}).box;
    };
    CollisionWorld w;
    w.addGrid(tiles({"................", "................", "................", "################"}));
    SUBCASE("a wall that moves takes a box along, as far as there is room") {
        w.addBox({0, 16, 23, 32}, 5);
        CHECK(alone(w, {20, 28, 12, 20}) == Rect{23, 28, 12, 20});
        w.addBox({33, 16, 20, 32}, 6); // two pixels too few
        const Rect squeezed = alone(w, {20, 28, 12, 20});
        CHECK(squeezed.x == doctest::Approx(22).epsilon(0.02));
        // It stays between them, wherever it wants to go...
        const Rect still = alone(w, squeezed, {200, 0});
        CHECK(still.x < 24.0f);
        CHECK(alone(w, squeezed, {-200, 0}).x > 20.0f);
        // ...and gets out where there is a way.
        CHECK(alone(w, squeezed, {0, -100}).y < -60.0f);
    }
    SUBCASE("a floor that rose a little under its feet carries it") {
        w.addBox({0, 40, 60, 4}, 5);
        const MoveResult r = w.moveBox({20, 21, 12, 20}, {0, 5});
        CHECK(r.box.bottom() == doctest::Approx(40).epsilon(1e-4));
        CHECK(r.hitBottom);
        CHECK(r.groundOwner == 5);
    }
    SUBCASE("one that grew under a low ceiling walks on as if it had not, until there is room") {
        w.addBox({0, 0, 100, 34}, 5); // 14 above the floor
        Rect box{20, 24, 12, 24};
        for (int i = 0; i < 20; ++i)
            box = alone(w, box, {2, 1}, false);
        CHECK(box.x == doctest::Approx(60).epsilon(1e-3));
        CHECK(box.top() > 24.0f);
        CHECK(box.bottom() < 58.0f);
        for (int i = 0; i < 40; ++i)
            box = alone(w, box, {2, 1}, false);
        CHECK(box.x >= 140.0f); // (it slips out of the last bit)
        CHECK(box.x < 143.0f);
        CHECK(box.bottom() == doctest::Approx(48).epsilon(1e-3));
    }
    SUBCASE("it can walk out of what is over its middle") {
        w.addBox({0, 16, 60, 32}, 5);
        const Rect box{20, 28, 12, 20};
        CHECK(alone(w, box) == box);
        CHECK(alone(w, box, {100, 0}) == box.translated({100, 0}));
        CHECK(alone(w, box, {0, 30}).bottom() == doctest::Approx(48).epsilon(1e-4)); // (the floor still holds)
    }
}

TEST_CASE("Moving shapes: seen from above everything is slid along") {
    CollisionWorld w;
    w.addShape(boxShape({100, 100}, {200, 20}, turnOf(45)), 5); // a wall going down to the right
    const Convex tank = boxShape({100, 60}, {20, 12}, turnOf(20));
    SUBCASE("along a wall at an angle") {
        const MoveResult r = w.moveShape({&tank, 1}, {0, 100}, {0, {}, true});
        CHECK(r.hitCount >= 1);
        CHECK(r.hits[0].owner == 5);
        CHECK(r.hits[0].normal.x == doctest::Approx(0.7071f).epsilon(1e-3));
        CHECK(r.hits[0].normal.y == doctest::Approx(-0.7071f).epsilon(1e-3));
        CHECK(r.moved.x > 30.0f); // down along it
        CHECK(r.moved.y == doctest::Approx(100.0f - r.moved.x).epsilon(0.01));
        CHECK(-gapBetween(movedBy(tank, r.moved), boxShape({100, 100}, {200, 20}, turnOf(45))).distance < 0.02f);
    }
    SUBCASE("into a corner and no further") {
        w.addBox({140, 0, 20, 400}, 6);
        const MoveResult r = w.moveShape({&tank, 1}, {200, 200}, {0, {}, true});
        CHECK(r.hitRight);
        const Convex end = movedBy(tank, r.moved);
        CHECK(boundsOf(end).right() == doctest::Approx(140).epsilon(1e-3));
        const MoveResult again = w.moveShape({&end, 1}, {200, 200}, {0, {}, true});
        CHECK(length(again.moved) < 0.1f);
    }
    SUBCASE("without floors: nothing pulls it down onto what is close") {
        CollisionWorld flat;
        flat.addBox({0, 100, 100, 20});
        flat.addShape(circleShape({300, 100}, 5));
        const Convex ball = circleShape({50, 91.5f}, 8);
        const MoveResult r = flat.moveShape({&ball, 1}, {5, 0}, {6, {}, true});
        CHECK(r.moved == Vec2{5, 0});
        CHECK_FALSE(r.hitBottom);
    }
    SUBCASE("a wall of many blocks is one wall") {
        CollisionWorld blocks;
        blocks.addGrid(tiles({"################", "################"}));
        const Convex ball = circleShape({40, 60}, 8);
        const MoveResult r = blocks.moveShape({&ball, 1}, {100, -100}, {0, {}, true});
        CHECK(r.moved.x == doctest::Approx(100).epsilon(1e-3));
        CHECK(r.moved.y == doctest::Approx(-20).epsilon(1e-2));
    }
}

TEST_CASE("Moving shapes: several shapes together, and nothing at all") {
    CollisionWorld w;
    w.addBox({0, 100, 300, 20});
    w.addShape(circleShape({150, 95}, 10), 5);
    // A head on a body: the body meets the ball first.
    const Convex both[] = {circleShape({60, 70}, 6), boxShape(Rect{52, 76, 16, 24})};
    const MoveResult r = w.moveShape(both, {200, 0}, {1, {}, false});
    CHECK(r.hitRight);
    CHECK(r.hitBottom);
    CHECK(r.box.right() == doctest::Approx(140).epsilon(1e-3));
    CHECK(r.box == Rect{r.box.x, 64, 16, 36});
    const SolidOwner own[] = {3, 5};
    CHECK(w.moveShape(both, {200, 0}, {1, own, false}).moved.x == 200.0f); // through what is its own
    w.addShape(circleShape({200, 95}, 10), 6, false, 3);                   // part of its own body
    CHECK(w.moveShape(both, {200, 0}, {1, own, false}).moved.x == 200.0f);
    CHECK(w.moveShape(both, {200, 0}, {1, {}, false}).allHits().size() == 1);
    const SolidOwner ball[] = {5};
    const MoveResult next = w.moveShape(both, {200, 0}, {1, ball, false});
    REQUIRE(next.hitCount == 1);
    CHECK(next.hits[0].owner == 6);
    CHECK(next.hits[0].body == 3);
    CHECK(w.moveShape({}, {3, 4}).moved == Vec2{3, 4});
    CHECK(w.moveShape(both, {0, 0}).moved == Vec2{0, 0});
}

TEST_CASE("Rays and overlaps know every shape") {
    CollisionWorld w;
    w.addShape(circleShape({100, 100}, 10), 5);
    w.addShape(boxShape({200, 100}, {20, 20}, turnOf(45)), 6);
    w.addShape(boxShape({300, 100}, {20, 20}, turnOf(45)), 7, true);
    w.addShape(boxShape({400, 100}, {20, 20}, turnOf(90)), 8); // upright again
    CHECK(w.boxes().size() == 4);
    CHECK(w.shapes().size() == 3);
    const auto ball = w.raycast({0, 100}, {500, 100});
    REQUIRE(ball);
    CHECK(ball->owner == 5);
    CHECK(ball->point.x == doctest::Approx(90).epsilon(1e-4));
    CHECK(ball->normal.x == doctest::Approx(-1));
    CHECK(ball->distance == doctest::Approx(90).epsilon(1e-4));
    const auto turned = w.raycast({150, 95}, {500, 95});
    REQUIRE(turned);
    CHECK(turned->owner == 6);
    CHECK(turned->point.x == doctest::Approx(200.0f - 14.142f + 5.0f).epsilon(1e-3));
    CHECK(turned->normal.x == doctest::Approx(-0.7071f).epsilon(1e-3));
    CHECK(turned->normal.y == doctest::Approx(-0.7071f).epsilon(1e-3));
    const auto past = w.raycast({250, 100}, {500, 100}); // a thin floor stops no ray
    REQUIRE(past);
    CHECK(past->owner == 8);
    CHECK_FALSE(w.raycast({0, 88}, {150, 88}));
    CHECK_FALSE(w.raycast({0, 100}, {150, 100}, 5));
    const auto inside = w.raycast({100, 100}, {150, 100});
    REQUIRE(inside);
    CHECK(inside->distance == 0.0f);
    CHECK(w.overlapsSolid({94, 94, 12, 12}));
    CHECK_FALSE(w.overlapsSolid({88, 88, 4, 4})); // the corner of its box, not of the ball
    CHECK_FALSE(w.overlapsSolid({186, 86, 5, 5}));
    CHECK(w.overlapsSolid({195, 87, 10, 5}));
    CHECK(w.overlapsSolid({295, 95, 10, 10}));
}
