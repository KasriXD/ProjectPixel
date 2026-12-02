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

void CollisionWorld::file(std::uint32_t index, const Span& s) {
    for (int y = s.y0; y <= s.y1; ++y) {
        for (int x = s.x0; x <= s.x1; ++x) m_buckets[bucketKey(x, y)].push_back(index);
    }
}

void CollisionWorld::unfile(std::uint32_t index, const Span& s) {
    for (int y = s.y0; y <= s.y1; ++y) {
        for (int x = s.x0; x <= s.x1; ++x) {
            auto it = m_buckets.find(bucketKey(x, y));
            if (it == m_buckets.end()) continue;
            auto& list = it->second;
            if (const auto at = std::find(list.begin(), list.end(), index); at != list.end()) {
                *at = list.back();
                list.pop_back();
            }
        }
    }
}

void CollisionWorld::clear() {
    m_grids.clear();
    clearBoxes();
}

void CollisionWorld::addGrid(SolidGrid grid) {
    if (grid.width <= 0 || grid.height <= 0 || grid.cellSize.x <= 0.0f || grid.cellSize.y <= 0.0f) return;
    grid.solid.resize(static_cast<std::size_t>(grid.width) * static_cast<std::size_t>(grid.height), 0);
    m_grids.push_back(std::move(grid));
}

void CollisionWorld::addBox(const Rect& box, SolidOwner owner, Shape shape) {
    if (box.empty() || shape == Shape::Empty) return;
    const auto index = static_cast<std::uint32_t>(m_boxes.size());
    m_boxes.push_back(Solid{box, owner, shape});
    m_spans.push_back(spanOf(box));
    m_seen.push_back(0);
    file(index, m_spans.back());
    if (owner != kNoOwner) m_ownerBox.try_emplace(owner, index);
}

void CollisionWorld::clearBoxes() {
    m_boxes.clear();
    m_spans.clear();
    m_seen.clear();
    m_ownerBox.clear();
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
                                    kNoOwner, shape});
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
};

Floor findFloor(const std::vector<Solid>& solids, const Rect& box, float startBottom, float limit, float lift) {
    Floor floor;
    const float bottom = box.bottom();
    for (const Solid& solid : solids) {
        const Rect& s = solid.rect;
        if (!overlapsX(box, s)) continue;
        float top = 0.0f;
        switch (solid.shape) {
            case Shape::Empty: continue;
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
        }
    }
    return floor;
}

} // namespace

MoveResult CollisionWorld::moveBox(const Rect& box, Vec2 delta, float snapDown, SolidOwner ignore) const {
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
    if (ignore != kNoOwner) std::erase_if(solids, [ignore](const Solid& s) { return s.owner == ignore; });

    // X axis: only fully solid shapes block sideways movement.
    if (delta.x != 0.0f) {
        float dx = delta.x;
        for (const Solid& solid : solids) {
            if (solid.shape != Shape::Solid) continue;
            const Rect& s = solid.rect;
            const bool overlapY = result.box.bottom() > s.top() + kSkin && result.box.top() < s.bottom() - kSkin;
            if (!overlapY) continue;
            if (dx > 0.0f && s.left() >= result.box.right() - kSkin) {
                const float allowed = s.left() - result.box.right();
                if (allowed < dx) {
                    dx = allowed;
                    result.hitRight = true;
                    result.wallOwner = solid.owner;
                }
            } else if (dx < 0.0f && s.right() <= result.box.left() + kSkin) {
                const float allowed = s.right() - result.box.left();
                if (allowed > dx) {
                    dx = allowed;
                    result.hitLeft = true;
                    result.wallOwner = solid.owner;
                }
            }
        }
        result.box.x += dx;
        result.moved.x = dx;
    }

    // Y axis, using the post-X position.
    float dy = delta.y;
    if (dy < 0.0f) {
        // Up: only solid ceilings stop it.
        for (const Solid& solid : solids) {
            if (solid.shape != Shape::Solid) continue;
            const Rect& s = solid.rect;
            if (!overlapsX(result.box, s)) continue;
            if (s.bottom() <= result.box.top() + kSkin) {
                const float allowed = s.bottom() - result.box.top();
                if (allowed > dy) {
                    dy = allowed;
                    result.hitTop = true;
                }
            }
        }
    } else if (dy > 0.0f || snapDown > 0.0f) {
        // Down: floors, slopes lifting the box, then snapping.
        const Floor floor = findFloor(solids, result.box, box.bottom(), dy, std::abs(result.moved.x));
        if (floor.found) {
            dy = floor.allowed;
            result.hitBottom = true;
            result.groundOwner = floor.owner;
        } else if (snapDown > 0.0f) {
            const Floor below = findFloor(solids, result.box, box.bottom(), dy + snapDown, 0.0f);
            if (below.found) {
                dy = below.allowed;
                result.hitBottom = true;
                result.groundOwner = below.owner;
            }
        }
    }
    result.box.y += dy;
    result.moved.y = dy;
    return result;
}

void CollisionWorld::setBox(SolidOwner owner, const Rect& rect) {
    const auto found = m_ownerBox.find(owner);
    if (found == m_ownerBox.end()) return;
    const std::uint32_t i = found->second; // an owner (an entity) has one box
    m_boxes[i].rect = rect;
    const Span now = spanOf(rect);
    const Span& was = m_spans[i];
    if (now.x0 != was.x0 || now.y0 != was.y0 || now.x1 != was.x1 || now.y1 != was.y1) {
        unfile(i, was);
        file(i, now);
        m_spans[i] = now;
    }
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
        if (s.shape == Shape::OneWay || (ignore != kNoOwner && s.owner == ignore)) continue;
        consider(s.rect, s.owner);
    }
    if (best) best->distance *= lengthTotal;
    return best;
}

bool CollisionWorld::overlapsSolid(const Rect& box) const {
    std::vector<Solid> solids;
    querySolids(box, solids);
    return std::any_of(solids.begin(), solids.end(), [&](const Solid& s) { return s.rect.intersects(box); });
}

} // namespace px::physics
