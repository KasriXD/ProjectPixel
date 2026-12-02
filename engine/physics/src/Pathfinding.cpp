#include "px/physics/Pathfinding.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <queue>
#include <unordered_map>

namespace px::physics {

namespace {

struct Cell {
    int x = 0;
    int y = 0;
};

std::int64_t key(int x, int y) {
    return (static_cast<std::int64_t>(x) << 32) ^ static_cast<std::int64_t>(static_cast<std::uint32_t>(y));
}

class Grid {
public:
    Grid(const CollisionWorld& world, float cell, Vec2 body) : m_world(world), m_cell(cell), m_body(body) {}

    [[nodiscard]] Cell cellOf(Vec2 p) const {
        return {static_cast<int>(std::floor(p.x / m_cell)), static_cast<int>(std::floor(p.y / m_cell))};
    }
    [[nodiscard]] Vec2 centre(Cell c) const {
        return {(static_cast<float>(c.x) + 0.5f) * m_cell, (static_cast<float>(c.y) + 0.5f) * m_cell};
    }
    [[nodiscard]] bool fits(Vec2 p) const {
        // A hair smaller than the body, so touching a wall is not "inside" it.
        const Vec2 size{std::max(0.5f, m_body.x - 0.02f), std::max(0.5f, m_body.y - 0.02f)};
        return !m_world.overlapsSolid(Rect::fromCenter(p, size));
    }
    bool walkable(Cell c) {
        const std::int64_t k = key(c.x, c.y);
        const auto it = m_walkable.find(k);
        if (it != m_walkable.end()) return it->second;
        const bool ok = fits(centre(c));
        m_walkable.emplace(k, ok);
        return ok;
    }
    // Whether the body can go straight from a to b (checked in small steps).
    [[nodiscard]] bool clear(Vec2 a, Vec2 b) const {
        const Vec2 d = b - a;
        const float distance = std::sqrt(d.x * d.x + d.y * d.y);
        const float step = std::max(1.0f, std::min(m_cell, std::min(m_body.x, m_body.y)) * 0.5f);
        const int steps = static_cast<int>(std::ceil(distance / step));
        for (int i = 1; i <= steps; ++i) {
            if (!fits(a + d * (static_cast<float>(i) / static_cast<float>(steps)))) return false;
        }
        return true;
    }

private:
    const CollisionWorld& m_world;
    float m_cell;
    Vec2 m_body;
    std::unordered_map<std::int64_t, bool> m_walkable;
};

} // namespace

std::optional<PathResult> findPath(const CollisionWorld& world, Vec2 from, Vec2 to, const PathOptions& options) {
    float cell = options.cellSize;
    if (cell <= 0.0f) cell = world.grids().empty() ? 16.0f : world.grids().front().cellSize.x;
    cell = std::clamp(cell, 1.0f, 1024.0f);
    const int maxNodes = std::clamp(options.maxNodes, 1, kMaxPathNodes);
    Grid grid(world, cell, options.bodySize);

    PathResult result;
    // Straight there: the simplest answer.
    if (grid.fits(to) && grid.clear(from, to)) {
        result.points.push_back(to);
        return result;
    }
    const Cell start = grid.cellOf(from);
    const Cell goal = grid.cellOf(to);
    if (!grid.walkable(goal) && !grid.fits(to)) return std::nullopt;

    struct Open {
        float f;
        float g;
        Cell c;
        bool operator>(const Open& o) const { return f > o.f; }
    };
    const auto h = [&](Cell c) {
        const float dx = static_cast<float>(std::abs(c.x - goal.x));
        const float dy = static_cast<float>(std::abs(c.y - goal.y));
        return options.diagonal ? std::max(dx, dy) + 0.41421356f * std::min(dx, dy) : dx + dy;
    };
    std::priority_queue<Open, std::vector<Open>, std::greater<>> open;
    std::unordered_map<std::int64_t, float> best;
    std::unordered_map<std::int64_t, std::int64_t> cameFrom;
    open.push({h(start), 0.0f, start});
    best[key(start.x, start.y)] = 0.0f;
    bool found = false;
    while (!open.empty()) {
        const Open node = open.top();
        open.pop();
        const std::int64_t k = key(node.c.x, node.c.y);
        if (node.g > best[k] + 1.0e-4f) continue; // an older, longer way here
        if (node.c.x == goal.x && node.c.y == goal.y) {
            found = true;
            break;
        }
        if (++result.visited > maxNodes) break;
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dy == 0) continue;
                const bool diag = dx != 0 && dy != 0;
                if (diag && !options.diagonal) continue;
                const Cell next{node.c.x + dx, node.c.y + dy};
                if (!grid.walkable(next)) continue;
                // Never cut a corner.
                if (diag && (!grid.walkable({node.c.x + dx, node.c.y}) || !grid.walkable({node.c.x, node.c.y + dy}))) continue;
                const float g = node.g + (diag ? 1.41421356f : 1.0f);
                const std::int64_t nk = key(next.x, next.y);
                const auto it = best.find(nk);
                if (it != best.end() && it->second <= g) continue;
                best[nk] = g;
                cameFrom[nk] = k;
                open.push({g + h(next), g, next});
            }
        }
    }
    if (!found) return std::nullopt;

    // Cells from the goal back to the start.
    std::vector<Vec2> cells;
    for (std::int64_t k = key(goal.x, goal.y);;) {
        const int x = static_cast<int>(k >> 32);
        const int y = static_cast<int>(static_cast<std::int32_t>(k & 0xffffffff));
        cells.push_back(grid.centre({x, y}));
        const auto it = cameFrom.find(k);
        if (it == cameFrom.end()) break;
        k = it->second;
    }
    std::reverse(cells.begin(), cells.end());
    if (!cells.empty()) cells.erase(cells.begin()); // the start cell: we are in it
    if (grid.fits(to)) {
        if (!cells.empty()) cells.back() = to;
        else cells.push_back(to);
    }
    // Straighten: from each point, go to the farthest one in plain sight.
    Vec2 at = from;
    std::size_t i = 0;
    while (i < cells.size()) {
        std::size_t far = i;
        for (std::size_t j = cells.size(); j-- > i + 1;) {
            if (grid.clear(at, cells[j])) {
                far = j;
                break;
            }
        }
        result.points.push_back(cells[far]);
        at = cells[far];
        i = far + 1;
    }
    return result;
}

} // namespace px::physics
