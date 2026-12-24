#pragma once

#include "px/core/Math.hpp"
#include "px/physics/Shapes.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

// What characters walk into: solid tile grids, solid boxes and solid shapes,
// and swept movement through them. This module knows nothing about scenes or
// components; the runtime feeds it geometry. Things that fall, roll and stack
// are RigidWorld's (RigidWorld.hpp); here they are solids like any other. See
// docs/adr/0004-physics.md and docs/adr/0080-rigid-bodies-with-box2d.md.
namespace px::physics {

// How a tile, box or shape blocks movement.
enum class Shape : std::uint8_t {
    Empty = 0,
    Solid = 1,        // blocks from every side
    OneWay = 2,       // a floor only: bodies jump up through it and walk through it sideways
    SlopeUpRight = 3, // a 45-degree floor rising towards the right ('/'), only a floor
    SlopeUpLeft = 4,  // rising towards the left ('\'), only a floor
    Convex = 5,       // a convex shape (not a tile): blocks from every side
    OneWayConvex = 6, // a convex shape that is a floor only
};

[[nodiscard]] constexpr bool isSlope(Shape s) { return s == Shape::SlopeUpRight || s == Shape::SlopeUpLeft; }

struct SolidGrid {
    Vec2 origin{}; // world position of cell (0, 0)'s top-left corner
    Vec2 cellSize{16.0f, 16.0f};
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> solid; // row-major Shape values (non-zero blocks in some way)

    [[nodiscard]] Shape shapeAt(int x, int y) const {
        if (x < 0 || y < 0 || x >= width || y >= height) return Shape::Empty;
        const std::uint8_t v =
            solid[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)];
        return v <= static_cast<std::uint8_t>(Shape::SlopeUpLeft) ? static_cast<Shape>(v) : Shape::Solid;
    }
    [[nodiscard]] bool isSolid(int x, int y) const { return shapeAt(x, y) != Shape::Empty; }
};

// Identifies who owns a solid box (e.g. an entity), so movement results can
// say what a body is standing on. kNoOwner is used for tile grids.
using SolidOwner = std::uint32_t;
inline constexpr SolidOwner kNoOwner = 0;

struct Solid {
    Rect rect; // the box, or what the shape covers
    SolidOwner owner = kNoOwner;
    Shape shape = Shape::Solid;
    // The physics body it is a part of (kNoOwner: part of the level). Such things can be
    // pushed, and rest a hair inside what they touch.
    SolidOwner body = kNoOwner;
    std::uint32_t convex = 0; // Convex and OneWayConvex: which shape (CollisionWorld::shapes)

    [[nodiscard]] bool isOf(std::span<const SolidOwner> owners) const {
        return std::any_of(owners.begin(), owners.end(),
                           [&](SolidOwner o) { return o != kNoOwner && (o == owner || o == body); });
    }
};

// What a movement ran into.
struct MoveHit {
    SolidOwner owner = kNoOwner;
    SolidOwner body = kNoOwner; // the physics body it is a part of
    Vec2 normal{};              // away from what it ran into
    Vec2 point{};               // where the two meet
};

struct MoveOptions {
    // How far below a floor still holds what moves (moveBox).
    float snapDown = 0.0f;
    // Solids of these owners, or of these bodies, do not block it.
    std::span<const SolidOwner> ignore{};
    // Seen from above: no floors or ceilings, it slides along whatever it meets.
    bool floating = false;
};

struct MoveResult {
    Rect box;     // final box (what the shapes cover)
    Vec2 moved{}; // actual displacement applied
    bool hitLeft = false;
    bool hitRight = false;
    bool hitTop = false;               // ceiling (moving up, Y-down world)
    bool hitBottom = false;            // ground (moving down)
    SolidOwner groundOwner = kNoOwner; // owner of the solid that stopped downward movement
    SolidOwner wallOwner = kNoOwner;   // owner of the solid that stopped sideways movement
    Vec2 groundPoint{};                // where it stands on the ground (with hitBottom)

    // What stopped it: walls and ceilings (and everything it slid along, floating).
    static constexpr std::size_t kMaxHits = 4;
    std::array<MoveHit, kMaxHits> hits{};
    std::size_t hitCount = 0;
    [[nodiscard]] std::span<const MoveHit> allHits() const { return {hits.data(), hitCount}; }
};

// Where a ray first meets a solid.
struct RayHit {
    Vec2 point{};
    Vec2 normal{};         // the side it hit, e.g. (0, -1) for the top of a floor
    float distance = 0.0f; // from the ray's start
    SolidOwner owner = kNoOwner;
};

class CollisionWorld {
public:
    // Distance used to treat touching surfaces as contact and to absorb
    // floating-point error. What overlaps a solid by more than this got into it:
    // see moveShape.
    static constexpr float kSkin = 1.0e-3f;

