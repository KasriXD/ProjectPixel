#include "px/physics/RigidWorld.hpp"

#include "px/core/Log.hpp"

#include <box2d/box2d.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <optional>
#include <unordered_map>
#include <utility>

namespace px::physics {

namespace {

// Box2D is made for things between a tenth of a metre and ten metres. Sixteen
// pixels are a metre here, so a crate of one tile rests, stacks and falls
// asleep like the ones it was tuned with. (A power of two: positions come back
// exactly as they went in.)
constexpr float kPerMetre = 16.0f;
// Bodies further out than this are lost: floats get too coarse there.
constexpr float kFarthest = 1.0e6f;
// What friction means for a body without gravity when it touches something.
constexpr float kNeutralPull = 900.0f;
// Hits slower than this do not bounce (units/s): no endless trembling.
constexpr float kRestSpeed = 20.0f;
// A solid that moves further than this in one step was put somewhere else.
constexpr float kJump = 32.0f;
constexpr float kJumpTurn = 45.0f;
// Things put this far into each other go through each other until they part.
constexpr float kInside = 0.5f;
// Bodies may lean this far into characters, who give way when it is more (Mover.cpp).
constexpr float kLeaning = 0.5f;
// Speeds below this are nothing: what lies still says so.
constexpr float kStill = 0.05f;
// A normal at least this much upwards is a floor (60 degrees and flatter).
constexpr float kFloor = 0.5f;
// Steps this high do not stop what slides over them: stacks sink into each other a little,
// and what goes from one onto a ledge next to it should not notice.
constexpr float kLowStep = 0.35f;
// What points up or down less than this is beside a body (17 degrees from level).
constexpr float kBeside = 0.3f;
// Box2D starts each contact point with the impulse that the one with the same number had in
// the last step. Its own numbers are made of two corners; these are never among them: for
// points where a body is held from the side it came from, for those where it goes over an edge
// (theWayItCame), and marks for those that should start anew.
constexpr std::uint16_t kHeldBack = 0xfffe;
constexpr std::uint16_t kGoesOver = 0xfffd;
constexpr std::array<std::uint16_t, 2> kAnew = {0x4000, 0x2000};
// Box2D works in small steps, this many a second whatever the game's tick rate.
// Twice as many as it needs: tall stacks sink into each other four times less.
constexpr float kSmallSteps = 480.0f;
// Solid tiles become outlines in squares of this many cells, near bodies only.
constexpr int kChunk = 32;
constexpr int kWindow = kChunk + 2; // with the cells around it
constexpr float kNear = 128.0f;

constexpr std::uint64_t kLevelBit = 1;
constexpr std::uint64_t kBodyBit = 2;
constexpr std::uint64_t kCharacterBit = 4;
// Material of the level and of characters: whatever touches it decides.
constexpr std::uint64_t kNeutral = 1;

// What leans less than this (degrees) stands straight: nobody sees the difference, but
// pictures that are not turned at all are drawn pixel for pixel.
constexpr float kStraight = 0.05f;

constexpr float kDegrees = 180.0f / std::numbers::pi_v<float>;

b2Vec2 toBox(Vec2 v) { return {v.x / kPerMetre, v.y / kPerMetre}; }
Vec2 fromBox(b2Vec2 v) { return {v.x * kPerMetre, v.y * kPerMetre}; }
b2Rot toBox(Turn t) { return {t.c, t.s}; }

float mixFriction(float a, std::uint64_t materialA, float b, std::uint64_t materialB) {
    if (materialA == kNeutral) return b;
    if (materialB == kNeutral) return a;
    return std::sqrt(a * b);
}

float mixBounce(float a, std::uint64_t materialA, float b, std::uint64_t materialB) {
    if (materialA == kNeutral) return b;
    if (materialB == kNeutral) return a;
    return std::max(a, b);
}

bool finite(Vec2 v) { return std::isfinite(v.x) && std::isfinite(v.y); }
float bounded(float v, float lo, float hi) { return std::isfinite(v) ? std::clamp(v, lo, hi) : lo; }

float straightened(float degrees) {
    const float quarter = std::round(degrees / 90.0f) * 90.0f + 0.0f; // never -0
    return std::abs(degrees - quarter) < kStraight ? wrapAngle(quarter) : degrees;
}

// --- Shapes ----------------------------------------------------------------------------------

bool usable(const Convex& c) {
    if (c.count < 1 || c.count > kMaxCorners || !std::isfinite(c.radius) || c.radius < 0.0f) return false;
    return std::ranges::all_of(c.corners(),
                               [](Vec2 p) { return finite(p) && std::max(std::abs(p.x), std::abs(p.y)) <= kFarthest; });
}

// The narrowest it is, measured across.
float thinnest(const Convex& c) {
    if (c.count < 3) return 2.0f * c.radius;
    float least = std::numeric_limits<float>::max();
    for (int i = 0; i < c.count; ++i) {
        const Vec2 a = c.points[static_cast<std::size_t>(i)];
        const Vec2 b = c.points[static_cast<std::size_t>((i + 1) % c.count)];
        const float along = length(b - a);
        if (along < 1.0e-6f) continue;
        float deep = 0.0f;
        for (const Vec2 p : c.corners())
            deep = std::max(deep, cross(b - a, p - a) / along);
        least = std::min(least, deep);
    }
    return least + 2.0f * c.radius;
}

// How far apart two shapes are, measured along `way` (from `b` to `a`). Negative: how far
// `a` would have to go that way to be out of `b`.
float apartAlong(const Convex& a, const Convex& b, Vec2 way) {
    float nearest = std::numeric_limits<float>::max();
    for (const Vec2 p : a.corners())
        nearest = std::min(nearest, dot(p, way));
    float furthest = std::numeric_limits<float>::lowest();
    for (const Vec2 p : b.corners())
        furthest = std::max(furthest, dot(p, way));
    return nearest - a.radius - furthest - b.radius;
}

// The polygon with every side moved in by `r`, so that growing it by `r` gives
// the same size with rounded corners. Nothing if it is too small or too sharp.
std::optional<Convex> movedIn(const Convex& c, float r) {
    const auto at = [&](int i) { return c.points[static_cast<std::size_t>((i + c.count) % c.count)]; };
    const auto outwards = [&](int i) {
        const Vec2 d = at(i + 1) - at(i);
        const float l = length(d);
        return l > 0.0f ? Vec2{d.y / l, -d.x / l} : Vec2{};
    };
    Convex out = c;
    out.radius = c.radius + r;
    for (int i = 0; i < c.count; ++i) {
        const Vec2 n0 = outwards(i - 1);
        const Vec2 n1 = outwards(i);
        const float d = 1.0f + dot(n0, n1);
        if (d < 0.2f) return std::nullopt;
        out.points[static_cast<std::size_t>(i)] = at(i) - (n0 + n1) * (r / d);
    }
    for (int i = 0; i < c.count; ++i) {
        const Vec2 now =
            out.points[static_cast<std::size_t>((i + 1) % c.count)] - out.points[static_cast<std::size_t>(i)];
        const Vec2 was = at(i + 1) - at(i);
        if (dot(now, was) <= 0.0f || length(now) < 0.1f) return std::nullopt;
    }
    return out;
}

b2Hull hullOf(const Convex& c) {
    std::array<b2Vec2, kMaxCorners> corners{};
    for (int i = 0; i < c.count; ++i)
        corners[static_cast<std::size_t>(i)] = toBox(c.points[static_cast<std::size_t>(i)]);
    return b2ComputeHull(corners.data(), c.count);
}

// The shape Box2D gets for `shape`.
Convex fitted(const Convex& shape, bool rounded) {
    if (shape.count < 3) return shape;
    // Slightly rounded corners let moving things slide over the seams between
    // tiles and between blocks instead of catching on them.
    if (rounded) {
        const auto in = movedIn(shape, std::min(0.5f, thinnest(shape) * 0.05f));
        if (in && hullOf(*in).count >= 3) return *in;
    }
    if (hullOf(shape).count >= 3) return shape;
    // Too thin for a polygon: a bar along its longest way.
    Convex bar;
    bar.count = 2;
    bar.radius = std::max(0.5f * thinnest(shape), 0.05f);
    bar.points[0] = bar.points[1] = shape.points[0];
    for (const Vec2 p : shape.corners()) {
        for (const Vec2 q : shape.corners()) {
            if (length(p - q) > length(bar.points[0] - bar.points[1])) {
                bar.points[0] = p;
                bar.points[1] = q;
            }
        }
    }
    return bar;
}

// `shape` (around the body's position, in pixels) as a shape of `body`.
b2ShapeId addShape(b2BodyId body, const Convex& shape, const b2ShapeDef& def) {
    const float radius = std::max(shape.radius, 0.05f) / kPerMetre;
    if (shape.count == 1) {
        const b2Circle circle{toBox(shape.points[0]), radius};
        return b2CreateCircleShape(body, &def, &circle);
    }
    if (shape.count == 2) {
        const b2Capsule capsule{toBox(shape.points[0]), toBox(shape.points[1]), radius};
        return b2CreateCapsuleShape(body, &def, &capsule);
    }
    const b2Hull hull = hullOf(shape);
    const b2Polygon polygon = b2MakePolygon(&hull, shape.radius / kPerMetre);
    return b2CreatePolygonShape(body, &def, &polygon);
}

// --- Outlines of tiles -----------------------------------------------------------------------

// A straight stretch of the outline of solid tiles, clockwise round them, with
// the outline's points before and after it (Box2D needs them to let things
// slide smoothly from one stretch onto the next). In cells.
struct Stretch {
    Vec2i before;
    Vec2i from;
    Vec2i to;
    Vec2i after;
    bool oneWay = false;
};

struct TileWindow {
    std::array<std::uint8_t, static_cast<std::size_t>(kWindow* kWindow)> cells{};

