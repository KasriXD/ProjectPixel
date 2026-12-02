#pragma once

#include "px/core/Math.hpp"
#include "px/physics/CollisionWorld.hpp"

#include <optional>
#include <vector>

// Finding a way around walls (docs/physics.md#paths): A* over a grid of cells
// laid on the collision world, for a body of a given size, then straightened
// where the body can go in a straight line. For top-down games and things
// that fly; it does not know about gravity or jumping.
namespace px::physics {

struct PathOptions {
    Vec2 bodySize{12.0f, 12.0f}; // the box that must fit through
    float cellSize = 0.0f;       // grid spacing (0: the first tile grid's cell width, else 16)
    int maxNodes = 4000;         // cells looked at before giving up (at most kMaxPathNodes)
    bool diagonal = true;        // may move diagonally (never cutting corners)
};

inline constexpr int kMaxPathNodes = 20000;

struct PathResult {
    std::vector<Vec2> points; // waypoints after the start, ending at the goal
    int visited = 0;          // cells looked at
};

// The way from `from` to `to`, or nothing when there is none within the limits
// (or the goal is inside a wall).
[[nodiscard]] std::optional<PathResult> findPath(const CollisionWorld& world, Vec2 from, Vec2 to,
                                                 const PathOptions& options = {});

} // namespace px::physics
