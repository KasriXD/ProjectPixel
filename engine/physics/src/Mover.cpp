#include "px/physics/CollisionWorld.hpp"

#include <algorithm>
#include <cmath>

// CollisionWorld::moveShape for everything that is not an upright box among
// upright boxes: a character of any shape among solids of any shape. It goes
// sideways first, then up or down, like the movement of boxes, so the two agree
// wherever they meet.
namespace px::physics {

namespace {

// Getting this much into something is not a hit (rounding, things that rest on
// each other, the seams between tiles); more than twice as much is being inside it.
constexpr float kShapeSkin = 0.01f;
// The same for a box and a box, so that moveBox agrees on what is inside what.
constexpr float kBoxSkin = CollisionWorld::kSkin * 0.5f;
// Ground at least this level can be stood on: the cosine of kSteepest.
constexpr float kWalkable = 0.6428f;
// The sides of a one-way shape that can be stood on point up at least this much.
constexpr float kFacesUp = 0.5f;
// Ceilings no flatter than this let things slide past them.
constexpr float kSlips = 0.9f;
// A body leaning this far into a character is as it should be; deeper, the
// character gives way.
constexpr float kLeaning = 0.5f;
constexpr int kRounds = 6;
constexpr int kSlipRounds = 12;
// A wall that even this share of the shape, around its middle, does not fit beside
// is not beside it but over it: it can walk out of that.
constexpr float kSmallest = 1.0f / 64.0f;
// Walls this near count when it looks for room, and this many sides of them.
constexpr float kClose = 4.0f;
constexpr std::size_t kMostSides = 8;

struct Near {
    Convex shape;
    Rect rect;
    SolidOwner owner = kNoOwner;
    SolidOwner body = kNoOwner;
    bool box = false;   // an upright box: exact numbers
    bool slope = false; // a slope tile
    bool oneWay = false;
    bool loose = false; // part of a physics body
};

struct Hit {
    float t = 0.0f;
    Vec2 normal{};
    std::size_t solid = 0;
    std::size_t piece = 0;
};

Rect grownBy(const Rect& r, float by) { return {r.x - by, r.y - by, r.w + 2.0f * by, r.h + 2.0f * by}; }

bool meet(const Rect& a, const Rect& b) {
    return a.left() <= b.right() && a.right() >= b.left() && a.top() <= b.bottom() && a.bottom() >= b.top();
}

// `shapes` drawn in towards `middle` to `share` of their size.
std::vector<Convex> drawnIn(std::span<const Convex> shapes, Vec2 middle, float share) {
    std::vector<Convex> smaller(shapes.begin(), shapes.end());
    for (Convex& c : smaller) {
        for (Vec2& p : c.points)
            p = middle + (p - middle) * share;
        c.radius *= share;
    }
    return smaller;
}

// A slope tile as the triangle it is.
Convex slopeShape(const Rect& r, bool upRight) {
    Convex c;
    c.count = 3;
    if (upRight) {
        c.points[0] = {r.right(), r.top()};
        c.points[1] = {r.right(), r.bottom()};
        c.points[2] = {r.left(), r.bottom()};
    } else {
        c.points[0] = {r.left(), r.top()};
        c.points[1] = {r.right(), r.bottom()};
        c.points[2] = {r.left(), r.bottom()};
    }
    return c;
}

class Mover {
public:
    Mover(std::span<const Convex> pieces, const std::vector<Solid>& solids, const std::vector<Convex>& shapes) {
        use({pieces.begin(), pieces.end()});
        m_near.reserve(solids.size());
        for (const Solid& s : solids) {
            Near n;
            n.rect = s.rect;
            n.owner = s.owner;
            n.body = s.body;
            n.loose = s.body != kNoOwner;
            n.oneWay = s.shape != Shape::Solid && s.shape != Shape::Convex;
            switch (s.shape) {
            case Shape::Empty: continue;
            case Shape::Solid:
            case Shape::OneWay:
                n.shape = boxShape(s.rect);
                n.box = true;
                break;
            case Shape::SlopeUpRight:
            case Shape::SlopeUpLeft:
                n.shape = slopeShape(s.rect, s.shape == Shape::SlopeUpRight);
                n.slope = true;
                break;
            case Shape::Convex:
            case Shape::OneWayConvex: n.shape = shapes[s.convex]; break;
            }
            m_near.push_back(n);
        }
    }

