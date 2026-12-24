// Turning, and the shapes things collide with (engine/physics Shapes.hpp).
// Distances are checked against Box2D's own.
#include "px/core/Math.hpp"
#include "px/physics/Shapes.hpp"

#include <box2d/collision.h>
#include <doctest.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <span>
#include <vector>

using namespace px;
using namespace px::physics;

namespace {

// Random numbers that are the same on every machine.
struct Dice {
    std::uint32_t state = 1;
    std::uint32_t next() {
        state = state * 1664525u + 1013904223u;
        return state >> 8;
    }
    float between(float lo, float hi) { return lo + (hi - lo) * static_cast<float>(next() % 100000) / 99999.0f; }
    int below(int n) { return static_cast<int>(next() % static_cast<std::uint32_t>(n)); }
};

Convex anyShape(Dice& dice, Vec2 around, float spread) {
    const Vec2 at{around.x + dice.between(-spread, spread), around.y + dice.between(-spread, spread)};
    const Turn turn = turnOf(static_cast<double>(dice.between(-180.0f, 180.0f)));
    switch (dice.below(5)) {
    case 0: return circleShape(at, dice.between(1.0f, 20.0f));
    case 1: return capsuleShape(at, {dice.between(4.0f, 30.0f), dice.between(4.0f, 30.0f)}, turn);
    case 2: return boxShape(at, {dice.between(4.0f, 40.0f), dice.between(4.0f, 40.0f)}, turn);
    case 3: return boxShape(at, {dice.between(4.0f, 40.0f), dice.between(4.0f, 40.0f)}, Turn{});
    default: {
        std::vector<Vec2> cloud; // few points make thin and pointed shapes
        const int count = 3 + dice.below(5);
        for (int i = 0; i < count; ++i)
            cloud.push_back(at + Vec2{dice.between(-20.0f, 20.0f), dice.between(-20.0f, 20.0f)});
        const auto pieces = convexPieces(convexHull(cloud));
        return pieces.empty() ? circleShape(at, 5.0f) : pieces.front();
    }
    }
}

float boxDistance(const Convex& a, const Convex& b) { // Box2D's; 0 when they overlap
    const auto proxy = [](const Convex& c) {
        std::array<b2Vec2, 8> p{};
        for (int i = 0; i < c.count; ++i)
            p[static_cast<std::size_t>(i)] = {c.points[static_cast<std::size_t>(i)].x,
                                              c.points[static_cast<std::size_t>(i)].y};
        return b2MakeProxy(p.data(), c.count, c.radius);
    };
    b2DistanceInput input{};
    input.proxyA = proxy(a);
    input.proxyB = proxy(b);
    input.transform = b2Transform_identity;
    input.useRadii = true;
    b2SimplexCache cache{};
    return b2ComputeShapeDistance(&input, &cache, nullptr, 0).distance;
}

} // namespace

TEST_CASE("Turns are exact for quarter turns and right to the last digit in between") {
    CHECK(turnOf(0) == Turn{1.0f, 0.0f});
    CHECK(turnOf(90) == Turn{0.0f, 1.0f});
    CHECK(turnOf(180) == Turn{-1.0f, 0.0f});
    CHECK(turnOf(270) == Turn{0.0f, -1.0f});
    CHECK(turnOf(-90) == Turn{0.0f, -1.0f});
    CHECK(turnOf(-180) == Turn{-1.0f, 0.0f});
    CHECK(turnOf(360) == Turn{1.0f, 0.0f});
    CHECK(turnOf(3600 + 90) == Turn{0.0f, 1.0f});
    CHECK_FALSE(std::signbit(turnOf(180).s)); // no -0 to leak into positions
    CHECK_FALSE(std::signbit(turnOf(90).c));
    CHECK(turnOf(std::nan("")) == Turn{});
    double worst = 0.0;
    for (int i = -7200; i <= 7200; ++i) {
        const double degrees = i * 0.1;
        const Turn t = turnOf(degrees);
        const double r = degrees * std::numbers::pi / 180.0;
        worst = std::max({worst, std::abs(static_cast<double>(t.c) - std::cos(r)),
                          std::abs(static_cast<double>(t.s) - std::sin(r))});
    }
    CHECK(worst < 6.0e-8); // half the last digit of a float near 1
    // Turning clockwise on the screen: right becomes down.
    CHECK(turnOf(90).apply({10, 0}) == Vec2{0, 10});
    CHECK(turnOf(90).undo({0, 10}) == Vec2{10, 0});
}