    // x and y from -1 to kChunk.
    [[nodiscard]] Shape at(int x, int y) const {
        return static_cast<Shape>(cells[static_cast<std::size_t>((y + 1) * kWindow + x + 1)]);
    }
    [[nodiscard]] bool empty() const {
        for (int y = 0; y < kChunk; ++y) {
            for (int x = 0; x < kChunk; ++x) {
                if (at(x, y) != Shape::Empty) return false;
            }
        }
        return true;
    }
    bool operator==(const TileWindow&) const = default;
};

TileWindow windowOf(const SolidGrid& grid, int chunkX, int chunkY) {
    TileWindow w;
    for (int y = -1; y <= kChunk; ++y) {
        for (int x = -1; x <= kChunk; ++x) {
            w.cells[static_cast<std::size_t>((y + 1) * kWindow + x + 1)] =
                static_cast<std::uint8_t>(grid.shapeAt(chunkX * kChunk + x, chunkY * kChunk + y));
        }
    }
    return w;
}

// Which whole sides of its cell a tile fills. (Slopes are triangles for bodies.)
bool fillsTop(Shape s) { return s == Shape::Solid; }
bool fillsBottom(Shape s) { return s == Shape::Solid || isSlope(s); }
bool fillsLeft(Shape s) { return s == Shape::Solid || s == Shape::SlopeUpLeft; }
bool fillsRight(Shape s) { return s == Shape::Solid || s == Shape::SlopeUpRight; }

std::vector<Stretch> outlinesOf(const TileWindow& w) {
    // The outline's steps that start and end at a corner between four cells.
    // One-way floors count with their tops, so walking from one onto a solid
    // tile is smooth too.
    struct Steps {
        std::array<Vec2i, 6> way{};
        int count = 0;
        void add(Vec2i v) { way[static_cast<std::size_t>(count++)] = v; }
    };
    const auto leaving = [&](Vec2i v) {
        const Shape nw = w.at(v.x - 1, v.y - 1);
        const Shape ne = w.at(v.x, v.y - 1);
        const Shape sw = w.at(v.x - 1, v.y);
        const Shape se = w.at(v.x, v.y);
        Steps s;
        if ((fillsTop(se) && !fillsBottom(ne)) || se == Shape::OneWay) s.add({1, 0});
        if (fillsRight(sw) && !fillsLeft(se)) s.add({0, 1});
        if (fillsBottom(nw) && !fillsTop(sw)) s.add({-1, 0});
        if (fillsLeft(ne) && !fillsRight(nw)) s.add({0, -1});
        if (ne == Shape::SlopeUpRight) s.add({1, -1});
        if (se == Shape::SlopeUpLeft) s.add({1, 1});
        return s;
    };
    const auto arriving = [&](Vec2i v) {
        const Shape nw = w.at(v.x - 1, v.y - 1);
        const Shape ne = w.at(v.x, v.y - 1);
        const Shape sw = w.at(v.x - 1, v.y);
        const Shape se = w.at(v.x, v.y);
        Steps s;
        if ((fillsTop(sw) && !fillsBottom(nw)) || sw == Shape::OneWay) s.add({1, 0});
        if (fillsRight(nw) && !fillsLeft(ne)) s.add({0, 1});
        if (fillsBottom(ne) && !fillsTop(se)) s.add({-1, 0});
        if (fillsLeft(se) && !fillsRight(sw)) s.add({0, -1});
        if (sw == Shape::SlopeUpRight) s.add({1, -1});
        if (nw == Shape::SlopeUpLeft) s.add({1, 1});
        return s;
    };
    // Where tiles meet only at a corner the outline has a choice: it takes the
    // one that closes the gap between them.
    const auto closing = [](const Steps& steps, Vec2i along, bool after) -> std::optional<Vec2i> {
        std::optional<Vec2i> best;
        float least = 0.0f;
        for (int i = 0; i < steps.count; ++i) {
            const Vec2i s = steps.way[static_cast<std::size_t>(i)];
            const Vec2i a = after ? along : s;
            const Vec2i b = after ? s : along;
            const int turn = a.x * b.y - a.y * b.x;
            const int same = a.x * b.x + a.y * b.y;
            if (turn == 0 && same < 0) continue; // straight back
            const float angle = angleOf(same, turn);
            if (!best || angle < least) {
                best = s;
                least = angle;
            }
        }
        return best;
    };
    std::vector<Stretch> out;
    const auto add = [&](Vec2i from, Vec2i to, Vec2i way, bool oneWay) {
        Stretch s;
        s.from = from;
        s.to = to;
        s.oneWay = oneWay;
        const auto in = closing(arriving(from), way, false);
        const auto on = closing(leaving(to), way, true);
        // A one-way floor that just ends: its end is a corner like any other.
        s.before = in ? Vec2i{from.x - in->x, from.y - in->y} : Vec2i{from.x, from.y + 1};
        s.after = on ? Vec2i{to.x + on->x, to.y + on->y} : Vec2i{to.x, to.y + 1};
        out.push_back(s);
    };
    // Runs of steps along rows, columns and diagonals become one stretch each.
    const auto runs = [&](auto&& has, auto&& cell, auto&& emit) {
        for (int line = 0; line < kChunk; ++line) {
            int start = -1;
            for (int i = 0; i <= kChunk; ++i) {
                const bool here = i < kChunk && has(cell(line, i));
                if (here && start < 0) start = i;
                if (!here && start >= 0) {
                    emit(line, start, i);
                    start = -1;
                }
            }
        }
    };
    const auto rowCell = [](int line, int i) { return Vec2i{i, line}; };
    const auto columnCell = [](int line, int i) { return Vec2i{line, i}; };
    runs([&](Vec2i c) { return fillsTop(w.at(c.x, c.y)) && !fillsBottom(w.at(c.x, c.y - 1)); }, rowCell,
         [&](int y, int a, int b) { add({a, y}, {b, y}, {1, 0}, false); });
    runs([&](Vec2i c) { return w.at(c.x, c.y) == Shape::OneWay; }, rowCell,
         [&](int y, int a, int b) { add({a, y}, {b, y}, {1, 0}, true); });
    runs([&](Vec2i c) { return fillsBottom(w.at(c.x, c.y)) && !fillsTop(w.at(c.x, c.y + 1)); }, rowCell,
         [&](int y, int a, int b) { add({b, y + 1}, {a, y + 1}, {-1, 0}, false); });
    runs([&](Vec2i c) { return fillsRight(w.at(c.x, c.y)) && !fillsLeft(w.at(c.x + 1, c.y)); }, columnCell,
         [&](int x, int a, int b) { add({x + 1, a}, {x + 1, b}, {0, 1}, false); });
    runs([&](Vec2i c) { return fillsLeft(w.at(c.x, c.y)) && !fillsRight(w.at(c.x - 1, c.y)); }, columnCell,
         [&](int x, int a, int b) { add({x, b}, {x, a}, {0, -1}, false); });
    for (int y = 0; y < kChunk; ++y) {
        for (int x = 0; x < kChunk; ++x) {
            // Slopes that go on diagonally: each run starts at its left end.
            if (w.at(x, y) == Shape::SlopeUpRight &&
                !(x > 0 && y + 1 < kChunk && w.at(x - 1, y + 1) == Shape::SlopeUpRight)) {
                int n = 1;
                while (x + n < kChunk && y - n >= 0 && w.at(x + n, y - n) == Shape::SlopeUpRight)
                    ++n;
                add({x, y + 1}, {x + n, y + 1 - n}, {1, -1}, false);
            }
            if (w.at(x, y) == Shape::SlopeUpLeft && !(x > 0 && y > 0 && w.at(x - 1, y - 1) == Shape::SlopeUpLeft)) {
                int n = 1;
                while (x + n < kChunk && y + n < kChunk && w.at(x + n, y + n) == Shape::SlopeUpLeft)
                    ++n;
                add({x, y}, {x + n, y + n}, {1, 1}, false);
            }
        }
    }
    return out;
}

} // namespace

// --- Mass ------------------------------------------------------------------------------------

RigidMass massOf(std::span<const RigidPiece> pieces) {
    struct Part {
        double mass = 0.0;
        double x = 0.0;
        double y = 0.0;
        double inertia = 0.0; // about its own middle
    };
    std::vector<Part> parts;
    for (const RigidPiece& piece : pieces) {
        const Convex& c = piece.shape;
        const auto r = static_cast<double>(c.radius);
        Part part;
        if (c.count == 1) {
            part = {std::numbers::pi * r * r, static_cast<double>(c.points[0].x), static_cast<double>(c.points[0].y),
                    0.0};
            part.inertia = part.mass * r * r * 0.5;
        } else if (c.count == 2) {
            const Vec2 d = c.points[1] - c.points[0];
            const Vec2 mid = (c.points[0] + c.points[1]) * 0.5f;
            const auto l = static_cast<double>(length(d));
            const double bar = 2.0 * r * l;
            const double ends = std::numbers::pi * r * r;
            const double offset = 4.0 * r / (3.0 * std::numbers::pi); // of a half circle's middle from its flat side
            part = {bar + ends, static_cast<double>(mid.x), static_cast<double>(mid.y), 0.0};
            part.inertia = bar * (l * l + 4.0 * r * r) / 12.0 + ends * (0.5 * r * r + 0.25 * l * l + l * offset);
        } else if (c.count >= 3) {
            const auto x0 = static_cast<double>(c.points[0].x);
            const auto y0 = static_cast<double>(c.points[0].y);
            double area = 0.0;
            double cx = 0.0;
            double cy = 0.0;
            double about = 0.0; // the first corner
            for (int i = 1; i + 1 < c.count; ++i) {
                const Vec2 p = c.points[static_cast<std::size_t>(i)];
                const Vec2 q = c.points[static_cast<std::size_t>(i + 1)];
                const double ax = static_cast<double>(p.x) - x0;
                const double ay = static_cast<double>(p.y) - y0;
                const double bx = static_cast<double>(q.x) - x0;
                const double by = static_cast<double>(q.y) - y0;
                const double twice = ax * by - ay * bx;
                area += twice * 0.5;
                cx += twice * 0.5 * (ax + bx) / 3.0;
                cy += twice * 0.5 * (ay + by) / 3.0;
                about += twice / 12.0 * (ax * ax + ax * bx + bx * bx + ay * ay + ay * by + by * by);
            }
            if (area <= 0.0) continue;
            cx /= area;
            cy /= area;
            part = {area, x0 + cx, y0 + cy, about - area * (cx * cx + cy * cy)};
        }
        if (part.mass > 0.0) parts.push_back(part);
    }
    RigidMass out;
    double mass = 0.0;
    double x = 0.0;
    double y = 0.0;
    for (const Part& p : parts) {
        mass += p.mass;
        x += p.mass * p.x;
        y += p.mass * p.y;
    }
    if (mass <= 0.0) return {{}, 1.0f};
    x /= mass;
    y /= mass;
    double inertia = 0.0;
    for (const Part& p : parts) {
        inertia += p.inertia + p.mass * ((p.x - x) * (p.x - x) + (p.y - y) * (p.y - y));
    }
    out.centre = {static_cast<float>(x), static_cast<float>(y)};
    out.inertia = std::max(static_cast<float>(inertia / mass), 1.0e-3f);
    return out;
}

// --- The world -------------------------------------------------------------------------------

namespace {

enum class Role : std::uint8_t { Solid, Character, Body };

struct Thing;

// What a Box2D shape belongs to.
struct Tag {
    const Thing* thing = nullptr; // nullptr: tiles
    bool oneWay = false;
    Convex shape;          // around the thing's position; of tiles: the stretch, clockwise round them
    std::size_t piece = 0; // which of the thing's
};

struct Pose {
    Vec2 position{};
    float rotation = 0.0f;
};

struct Thing {
    SolidOwner owner = kNoOwner;
    Role role = Role::Solid;
    b2BodyId body = b2_nullBodyId;
    std::vector<RigidPiece> pieces;
    std::vector<b2ShapeId> shapes;
    std::vector<Tag> tags;  // one for each shape
    std::uint64_t seen = 0; // the step it was last mentioned for
    float reach = 0.0f;     // from its position to its furthest corner
    bool placed = true;     // it is new, or was put somewhere else
    // Bodies and solids that move: where they are when a step of Box2D's begins, and where
    // they were when the last one began.
    Pose now;
    Pose before;
    bool jumped = true; // it did not move from there to here: somebody put it here

