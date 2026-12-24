#pragma once

#include "px/core/Math.hpp"

#include <array>
#include <optional>
#include <span>
#include <string>
#include <vector>

// The shapes things collide with: turned boxes, circles, capsules and
// polygons, all as convex shapes, and the exact questions the engine asks
// about them. Everything is worked out with plain float arithmetic, so the
// answers are the same on every platform.
namespace px::physics {

// Corners a convex shape can have (Box2D's limit too); shapes with more are
// cut into several.
inline constexpr int kMaxCorners = 8;
// Corners a polygon somebody drew can have.
inline constexpr std::size_t kMaxPolygonPoints = 64;

// A convex shape: its corners, in clockwise order on the screen, grown by
// `radius` all round. One point with a radius is a circle, two are a capsule,
// three or more a polygon (with rounded corners if it has a radius).
struct Convex {
    std::array<Vec2, kMaxCorners> points{};
    int count = 0;
    float radius = 0.0f;

    [[nodiscard]] std::span<const Vec2> corners() const { return {points.data(), static_cast<std::size_t>(count)}; }
    bool operator==(const Convex& o) const;
};

[[nodiscard]] Convex boxShape(const Rect& box);
// A box of `size` around `centre`, turned.
[[nodiscard]] Convex boxShape(Vec2 centre, Vec2 size, Turn turn);
[[nodiscard]] Convex circleShape(Vec2 centre, float radius);
// A box of `size` whose shorter ends are half circles; a square one is a circle.
[[nodiscard]] Convex capsuleShape(Vec2 centre, Vec2 size, Turn turn = {});

// `shape` moved by `delta`.
[[nodiscard]] Convex movedBy(const Convex& shape, Vec2 delta);
// `shape`, given around (0, 0), turned and put at `position`.
[[nodiscard]] Convex placedAt(const Convex& shape, Vec2 position, Turn turn);

// The smallest upright box around it.
[[nodiscard]] Rect boundsOf(const Convex& shape);
// The box it is, if it is one that stands upright (also after a quarter turn).
[[nodiscard]] std::optional<Rect> uprightBox(const Convex& shape);
[[nodiscard]] bool containsPoint(const Convex& shape, Vec2 point);
// Its middle: the centre of a circle or capsule, the average of a polygon's corners.
[[nodiscard]] Vec2 middleOf(const Convex& shape);

// How far apart two shapes are.
struct Gap {
    float distance = 0.0f; // negative: how deep they overlap
    Vec2 normal{};         // the way to move `a` to get it away from `b` the quickest
};
[[nodiscard]] Gap gapBetween(const Convex& a, const Convex& b);
// True if they share more than their edges.
[[nodiscard]] bool overlaps(const Convex& a, const Convex& b);

// Where a moving shape first touches another.
struct Touch {
    float t = 0.0f; // 0 to 1: the share of the way it gets
    Vec2 normal{};  // the side it hits, pointing at the moving shape
};
// `mover` moving by `delta` against `solid`. Moving along or away from
// something it touches is not a hit, and neither is getting less than `skin`
// into it (rounding, the seams between tiles). A shape that starts deeper
// inside than `skin` is stopped only when it moves further in, so it can
// always get out.
[[nodiscard]] std::optional<Touch> sweep(const Convex& mover, Vec2 delta, const Convex& solid, float skin);

// Where the segment from `from` by `delta` enters the shape. Starting inside:
// t = 0 and no normal.
[[nodiscard]] std::optional<Touch> rayAgainst(Vec2 from, Vec2 delta, const Convex& shape);

// The middle of where two touching shapes meet, given the normal of the touch.
[[nodiscard]] Vec2 meetingPoint(const Convex& a, const Convex& b, Vec2 normal);

// --- Polygons people draw --------------------------------------------------------------------

// Why `points` do not make a polygon ("": they do): 3 to 64 points, not all on
// a line, no two sides crossing.
[[nodiscard]] std::string polygonProblem(std::span<const Vec2> points);

// Any polygon cut into convex pieces of at most kMaxCorners corners, whichever
// way round its points go. One with crossing sides becomes its outline as a
// rubber band around it would have it; points on one line give nothing.
[[nodiscard]] std::vector<Convex> convexPieces(std::span<const Vec2> points);

// The rubber band around `points`, clockwise on the screen (empty: they are on a line).
[[nodiscard]] std::vector<Vec2> convexHull(std::span<const Vec2> points);

// The outline with fewer points: those that stray less than `tolerance` from
// the line between their neighbours go, most needless first, until at most
// `most` are left.
[[nodiscard]] std::vector<Vec2> simplified(std::span<const Vec2> outline, float tolerance, std::size_t most);

} // namespace px::physics
