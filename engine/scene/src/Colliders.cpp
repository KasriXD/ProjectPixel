#include "px/scene/Colliders.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <unordered_map>

namespace px::scene {

namespace {

// The convex parts of a polygon, remembered: working them out is slow and they are
// asked for every tick.
const std::vector<physics::Convex>& partsOf(const std::vector<Vec2>& points) {
    struct Known {
        std::vector<Vec2> points;
        std::vector<physics::Convex> parts;
    };
    thread_local std::unordered_map<std::uint64_t, Known> known;
    std::uint64_t key = 0xcbf29ce484222325ull;
    for (const Vec2 p : points) {
        for (const float v : {p.x, p.y})
            key = (key ^ std::bit_cast<std::uint32_t>(v)) * 0x100000001b3ull;
    }
    const auto it = known.find(key);
    if (it != known.end() && it->second.points == points) return it->second.parts;
    if (known.size() >= 4096) known.clear();
    Known& entry = known[key];
    entry.points = points;
    entry.parts =
        physics::polygonProblem(points).empty() ? physics::convexPieces(points) : std::vector<physics::Convex>{};
    return entry.parts;
}

bool finite(Vec2 v) { return std::isfinite(v.x) && std::isfinite(v.y); }
bool someSize(Vec2 size) { return finite(size) && size.x > 0.0f && size.y > 0.0f; }

// Mirrored where the scale is negative.
struct Flip {
    bool x = false;
    bool y = false;
    [[nodiscard]] Vec2 of(Vec2 v) const { return {x ? -v.x : v.x, y ? -v.y : v.y}; }
};

physics::Convex flipped(const physics::Convex& shape, Flip flip) {
    if (!flip.x && !flip.y) return shape;
    physics::Convex out = shape;
    for (int i = 0; i < shape.count; ++i) {
        // Mirrored once its corners would go round the other way.
        const int from = flip.x != flip.y ? shape.count - 1 - i : i;
        out.points[static_cast<std::size_t>(i)] = flip.of(shape.points[static_cast<std::size_t>(from)]);
    }
    return out;
}

// One collider: what it is while its entity stands straight at (0, 0).
struct Local {
    physics::Convex shape;
    bool oneWay = false;
    bool isTrigger = false;
    bool upright = false;
};

template <typename Fn>
void eachCollider(const ColliderSet& set, Flip mirrored, Fn&& fn) {
    if (const auto* c = set.box; c != nullptr && someSize(c->size) && finite(c->offset)) {
        const Flip flip = c->upright ? Flip{} : mirrored;
        fn(Local{physics::boxShape(Rect::fromCenter(flip.of(c->offset), c->size)), c->oneWay, c->isTrigger,
                 c->upright});
    }
    if (const auto* c = set.circle; c != nullptr && std::isfinite(c->radius) && c->radius > 0.0f && finite(c->offset)) {
        fn(Local{physics::circleShape(mirrored.of(c->offset), c->radius), false, c->isTrigger, false});
    }
    if (const auto* c = set.capsule; c != nullptr && someSize(c->size) && finite(c->offset)) {
        const Flip flip = c->upright ? Flip{} : mirrored;
        fn(Local{physics::capsuleShape(flip.of(c->offset), c->size), false, c->isTrigger, c->upright});
    }
    if (const auto* c = set.polygon; c != nullptr && finite(c->offset)) {
        const Flip flip = c->upright ? Flip{} : mirrored;
        for (const physics::Convex& part : partsOf(c->points)) {
            fn(Local{flipped(physics::movedBy(part, c->offset), flip), c->oneWay, c->isTrigger, c->upright});
        }
    }
}

Flip flipOf(const Transform& t) { return {t.scale.x < 0.0f, t.scale.y < 0.0f}; }

// Whether `fn` holds for any of the colliders in `set`.
template <typename Fn>
bool any(const ColliderSet& set, Fn&& fn) {
    return (set.box != nullptr && fn(*set.box)) || (set.circle != nullptr && fn(*set.circle)) ||
           (set.capsule != nullptr && fn(*set.capsule)) || (set.polygon != nullptr && fn(*set.polygon));
}

template <typename Collider>
bool isUpright(const Collider& c) {
    if constexpr (requires { c.upright; }) return c.upright;
    return false;
}

// Colliders of something that is at `own` around the position of what holds it, which
// is turned by `holderTurn` degrees itself.
void appendWithin(const ColliderSet& set, const Transform& own, float holderTurn, std::vector<ColliderPiece>& out) {
    if (!finite(own.position) || !std::isfinite(own.rotation) || !std::isfinite(holderTurn)) return;
    eachCollider(set, flipOf(own), [&](const Local& c) {
        ColliderPiece piece{c.shape, c.oneWay, c.isTrigger};
        const float degrees = c.upright ? -holderTurn : own.rotation;
        const Turn turn = degrees == 0.0f ? Turn{} : turnOf(static_cast<double>(degrees));
        if (own.position != Vec2{} || degrees != 0.0f) piece.shape = physics::placedAt(c.shape, own.position, turn);
        out.push_back(piece);
    });
}

} // namespace

bool ColliderSet::anySolid() const {
    return any(*this, [](const auto& c) { return !c.isTrigger; });
}

bool ColliderSet::anyTrigger() const {
    return any(*this, [](const auto& c) { return c.isTrigger; });
}

bool ColliderSet::anyUpright() const {
    return any(*this, [](const auto& c) { return !c.isTrigger && isUpright(c); });
}

bool ColliderSet::allUpright() const {
    return !any(*this, [](const auto& c) { return !isUpright(c); });
}

ColliderSet collidersOn(const Scene& scene, Entity e) {
    return {scene.tryGet<BoxCollider>(e), scene.tryGet<CircleCollider>(e), scene.tryGet<CapsuleCollider>(e),
            scene.tryGet<PolygonCollider>(e)};
}

ColliderFinder::ColliderFinder(const Scene& scene)
    : m_scene(scene), m_places(scene.registry().all<Transform>()), m_boxes(scene.registry().all<BoxCollider>()),
      m_circles(scene.registry().all<CircleCollider>()), m_capsules(scene.registry().all<CapsuleCollider>()),
      m_polygons(scene.registry().all<PolygonCollider>()), m_characters(scene.registry().all<KinematicBody>()),
      m_bodies(scene.registry().all<PhysicsBody>()) {}

Entity ColliderFinder::bodyOf(Entity entity) const {
    for (Entity e = entity; !e.isNull(); e = m_scene.parent(e)) {
        const bool character = m_characters.of(e) != nullptr;
        if ((character || m_bodies.of(e) != nullptr) && isSomewhere(e)) return character ? kNullEntity : e;
    }
    return kNullEntity;
}

void appendColliders(const ColliderSet& set, const Transform& world, std::vector<ColliderPiece>& out) {
    if (!finite(world.position) || !std::isfinite(world.rotation)) return;
    ColliderSet others = set;
    if (const auto* c = set.box; c != nullptr && (c->upright || world.rotation == 0.0f)) {
        // Most colliders are these. Added up in the order it always was, so that boxes are
        // where they always were.
        others.box = nullptr;
        if (someSize(c->size) && finite(c->offset)) {
            const Vec2 offset = c->upright ? c->offset : flipOf(world).of(c->offset);
            out.push_back(
                {physics::boxShape(Rect::fromCenter(world.position + offset, c->size)), c->oneWay, c->isTrigger});
        }
    }
    if (others.empty()) return;
    const Turn turn = world.rotation == 0.0f ? Turn{} : turnOf(static_cast<double>(world.rotation));
    eachCollider(others, flipOf(world), [&](const Local& c) {
        out.push_back({physics::placedAt(c.shape, world.position, c.upright ? Turn{} : turn), c.oneWay, c.isTrigger});
    });
}

void appendColliders(const Scene& scene, Entity entity, std::vector<ColliderPiece>& out) {
    const ColliderSet set = collidersOn(scene, entity);
    if (set.empty() || scene.tryGet<Transform>(entity) == nullptr) return;
    appendColliders(set, scene.worldTransform(entity), out);
}

std::vector<ColliderPiece> collidersOf(const Scene& scene, Entity entity) {
    std::vector<ColliderPiece> out;
    appendColliders(scene, entity, out);
    return out;
}

std::vector<ColliderOutline> colliderOutlines(const Scene& scene, Entity entity) {
    std::vector<ColliderOutline> out;
    const ColliderSet set = collidersOn(scene, entity);
    if (set.empty() || scene.tryGet<Transform>(entity) == nullptr) return out;
    const Transform world = scene.worldTransform(entity);
    // One kind at a time, so that a polygon of several parts becomes one outline.
    std::vector<ColliderPiece> pieces;
    const auto piecesOf = [&](const ColliderSet& one) {
        pieces.clear();
        appendColliders(one, world, pieces);
        return !pieces.empty();
    };
    // Points on a round end around `centre`, from one direction (in degrees) to another.
    const auto addArc = [](std::vector<Vec2>& points, Vec2 centre, float radius, double from, double to) {
        const double angle = std::abs(to - from);
        const int least = static_cast<int>(angle / 22.5); // 16 all the way round
        const int steps = std::clamp(static_cast<int>(std::ceil(radius * angle / 180.0)), least, 4 * least);
        for (int i = 0; i <= steps; ++i) {
            const Turn at = turnOf(from + (to - from) * i / steps);
            points.push_back(centre + Vec2{at.c, at.s} * radius);
        }
    };
    const auto lineOf = [&] {
        ColliderOutline line;
        line.isTrigger = pieces.front().isTrigger;
        line.oneWay = pieces.front().oneWay;
        return line;
    };
    if (piecesOf({set.box, nullptr, nullptr, nullptr})) {
        ColliderOutline line = lineOf();
        const physics::Convex& shape = pieces.front().shape;
        line.points.assign(shape.corners().begin(), shape.corners().end());
        line.box = physics::uprightBox(shape);
        out.push_back(std::move(line));
    }
    if (piecesOf({nullptr, set.circle, nullptr, nullptr})) {
        ColliderOutline line = lineOf();
        const physics::Convex& shape = pieces.front().shape;
        const double turned = static_cast<double>(world.rotation);
        addArc(line.points, shape.points[0], shape.radius, turned, turned + 360.0);
        line.points.pop_back(); // (the first one again)
        line.middle = shape.points[0];
        out.push_back(std::move(line));
    }
    if (piecesOf({nullptr, nullptr, set.capsule, nullptr})) {
        ColliderOutline line = lineOf();
        const physics::Convex& shape = pieces.front().shape;
        const Vec2 a = shape.points[0];
        const Vec2 b = shape.points[shape.count > 1 ? 1 : 0];
        // Round the far end, then round the other one.
        const double along = a == b ? 0.0 : static_cast<double>(angleOf(b.x - a.x, b.y - a.y));
        addArc(line.points, b, shape.radius, along - 90.0, along + 90.0);
        addArc(line.points, a, shape.radius, along + 90.0, along + 270.0);
        out.push_back(std::move(line));
    }
    if (piecesOf({nullptr, nullptr, nullptr, set.polygon})) {
        const PolygonCollider& c = *set.polygon;
        ColliderOutline line = lineOf();
        const Flip flip = c.upright ? Flip{} : flipOf(world);
        const Turn turn = c.upright ? Turn{} : turnOf(static_cast<double>(world.rotation));
        for (const Vec2 p : c.points)
            line.points.push_back(world.position + turn.apply(flip.of(p + c.offset)));
        out.push_back(std::move(line));
    }
    return out;
}

void appendCollidersAround(const ColliderSet& set, const Transform& world, std::vector<ColliderPiece>& out) {
    appendWithin(set, Transform{{}, 0.0f, world.scale}, world.rotation, out);
}

Entity bodyOf(const Scene& scene, Entity entity) {
    return scene.isAlive(entity) ? ColliderFinder(scene).bodyOf(entity) : kNullEntity;
}

bool appendBodyPieces(const Scene& scene, Entity body, Entity entity, std::vector<physics::RigidPiece>& out) {
    const ColliderSet set = collidersOn(scene, entity);
    if (!set.anySolid()) return false;
    // Where it is in the body, from what is between the two: this does not change (not
    // even in the last digit) while the body moves.
    std::array<const Transform*, kMaxHierarchyDepth + 1> between{};
    std::size_t count = 0;
    for (Entity e = entity; e != body && !e.isNull() && count < between.size(); e = scene.parent(e)) {
        if (const auto* t = scene.tryGet<Transform>(e)) between[count++] = t;
    }
    const Transform world = scene.worldTransform(body);
    Transform own{{}, 0.0f, world.scale};
    while (count-- > 0)
        own = compose(own, *between[count]);
    std::vector<ColliderPiece> pieces;
    appendWithin(set, own, world.rotation, pieces);
    for (const ColliderPiece& p : pieces) {
        if (!p.isTrigger) out.push_back({p.shape, p.oneWay});
    }
    return set.anyUpright();
}

BodyShape bodyShape(const Scene& scene, Entity body) {
    BodyShape shape;
    for (const Entity e : scene.subtree(body)) {
        if (bodyOf(scene, e) == body && appendBodyPieces(scene, body, e, shape.pieces)) shape.upright = true;
    }
    return shape;
}

} // namespace px::scene