    // Solids and characters: where they were put last.
    Vec2 position{};
    float rotation = 0.0f;
    bool canMove = false; // a solid that has moved (Box2D's kinematic bodies)
    bool target = false;  // ...and moves in this step
    bool moving = false;  // ...and moved in the last one
    bool standsOnBody = false;

    // Bodies.
    RigidSettings settings;
    RigidState state; // as the last step left it
    RigidCarry carried;
    RigidMass mass;
    float narrow = 0.0f; // the thinnest part
    bool awake = true;
    bool lost = false; // too far out: not simulated
    bool bullet = false;
    bool cornered = false; // it is between a character and a wall
    float load = 0.0f;     // the mass of whoever stands on it...
    Vec2 loadAt{};         // ...and where they do
};

struct Chunk {
    TileWindow window;
    b2BodyId body = b2_nullBodyId;
    std::vector<Tag> tags; // one for each shape
};

struct TileGrid {
    TileGrid() = default;
    // Only moved. (Said in so many words: a list of them that grows would copy them on
    // MSVC, whose maps do not promise to move without an exception.)
    TileGrid(TileGrid&&) = default;
    TileGrid& operator=(TileGrid&&) = default;

    Vec2 origin{};
    Vec2 cellSize{};
    int width = 0;
    int height = 0;
    std::unordered_map<std::int64_t, std::unique_ptr<Chunk>> chunks;

    [[nodiscard]] bool same(const SolidGrid& g) const {
        return origin == g.origin && cellSize == g.cellSize && width == g.width && height == g.height;
    }
};

std::int64_t chunkKey(int x, int y) {
    return (static_cast<std::int64_t>(x) << 32) ^ static_cast<std::int64_t>(static_cast<std::uint32_t>(y));
}

struct Push {
    SolidOwner body = kNoOwner;
    Vec2 point{};
    Vec2 direction{};
    float speed = 0.0f;
};

struct Weight {
    SolidOwner body = kNoOwner;
    Vec2 point{};
    float mass = 0.0f;
};

} // namespace

struct RigidWorld::Impl {
    b2WorldId world = b2_nullWorldId;
    bool failed = false;                        // no room for another Box2D world
    std::vector<std::unique_ptr<Thing>> things; // in the order they came: Box2D's results depend on it
    std::unordered_map<SolidOwner, Thing*> byOwner;
    std::vector<TileGrid> grids;
    std::uint64_t gridsRevision = 0;
    std::vector<Push> pushes;
    std::vector<Weight> weights;
    std::uint64_t steps = 0; // the game's ticks
    float dt = 1.0f / 60.0f; // ...and how long one is
    std::uint64_t boxSteps = 0;
    float boxDt = 1.0f / 60.0f;
    int asleep = 0;                        // bodies
    const CollisionWorld* level = nullptr; // during a step
    // What was decided about a body touching a one-way floor, while they touch.
    struct Meeting {
        b2ShapeId floor;
        b2ShapeId body;
        std::uint64_t step = 0;
        bool held = false;
    };
    std::unordered_map<std::uint64_t, Meeting> meetings;
    // Characters and bodies that were put into each other and have not parted yet.
    struct Passing {
        SolidOwner character = kNoOwner;
        SolidOwner body = kNoOwner;
    };
    std::vector<Passing> passing;
    // Bodies that touched a wall or an edge in the last step, and which way is out.
    struct Beside {
        Thing* thing = nullptr;
        std::size_t piece = 0;
        b2ShapeId wall{};
        Vec2 out{};
    };
    std::vector<Beside> beside;
    std::vector<b2ContactData> contacts; // scratch

    ~Impl() { destroyWorld(); }

    void destroyWorld() {
        if (b2World_IsValid(world)) b2DestroyWorld(world);
        world = b2_nullWorldId;
    }

    bool ensureWorld() {
        if (b2World_IsValid(world)) return true;
        if (failed) return false;
        b2WorldDef def = b2DefaultWorldDef();
        def.gravity = {0.0f, 1.0f}; // each body scales it to its own
        def.restitutionThreshold = kRestSpeed / kPerMetre;
        def.maximumLinearSpeed = 10000.0f;     // bodies have speed limits of their own
        def.contactHertz = kSmallSteps / 8.0f; // the stiffest its small steps allow
        def.frictionCallback = mixFriction;
        def.restitutionCallback = mixBounce;
        world = b2CreateWorld(&def);
        if (!b2World_IsValid(world)) {
            failed = true;
            log::warn("Physics: too many games with physics bodies at once; the bodies of this one stay still");
            return false;
        }
        b2World_SetContactRecycleDistance(world, 0.0f); // every contact is looked at in every step
        b2World_SetPreSolveCallback(world, &Impl::preSolve, &Impl::preContinuous, this);
        return true;
    }

    // --- Decisions about touching ---

    static const Tag& tagOf(b2ShapeId shape) { return *static_cast<const Tag*>(b2Shape_GetUserData(shape)); }
    static bool isLevel(const Tag& t) { return t.thing == nullptr || t.thing->role == Role::Solid; }
    static bool isCharacter(const Tag& t) { return t.thing != nullptr && t.thing->role == Role::Character; }