    [[nodiscard]] Vec2 moved() const { return m_at; }

    // Out of the walls it is in (it turned, or one came at it), as far as there is
    // room. Where there is not enough it goes on as large as there is room for, so
    // however it turns it never gets through a wall. One that is over its middle
    // holds nothing: it can walk out.
    void comeOut() {
        if (!inWalls(m_pieces, 1.0f)) return;
        const std::vector<Convex> whole = m_pieces;
        const Vec2 middle = middleOf(whole.front());
        const std::vector<Convex> smallest = drawnIn(whole, middle, kSmallest);
        std::erase_if(m_near, [&](const Near& s) { return isWall(s) && inWall(smallest, s, 0.5f); });
        if (!inWalls(whole, 1.0f)) return;
        float share = kSmallest;
        float tooLarge = 1.0f;
        for (int i = 0; i < 10; ++i) {
            const float between = (share + tooLarge) * 0.5f;
            (inWalls(drawnIn(whole, middle, between), 0.5f) ? tooLarge : share) = between;
        }
        // It grows back a pixel or so at a time, out of the way of what it grows into.
        float reach = 1.0f;
        for (const Convex& c : whole) {
            for (const Vec2 p : c.corners())
                reach = std::max(reach, length(p - middle) + c.radius);
        }
        const float grows = std::max(1.0f / reach, (1.0f - share) / 8.0f);
        use(drawnIn(whole, middle, share));
        while (share < 1.0f) {
            share = std::min(1.0f, share + grows);
            std::vector<Convex> larger = share < 1.0f ? drawnIn(whole, middle, share) : whole;
            if (!makeRoom(larger)) return;
            use(std::move(larger));
        }
    }

    // Out of the way of bodies that lean too far into it, as far as there is room;
    // and onto a slope it is no more than `lift` under the surface of.
    void giveWay(float lift) {
        for (const Near& s : m_near) {
            if (!s.loose && (!s.slope || lift <= 0.0f)) continue;
            for (std::size_t p = 0; p < m_pieces.size(); ++p) {
                const Convex piece = here(p);
                if (!meet(boundsOf(piece), s.rect)) continue;
                const Gap gap = gapBetween(piece, s.shape);
                const float deep = 0.0f - gap.distance;
                if (deep <= (s.loose ? kLeaning : kShapeSkin)) continue;
                if (s.slope && (gap.normal.y > -kWalkable || deep > lift * -gap.normal.y)) continue;
                const Vec2 way = wayOut(gap.normal, s.loose ? deep - kLeaning : deep);
                s.slope ? push(way) : pushOut(way);
            }
        }
    }

    // Sideways by `dx`: up what can be walked up, as far as the first wall.
    void sideways(float dx, bool onGround, MoveResult& result) {
        const float goal = m_at.x + dx;
        Vec2 way{dx, 0.0f};
        for (int round = 0; round < kRounds; ++round) {
            const auto hit = cast(way);
            if (!hit) {
                m_at += way;
                return;
            }
            m_at = stopped(*hit, way);
            const float left = goal - m_at.x;
            if (left * dx <= 0.0f) return;
            const Vec2 n = hit->normal;
            if (n.y <= -kWalkable) {
                way = {left, -left * n.x / n.y};
                continue;
            }
            if (onGround && way.y == 0.0f && stepOnto(left)) {
                way = {left, 0.0f};
                continue;
            }
            const Near& wall = m_near[hit->solid];
            (dx > 0.0f ? result.hitRight : result.hitLeft) = true;
            result.wallOwner = wall.owner;
            record(*hit, result);
            return;
        }
    }

    // Up by `dy` (negative): slipping past the round and slanted, stopped by the flat.
    void up(float dy, MoveResult& result) {
        const auto ceiling = travel({0.0f, dy}, [](const Hit& hit) { return hit.normal.y >= kSlips; });
        if (!ceiling) return;
        result.hitTop = true;
        record(*ceiling, result);
    }