TEST_CASE("Angles come back from directions") {
    CHECK(angleOf(1, 0) == 0.0f);
    CHECK(angleOf(0, 1) == 90.0f);
    CHECK(angleOf(-1, 0) == 180.0f);
    CHECK(angleOf(-1, -0.0) == 180.0f);
    CHECK(angleOf(0, -1) == -90.0f);
    CHECK(angleOf(3, 3) == 45.0f);
    CHECK(angleOf(-2, -2) == -135.0f);
    CHECK(angleOf(0, 0) == 0.0f);
    double worst = 0.0;
    for (int i = -17990; i <= 18000; ++i) {
        const double degrees = i * 0.01;
        const double r = degrees * std::numbers::pi / 180.0;
        const auto back = static_cast<double>(angleOf(std::cos(r) * 7.0, std::sin(r) * 7.0));
        worst = std::max(worst, std::min(std::abs(back - degrees), 360.0 - std::abs(back - degrees)));
    }
    CHECK(worst < 1.0e-5);
    CHECK(wrapAngle(180) == 180.0f);
    CHECK(wrapAngle(-180) == 180.0f);
    CHECK(wrapAngle(190) == -170.0f);
    CHECK(wrapAngle(-190) == 170.0f);
    CHECK(wrapAngle(725) == 5.0f);
    CHECK(wrapAngle(45.5f) == 45.5f);
}

TEST_CASE("Shapes know their bounds, corners and middle") {
    const Convex box = boxShape({100, 50}, {20, 10}, turnOf(90));
    CHECK(boundsOf(box) == Rect{95, 40, 10, 20});
    CHECK(uprightBox(box) == Rect{95, 40, 10, 20}); // a quarter turn is upright again
    CHECK_FALSE(uprightBox(boxShape({0, 0}, {10, 10}, turnOf(30))).has_value());
    CHECK_FALSE(uprightBox(circleShape({0, 0}, 5)).has_value());
    CHECK(middleOf(box) == Vec2{100, 50});
    CHECK(boundsOf(circleShape({10, 20}, 5)) == Rect{5, 15, 10, 10});
    // A capsule fills its box; a square one is a circle.
    const Convex capsule = capsuleShape({0, 0}, {10, 30});
    CHECK(capsule.count == 2);
    CHECK(boundsOf(capsule) == Rect{-5, -15, 10, 30});
    CHECK(capsuleShape({0, 0}, {10, 10}).count == 1);
    CHECK(containsPoint(capsule, {4, 5}));
    CHECK_FALSE(containsPoint(capsule, {4.9f, 14.9f})); // the round end
    CHECK(containsPoint(box, {96, 41}));
    CHECK_FALSE(containsPoint(box, {94, 50}));
    CHECK(placedAt(boxShape(Rect{-5, -5, 10, 10}), {100, 0}, Turn{}) == boxShape(Rect{95, -5, 10, 10}));
}

TEST_CASE("Distances between shapes agree with Box2D's") {
    Dice dice{7};
    int apart = 0;
    int inside = 0;
    double worst = 0.0;
    for (int i = 0; i < 20000; ++i) {
        const Convex a = anyShape(dice, {0, 0}, 40);
        const Convex b = anyShape(dice, {0, 0}, 40);
        const Gap gap = gapBetween(a, b);
        CHECK(length(gap.normal) == doctest::Approx(1.0f).epsilon(1e-4));
        const float theirs = boxDistance(a, b);
        if (theirs > 0.01f) {
            ++apart;
            worst = std::max(worst, std::abs(static_cast<double>(gap.distance - theirs)));
            CHECK_FALSE(overlaps(a, b));
        } else if (gap.distance < -0.01f) {
            ++inside;
            CHECK(overlaps(a, b));
            // Moved out by as much as it says, they just touch.
            const Convex out = movedBy(a, gap.normal * -gap.distance);
            CHECK(std::abs(gapBetween(out, b).distance) < 1.0e-3f);
        }
        // The other way round it is the same distance, the opposite way.
        const Gap back = gapBetween(b, a);
        CHECK(std::abs(back.distance - gap.distance) < 1.0e-4f);
    }
    CHECK(apart > 5000);
    CHECK(inside > 3000);
    CHECK(worst < 2.0e-3);
}

