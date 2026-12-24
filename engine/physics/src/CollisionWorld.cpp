#include "px/physics/CollisionWorld.hpp"

#include <algorithm>
#include <cmath>

namespace px::physics {

namespace {

std::int64_t bucketKey(int x, int y) {
    return (static_cast<std::int64_t>(x) << 32) ^ static_cast<std::int64_t>(static_cast<std::uint32_t>(y));
}

// Boxes bigger than this many buckets on a side are checked like the rest but filed
// once per bucket they cover; a sanity cap keeps a huge box from filling memory.
constexpr int kMaxSpan = 256;

} // namespace

CollisionWorld::Span CollisionWorld::spanOf(const Rect& r) {
    Span s;
    s.x0 = static_cast<int>(std::floor(r.left() / kBucket));
    s.y0 = static_cast<int>(std::floor(r.top() / kBucket));
    s.x1 = std::min(s.x0 + kMaxSpan, static_cast<int>(std::floor(r.right() / kBucket)));
    s.y1 = std::min(s.y0 + kMaxSpan, static_cast<int>(std::floor(r.bottom() / kBucket)));
    return s;
}

void CollisionWorld::add(const Solid& solid) {
    const auto index = static_cast<std::uint32_t>(m_boxes.size());
    m_boxes.push_back(solid);
    m_seen.push_back(0);
    const Span s = spanOf(solid.rect);
    for (int y = s.y0; y <= s.y1; ++y) {
        for (int x = s.x0; x <= s.x1; ++x)
            m_buckets[bucketKey(x, y)].push_back(index);
    }
}

void CollisionWorld::clear() {
    m_grids.clear();
    ++m_gridsRevision;
    clearBoxes();
}

void CollisionWorld::addGrid(SolidGrid grid) {
    if (grid.width <= 0 || grid.height <= 0 || grid.cellSize.x <= 0.0f || grid.cellSize.y <= 0.0f) return;
    grid.solid.resize(static_cast<std::size_t>(grid.width) * static_cast<std::size_t>(grid.height), 0);
    m_grids.push_back(std::move(grid));
    ++m_gridsRevision;
}

void CollisionWorld::addBox(const Rect& box, SolidOwner owner, Shape shape, SolidOwner body) {
    if (box.empty() || (shape != Shape::Solid && shape != Shape::OneWay)) return;
    add(Solid{box, owner, shape, body, 0});
}

void CollisionWorld::addShape(const Convex& shape, SolidOwner owner, bool oneWay, SolidOwner body) {
    if (const auto box = uprightBox(shape)) {
        addBox(*box, owner, oneWay ? Shape::OneWay : Shape::Solid, body);
        return;
    }
    const Rect bounds = boundsOf(shape);
    if (bounds.empty()) return;
    add(Solid{bounds, owner, oneWay ? Shape::OneWayConvex : Shape::Convex, body,
              static_cast<std::uint32_t>(m_shapes.size())});
    m_shapes.push_back(shape);
}

void CollisionWorld::clearBoxes() {
    m_boxes.clear();
    m_shapes.clear();
    m_seen.clear();
    for (auto& [key, list] : m_buckets) list.clear(); // keep the buckets: the same ones come back
}

void CollisionWorld::querySolids(const Rect& region, std::vector<Solid>& out) const {
    for (const auto& grid : m_grids) {
        const float localLeft = (region.left() - grid.origin.x) / grid.cellSize.x;
        const float localRight = (region.right() - grid.origin.x) / grid.cellSize.x;
        const float localTop = (region.top() - grid.origin.y) / grid.cellSize.y;
        const float localBottom = (region.bottom() - grid.origin.y) / grid.cellSize.y;
        if (localRight < 0.0f || localBottom < 0.0f || localLeft >= static_cast<float>(grid.width) ||
            localTop >= static_cast<float>(grid.height)) {
            continue;
        }
        const int x0 = std::max(0, static_cast<int>(std::floor(localLeft)));
        const int x1 = std::min(grid.width - 1, static_cast<int>(std::floor(localRight)));
        const int y0 = std::max(0, static_cast<int>(std::floor(localTop)));
        const int y1 = std::min(grid.height - 1, static_cast<int>(std::floor(localBottom)));
        for (int y = y0; y <= y1; ++y) {
            for (int x = x0; x <= x1; ++x) {
                const Shape shape = grid.shapeAt(x, y);
                if (shape == Shape::Empty) continue;
                out.push_back(Solid{Rect{grid.origin.x + static_cast<float>(x) * grid.cellSize.x,
                                         grid.origin.y + static_cast<float>(y) * grid.cellSize.y, grid.cellSize.x,
                                         grid.cellSize.y},
                                    kNoOwner, shape, kNoOwner, 0});
            }
        }
    }
    if (m_boxes.empty()) return;
    // The buckets the region touches (a hair bigger: touching counts).
    const Span s = spanOf(Rect{region.x - kSkin, region.y - kSkin, region.w + 2.0f * kSkin, region.h + 2.0f * kSkin});
    if (++m_query == 0) {
        std::fill(m_seen.begin(), m_seen.end(), 0);
        m_query = 1;
    }
    for (int y = s.y0; y <= s.y1; ++y) {
        for (int x = s.x0; x <= s.x1; ++x) {
            const auto it = m_buckets.find(bucketKey(x, y));
            if (it == m_buckets.end()) continue;
            for (const std::uint32_t i : it->second) {
                if (m_seen[i] == m_query) continue;
                m_seen[i] = m_query;
                // Inclusive test so touching solids are returned as contact candidates.
                const Rect& box = m_boxes[i].rect;
                if (box.left() <= region.right() && box.right() >= region.left() && box.top() <= region.bottom() &&
                    box.bottom() >= region.top()) {
                    out.push_back(m_boxes[i]);
                }
            }
        }
    }
}

namespace {

// The height (Y, pointing down) of a slope's surface under `box`: the
// highest point of the slope within the box's horizontal extent, where the
// box's lower corner rests.
float slopeSurface(const Solid& s, const Rect& box) {
    const Rect& r = s.rect;
    if (s.shape == Shape::SlopeUpRight) {
        const float x = std::clamp(box.right(), r.left(), r.right());
        return r.bottom() - (x - r.left()) * (r.h / r.w);
    }
    const float x = std::clamp(box.left(), r.left(), r.right());
    return r.top() + (x - r.left()) * (r.h / r.w);
}

bool overlapsX(const Rect& box, const Rect& s) {
    return box.right() > s.left() + CollisionWorld::kSkin && box.left() < s.right() - CollisionWorld::kSkin;
}

// The highest floor under `box` no further down than `limit`, as the
// distance the box may move down (negative: a slope lifts it). `startBottom`
// is where the box's bottom was before this move (one-way floors only catch
// boxes that were above them); `lift` is how far a slope may push it up (how
// far it moved sideways this step).
struct Floor {
    float allowed = 0.0f;
    bool found = false;
    SolidOwner owner = kNoOwner;
    Rect rect{};
};

Floor findFloor(const std::vector<Solid>& solids, const Rect& box, float startBottom, float limit, float lift) {
    Floor floor;
    const float bottom = box.bottom();
    for (const Solid& solid : solids) {
        const Rect& s = solid.rect;
        if (!overlapsX(box, s)) continue;
        float top = 0.0f;
        switch (solid.shape) {
        case Shape::Empty:
        case Shape::Convex:
        case Shape::OneWayConvex: continue; // (moveFreely's)
        case Shape::Solid:
            if (s.top() < bottom - CollisionWorld::kSkin) continue; // beside or above: not a floor
            top = s.top();
            break;
        case Shape::OneWay:
            if (s.top() < startBottom - CollisionWorld::kSkin || s.top() < bottom - CollisionWorld::kSkin) continue;
            top = s.top();
            break;
        case Shape::SlopeUpRight:
        case Shape::SlopeUpLeft:
            top = slopeSurface(solid, box);
            if (bottom - top > lift + CollisionWorld::kSkin) continue; // deep inside: not walking onto it
            break;
        }
        const float allowed = top - bottom;
        if (allowed > limit) continue;
        if (!floor.found || allowed < floor.allowed) {
            floor.allowed = allowed;
            floor.owner = solid.owner;
            floor.found = true;
            floor.rect = s;
        }
    }
    return floor;
}

} // namespace

MoveResult CollisionWorld::moveBox(const Rect& box, Vec2 delta, float snapDown) const {
    const Convex shape = boxShape(box);
    return moveShape({&shape, 1}, delta, MoveOptions{snapDown, {}, false});
}

MoveResult CollisionWorld::moveShape(std::span<const Convex> pieces, Vec2 delta, const MoveOptions& options) const {
    const auto upright = pieces.size() == 1 ? uprightBox(pieces.front()) : std::nullopt;
    if (!upright) return moveFreely(pieces, delta, options);
    const Rect box = *upright;
    const float snapDown = options.snapDown;

    MoveResult result;
    result.box = box;

    Rect swept = unite(box, box.translated(delta));
    swept = {swept.x - kSkin, swept.y - kSkin, swept.w + 2.0f * kSkin, swept.h + 2.0f * kSkin + std::max(0.0f, snapDown)};
    // Slopes may lift the box by up to the sideways distance: look that far up too.
    const float lift = std::abs(delta.x);
    swept.y -= lift;
    swept.h += lift;
    std::vector<Solid> solids;
    querySolids(swept, solids);
    if (!options.ignore.empty()) std::erase_if(solids, [&](const Solid& s) { return s.isOf(options.ignore); });
    // Bodies, shapes, and boxes it got into (one came at it) are for the shapes' rules.
    const auto needsShapes = [&box](const Solid& s) {
        if (s.body != kNoOwner || s.shape == Shape::Convex || s.shape == Shape::OneWayConvex) return true;
        const Rect& r = s.rect;
        return s.shape == Shape::Solid && std::min(box.right(), r.right()) - std::max(box.left(), r.left()) > kSkin &&
               std::min(box.bottom(), r.bottom()) - std::max(box.top(), r.top()) > kSkin;
    };
    if (std::any_of(solids.begin(), solids.end(), needsShapes)) return moveFreely(pieces, delta, options);

    const auto ranInto = [&result](SolidOwner owner, Vec2 normal, Vec2 point) {
        result.hits[result.hitCount++] = MoveHit{owner, kNoOwner, normal, point};
    };
    // The middle of what two stretches share.
    const auto shared = [](float from, float to, float otherFrom, float otherTo) {
        return (std::max(from, otherFrom) + std::min(to, otherTo)) * 0.5f;
    };

    // X axis: only fully solid shapes block sideways movement.
    if (delta.x != 0.0f) {
        float dx = delta.x;
        const Solid* wall = nullptr;
        for (const Solid& solid : solids) {
            if (solid.shape != Shape::Solid) continue;
            const Rect& s = solid.rect;
            const bool overlapY = result.box.bottom() > s.top() + kSkin && result.box.top() < s.bottom() - kSkin;
            if (!overlapY) continue;
            if (dx > 0.0f && s.left() >= result.box.right() - kSkin) {
                const float allowed = s.left() - result.box.right();
                if (allowed < dx) {
                    dx = allowed;
                    wall = &solid;
                }
            } else if (dx < 0.0f && s.right() <= result.box.left() + kSkin) {
                const float allowed = s.right() - result.box.left();
                if (allowed > dx) {
                    dx = allowed;
                    wall = &solid;
                }
            }
        }
        if (wall != nullptr) {
            const bool right = delta.x > 0.0f;
            const Rect& s = wall->rect;
            result.hitRight = right;
            result.hitLeft = !right;
            result.wallOwner = wall->owner;
            ranInto(wall->owner, {right ? -1.0f : 1.0f, 0.0f},
                    {right ? s.left() : s.right(), shared(box.top(), box.bottom(), s.top(), s.bottom())});
        }
        result.box.x += dx;
        result.moved.x = dx;
    }

    // Y axis, using the post-X position.
    float dy = delta.y;
    if (dy < 0.0f) {
        // Up: only solid ceilings stop it.
        const Solid* ceiling = nullptr;
        for (const Solid& solid : solids) {
            if (solid.shape != Shape::Solid) continue;
            const Rect& s = solid.rect;
            if (!overlapsX(result.box, s)) continue;
            if (s.bottom() <= result.box.top() + kSkin) {
                const float allowed = s.bottom() - result.box.top();
                if (allowed > dy) {
                    dy = allowed;
                    ceiling = &solid;
                }
            }
        }
        if (ceiling != nullptr) {
            const Rect& s = ceiling->rect;
            result.hitTop = true;
            ranInto(ceiling->owner, {0.0f, 1.0f},
                    {shared(result.box.left(), result.box.right(), s.left(), s.right()), s.bottom()});
        }
    } else if (dy > 0.0f || snapDown > 0.0f) {
        // Down: floors, slopes lifting the box, then snapping.
        Floor floor = findFloor(solids, result.box, box.bottom(), dy, std::abs(result.moved.x));
        if (!floor.found && snapDown > 0.0f) floor = findFloor(solids, result.box, box.bottom(), dy + snapDown, 0.0f);
        if (floor.found) {
            dy = floor.allowed;
            result.hitBottom = true;
            result.groundOwner = floor.owner;
            result.groundPoint = {shared(result.box.left(), result.box.right(), floor.rect.left(), floor.rect.right()),
                                  result.box.bottom() + dy};
            if (options.floating) ranInto(floor.owner, {0.0f, -1.0f}, result.groundPoint);
        }
    }
    result.box.y += dy;
    result.moved.y = dy;
    return result;
}

namespace {

// Where the segment from + d * t (t in [0, 1]) enters `r`, if it does.
std::optional<RayHit> rayBox(Vec2 from, Vec2 d, const Rect& r) {
    float tMin = 0.0f;
    float tMax = 1.0f;
    Vec2 normal{};
    const float origin[2] = {from.x, from.y};
    const float dir[2] = {d.x, d.y};
    const float lo[2] = {r.left(), r.top()};
    const float hi[2] = {r.right(), r.bottom()};
    for (int axis = 0; axis < 2; ++axis) {
        if (std::abs(dir[axis]) < 1.0e-9f) {
            if (origin[axis] < lo[axis] || origin[axis] > hi[axis]) return std::nullopt;
            continue;
        }
        float t1 = (lo[axis] - origin[axis]) / dir[axis];
        float t2 = (hi[axis] - origin[axis]) / dir[axis];
        float sign = -1.0f; // entering through the low side
        if (t1 > t2) {
            std::swap(t1, t2);
            sign = 1.0f;
        }
        if (t1 > tMin) {
            tMin = t1;
            normal = axis == 0 ? Vec2{sign, 0.0f} : Vec2{0.0f, sign};
        }
        tMax = std::min(tMax, t2);
        if (tMin > tMax) return std::nullopt;
    }
    RayHit hit;
    hit.point = from + d * tMin;
    hit.normal = normal;
    hit.distance = tMin; // as a fraction for now
    return hit;
}

} // namespace

std::optional<RayHit> CollisionWorld::raycast(Vec2 from, Vec2 to, SolidOwner ignore) const {
    const Vec2 d = to - from;
    const float lengthTotal = std::sqrt(d.x * d.x + d.y * d.y);
    std::optional<RayHit> best;
    const auto consider = [&](const Rect& r, SolidOwner owner) {
        auto hit = rayBox(from, d, r);
        if (hit && (!best || hit->distance < best->distance)) {
            hit->owner = owner;
            best = hit;
        }
    };
    for (const auto& grid : m_grids) {
        // Walk the cells the segment crosses (Amanatides-Woo), stopping at the first solid one.
        const Vec2 a{(from.x - grid.origin.x) / grid.cellSize.x, (from.y - grid.origin.y) / grid.cellSize.y};
        const Vec2 b{(to.x - grid.origin.x) / grid.cellSize.x, (to.y - grid.origin.y) / grid.cellSize.y};
        int x = static_cast<int>(std::floor(a.x));
        int y = static_cast<int>(std::floor(a.y));
        const int endX = static_cast<int>(std::floor(b.x));
        const int endY = static_cast<int>(std::floor(b.y));
        const Vec2 step{b.x - a.x, b.y - a.y};
        const int sx = step.x > 0 ? 1 : (step.x < 0 ? -1 : 0);
        const int sy = step.y > 0 ? 1 : (step.y < 0 ? -1 : 0);
        const float inf = 1.0e30f;
        const float dtx = sx != 0 ? std::abs(1.0f / step.x) : inf;
        const float dty = sy != 0 ? std::abs(1.0f / step.y) : inf;
        float tx = sx > 0 ? (std::floor(a.x) + 1.0f - a.x) * dtx : (sx < 0 ? (a.x - std::floor(a.x)) * dtx : inf);
        float ty = sy > 0 ? (std::floor(a.y) + 1.0f - a.y) * dty : (sy < 0 ? (a.y - std::floor(a.y)) * dty : inf);
        const int maxSteps = std::abs(endX - x) + std::abs(endY - y) + 2;
        for (int i = 0; i < maxSteps; ++i) {
            const Shape shape = grid.shapeAt(x, y);
            if (shape != Shape::Empty && shape != Shape::OneWay) {
                consider(Rect{grid.origin.x + static_cast<float>(x) * grid.cellSize.x,
                              grid.origin.y + static_cast<float>(y) * grid.cellSize.y, grid.cellSize.x, grid.cellSize.y},
                         kNoOwner);
                break;
            }
            if (x == endX && y == endY) break;
            if (tx < ty) {
                x += sx;
                tx += dtx;
            } else {
                y += sy;
                ty += dty;
            }
        }
    }
    for (const Solid& s : m_boxes) {
        if (s.shape == Shape::OneWay || s.shape == Shape::OneWayConvex || s.isOf({&ignore, 1})) continue;
        if (s.shape == Shape::Solid) {
            consider(s.rect, s.owner);
        } else if (rayBox(from, d, s.rect)) {
            const auto touch = rayAgainst(from, d, m_shapes[s.convex]);
            if (touch && (!best || touch->t < best->distance)) {
                best = RayHit{from + d * touch->t, touch->normal, touch->t, s.owner};
            }
        }
    }
    if (best) best->distance *= lengthTotal;
    return best;
}

Convex CollisionWorld::shapeOf(const Solid& solid) const {
    const bool convex = solid.shape == Shape::Convex || solid.shape == Shape::OneWayConvex;
    return convex ? m_shapes[solid.convex] : boxShape(solid.rect);
}

bool CollisionWorld::overlapsSolid(const Rect& box) const {
    std::vector<Solid> solids;
    querySolids(box, solids);
    return std::any_of(solids.begin(), solids.end(), [&](const Solid& s) {
        if (!s.rect.intersects(box)) return false;
        const bool convex = s.shape == Shape::Convex || s.shape == Shape::OneWayConvex;
        return !convex || overlaps(boxShape(box), m_shapes[s.convex]);
    });
}

bool CollisionWorld::overlapsSolid(const Convex& shape) const {
    if (const auto box = uprightBox(shape)) return overlapsSolid(*box);
    const Rect bounds = boundsOf(shape);
    std::vector<Solid> solids;
    querySolids(bounds, solids);
    return std::any_of(solids.begin(), solids.end(),
                       [&](const Solid& s) { return s.rect.intersects(bounds) && overlaps(shape, shapeOf(s)); });
}

void CollisionWorld::bodiesInside(std::span<const Convex> pieces, float deep, std::vector<SolidOwner>& out) const {
    std::vector<Solid> solids;
    for (const Convex& piece : pieces) {
        solids.clear();
        querySolids(boundsOf(piece), solids);
        for (const Solid& s : solids) {
            if (s.body == kNoOwner || std::find(out.begin(), out.end(), s.body) != out.end()) continue;
            if (gapBetween(piece, shapeOf(s)).distance < -deep) out.push_back(s.body);
        }
    }
}

} // namespace px::physics