    // Down by `dy`, onto the ground or down what is too steep (between two steep
    // sides it stands); then, with nothing underneath, down to ground no further
    // than `snap` below (`slopeSnap` if it is a slope).
    void down(float dy, float snap, float slopeSnap, MoveResult& result) {
        if (dy > 0.0f) {
            if (const auto ground = travel({0.0f, dy}, [](const Hit& hit) { return hit.normal.y <= -kWalkable; })) {
                standOn(*ground, result);
                return;
            }
        }
        if (snap <= 0.0f) return;
        const Vec2 below{0.0f, slopeSnap};
        const auto hit = cast(below);
        if (!hit || hit->normal.y > -kWalkable || (hit->normal.x == 0.0f && slopeSnap * hit->t > snap)) return;
        m_at = stopped(*hit, below);
        standOn(*hit, result);
    }

    // Seen from above: as far as it gets, along everything in the way.
    void glide(Vec2 delta, MoveResult& result) {
        travel(delta, [&](const Hit& hit) {
            const Vec2 n = hit.normal;
            const Near& s = m_near[hit.solid];
            if (n.x >= kFacesUp || n.x <= -kFacesUp) {
                (n.x > 0.0f ? result.hitLeft : result.hitRight) = true;
                result.wallOwner = s.owner;
            }
            if (n.y >= kFacesUp) result.hitTop = true;
            if (n.y <= -kFacesUp) {
                result.hitBottom = true;
                result.groundOwner = s.owner;
                result.groundPoint = meetingPoint(here(hit.piece), s.shape, n);
            }
            record(hit, result);
            return false;
        });
    }

private:
    void use(std::vector<Convex> pieces) {
        m_pieces = std::move(pieces);
        m_boxes.clear();
        for (const Convex& p : m_pieces)
            m_boxes.push_back(uprightBox(p));
    }

    [[nodiscard]] Convex here(std::size_t piece) const { return movedBy(m_pieces[piece], m_at); }

    [[nodiscard]] float skinOf(std::size_t piece, const Near& s) const {
        return m_boxes[piece] && s.box && !s.loose ? kBoxSkin : kShapeSkin;
    }

    // Solid from every side, and not to be moved.
    [[nodiscard]] static bool isWall(const Near& s) { return !s.oneWay && !s.loose; }

    // By how much `piece` (where it is now) is in `wall` instead of against it, and which
    // way is out; `slack` 1 leaves the room everything that touches needs.
    [[nodiscard]] std::optional<Gap> inWall(const Convex& piece, const Near& wall, float slack) const {
        const Convex c = movedBy(piece, m_at);
        if (!meet(boundsOf(c), wall.rect)) return std::nullopt;
        const Gap gap = gapBetween(c, wall.shape);
        const float touching = wall.box && uprightBox(piece) ? CollisionWorld::kSkin : kShapeSkin;
        if (0.0f - gap.distance <= touching * slack) return std::nullopt;
        return gap;
    }
    [[nodiscard]] bool inWall(std::span<const Convex> pieces, const Near& wall, float slack) const {
        return std::any_of(pieces.begin(), pieces.end(),
                           [&](const Convex& p) { return inWall(p, wall, slack).has_value(); });
    }
    [[nodiscard]] bool inWalls(std::span<const Convex> pieces, float slack) const {
        return std::any_of(m_near.begin(), m_near.end(),
                           [&](const Near& s) { return isWall(s) && inWall(pieces, s, slack); });
    }

    // Straight up from what it stands on: pushed at an angle it would creep downhill.
    [[nodiscard]] static Vec2 wayOut(Vec2 normal, float by) {
        return normal.y <= -kWalkable ? Vec2{0.0f, by / normal.y} : normal * by;
    }