TEST_CASE("Overlapping shapes know the shortest way apart") {
    // Checked the slow way: along every side of the one and of the other.
    const auto reach = [](const Convex& c, Vec2 n) {
        float most = -1.0e9f;
        for (const Vec2 p : c.corners())
            most = std::max(most, dot(p, n));
        return most + c.radius;
    };
    Dice dice;
    int deep = 0;
    for (int i = 0; i < 20000; ++i) {
        const Convex a = anyShape(dice, {500, 300}, 12);
        const Convex b = anyShape(dice, {500, 300}, 12);
        if (a.count < 3 && b.count < 3) continue; // (round ones have no sides to try)
        float shortest = 1.0e9f;
        for (const Convex* c : {&a, &b}) {
            for (int k = 0; k < c->count; ++k) {
                const Vec2 side =
                    c->points[static_cast<std::size_t>((k + 1) % c->count)] - c->points[static_cast<std::size_t>(k)];
                const float size = length(side);
                if (size < 1.0e-4f) continue;
                for (const float sign : {1.0f, -1.0f}) {
                    const Vec2 n{sign * side.y / size, -sign * side.x / size}; // from b to a
                    shortest = std::min(shortest, reach(b, n) + reach(a, n * -1.0f));
                }
            }
        }
        const Gap gap = gapBetween(a, b);
        // Two pointed shapes a hair apart, corner to corner, are apart along no side at all.
        if (shortest <= 0.5f) continue;
        if (a.radius + b.radius > 0.0f && gap.distance > -a.radius - b.radius) continue; // only the round parts touch
        ++deep;
        REQUIRE(gap.distance == doctest::Approx(-shortest).epsilon(0.001));
        REQUIRE(gapBetween(movedBy(a, gap.normal * (0.001f - gap.distance)), b).distance > -0.001f);
    }
    CHECK(deep > 5000);
}

TEST_CASE("A corner that touches a corner stops what moves into it") {
    // The lowest corner of a leaning board exactly at the lower corner of a block.
    Convex board;
    board.count = 4;
    board.points[0] = {164.474243f, 26.9453278f};
    board.points[1] = {172.685699f, 21.3819199f};
    board.points[2] = {175.003769f, 23.6918297f};
    board.points[3] = {176, 32};
    const auto hit = sweep(board, {3.128f, 0}, boxShape(Rect{176, 16, 16, 16}), 0.01f);
    REQUIRE(hit);
    CHECK(hit->t < 1.0e-6f);
    CHECK(hit->normal.x < -0.99f);
    CHECK_FALSE(sweep(board, {3.128f, 0}, boxShape(Rect{176, 32, 16, 16}), 0.01f)); // over the one below
}