    static std::uint64_t pairKey(b2ShapeId a, b2ShapeId b) {
        return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(a.index1)) << 32) |
               static_cast<std::uint64_t>(static_cast<std::uint32_t>(b.index1));
    }

    static void preSolve(b2ShapeId a, b2ShapeId b, b2Manifold* m, void* self) {
        auto& w = *static_cast<Impl*>(self);
        const Tag& ta = tagOf(a);
        const Tag& tb = tagOf(b);
        const Vec2 out{m->normal.x, m->normal.y}; // from a to b
        bool keep = true;
        if (w.goThrough(ta, tb)) {
            keep = false;
        } else if (isLevel(ta)) {
            keep = (!ta.oneWay || w.holds(a, b, out, *m, true)) && !w.onlyASeam(a, b, out, *m, true);
            if (keep && !ta.oneWay) w.meetTheLevel(a, b, out, *m, true);
        } else if (isLevel(tb)) {
            keep = (!tb.oneWay || w.holds(b, a, -out, *m, false)) && !w.onlyASeam(b, a, -out, *m, false);
            if (keep && !tb.oneWay) w.meetTheLevel(b, a, -out, *m, false);
        } else {
            if (isCharacter(ta) && ta.thing->standsOnBody) keep = out.y < kFloor; // the body is under its feet
            if (isCharacter(tb) && tb.thing->standsOnBody) keep = out.y > -kFloor;
            // What cannot get out of the way of a character may lean into it.
            if ((isCharacter(ta) && tb.thing->cornered) || (isCharacter(tb) && ta.thing->cornered)) {
                for (int i = 0; i < m->pointCount; ++i) {
                    b2ManifoldPoint& p = m->points[i];
                    p.separation += kLeaning / kPerMetre;
                    p.id = static_cast<std::uint16_t>(p.id | kAnew[w.boxSteps % kAnew.size()]);
                }
            }
        }
        if (!keep) m->pointCount = 0;
    }

    // `a` is what the fast body `b` would run into.
    static bool preContinuous(b2ShapeId a, b2ShapeId b, b2Pos point, b2Vec2 normal, void* self) {
        auto& w = *static_cast<Impl*>(self);
        const Tag& ta = tagOf(a);
        if (ta.oneWay) {
            if (normal.y > -kFloor) return false;
            const Meeting* known = w.meetingOf(a, b);
            if ((known != nullptr && !known->held) || fallingOnto(a, b, point) <= 0.0f) return false;
        }
        if (w.goThrough(ta, tagOf(b))) return false;
        if (isLevel(ta)) return !w.isSeam(a, fromBox(point), {normal.x, normal.y}, tagOf(b).shape.radius);
        if (isCharacter(ta) && ta.thing->standsOnBody) return normal.y < kFloor;
        return true;
    }

    bool goThrough(const Tag& a, const Tag& b) const {
        if (passing.empty() || a.thing == nullptr || b.thing == nullptr) return false;
        const SolidOwner first = a.thing->owner;
        const SolidOwner second = b.thing->owner;
        return std::ranges::any_of(passing, [&](const Passing& p) {
            return (p.character == first && p.body == second) || (p.character == second && p.body == first);
        });
    }

    // How deep two things are in each other, as they are now.
    static float deepIn(const Thing& a, Vec2 atA, float rotationA, const Thing& b, Vec2 atB, float rotationB) {
        if (length(atB - atA) >= a.reach + b.reach) return 0.0f;
        const Turn turnA = turnOf(static_cast<double>(rotationA));
        const Turn turnB = turnOf(static_cast<double>(rotationB));
        float deep = 0.0f;
        for (const RigidPiece& p : a.pieces) {
            if (!usable(p.shape)) continue;
            const Convex c = placedAt(p.shape, atA, turnA);
            for (const RigidPiece& q : b.pieces) {
                if (usable(q.shape)) deep = std::max(deep, -gapBetween(c, placedAt(q.shape, atB, turnB)).distance);
            }
        }
        return deep;
    }

    void updatePassing() {
        const auto deep = [](const Thing& character, const Thing& body) {
            return deepIn(character, character.position, character.rotation, body, body.state.position,
                          body.state.rotation);
        };
        std::erase_if(passing, [&](const Passing& p) {
            const Thing* c = find(p.character);
            const Thing* b = find(p.body);
            return c == nullptr || b == nullptr || c->role != Role::Character || b->role != Role::Body || b->lost ||
                   deep(*c, *b) <= 0.0f;
        });
        // (In most steps nothing was placed.)
        if (std::ranges::none_of(things, [](const auto& t) { return t->placed; })) return;
        for (const auto& c : things) {
            if (c->role != Role::Character) continue;
            for (const auto& b : things) {
                if (b->role != Role::Body || b->lost || !(b->placed || c->placed) || deep(*c, *b) <= kInside) continue;
                const Passing pair{c->owner, b->owner};
                const bool known = std::ranges::any_of(
                    passing, [&](const Passing& p) { return p.character == pair.character && p.body == pair.body; });
                if (!known) passing.push_back(pair);
            }
        }
        for (const auto& t : things)
            t->placed = false;
    }

    bool onlyASeam(b2ShapeId wall, b2ShapeId body, Vec2 out, const b2Manifold& m, bool wallIsA) const {
        if (m.pointCount != 1) return false; // it lies on a side
        const b2Pos a = b2Body_GetPosition(b2Shape_GetBody(wallIsA ? wall : body));
        const Vec2 between = fromBox(b2Vec2{a.x + m.points[0].anchorA.x, a.y + m.points[0].anchorA.y});
        return isSeam(wall, between, out, tagOf(body).shape.radius);
    }

    // Where blocks or tiles lie side by side, the corners between them are not
    // really there, and catching on one would throw the body. So a corner of the
    // level does not count if something else of the level is there too and is
    // closer to the body. `at` is where they touch, `out` points to the body and
    // `radius` is the rounding of the body there.
    bool isSeam(b2ShapeId wall, Vec2 at, Vec2 out, float radius) const {
        const Tag& w = tagOf(wall);
        if (w.shape.count < 2 || w.shape.radius > 0.0f) return false; // round: no corners
        const b2WorldTransform place = b2Body_GetTransform(b2Shape_GetBody(wall));
        const Convex own = placedAt(w.shape, fromBox(place.p), Turn{place.q.c, place.q.s});
        Vec2 corner = own.points[0];
        for (int i = 0; i < own.count; ++i) {
            const Vec2 p = own.points[static_cast<std::size_t>(i)];
            const Vec2 d = own.points[static_cast<std::size_t>((i + 1) % own.count)] - p;
            if ((own.count > 2 || i == 0) && dot(Vec2{d.y, -d.x}, out) > 0.9995f * length(d)) return false; // a side
            if (length(p - at) < length(corner - at)) corner = p;
        }
        if (length(corner - at) > 1.0f) return false;
        return isHidden(corner, w, at, out, radius);
    }

    // Whether something else of the level covers this corner of `wall` towards `out`.
    bool isHidden(Vec2 corner, const Tag& wall, Vec2 at, Vec2 out, float radius) const {
        const Seam seam{corner, corner + out * std::max(radius, 4.0f), std::max(radius, 4.0f), at + out * radius,
                        radius};
        return tilesAt(seam) || solidsAt(seam, wall);
    }

    struct Seam {
        Vec2 corner;
        Vec2 from; // towards the body
        float far; // ...this far from the corner
        Vec2 body; // the middle of its rounding
        float radius;

        // Whether a neighbour hides the corner.
        [[nodiscard]] bool hiddenBy(const Convex& c, bool oneWay) const {
            if (gapBetween(circleShape(corner, 0.0f), c).distance > 0.1f) return false;
            if (gapBetween(circleShape(from, 0.0f), c).distance > far - 0.002f) return false;
            if (!oneWay) return true;
            // One-way floors only count for what is on top of them.
            const Gap gap = gapBetween(circleShape(body, 0.0f), c);
            return gap.normal.y < -kFloor && gap.distance > radius - 1.0f;
        }
    };

    // Whether `matches(shape, oneWay)` for any tile in `region`.
    template <typename Matches>
    bool anyTile(const Rect& region, const Matches& matches) const {
        for (const SolidGrid& g : level->grids()) {
            const auto cell = [](float v, int count) {
                return static_cast<int>(std::floor(std::clamp(v, -1.0f, static_cast<float>(count))));
            };
            const int x0 = cell((region.left() - g.origin.x) / g.cellSize.x, g.width);
            const int x1 = cell((region.right() - g.origin.x) / g.cellSize.x, g.width);
            const int y0 = cell((region.top() - g.origin.y) / g.cellSize.y, g.height);
            const int y1 = cell((region.bottom() - g.origin.y) / g.cellSize.y, g.height);
            for (int y = y0; y <= y1; ++y) {
                for (int x = x0; x <= x1; ++x) {
                    const Shape s = g.shapeAt(x, y);
                    if (s == Shape::Empty) continue;
                    const Vec2 tl{g.origin.x + static_cast<float>(x) * g.cellSize.x,
                                  g.origin.y + static_cast<float>(y) * g.cellSize.y};
                    const Vec2 tr{tl.x + g.cellSize.x, tl.y};
                    const Vec2 bl{tl.x, tl.y + g.cellSize.y};
                    const Vec2 br{tr.x, bl.y};
                    Convex c;
                    if (s == Shape::OneWay) {
                        c.count = 2;
                        c.points = {tl, tr};
                    } else if (s == Shape::SlopeUpRight) {
                        c.count = 3;
                        c.points = {bl, tr, br};
                    } else if (s == Shape::SlopeUpLeft) {
                        c.count = 3;
                        c.points = {tl, br, bl};
                    } else {
                        c.count = 4;
                        c.points = {tl, tr, br, bl};
                    }
                    if (matches(c, s == Shape::OneWay)) return true;
                }
            }
        }
        return false;
    }

    bool tilesAt(const Seam& seam) const {
        const Rect around{seam.corner.x - 0.1f, seam.corner.y - 0.1f, 0.2f, 0.2f};
        return anyTile(around, [&](const Convex& c, bool oneWay) { return seam.hiddenBy(c, oneWay); });
    }

    bool solidsAt(const Seam& seam, const Tag& except) const {
        for (const auto& t : things) {
            if (t->role != Role::Solid) continue;
            const float near = t->reach + kJump;
            if (std::abs(t->position.x - seam.corner.x) > near || std::abs(t->position.y - seam.corner.y) > near)
                continue;
            const b2WorldTransform at = b2Body_GetTransform(t->body);
            const Turn turn{at.q.c, at.q.s};
            for (const Tag& tag : t->tags) {
                if (&tag != &except && seam.hiddenBy(placedAt(tag.shape, fromBox(at.p), turn), tag.oneWay)) return true;
            }
        }
        return false;
    }

    // The side to stand on, of those of the two, that `body` is least deep in, and how deep.
    static std::pair<Vec2, float> wayOver(const Convex& body, const Convex& wall, Vec2 up) {
        std::pair<Vec2, float> best{up, -apartAlong(body, wall, up)};
        const auto look = [&](const Convex& c, float outwards) {
            for (int i = 0; i < (c.count > 2 ? c.count : 1); ++i) {
                const Vec2 d =
                    c.points[static_cast<std::size_t>((i + 1) % c.count)] - c.points[static_cast<std::size_t>(i)];
                const float size = length(d) * outwards;
                if (size == 0.0f) continue;
                const Vec2 n{d.y / size, -d.x / size};
                if (dot(n, up) < 0.7f) continue;
                const float deep = -apartAlong(body, wall, n);
                if (deep < best.second) best = {n, deep};
            }
        };
        look(wall, 1.0f);
        look(body, -1.0f);
        return best;
    }

    // Whether something is right under `t` if it is `by` from where it is now.
    bool standsOnSomething(const Thing& t, Vec2 by) const {
        const Vec2 down{0.0f, t.settings.gravity > 0.0f ? 1.0f : -1.0f};
        const Turn turn = turnOf(static_cast<double>(t.now.rotation));
        for (const RigidPiece& piece : t.pieces) {
            if (!usable(piece.shape)) continue;
            const Convex own = placedAt(piece.shape, t.now.position + by + down * kLowStep, turn);
            const auto holds = [&](const Convex& c, bool) {
                const Gap gap = gapBetween(own, c);
                return gap.distance < 0.0f && dot(gap.normal, down) < -kFloor;
            };
            if (anyTile(boundsOf(own), holds)) return true;
            for (const auto& other : things) {
                if (other.get() == &t || other->lost) continue;
                const b2WorldTransform at = b2Body_GetTransform(other->body);
                const Vec2 place = fromBox(at.p);
                if (length(place - t.now.position - by) > t.reach + other->reach + 1.0f) continue;
                for (const RigidPiece& p : other->pieces) {
                    if (usable(p.shape) && holds(placedAt(p.shape, place, Turn{at.q.c, at.q.s}), false)) return true;
                }
            }
        }
        return false;
    }

    // How far a point of a thing went in the last step.
    static Vec2 movementAt(const Thing& t, Vec2 point) {
        if (t.before.rotation == t.now.rotation) return t.now.position - t.before.position;
        const Vec2 own = turnOf(static_cast<double>(t.now.rotation)).undo(point - t.now.position);
        return point - (t.before.position + turnOf(static_cast<double>(t.before.rotation)).apply(own));
    }

    void meetTheLevel(b2ShapeId wall, b2ShapeId body, Vec2 out, b2Manifold& m, bool wallIsA) {
        if (tagOf(body).thing->settings.gravity == 0.0f) return;
        theWayItCame(wall, body, out, m, wallIsA);
        if (std::abs(m.normal.y) >= kBeside) return;
        // putNextToWalls() sees to it that it gets out of the wall.
        for (int i = 0; i < m.pointCount; ++i)
            m.points[i].separation = std::max(m.points[i].separation, 0.0f);
    }

    // Box2D pushes things that are in each other apart the shortest way, and the corners it
    // knows are slightly rounded. Where a body meets an edge of the level that need not be the
    // way it came: a crate pushed over a hole has only just begun to fall when it gets to the
    // far side, and would be lifted onto it. It should bump into it and fall in. So at edges a
    // body is held from the side it came from, or goes over them where they are low enough.
    void theWayItCame(b2ShapeId wall, b2ShapeId body, Vec2 out, b2Manifold& m, bool wallIsA) {
        const Tag& tag = tagOf(body);
        const Tag& wallTag = tagOf(wall);
        const Thing& t = *tag.thing;
        const Convex& own = t.pieces[tag.piece].shape;
        if (m.pointCount == 0) return;
        if (own.count < 3 || own.radius > 0.0f) return; // round things roll over edges
        if (wallTag.shape.count < 2 || wallTag.shape.radius > 0.0f) return;

        const Vec2 from = fromBox(b2Body_GetPosition(b2Shape_GetBody(wallIsA ? wall : body)));
        const Vec2 one = from + fromBox(m.points[0].anchorA);
        const Vec2 two = from + fromBox(m.points[m.pointCount - 1].anchorA);
        Vec2 by = movementAt(t, (one + two) * 0.5f);
        if (wallTag.thing != nullptr && wallTag.thing->canMove) {
            by = by - movementAt(*wallTag.thing, (one + two) * 0.5f);
        }
        const float far = length(by);
        const b2WorldTransform at = b2Body_GetTransform(b2Shape_GetBody(wall));
        const Convex solid = placedAt(wallTag.shape, fromBox(at.p), Turn{at.q.c, at.q.s});
        Vec2 corner = solid.points[0];
        float near = std::numeric_limits<float>::max();
        for (const Vec2 p : solid.corners()) {
            const float d = std::min(length(p - one), length(p - two));
            if (d < near) corner = p;
            near = std::min(near, d);
        }
        if (near > far + 1.0f) return; // no edge here

        const Convex shape = placedAt(own, t.now.position, turnOf(static_cast<double>(t.now.rotation)));
        const Gap gap = gapBetween(shape, solid);
        Vec2 side = gap.normal;
        bool meets = gap.distance <= 0.0f; // if it goes on like this
        if (gap.distance < -0.05f) {
            if (far < 0.01f) return;
            const Vec2 way = by * std::max(1.0f, 0.7f / far);
            const auto touch = sweep(movedBy(shape, -way), way, solid, 0.001f);
            if (!touch || touch->t <= 0.0f) return; // it was in there before
            side = touch->normal;
        } else if (gap.distance > 0.0f && far >= 0.01f) {
            if (const auto touch = sweep(shape, by, solid, 0.001f)) {
                side = touch->normal;
                meets = true;
            }
        }
        if (dot(side, out) > 0.999f) return; // Box2D sees it the same way
        if (isHidden(corner, wallTag, corner, side, tag.shape.radius)) return;

        const Vec2 up{0.0f, t.settings.gravity > 0.0f ? -1.0f : 1.0f};
        const float deep = std::max(-apartAlong(shape, solid, side), 0.0f);
        Vec2 normal = side;
        if (dot(out, up) > 0.0f && dot(side, up) < kFloor) {
            // What stands on something goes up low steps. What falls has nothing to go up from.
            const auto [over, step] = wayOver(shape, solid, up);
            if (meets && (step <= 0.01f || (step <= kLowStep && standsOnSomething(t, side * (deep + 0.05f))))) {
                normal = over;
            }
        } else if (-apartAlong(shape, solid, out) <= 0.5f) {
            return; // it slips past
        }
        if (dot(normal, out) > 0.999f) return;

        const float apart = apartAlong(shape, solid, normal);
        const Vec2 meet = meetingPoint(movedBy(shape, side * deep), solid, side);
        const b2Pos a = b2Body_GetPosition(b2Shape_GetBody(wallIsA ? wall : body));
        const b2Pos b = b2Body_GetPosition(b2Shape_GetBody(wallIsA ? body : wall));
        m.normal = {wallIsA ? normal.x : -normal.x, wallIsA ? normal.y : -normal.y};
        m.pointCount = 1;
        m.points[0].anchorA = toBox(meet - fromBox(a));
        m.points[0].anchorB = toBox(meet - fromBox(b));
        m.points[0].separation = apart / kPerMetre;
        m.points[0].id = normal == side ? kHeldBack : kGoesOver;
    }

    // Box2D takes its time to push things out of each other, and what is pressed is held by
    // friction: a crate that bumped into a wall would stick to it for a moment, and one that
    // something leans on for good. So what got into a wall is put next to it at once, and
    // what is behind it next to that.
    void putNextToWalls() {
        for (const Beside& b : beside) {
            if (b.thing->lost) continue;
            const b2WorldTransform at = b2Body_GetTransform(b2Shape_GetBody(b.wall));
            const Convex wall = placedAt(tagOf(b.wall).shape, fromBox(at.p), Turn{at.q.c, at.q.s});
            moveOut(*b.thing, b.piece, wall, b.out, 0);
        }
        beside.clear();
    }

    void moveOut(Thing& t, std::size_t piece, const Convex& of, Vec2 out, int behind) {
        const Turn turn = turnOf(static_cast<double>(t.state.rotation));
        const float deep = -apartAlong(placedAt(t.pieces[piece].shape, t.state.position, turn), of, out);
        if (deep <= 1.0e-4f || deep > kJump) return;
        t.state.position += out * deep;
        const b2Rot rotation = b2Body_GetRotation(t.body);
        b2Body_SetTransform(t.body, toBox(t.state.position), rotation);
        if (behind == 8) return;
        std::vector<b2ContactData> touching(static_cast<std::size_t>(std::max(b2Body_GetContactCapacity(t.body), 0)));
        const int count = b2Body_GetContactData(t.body, touching.data(), static_cast<int>(touching.size()));
        for (int i = 0; i < count; ++i) {
            const b2ContactData& c = touching[static_cast<std::size_t>(i)];
            const bool isA = B2_ID_EQUALS(b2Shape_GetBody(c.shapeIdA), t.body);
            const Tag& other = tagOf(isA ? c.shapeIdB : c.shapeIdA);
            if (other.thing == nullptr || other.thing->role != Role::Body || c.manifold.pointCount == 0) continue;
            const Vec2 towards = Vec2{c.manifold.normal.x, c.manifold.normal.y} * (isA ? 1.0f : -1.0f);
            if (dot(towards, out) < 0.9f) continue;
            const Tag& own = tagOf(isA ? c.shapeIdA : c.shapeIdB);
            moveOut(*find(other.thing->owner), other.piece, placedAt(t.pieces[own.piece].shape, t.state.position, turn),
                    out, behind + 1);
        }
    }

    // How fast `body` comes down onto `floor` at a point.
    static float fallingOnto(b2ShapeId floor, b2ShapeId body, b2Pos point) {
        const b2Vec2 down = b2Body_GetWorldPointVelocity(b2Shape_GetBody(body), point);
        const b2Vec2 own = b2Body_GetWorldPointVelocity(b2Shape_GetBody(floor), point);
        return down.y - own.y;
    }

    const Meeting* meetingOf(b2ShapeId floor, b2ShapeId body) const {
        const auto it = meetings.find(pairKey(floor, body));
        if (it == meetings.end() || it->second.step + 1 < boxSteps) return nullptr;
        if (!B2_ID_EQUALS(it->second.floor, floor) || !B2_ID_EQUALS(it->second.body, body)) return nullptr;
        return &it->second;
    }

    // Whether a one-way floor holds a body: only one that comes from above, and
    // from then on until they part. `up` points from the floor to the body.
    bool holds(b2ShapeId floor, b2ShapeId body, Vec2 up, const b2Manifold& m, bool floorIsA) {
        const Meeting* known = meetingOf(floor, body);
        bool hold = false;
        if (up.y < -kFloor) {
            float deep = 0.0f;
            for (int i = 0; i < m.pointCount; ++i)
                deep = std::max(deep, -m.points[i].separation);
            if (deep <= 0.01f) {
                hold = true; // on top of it
            } else if (known != nullptr) {
                hold = known->held;
            } else {
                // It was above before the last step if its fall explains how deep it is.
                // (At this stage Box2D gives contact points from A's position.)
                const b2Pos a = b2Body_GetPosition(b2Shape_GetBody(floorIsA ? floor : body));
                const b2Pos point{a.x + m.points[0].anchorA.x, a.y + m.points[0].anchorA.y};
                const float fall = fallingOnto(floor, body, point);
                hold = fall > -0.01f && deep <= fall * boxDt + 0.04f;
            }
        }
        meetings[pairKey(floor, body)] = Meeting{floor, body, boxSteps, hold};
        return hold;
    }

    // --- Things ---

    Thing* find(SolidOwner owner) const {
        const auto it = byOwner.find(owner);
        return it == byOwner.end() ? nullptr : it->second;
    }

    // The thing of `owner`, made anew if it was something else before.
    std::pair<Thing*, bool> mention(SolidOwner owner, Role role) {
        if (Thing* t = find(owner)) {
            if (t->role == role) {
                t->seen = steps + 1;
                return {t, false};
            }
            remove(*t);
        }
        auto made = std::make_unique<Thing>();
        Thing* t = made.get();
        t->owner = owner;
        t->role = role;
        t->seen = steps + 1;
        things.push_back(std::move(made));
        byOwner.emplace(owner, t);
        return {t, true};
    }

    void remove(Thing& t) {
        if (b2Body_IsValid(t.body)) b2DestroyBody(t.body); // wakes what lay on it
        byOwner.erase(t.owner);
        std::erase_if(things, [&](const std::unique_ptr<Thing>& p) { return p.get() == &t; });
    }

    static bool isDisc(std::span<const RigidPiece> pieces) {
        return pieces.size() == 1 && pieces.front().shape.count == 1;
    }

    void makeBody(Thing& t, Vec2 position, float rotation, b2BodyType type, std::span<const RigidPiece> pieces) {
        b2BodyDef def = b2DefaultBodyDef();
        def.type = type;
        def.position = toBox(position);
        def.rotation = toBox(turnOf(static_cast<double>(rotation)));
        def.userData = &t;
        // Box2D stops turning at 45 degrees a step, for corners that would pass
        // through things. A disc has none, and small balls roll faster than that.
        def.allowFastRotation = isDisc(pieces);
        t.body = b2CreateBody(world, &def);
    }

    void makeShapes(Thing& t, std::span<const RigidPiece> pieces) {
        for (const b2ShapeId s : t.shapes)
            b2DestroyShape(s, false);
        t.shapes.clear();
        t.pieces.assign(pieces.begin(), pieces.end());
        t.tags.clear();
        t.tags.reserve(pieces.size()); // Box2D keeps pointers to them
        t.reach = 0.0f;
        t.narrow = std::numeric_limits<float>::max();
        for (const RigidPiece& piece : t.pieces) {
            if (!usable(piece.shape)) continue;
            for (const Vec2 p : piece.shape.corners())
                t.reach = std::max(t.reach, length(p) + piece.shape.radius);
            t.narrow = std::min(t.narrow, thinnest(piece.shape));
            b2ShapeDef def = b2DefaultShapeDef();
            def.updateBodyMass = false;
            def.userData = &t.tags.emplace_back(Tag{&t, piece.oneWay && t.role == Role::Solid,
                                                    fitted(piece.shape, t.role == Role::Body),
                                                    static_cast<std::size_t>(&piece - t.pieces.data())});
            if (t.role == Role::Body) {
                def.filter.categoryBits = kBodyBit;
                def.filter.maskBits = kLevelBit | kBodyBit | kCharacterBit;
            } else {
                def.filter.categoryBits = t.role == Role::Solid ? kLevelBit : kCharacterBit;
                def.filter.maskBits = kBodyBit;
                def.material.userMaterialId = kNeutral;
                def.enablePreSolveEvents = true;
            }
            t.shapes.push_back(addShape(t.body, t.tags.back().shape, def));
        }
        // Once for all shapes. (applySettings() gives bodies the mass they should have.)
        if (t.role != Role::Body) b2Body_UpdateMassFromShapes(t.body);
    }

    void applySettings(Thing& t) {
        const RigidSettings& s = t.settings;
        const float pull = s.gravity == 0.0f ? kNeutralPull : std::abs(s.gravity);
        for (const b2ShapeId shape : t.shapes) {
            b2SurfaceMaterial m = b2DefaultSurfaceMaterial();
            m.friction = std::min(s.friction / pull, 10.0f);
            m.restitution = s.bounce;
            // A disc that rolls on a level floor loses 2/3 of this times the pull.
            m.rollingResistance = std::min(1.5f * s.rollingFriction / pull, 10.0f);
            b2Shape_SetSurfaceMaterial(shape, &m);
        }
        b2Body_SetGravityScale(t.body, s.gravity / kPerMetre);
        b2Body_SetMotionLocks(t.body, b2MotionLocks{false, false, !s.turns});
        t.mass = massOf(t.pieces);
        b2MassData mass{};
        mass.mass = s.mass;
        mass.center = toBox(t.mass.centre);
        mass.rotationalInertia = s.mass * t.mass.inertia / (kPerMetre * kPerMetre);
        b2Body_SetMassData(t.body, mass);
    }

    void moveTo(Thing& t, Vec2 position, float rotation) {
        b2Body_WakeTouching(t.body); // what lay on it or leaned against it
        b2Body_SetTransform(t.body, toBox(position), toBox(turnOf(static_cast<double>(rotation))));
    }

    // Bodies asleep in `region` look around again: something new is there.
    void wakeIn(const Rect& region) {
        if (asleep == 0) return;
        for (const auto& t : things) {
            if (t->role != Role::Body || t->lost || t->awake) continue;
            const Rect around{t->state.position.x - t->reach, t->state.position.y - t->reach, 2.0f * t->reach,
                              2.0f * t->reach};
            if (around.intersects(region)) b2Body_SetAwake(t->body, true);
        }
    }
    void wakeNear(const Thing& t) {
        wakeIn(Rect{t.position.x - t.reach - 1.0f, t.position.y - t.reach - 1.0f, 2.0f * t.reach + 2.0f,
                    2.0f * t.reach + 2.0f});
    }

    void lose(Thing& t) {
        if (b2Body_IsValid(t.body)) b2DestroyBody(t.body);
        t.body = b2_nullBodyId;
        t.shapes.clear();
        t.lost = true;
        t.awake = false;
        t.state.velocity = {};
        t.state.spin = 0.0f;
        t.state.onGround = false;
    }

    // --- Tiles ---

    void buildChunk(TileGrid& g, Chunk& c, int x, int y) {
        c.body = b2_nullBodyId;
        c.tags.clear();
        if (c.window.empty()) return;
        const auto stretches = outlinesOf(c.window);
        if (stretches.empty()) return;
        b2BodyDef def = b2DefaultBodyDef();
        const Vec2 corner{g.origin.x + static_cast<float>(x * kChunk) * g.cellSize.x,
                          g.origin.y + static_cast<float>(y * kChunk) * g.cellSize.y};
        def.position = toBox(corner);
        c.body = b2CreateBody(world, &def);
        const auto point = [&](Vec2i p) {
            return Vec2{static_cast<float>(p.x) * g.cellSize.x, static_cast<float>(p.y) * g.cellSize.y};
        };
        c.tags.reserve(stretches.size()); // Box2D keeps pointers to them
        for (const Stretch& s : stretches) {
            b2ShapeDef shape = b2DefaultShapeDef();
            shape.filter.categoryBits = kLevelBit;
            shape.filter.maskBits = kBodyBit;
            shape.material.userMaterialId = kNeutral;
            Tag& tag = c.tags.emplace_back(Tag{nullptr, s.oneWay, {}, 0});
            tag.shape.count = 2;
            tag.shape.points[0] = point(s.from);
            tag.shape.points[1] = point(s.to);
            shape.userData = &tag;
            shape.enablePreSolveEvents = true;
            b2ChainSegment segment{};
            segment.ghost1 = toBox(point(s.before));
            segment.segment = b2Segment{toBox(tag.shape.points[0]), toBox(tag.shape.points[1])};
            segment.ghost2 = toBox(point(s.after));
            b2CreateChainSegmentShape(c.body, &shape, &segment);
        }
    }

    static Rect chunkRect(const TileGrid& g, int x, int y) {
        return {g.origin.x + static_cast<float>(x * kChunk) * g.cellSize.x,
                g.origin.y + static_cast<float>(y * kChunk) * g.cellSize.y, static_cast<float>(kChunk) * g.cellSize.x,
                static_cast<float>(kChunk) * g.cellSize.y};
    }

    // The chunks there are, row by row. (The map's own order may differ from one
    // system to the next, and Box2D's results depend on the order of what is asked of it.)
    static std::vector<Vec2i> chunksOf(const TileGrid& g) {
        std::vector<Vec2i> places;
        places.reserve(g.chunks.size());
        for (const auto& [key, c] : g.chunks) {
            places.push_back(
                {static_cast<int>(key >> 32), static_cast<int>(static_cast<std::uint32_t>(key & 0xffffffff))});
        }
        std::ranges::sort(places, [](Vec2i a, Vec2i b) { return a.y < b.y || (a.y == b.y && a.x < b.x); });
        return places;
    }

    static void dropChunks(TileGrid& g) {
        for (const Vec2i at : chunksOf(g)) {
            const Chunk& c = *g.chunks.at(chunkKey(at.x, at.y));
            if (b2Body_IsValid(c.body)) b2DestroyBody(c.body);
        }
        g.chunks.clear();
    }

    // The tiles changed: outlines that are no longer right are made again.
    void updateGrids(const CollisionWorld& tiles) {
        const auto& now = tiles.grids();
        if (tiles.gridsRevision() == gridsRevision && grids.size() == now.size()) return;
        gridsRevision = tiles.gridsRevision();
        while (grids.size() > now.size()) {
            dropChunks(grids.back());
            grids.pop_back();
        }
        for (std::size_t i = 0; i < now.size(); ++i) {
            const SolidGrid& g = now[i];
            if (i >= grids.size()) grids.emplace_back();
            TileGrid& known = grids[i];
            if (!known.same(g)) {
                dropChunks(known);
                known.origin = g.origin;
                known.cellSize = g.cellSize;
                known.width = g.width;
                known.height = g.height;
                continue;
            }
            for (const Vec2i at : chunksOf(known)) {
                Chunk& c = *known.chunks.at(chunkKey(at.x, at.y));
                const TileWindow window = windowOf(g, at.x, at.y);
                if (window == c.window) continue;
                if (b2Body_IsValid(c.body)) b2DestroyBody(c.body);
                c.window = window;
                buildChunk(known, c, at.x, at.y);
                wakeIn(chunkRect(known, at.x, at.y));
            }
        }
    }

    // Outlines of the tiles a body can get to in this step.
    void buildAround(const Thing& t, const CollisionWorld& tiles) {
        const Vec2 v = t.state.velocity;
        const float margin = t.reach + kNear + 0.5f * (std::abs(v.x) + std::abs(v.y)) * dt;
        const Vec2 p = t.state.position;
        const Vec2 q = p + v * dt;
        const Rect region = unite(Rect{p.x - margin, p.y - margin, 2.0f * margin, 2.0f * margin},
                                  Rect{q.x - margin, q.y - margin, 2.0f * margin, 2.0f * margin});
        for (std::size_t i = 0; i < grids.size(); ++i) {
            TileGrid& g = grids[i];
            const Vec2 size{static_cast<float>(kChunk) * g.cellSize.x, static_cast<float>(kChunk) * g.cellSize.y};
            const auto first = [](float at, float step) {
                return static_cast<int>(std::floor(std::max(at / step, 0.0f)));
            };
            const auto last = [](float at, float step, int count) {
                return static_cast<int>(std::floor(std::min(at / step, static_cast<float>((count - 1) / kChunk))));
            };
            const int x0 = first(region.left() - g.origin.x, size.x);
            const int y0 = first(region.top() - g.origin.y, size.y);
            const int x1 = last(region.right() - g.origin.x, size.x, g.width);
            const int y1 = last(region.bottom() - g.origin.y, size.y, g.height);
            for (int y = y0; y <= y1; ++y) {
                for (int x = x0; x <= x1; ++x) {
                    auto& chunk = g.chunks[chunkKey(x, y)];
                    if (chunk) continue;
                    chunk = std::make_unique<Chunk>();
                    chunk->window = windowOf(tiles.grids()[i], x, y);
                    buildChunk(g, *chunk, x, y);
                }
            }
        }
    }

    // --- The step ---

    // What Box2D does not do: speed limits, slowing in the air, and friction with
    // the ground for games seen from above.
    void slowDown(Thing& t) {
        const RigidSettings& s = t.settings;
        Vec2 v = t.state.velocity - t.carried.velocity;
        float spin = t.state.spin - t.carried.spin;
        if (s.gravity == 0.0f && s.friction > 0.0f) {
            const float slow = s.friction * dt;
            const float speed = length(v);
            v = speed <= slow ? Vec2{} : v * ((speed - slow) / speed);
            // The same rubbing under a turning disc of its size.
            const float turnSlow = 0.94f * slow / std::sqrt(t.mass.inertia) * kDegrees;
            spin = approach(spin, 0.0f, turnSlow);
        }
        if (s.drag > 0.0f && !t.state.onGround) {
            const float keep = 1.0f / (1.0f + s.drag * dt);
            v = v * keep;
            spin *= keep;
        }
        v += t.carried.velocity;
        spin += t.carried.spin;
        v = {std::clamp(v.x, -s.maxSpeed, s.maxSpeed), std::clamp(v.y, -s.maxSpeed, s.maxSpeed)};
        if (v != t.state.velocity) b2Body_SetLinearVelocity(t.body, toBox(v));
        if (spin != t.state.spin) b2Body_SetAngularVelocity(t.body, spin / kDegrees);
        t.state.velocity = v;
        t.state.spin = spin;
    }

    // Whether something that does not move is right behind a body (no further than `near`) as
    // seen by somebody who pushes it that way, or behind the bodies that are.
    static bool isAgainstWall(const Thing& t, Vec2 way, float near, int behind = 0) {
        std::vector<b2ContactData> touching(static_cast<std::size_t>(std::max(b2Body_GetContactCapacity(t.body), 0)));
        const int count = b2Body_GetContactData(t.body, touching.data(), static_cast<int>(touching.size()));
        for (int i = 0; i < count; ++i) {
            const b2ContactData& c = touching[static_cast<std::size_t>(i)];
            const bool isA = B2_ID_EQUALS(b2Shape_GetBody(c.shapeIdA), t.body);
            const Tag& other = tagOf(isA ? c.shapeIdB : c.shapeIdA);
            // From the other one to this one.
            const Vec2 normal{isA ? -c.manifold.normal.x : c.manifold.normal.x,
                              isA ? -c.manifold.normal.y : c.manifold.normal.y};
            if (dot(normal, way) > -0.7f) continue;
            bool touches = false;
            for (int k = 0; k < c.manifold.pointCount; ++k)
                touches = touches || c.manifold.points[k].separation * kPerMetre < near;
            if (!touches) continue;
            const bool isBody = other.thing != nullptr && other.thing->role == Role::Body;
            if (!isBody || (behind < 8 && isAgainstWall(*other.thing, way, near, behind + 1))) return true;
        }
        return false;
    }

    // A crate that somebody pushes against a wall: pressed between the two it would stick
    // there, held up by friction, instead of falling into the hole it is over.
    void noteCornered() {
        for (const auto& t : things)
            t->cornered = false;
        for (const auto& c : things) {
            if (c->role != Role::Character) continue;
            contacts.resize(static_cast<std::size_t>(std::max(b2Body_GetContactCapacity(c->body), 0)));
            const int count = b2Body_GetContactData(c->body, contacts.data(), static_cast<int>(contacts.size()));
            for (int i = 0; i < count; ++i) {
                const b2ContactData& d = contacts[static_cast<std::size_t>(i)];
                const bool isA = B2_ID_EQUALS(b2Shape_GetBody(d.shapeIdA), c->body);
                Thing* t = find(tagOf(isA ? d.shapeIdB : d.shapeIdA).thing->owner);
                const Vec2 way = Vec2{d.manifold.normal.x, d.manifold.normal.y} * (isA ? 1.0f : -1.0f);
                if (t->settings.gravity != 0.0f && std::abs(way.y) > 0.7f) continue; // above or below
                t->cornered = t->cornered || isAgainstWall(*t, way, kLeaning);
            }
        }
    }

    void applyPush(const Push& p) {
        Thing* t = find(p.body);
        if (t == nullptr || t->role != Role::Body || t->lost) return;
        if (isAgainstWall(*t, p.direction, 0.1f)) return;
        const RigidSettings& s = t->settings;
        // Heavy things go slower than the one who pushes; light ones a hair, so
        // that they stay in front of them.
        float want = p.speed * std::clamp(1.0f / s.mass, 0.05f, 1.0f) * 0.95f;
        // What friction with the ground takes of the way in this step.
        if (t->state.onGround && s.gravity != 0.0f) want += 0.5625f * s.friction * dt * std::abs(p.direction.x);
        Vec2 v = fromBox(b2Body_GetLinearVelocity(t->body));
        float w = b2Body_GetAngularVelocity(t->body);
        const Vec2 centre = t->state.position + turnOf(static_cast<double>(t->state.rotation)).apply(t->mass.centre);
        const Vec2 r = p.point - centre;
        const float along = dot(v + Vec2{-w * r.y, w * r.x}, p.direction);
        if (along >= want) return;
        const float lever = s.turns ? cross(r, p.direction) : 0.0f;
        const float change = (want - along) / (1.0f + lever * lever / t->mass.inertia);
        v += p.direction * change;
        w += lever * change / t->mass.inertia;
        b2Body_SetAwake(t->body, true);
        b2Body_SetLinearVelocity(t->body, toBox(v));
        b2Body_SetAngularVelocity(t->body, w);
        t->awake = true;
    }

    // What stands on the bodies in this step. One lies on, asleep, while that stays the same.
    void putLoads(std::span<const Weight> given) {
        std::unordered_map<SolidOwner, std::pair<float, Vec2>> loads; // the sum of masses, and of mass * point
        for (const Weight& w : given) {
            auto& [mass, moment] = loads[w.body];
            mass += w.mass;
            moment += w.point * w.mass;
        }
        for (const auto& t : things) {
            if (t->role != Role::Body || t->lost) continue;
            float load = 0.0f;
            Vec2 at{};
            // Without something under it, it falls as fast as they do.
            if (const auto it = loads.find(t->owner);
                it != loads.end() && t->settings.gravity > 0.0f && t->state.onGround) {
                load = it->second.first;
                at = it->second.second * (1.0f / load);
            }
            if (load == t->load && at == t->loadAt) continue;
            t->load = load;
            t->loadAt = at;
            b2Body_SetAwake(t->body, true);
            t->awake = true;
        }
    }

    // Box2D forgets forces after each of its steps.
    void applyLoads() {
        for (const auto& t : things) {
            if (t->load <= 0.0f || t->role != Role::Body || t->lost || !t->awake) continue;
            const b2Vec2 force = toBox(Vec2{0.0f, t->load * t->settings.gravity});
            // Whoever stands on a ball stays on top of it while it rolls: it is not turned by that.
            if (isDisc(t->pieces)) {
                b2Body_ApplyForceToCenter(t->body, force, false);
            } else {
                b2Body_ApplyForce(t->body, force, toBox(t->loadAt), false);
            }
        }
    }

    // Whether something holds it up; and what is beside it is noted.
    bool restsOnSomething(Thing& t) {
        if (t.settings.gravity == 0.0f) return false;
        const int room = b2Body_GetContactCapacity(t.body);
        contacts.resize(static_cast<std::size_t>(std::max(room, 0)));
        const int count = b2Body_GetContactData(t.body, contacts.data(), room);
        const float down = t.settings.gravity > 0.0f ? 1.0f : -1.0f;
        bool rests = false;
        for (int i = 0; i < count; ++i) {
            const b2ContactData& c = contacts[static_cast<std::size_t>(i)];
            if (c.manifold.pointCount == 0) continue;
            // The normal points from A to B; as seen by this body it should hold it up.
            const bool isA = B2_ID_EQUALS(b2Shape_GetBody(c.shapeIdA), t.body);
            const float up = (isA ? c.manifold.normal.y : -c.manifold.normal.y) * down;
            const b2ShapeId other = isA ? c.shapeIdB : c.shapeIdA;
            if ((std::abs(up) < kBeside || c.manifold.points[0].id == kHeldBack) && isLevel(tagOf(other))) {
                const Vec2 normal{c.manifold.normal.x, c.manifold.normal.y};
                beside.push_back({&t, tagOf(isA ? c.shapeIdA : c.shapeIdB).piece, other, isA ? -normal : normal});
            }
            if (up < kFloor) continue;
            for (int k = 0; k < c.manifold.pointCount; ++k)
                rests = rests || c.manifold.points[k].totalNormalImpulse > 0.0f;
        }
        return rests;
    }

    void readBack(Thing& t, const b2WorldTransform& at, bool fellAsleep) {
        t.state.position = fromBox(at.p);
        if (!std::isfinite(t.state.position.x) || !std::isfinite(t.state.position.y) ||
            std::max(std::abs(t.state.position.x), std::abs(t.state.position.y)) > kFarthest) {
            t.state.position = {bounded(t.state.position.x, -kFarthest, kFarthest),
                                bounded(t.state.position.y, -kFarthest, kFarthest)};
            lose(t);
            return;
        }
        if (t.settings.turns) {
            t.state.rotation = straightened(angleOf(static_cast<double>(at.q.c), static_cast<double>(at.q.s)));
        }
        t.awake = !fellAsleep;
        if (fellAsleep) {
            t.state.velocity = {};
            t.state.spin = 0.0f;
            return;
        }
        const float most = t.settings.maxSpeed;
        const Vec2 v = fromBox(b2Body_GetLinearVelocity(t.body));
        const Vec2 kept{std::clamp(v.x, -most, most), std::clamp(v.y, -most, most)};
        if (kept != v) b2Body_SetLinearVelocity(t.body, toBox(kept));
        const float spin = b2Body_GetAngularVelocity(t.body) * kDegrees;
        t.state.velocity = {std::abs(kept.x) < kStill ? 0.0f : kept.x, std::abs(kept.y) < kStill ? 0.0f : kept.y};
        t.state.spin = std::abs(spin) < kStill || !t.settings.turns ? 0.0f : spin;
        t.state.onGround = restsOnSomething(t);
    }

    void step(float seconds, const CollisionWorld& tiles) {
        // Whatever was not mentioned is gone.
        for (std::size_t i = 0; i < things.size();) {
            if (things[i]->seen == steps + 1) {
                ++i;
            } else {
                remove(*things[i]);
            }
        }
        ++steps;
        const std::vector<Push> pushed = std::exchange(pushes, {});
        const std::vector<Weight> weighing = std::exchange(weights, {});
        dt = std::max(seconds, 1.0e-4f);
        if (!b2World_IsValid(world)) return;
        updatePassing();

        for (const auto& t : things) {
            if (t->role != Role::Solid || !t->canMove) continue;
            if (t->target) {
                const b2WorldTransform to{toBox(t->position), toBox(turnOf(static_cast<double>(t->rotation)))};
                b2Body_WakeTouching(t->body);
                b2Body_SetTargetTransform(t->body, to, dt, true);
            } else if (t->moving) { // it stopped
                b2Body_SetLinearVelocity(t->body, b2Vec2_zero);
                b2Body_SetAngularVelocity(t->body, 0.0f);
                b2Body_SetTransform(t->body, toBox(t->position), toBox(turnOf(static_cast<double>(t->rotation))));
            }
            t->moving = std::exchange(t->target, false);
        }
        updateGrids(tiles);
        noteCornered();
        for (const auto& t : things) {
            if (t->role != Role::Body || t->lost) continue;
            t->awake = b2Body_IsAwake(t->body);
            if (t->awake) slowDown(*t);
        }
        putLoads(weighing);
        for (const Push& p : pushed)
            applyPush(p);
        for (const auto& t : things) {
            if (t->role != Role::Body || !t->awake) continue;
            buildAround(*t, tiles);
            // Fast things are also stopped by other bodies and moving platforms, not only by the level.
            const bool fast = length(t->state.velocity) * dt > 0.25f * t->narrow;
            if (fast != t->bullet) {
                b2Body_SetBullet(t->body, fast);
                t->bullet = fast;
            }
        }

        // Never more than 1/60 s at once: what touches what is found once for each.
        level = &tiles;
        const int rounds = std::clamp(static_cast<int>(std::ceil(dt * 60.0f - 0.01f)), 1, 8);
        boxDt = dt / static_cast<float>(rounds);
        for (int i = 0; i < rounds; ++i) {
            ++boxSteps;
            applyLoads();
            notePlaces();
            b2World_Step(world, boxDt, std::max(static_cast<int>(boxDt * kSmallSteps + 0.5f), 1));
            readAll();
            putNextToWalls();
        }
        level = nullptr;
        asleep = 0;
        for (const auto& t : things) {
            if (t->role == Role::Body && !t->awake && !t->lost) ++asleep;
        }
        std::erase_if(meetings, [&](auto& entry) {
            Meeting& m = entry.second;
            // What sleeps on a one-way floor is still on it when it wakes.
            if (b2Shape_IsValid(m.body) && !b2Body_IsAwake(b2Shape_GetBody(m.body))) m.step = boxSteps;
            return m.step < boxSteps;
        });
    }

    void notePlaces() {
        for (const auto& t : things) {
            if (t->role == Role::Character || (t->role == Role::Solid && !t->canMove) || t->lost) continue;
            Pose at{t->state.position, t->state.rotation};
            if (t->role == Role::Solid) {
                const b2WorldTransform is = b2Body_GetTransform(t->body);
                at = {fromBox(is.p), angleOf(static_cast<double>(is.q.c), static_cast<double>(is.q.s))};
            }
            t->before = std::exchange(t->jumped, false) ? at : t->now;
            t->now = at;
        }
    }

    // What the last step did to the bodies.
    void readAll() {
        const b2BodyEvents events = b2World_GetBodyEvents(world);
        std::vector<Thing*> gone;
        for (int i = 0; i < events.moveCount; ++i) {
            const b2BodyMoveEvent& e = events.moveEvents[i];
            auto* t = static_cast<Thing*>(e.userData);
            if (t == nullptr || t->role != Role::Body) continue;
            const Vec2 p = fromBox(e.transform.p);
            if (!finite(p) || std::max(std::abs(p.x), std::abs(p.y)) > kFarthest) {
                gone.push_back(t); // the events end when a body goes
                continue;
            }
            readBack(*t, e.transform, e.fellAsleep);
        }
        for (Thing* t : gone)
            readBack(*t, b2Body_GetTransform(t->body), false);
    }
};