    // To the nearest place where `larger` fits, moving as it is now; false if there is none.
    bool makeRoom(std::span<const Convex> larger) {
        for (int round = 0; round < kRounds; ++round) {
            const std::vector<Side> sides = sidesNear(larger);
            if (sides.empty() || !sides.front().in) return !inWalls(larger, 0.5f);
            // Out of one of them, or into the corner between two: the shortest way first (the
            // others are often only their neighbours, the next tiles of the same wall).
            std::vector<Vec2> ways;
            for (std::size_t i = 0; i < sides.size() && sides[i].in; ++i) {
                ways.push_back(wayOut(sides[i].normal, sides[i].deep));
                for (std::size_t j = i + 1; j < sides.size(); ++j) {
                    const Side& a = sides[i];
                    const Side& b = sides[j];
                    const float across = cross(a.normal, b.normal);
                    if (std::abs(across) < 0.05f) continue; // side by side, or against each other
                    ways.push_back(
                        Vec2{a.deep * b.normal.y - b.deep * a.normal.y, b.deep * a.normal.x - a.deep * b.normal.x} *
                        (1.0f / across));
                }
            }
            std::stable_sort(ways.begin(), ways.end(), [](Vec2 a, Vec2 b) { return dot(a, a) < dot(b, b); });
            const Vec2 before = m_at;
            const auto way = std::find_if(ways.begin(), ways.end(), [&](Vec2 to) {
                m_at = before + to;
                const bool blocked = inWalls(larger, 0.5f);
                m_at = before;
                return !blocked;
            });
            // With no such place near: out of the deepest, and look again from there.
            pushOut(way != ways.end() ? *way : wayOut(sides.front().normal, sides.front().deep));
            if (m_at == before) return false;
        }
        return !inWalls(larger, 0.5f);
    }

    // The sides of walls that `pieces` (where it is now) are in or close to, the deepest first.
    struct Side {
        Vec2 normal{};
        float deep = 0.0f; // negative: how far away
        bool in = false;
    };
    [[nodiscard]] std::vector<Side> sidesNear(std::span<const Convex> pieces) const {
        std::vector<Side> all;
        for (const Near& s : m_near) {
            if (!isWall(s)) continue;
            for (const Convex& p : pieces) {
                const Convex c = movedBy(p, m_at);
                if (!meet(grownBy(boundsOf(c), kClose), s.rect)) continue;
                const Gap gap = gapBetween(c, s.shape);
                if (gap.distance <= kClose) {
                    all.push_back({gap.normal, 0.0f - gap.distance, inWall(p, s, 0.5f).has_value()});
                }
            }
        }
        std::stable_sort(all.begin(), all.end(),
                         [](const Side& a, const Side& b) { return a.in != b.in ? a.in : a.deep > b.deep; });
        std::vector<Side> sides;
        for (const Side& s : all) {
            const bool known = std::any_of(sides.begin(), sides.end(),
                                           [&](const Side& o) { return dot(o.normal, s.normal) > 0.9999f; });
            if (!known) sides.push_back(s);
            if (sides.size() == kMostSides) break;
        }
        return sides;
    }

    // Whether one-way `solid` is under the piece, so that it can hold it.
    [[nodiscard]] bool holds(std::size_t solid, const Convex& piece, float skin) const {
        const Near& s = m_near[solid];
        const Rect bounds = boundsOf(piece);
        if (bounds.bottom() <= s.rect.top() + skin) return true;
        if (s.box) return false;
        const Gap gap = gapBetween(piece, s.shape);
        if (gap.distance < -skin) return false;
        // On the far side of a side that faces up?
        for (int i = 0; i < s.shape.count; ++i) {
            const Vec2 a = s.shape.points[static_cast<std::size_t>(i)];
            const Vec2 b = s.shape.points[static_cast<std::size_t>((i + 1) % s.shape.count)];
            const Vec2 along = b - a;
            const float size = length(along);
            if (size <= 0.0f) continue;
            const Vec2 out{along.y / size, -along.x / size};
            if (out.y > -kFacesUp) continue;
            float lowest = dot(piece.points[0] - a, out);
            for (const Vec2 p : piece.corners())
                lowest = std::min(lowest, dot(p - a, out));
            if (lowest - piece.radius >= s.shape.radius - skin) return true;
        }
        if (gap.normal.y > -kFacesUp) return false;
        // Over its tip (the top of a hill). Not while coming up through the one next to it.
        return std::none_of(m_near.begin(), m_near.end(), [&](const Near& other) {
            return other.oneWay && &other != &s && meet(grownBy(other.rect, skin), s.rect) &&
                   meet(bounds, other.rect) && gapBetween(piece, other.shape).distance < -skin;
        });
    }