TEST_CASE("A moving shape stops where it first touches") {
    // Straight onto a floor.
    const Convex floor = boxShape(Rect{0, 100, 200, 20});
    const auto down = sweep(boxShape(Rect{10, 50, 10, 10}), {0, 100}, floor, 0.01f);
    REQUIRE(down);
    CHECK(down->t == doctest::Approx(0.4f));
    CHECK(down->normal == Vec2{0, -1});
    // Standing on it: walking along it and jumping off are free, falling is not.
    const Convex standing = boxShape(Rect{10, 90, 10, 10});
    CHECK_FALSE(sweep(standing, {50, 0}, floor, 0.01f));
    CHECK_FALSE(sweep(standing, {0, -50}, floor, 0.01f));
    REQUIRE(sweep(standing, {0, 1}, floor, 0.01f));
    CHECK(sweep(standing, {0, 1}, floor, 0.01f)->t == 0.0f);
    // A little deeper than touching (rounding) is no wall either...
    CHECK_FALSE(sweep(boxShape(Rect{10, 90.005f, 10, 10}), {50, 0}, floor, 0.01f));
    // ...and deep inside only getting deeper is stopped.
    CHECK_FALSE(sweep(boxShape(Rect{10, 95, 10, 10}), {0, -50}, floor, 0.01f));
    CHECK(sweep(boxShape(Rect{10, 95, 10, 10}), {0, 1}, floor, 0.01f));
    // A ball falling past an edge brushes it with its round side.
    const auto ball = sweep(circleShape({205, 50}, 10), {0, 100}, floor, 0.01f);
    REQUIRE(ball);
    CHECK(ball->normal.x > 0.4f);
    CHECK(ball->normal.y < -0.8f);
    CHECK_FALSE(sweep(circleShape({210, 50}, 10), {0, 100}, floor, 0.01f)); // just past it

    // Whatever the shapes: free up to where it stops, touching there; and if
    // nothing stops it, it is never deeper than the skin on the way.
    Dice dice{11};
    int hits = 0;
    int misses = 0;
    for (int i = 0; i < 20000; ++i) {
        const Convex solid = anyShape(dice, {0, 0}, 5);
        const Convex mover = anyShape(dice, {dice.between(-90.0f, 90.0f), dice.between(-90.0f, 90.0f)}, 5);
        const Vec2 delta{dice.between(-120.0f, 120.0f), dice.between(-120.0f, 120.0f)};
        constexpr float kSkin = 0.01f;
        if (gapBetween(mover, solid).distance <= 0.0f) continue;
        const auto touch = sweep(mover, delta, solid, kSkin);
        const float until = touch ? touch->t : 1.0f;
        bool clear = true;
        for (int step = 0; step <= 40; ++step) {
            const float t = until * static_cast<float>(step) / 40.0f;
            if (gapBetween(movedBy(mover, delta * t), solid).distance < -kSkin - 1.0e-3f) clear = false;
        }
        CHECK(clear);
        if (touch) {
            ++hits;
            CHECK(std::abs(gapBetween(movedBy(mover, delta * touch->t), solid).distance) < kSkin + 1.0e-3f);
            CHECK(dot(touch->normal, delta) < 0.0f);
            CHECK(length(touch->normal) == doctest::Approx(1.0f).epsilon(1e-4));
        } else {
            ++misses;
        }
    }
    CHECK(hits > 1500);
    CHECK(misses > 3000);
}

TEST_CASE("Rays enter shapes where they should") {
    const Convex box = boxShape({0, 0}, {20, 20}, turnOf(45));
    const auto hit = rayAgainst({-100, 0}, {200, 0}, box);
    REQUIRE(hit);
    CHECK(-100.0f + 200.0f * hit->t == doctest::Approx(-10.0f * std::numbers::sqrt2_v<float>).epsilon(1e-3));
    CHECK_FALSE(rayAgainst({-100, 20}, {200, 0}, box));
    CHECK_FALSE(rayAgainst({-100, 0}, {50, 0}, box)); // too short
    const auto ball = rayAgainst({0, -50}, {0, 100}, circleShape({0, 0}, 10));
    REQUIRE(ball);
    CHECK(ball->t == doctest::Approx(0.4f));
    CHECK(ball->normal.y == doctest::Approx(-1.0f));
    const auto inside = rayAgainst({1, 1}, {100, 0}, circleShape({0, 0}, 10));
    REQUIRE(inside);
    CHECK(inside->t == 0.0f);
    CHECK(inside->normal == Vec2{});
    Dice dice{3};
    for (int i = 0; i < 5000; ++i) {
        const Convex shape = anyShape(dice, {0, 0}, 5);
        const Vec2 from{dice.between(-90.0f, 90.0f), dice.between(-90.0f, 90.0f)};
        const Vec2 delta{dice.between(-120.0f, 120.0f), dice.between(-120.0f, 120.0f)};
        if (containsPoint(shape, from)) continue;
        const auto t = rayAgainst(from, delta, shape);
        const Convex dot = circleShape(from, 0.0f);
        if (t) {
            CHECK(std::abs(gapBetween(movedBy(dot, delta * t->t), shape).distance) < 1.0e-3f);
        } else {
            for (int k = 0; k <= 20; ++k) {
                CHECK(gapBetween(movedBy(dot, delta * (static_cast<float>(k) / 20.0f)), shape).distance > -1.0e-3f);
            }
        }
    }
}

TEST_CASE("Two shapes meet in the middle of what touches") {
    const Convex floor = boxShape(Rect{0, 100, 200, 20});
    CHECK(meetingPoint(boxShape(Rect{40, 90, 10, 10}), floor, {0, -1}) == Vec2{45, 100});
    // Half over the edge: the middle of the part on the floor.
    CHECK(meetingPoint(boxShape(Rect{195, 90, 10, 10}), floor, {0, -1}) == Vec2{197.5f, 100});
    CHECK(meetingPoint(circleShape({60, 90}, 10), floor, {0, -1}) == Vec2{60, 100});
    // Pushing a crate: where the two sides share.
    CHECK(meetingPoint(boxShape(Rect{0, 80, 10, 20}), boxShape(Rect{10, 90, 10, 10}), {-1, 0}) == Vec2{10, 95});
}