    void clear();
    void addGrid(SolidGrid grid);
    // `shape` may be Solid or OneWay (a platform to jump up through); `body` is the
    // physics body it is a part of, if any.
    void addBox(const Rect& box, SolidOwner owner = kNoOwner, Shape shape = Shape::Solid, SolidOwner body = kNoOwner);
    // Any convex shape. One that is an upright box counts as that box.
    void addShape(const Convex& shape, SolidOwner owner = kNoOwner, bool oneWay = false, SolidOwner body = kNoOwner);
    // Removes all boxes and shapes but keeps grids (they may move every tick).
    void clearBoxes();

    // Moves `box` by `delta`, first along X then along Y, stopping at solids.
    // Never tunnels: every solid in the swept region is considered.
    //
    // One-way floors stop only downward movement of a box that was above
    // them. Slopes are floors too: a box moving along them is lifted onto the
    // surface (its lowest corner rests on it), up to the distance it moved
    // sideways. With `snapDown` > 0 a box that ends up above a floor within
    // that distance below is moved down onto it (walking down slopes and
    // steps without leaving the ground); pass it only for grounded bodies.
    [[nodiscard]] MoveResult moveBox(const Rect& box, Vec2 delta, float snapDown = 0.0f) const;

    // The same for something of any shape (`pieces`, in the world), sideways first
    // and then up or down. It walks up ground no steeper than kSteepest at full
    // speed, slides down anything steeper, and round ceilings let it slip past.
    // A ledge of less than kLedge does not stop it on the ground (things that rest
    // on each other are never level to the last digit).
    //
    // An upright box among upright boxes and tiles moves exactly as it always did
    // (moveBox); everything else goes by the shapes themselves.
    //
    // What got into something (it turned, or a gate came down on it) first comes out
    // of it, as far as there is room; with too little room it moves on as if it were
    // as small as fits, so it never gets through a wall. Only a solid that is over its
    // middle does not hold it: it can walk out of that.
    [[nodiscard]] MoveResult moveShape(std::span<const Convex> pieces, Vec2 delta,
                                       const MoveOptions& options = {}) const;
    static constexpr float kSteepest = 50.0f; // degrees
    static constexpr float kLedge = 0.5f;

    // The first solid on the segment from `from` to `to`: solid tiles and slopes (as whole
    // cells), solid boxes and shapes; one-way floors do not stop rays. Those of the owner or
    // body `ignore` are skipped.
    [[nodiscard]] std::optional<RayHit> raycast(Vec2 from, Vec2 to, SolidOwner ignore = kNoOwner) const;

    // True if `box` (or `shape`) strictly overlaps any solid.
    [[nodiscard]] bool overlapsSolid(const Rect& box) const;
    [[nodiscard]] bool overlapsSolid(const Convex& shape) const;
    // Appends the physics bodies that are more than `deep` inside `pieces`.
    void bodiesInside(std::span<const Convex> pieces, float deep, std::vector<SolidOwner>& out) const;

    // Appends all solids overlapping or touching `region`.
    void querySolids(const Rect& region, std::vector<Solid>& out) const;

    [[nodiscard]] const std::vector<SolidGrid>& grids() const { return m_grids; }
    // Changes whenever the grids do (or may have).
    [[nodiscard]] std::uint64_t gridsRevision() const { return m_gridsRevision; }
    [[nodiscard]] const std::vector<Solid>& boxes() const { return m_boxes; }
    // The shapes of the solids that are not boxes (Solid::convex).
    [[nodiscard]] const std::vector<Convex>& shapes() const { return m_shapes; }

private:
    // Boxes are also filed in square buckets of kBucket units, so a query only looks
    // at the boxes near it (big worlds have thousands).
    static constexpr float kBucket = 64.0f;
    struct Span {
        int x0 = 0, y0 = 0, x1 = -1, y1 = -1;
    };
    [[nodiscard]] static Span spanOf(const Rect& r);
    void add(const Solid& solid);
    [[nodiscard]] Convex shapeOf(const Solid& solid) const;
    [[nodiscard]] MoveResult moveFreely(std::span<const Convex> pieces, Vec2 delta, const MoveOptions& options) const;

    std::vector<SolidGrid> m_grids;
    std::uint64_t m_gridsRevision = 0;
    std::vector<Solid> m_boxes;
    std::vector<Convex> m_shapes;
    std::unordered_map<std::int64_t, std::vector<std::uint32_t>> m_buckets; // bucket -> boxes
    mutable std::vector<std::uint32_t> m_seen;                              // per box: the query that saw it
    mutable std::uint32_t m_query = 0;
};

} // namespace px::physics