    // The first thing in the way.
    [[nodiscard]] std::optional<Hit> cast(Vec2 way) const {
        std::optional<Hit> best;
        if (way.x == 0.0f && way.y == 0.0f) return best;
        for (std::size_t p = 0; p < m_pieces.size(); ++p) {
            const Convex piece = here(p);
            const Rect bounds = boundsOf(piece);
            const Rect swept = grownBy(unite(bounds, bounds.translated(way)), kShapeSkin);
            for (std::size_t i = 0; i < m_near.size(); ++i) {
                const Near& s = m_near[i];
                if (!meet(swept, s.rect)) continue;
                const float skin = skinOf(p, s);
                if (s.oneWay && !holds(i, piece, skin)) continue;
                const auto touch = sweep(piece, way, s.shape, skin);
                if (!touch || (s.oneWay && touch->normal.y > -kFacesUp)) continue;
                // The nearest; of two as near, the one more in the way.
                if (best && (touch->t > best->t ||
                             (touch->t == best->t && dot(way, touch->normal) >= dot(way, best->normal)))) {
                    continue;
                }
                best = Hit{touch->t, touch->normal, i, p};
            }
        }
        return best;
    }

    // Where it is once stopped: a box against a box exactly as moveBox puts it.
    [[nodiscard]] Vec2 stopped(const Hit& hit, Vec2 way) const {
        Vec2 to = m_at + way * hit.t;
        const Near& s = m_near[hit.solid];
        if (!s.box || s.loose || !m_boxes[hit.piece]) return to;
        const Rect& box = *m_boxes[hit.piece];
        if (hit.normal.x == 1.0f) to.x = s.rect.right() - box.left();
        if (hit.normal.x == -1.0f) to.x = s.rect.left() - box.right();
        if (hit.normal.y == 1.0f) to.y = s.rect.bottom() - box.top();
        if (hit.normal.y == -1.0f) to.y = s.rect.top() - box.bottom();
        return to;
    }

    // Along `way` until something `stops` it, slipping past the rest, or until it is
    // stuck; gives what it stopped at. It slips a little at a time and then tries its
    // way again, so that it goes round a corner no wider than it must.
    template <typename Stops>
    std::optional<Hit> travel(Vec2 way, const Stops& stops) {
        for (int round = 0; round < kSlipRounds; ++round) {
            const auto hit = cast(way);
            if (!hit) {
                m_at += way;
                return std::nullopt;
            }
            m_at = stopped(*hit, way);
            if (stops(*hit)) return hit;
            way = way * (1.0f - hit->t);
            const Vec2 along = way - hit->normal * dot(way, hit->normal);
            const float size = length(along);
            if (size < 1.0e-4f) return hit;
            const bool lastTry = round + 1 == kSlipRounds;
            const float share = lastTry ? 1.0f : std::min(1.0f, std::max(1.0f / size, 0.25f));
            const Vec2 step = along * share;
            const auto next = cast(step);
            if (!next) {
                m_at += step;
                way = way * (1.0f - share);
                continue;
            }
            m_at = stopped(*next, step);
            if (stops(*next)) return next;
            if (next->t < 1.0e-3f) return next->normal.y < hit->normal.y ? next : hit;
            way = way * (1.0f - share * next->t);
        }
        return std::nullopt;
    }

    // As far as there is room.
    void push(Vec2 way) {
        const auto hit = cast(way);
        m_at = hit ? stopped(*hit, way) : m_at + way;
    }

    // Out of something by `way`; where that is blocked, along what blocks it, as
    // far as gets it out as well (a gate coming down on someone on the floor).
    void pushOut(Vec2 way) {
        const auto hit = cast(way);
        if (!hit) {
            m_at += way;
            return;
        }
        const Vec2 before = m_at;
        m_at = stopped(*hit, way);
        const Vec2 rest = way - (m_at - before);
        const Vec2 along = rest - hit->normal * dot(rest, hit->normal);
        const float share = dot(along, along);
        const float whole = dot(rest, rest);
        if (share > whole * 0.1f) push(along * (whole / share));
    }