TEST_CASE("Any polygon is cut into convex pieces that cover exactly it") {
    const auto area = [](std::span<const Vec2> p) {
        float sum = 0.0f;
        for (std::size_t i = 0; i < p.size(); ++i)
            sum += cross(p[i], p[(i + 1) % p.size()]);
        return sum * 0.5f;
    };
    const auto check = [&](const std::vector<Vec2>& points, std::size_t mostPieces) {
        CHECK(polygonProblem(points) == "");
        const auto pieces = convexPieces(points);
        REQUIRE_FALSE(pieces.empty());
        CHECK(pieces.size() <= mostPieces);
        float sum = 0.0f;
        for (const Convex& c : pieces) {
            CHECK(c.count >= 3);
            CHECK(c.count <= kMaxCorners);
            CHECK(area(c.corners()) > 0.0f);                                            // clockwise on the screen
            CHECK(convexHull(c.corners()).size() == static_cast<std::size_t>(c.count)); // convex, no needless corner
            sum += area(c.corners());
        }
        CHECK(sum == doctest::Approx(std::abs(area(points))).epsilon(1e-3));
    };
    check({{0, 0}, {10, 0}, {10, 10}, {0, 10}}, 1);
    check({{0, 10}, {10, 10}, {10, 0}, {0, 0}}, 1);                                         // the other way round
    check({{0, 0}, {5, 0}, {10, 0}, {10, 10}, {0, 10}, {0, 10}}, 1);                        // points that add nothing
    check({{0, 0}, {30, 0}, {30, 10}, {10, 10}, {10, 30}, {0, 30}}, 2);                     // an L
    check({{0, 0}, {30, 0}, {30, 30}, {20, 30}, {20, 10}, {10, 10}, {10, 30}, {0, 30}}, 3); // a gate
    std::vector<Vec2> star;
    std::vector<Vec2> round;
    for (int i = 0; i < 20; ++i)
        star.push_back(turnOf(i * 18.0).apply({i % 2 == 0 ? 20.0f : 8.0f, 0.0f}));
    for (int i = 0; i < 30; ++i)
        round.push_back(turnOf(i * 12.0).apply({20.0f, 0.0f}));
    check(star, 12);
    check(round, 5); // more corners than one piece may have

    CHECK(polygonProblem(std::vector<Vec2>{{0, 0}, {1, 1}}) != "");
    CHECK(polygonProblem(std::vector<Vec2>{{0, 0}, {10, 0}, {20, 0}, {5, 0}}) != "");
    const std::vector<Vec2> bow{{0, 0}, {10, 10}, {10, 0}, {0, 10}};
    CHECK(polygonProblem(bow) != "");
    CHECK(convexPieces(bow).size() == 1); // its rubber band
    CHECK(polygonProblem(std::vector<Vec2>(65, Vec2{1, 2})) != "");
    CHECK(convexPieces(std::vector<Vec2>{{0, 0}, {5, 5}, {10, 10}}).empty());

    // Random outlines without crossing sides.
    Dice dice{5};
    for (int i = 0; i < 300; ++i) {
        std::vector<Vec2> points;
        const int n = 5 + dice.below(40);
        for (int k = 0; k < n; ++k) {
            points.push_back(turnOf(360.0 * k / n).apply({dice.between(6.0f, 40.0f), 0.0f}));
        }
        if (polygonProblem(points).empty()) check(points, points.size());
    }
}

TEST_CASE("An outline loses the points it does not need") {
    std::vector<Vec2> stairs; // a 32-pixel circle as pixels would draw it
    for (int i = 0; i < 128; ++i) {
        const Vec2 p = turnOf(i * 360.0 / 128.0).apply({16.0f, 0.0f});
        stairs.push_back({std::round(p.x), std::round(p.y)});
    }
    const auto few = simplified(stairs, 1.0f, 16);
    CHECK(few.size() <= 16);
    CHECK(few.size() >= 6);
    CHECK(polygonProblem(few) == "");
    CHECK(simplified(std::vector<Vec2>{{0, 0}, {10, 0}, {10, 10}, {0, 10}}, 0.5f, 16).size() == 4);
}