RigidWorld::RigidWorld() : m_impl(std::make_unique<Impl>()) {}
RigidWorld::~RigidWorld() = default;

void RigidWorld::solid(SolidOwner owner, Vec2 position, float rotation, std::span<const RigidPiece> pieces) {
    if (!m_impl->ensureWorld() || !finite(position) || !std::isfinite(rotation)) return;
    if (std::max(std::abs(position.x), std::abs(position.y)) > kFarthest) return;
    const auto [t, isNew] = m_impl->mention(owner, Role::Solid);
    if (isNew) {
        t->position = position;
        t->rotation = rotation;
        m_impl->makeBody(*t, position, rotation, b2_staticBody, pieces);
        m_impl->makeShapes(*t, pieces);
        m_impl->wakeNear(*t);
        return;
    }
    if (!std::ranges::equal(t->pieces, pieces)) {
        b2Body_WakeTouching(t->body);
        m_impl->makeShapes(*t, pieces);
        m_impl->wakeNear(*t);
    }
    if (position == t->position && rotation == t->rotation) return;
    const bool jumps =
        length(position - t->position) > kJump || std::abs(wrapAngle(rotation - t->rotation)) > kJumpTurn;
    if (!t->canMove) {
        // It moves after all.
        b2Body_WakeTouching(t->body);
        b2Body_SetType(t->body, b2_kinematicBody);
        t->canMove = true;
    }
    t->position = position;
    t->rotation = rotation;
    if (jumps) {
        m_impl->moveTo(*t, position, rotation);
        m_impl->wakeNear(*t);
        t->target = false;
        t->moving = true; // so that it stands still in this step
        t->jumped = true;
    } else {
        t->target = true;
    }
}