    // Up a ledge no higher than kLedge, if that gets it further.
    bool stepOnto(float left) {
        const Vec2 before = m_at;
        push({0.0f, -CollisionWorld::kLedge});
        if (m_at.y < before.y) {
            const auto hit = cast({left, 0.0f});
            if (!hit || std::abs(left) * hit->t > kShapeSkin) return true;
        }
        m_at = before;
        return false;
    }

    void standOn(const Hit& hit, MoveResult& result) {
        const Near& s = m_near[hit.solid];
        // Things that rest on each other overlap a little: onto it exactly.
        if (!s.box || s.loose || !m_boxes[hit.piece]) {
            const Gap gap = gapBetween(here(hit.piece), s.shape);
            if (gap.distance < 0.0f && gap.normal.y <= -kWalkable) push({0.0f, 0.0f - gap.distance / gap.normal.y});
        }
        result.hitBottom = true;
        result.groundOwner = s.owner;
        result.groundPoint = meetingPoint(here(hit.piece), s.shape, hit.normal);
    }

    void record(const Hit& hit, MoveResult& result) const {
        const Near& s = m_near[hit.solid];
        const auto known = result.allHits();
        const auto same = [&](const MoveHit& h) { return h.owner == s.owner && dot(h.normal, hit.normal) > 0.999f; };
        if (known.size() >= MoveResult::kMaxHits || std::any_of(known.begin(), known.end(), same)) return;
        result.hits[result.hitCount++] =
            MoveHit{s.owner, s.body, hit.normal, meetingPoint(here(hit.piece), s.shape, hit.normal)};
    }

    std::vector<Convex> m_pieces;
    std::vector<std::optional<Rect>> m_boxes; // the pieces that are upright boxes
    std::vector<Near> m_near;
    Vec2 m_at{}; // how far it has come
};

} // namespace

MoveResult CollisionWorld::moveFreely(std::span<const Convex> pieces, Vec2 delta, const MoveOptions& options) const {
    MoveResult result;
    if (pieces.empty()) {
        result.moved = delta;
        return result;
    }
    Rect box = boundsOf(pieces.front());
    for (const Convex& p : pieces)
        box = unite(box, boundsOf(p));

    // Everything this could reach, whichever way it slides.
    const float dx = std::abs(delta.x);
    const float dy = std::abs(delta.y);
    const float snap = options.floating ? 0.0f : options.snapDown;
    // Slopes may fall away as steeply as they can be walked down.
    const float slopeSnap = snap > 0.0f ? snap + dx * 0.25f : 0.0f;
    const float reachX = dx + dy + 1.0f;
    const float reachY = 1.25f * dx + dy + slopeSnap + kLedge + 1.0f;
    std::vector<Solid> solids;
    querySolids({box.x - reachX, box.y - reachY, box.w + 2.0f * reachX, box.h + 2.0f * reachY}, solids);
    if (!options.ignore.empty()) std::erase_if(solids, [&](const Solid& s) { return s.isOf(options.ignore); });

    Mover mover(pieces, solids, m_shapes);
    mover.comeOut();
    mover.giveWay(options.floating || delta.y < 0.0f ? 0.0f : dx);
    if (options.floating) {
        mover.glide(delta, result);
    } else {
        const float from = mover.moved().y;
        if (delta.x != 0.0f) mover.sideways(delta.x, snap > 0.0f, result);
        if (delta.y < 0.0f) {
            // Running up a slope does not make a jump higher.
            const float left = delta.y - (mover.moved().y - from);
            if (left < 0.0f) mover.up(left, result);
        } else if (delta.y > 0.0f || snap > 0.0f) {
            mover.down(delta.y, snap, slopeSnap, result);
        }
    }
    result.moved = mover.moved();
    result.box = box.translated(result.moved);
    return result;
}

} // namespace px::physics