void RigidWorld::character(SolidOwner owner, Vec2 position, float rotation, std::span<const RigidPiece> pieces,
                           bool standsOnBody) {
    if (!m_impl->ensureWorld() || !finite(position) || !std::isfinite(rotation)) return;
    if (std::max(std::abs(position.x), std::abs(position.y)) > kFarthest) return;
    const auto [t, isNew] = m_impl->mention(owner, Role::Character);
    t->standsOnBody = standsOnBody;
    if (isNew) {
        t->position = position;
        t->rotation = rotation;
        m_impl->makeBody(*t, position, rotation, b2_kinematicBody, pieces);
        m_impl->makeShapes(*t, pieces);
        return;
    }
    if (!std::ranges::equal(t->pieces, pieces)) {
        b2Body_WakeTouching(t->body);
        m_impl->makeShapes(*t, pieces);
    }
    if (position == t->position && rotation == t->rotation) return;
    t->placed = t->placed || length(position - t->position) > kJump;
    t->position = position;
    t->rotation = rotation;
    m_impl->moveTo(*t, position, rotation);
}

void RigidWorld::body(SolidOwner owner, const RigidSettings& given, const RigidState& state,
                      std::span<const RigidPiece> pieces, const RigidCarry& carried) {
    if (!m_impl->ensureWorld()) return;
    RigidSettings settings = given;
    settings.gravity = std::isfinite(given.gravity) ? std::clamp(given.gravity, -100000.0f, 100000.0f) : 0.0f;
    settings.bounce = bounded(given.bounce, 0.0f, 1.0f);
    settings.friction = bounded(given.friction, 0.0f, 1.0e6f);
    settings.rollingFriction = bounded(given.rollingFriction, 0.0f, 1.0e6f);
    settings.drag = bounded(given.drag, 0.0f, 1.0e4f);
    settings.mass = bounded(given.mass, 1.0e-3f, 1.0e5f);
    settings.maxSpeed = bounded(given.maxSpeed, 0.0f, 100000.0f);
    const auto [t, isNew] = m_impl->mention(owner, Role::Body);
    t->carried = finite(carried.velocity) && std::isfinite(carried.spin) ? carried : RigidCarry{};
    const bool moved = isNew || state.position != t->state.position || state.rotation != t->state.rotation;
    if (t->lost && !moved) return; // still where it got lost
    if (moved) {
        const bool near = finite(state.position) && std::isfinite(state.rotation) &&
                          std::max(std::abs(state.position.x), std::abs(state.position.y)) <= kFarthest;
        t->placed = isNew || t->lost || !(length(state.position - t->state.position) <= kJump);
        t->jumped = true;
        t->state.position = state.position;
        t->state.rotation = state.rotation;
        if (!near) {
            m_impl->lose(*t);
            return;
        }
    }
    bool wake = isNew;
    if (!isNew && !t->lost && Impl::isDisc(pieces) != Impl::isDisc(t->pieces)) {
        b2DestroyBody(t->body); // discs are made differently
        t->shapes.clear();
        t->lost = true;
    }
    if (isNew || t->lost) {
        t->lost = false;
        t->settings = settings;
        m_impl->makeBody(*t, state.position, state.rotation, b2_dynamicBody, pieces);
        m_impl->makeShapes(*t, pieces);
        m_impl->applySettings(*t);
        t->state.velocity = {};
        t->state.spin = 0.0f;
        t->state.onGround = isNew && state.onGround;
        t->bullet = false;
        wake = true;
    } else {
        const bool reshaped = !std::ranges::equal(t->pieces, pieces);
        if (reshaped) {
            b2Body_WakeTouching(t->body);
            m_impl->makeShapes(*t, pieces);
        }
        if (reshaped || settings != t->settings) {
            t->settings = settings;
            m_impl->applySettings(*t);
            wake = true;
        }
        if (moved) {
            m_impl->moveTo(*t, state.position, state.rotation);
            wake = true;
        }
    }
    const Vec2 velocity = finite(state.velocity)
                              ? Vec2{std::clamp(state.velocity.x, -settings.maxSpeed, settings.maxSpeed),
                                     std::clamp(state.velocity.y, -settings.maxSpeed, settings.maxSpeed)}
                              : Vec2{};
    const float spin = settings.turns && std::isfinite(state.spin) ? std::clamp(state.spin, -36000.0f, 36000.0f) : 0.0f;
    const bool sped = velocity != t->state.velocity || spin != t->state.spin;
    if (wake || sped) b2Body_SetAwake(t->body, true);
    if (sped) {
        b2Body_SetLinearVelocity(t->body, toBox(velocity));
        b2Body_SetAngularVelocity(t->body, spin / kDegrees);
        t->state.velocity = velocity;
        t->state.spin = spin;
    }
}

void RigidWorld::push(SolidOwner body, Vec2 point, Vec2 direction, float speed) {
    if (speed > 0.0f && std::isfinite(speed)) m_impl->pushes.push_back({body, point, direction, speed});
}

void RigidWorld::weighDown(SolidOwner body, Vec2 point, float mass) {
    if (mass > 0.0f && std::isfinite(mass) && finite(point)) m_impl->weights.push_back({body, point, mass});
}

void RigidWorld::step(float dt, const CollisionWorld& level) { m_impl->step(dt, level); }

const RigidState* RigidWorld::stateOf(SolidOwner owner) const {
    const Thing* t = m_impl->find(owner);
    return t != nullptr && t->role == Role::Body ? &t->state : nullptr;
}

bool RigidWorld::isAwake(SolidOwner owner) const {
    const Thing* t = m_impl->find(owner);
    return t != nullptr && t->role == Role::Body && t->awake;
}

void RigidWorld::passingThrough(SolidOwner character, std::vector<SolidOwner>& out) const {
    for (const Impl::Passing& p : m_impl->passing) {
        if (p.character == character) out.push_back(p.body);
    }
}

void RigidWorld::forget(SolidOwner owner) {
    if (Thing* t = m_impl->find(owner)) m_impl->remove(*t);
}

void RigidWorld::clear() { m_impl = std::make_unique<Impl>(); }

RigidWorld::Stats RigidWorld::stats() const {
    Stats s;
    for (const auto& t : m_impl->things) {
        if (t->role == Role::Body) {
            ++s.bodies;
            if (t->awake) ++s.awake;
        } else if (t->role == Role::Solid) {
            ++s.solids;
        }
    }
    for (const TileGrid& g : m_impl->grids) {
        for (const auto& [key, c] : g.chunks)
            s.tileShapes += static_cast<int>(c->tags.size());
    }
    return s;
}

} // namespace px::physics
