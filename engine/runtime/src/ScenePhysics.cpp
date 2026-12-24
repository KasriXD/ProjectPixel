#include "px/runtime/ScenePhysics.hpp"

#include "px/runtime/Movement.hpp"
#include "px/scene/Colliders.hpp"
#include "px/scene/Components.hpp"

#include <algorithm>
#include <bitset>
#include <cmath>
#include <tuple>

namespace px::runtime {

using namespace px::scene;

namespace {

// Something that was moved further than this in one tick was put somewhere else.
constexpr float kJump = 32.0f;
// What a character pushes gives way if this much of the push gets it further, in one tick.
constexpr float kBudges = 0.02f;
// Jumping against something from below bumps it up with this share of the speed.
constexpr float kBump = 0.5f;
// Characters weigh on what they stand on as much as a body with this mass would.
constexpr float kCharacterMass = 1.0f;

// Solids, bodies and characters go by their entity's index + 1 (0 = tiles).
physics::SolidOwner ownerOf(Entity e) { return e.index + 1; }

// Moves an entity by a world-space offset. Root entities (the common case)
// are moved exactly; children are moved through their parent's transform.
void moveWorld(Scene& scene, Entity e, Transform& t, Vec2 delta) {
    if (scene.parent(e).isNull()) {
        t.position += delta;
    } else {
        scene.setWorldPosition(e, scene.worldPosition(e) + delta);
    }
}

// How far a point of a solid that moved from `was` to `now` went.
Vec2 movementOf(const SceneSolids::Moved& solid, Vec2 point, const Scene& scene) {
    const Vec2 straight = solid.now.position - solid.was.position;
    const float turned = wrapAngle(solid.now.rotation - solid.was.rotation);
    const ColliderSet set = collidersOn(scene, solid.entity);
    if (turned == 0.0f || set.allUpright()) return straight;
    if (set.box == nullptr && set.capsule == nullptr && set.polygon == nullptr) {
        // On a ball one stays where one is while it rolls underneath: it goes by its middle.
        std::vector<ColliderPiece> before;
        std::vector<ColliderPiece> after;
        appendColliders(set, solid.was, before);
        appendColliders(set, solid.now, after);
        if (before.empty() || after.empty()) return straight;
        return physics::middleOf(after.front().shape) - physics::middleOf(before.front().shape);
    }
    return solid.now.position + turnOf(static_cast<double>(turned)).apply(point - solid.was.position) - point;
}

// Whether `solid` moved as if it were fixed to `other`.
bool movedWith(const SceneSolids::Moved& solid, const SceneSolids::Moved& other) {
    if (solid.entity == other.entity || (!solid.body.isNull() && solid.body == other.body)) return true;
    const float turned = wrapAngle(other.now.rotation - other.was.rotation);
    if (std::abs(wrapAngle(solid.now.rotation - solid.was.rotation - turned)) > 0.01f) return false;
    const Vec2 around = solid.was.position - other.was.position;
    const Vec2 there =
        other.now.position + (turned == 0.0f ? around : turnOf(static_cast<double>(turned)).apply(around));
    return length(solid.now.position - there) <= 0.02f;
}

} // namespace

// --- SceneSolids -----------------------------------------------------------------------------

SceneSolids::Place& SceneSolids::placeOf(Entity entity) {
    if (entity.index >= m_places.size()) m_places.resize(static_cast<std::size_t>(entity.index) + 1);
    return m_places[entity.index];
}

void SceneSolids::rebuild(const Scene& scene, physics::CollisionWorld& world) {
    world.clearBoxes();
    m_moved.clear();
    m_held.clear();
    ++m_round;
    const ColliderFinder finder(scene);
    std::vector<ColliderPiece> pieces;
    for (const Entity e : scene.entities()) {
        const ColliderSet set = finder.on(e);
        if (!set.anySolid() || !finder.isSomewhere(e) || finder.character(e) != nullptr) continue;
        const Transform at = scene.worldTransform(e);
        const Entity body = finder.bodyOf(e);
        pieces.clear();
        appendColliders(set, at, pieces);
        for (const ColliderPiece& p : pieces) {
            if (!p.isTrigger) {
                world.addShape(p.shape, ownerOf(e), p.oneWay, body.isNull() ? physics::kNoOwner : ownerOf(body));
            }
        }
        for (Entity holder = scene.parent(e); !holder.isNull(); holder = scene.parent(holder)) {
            if (scene.tryGet<KinematicBody>(holder) != nullptr) m_held.emplace_back(holder, ownerOf(e));
        }
        Place& place = placeOf(e);
        if (place.entity == e && place.round + 1 == m_round && place.at != at)
            m_moved.push_back({e, body, place.at, at});
        place = {e, at, m_round};
        // (A body whose colliders are all on its children.)
        if (!body.isNull() && placeOf(body).round != m_round) placeOf(body) = {body, {}, m_round};
    }
}

Entity SceneSolids::entityOf(physics::SolidOwner owner) const {
    if (owner == physics::kNoOwner || owner > m_places.size()) return kNullEntity;
    const Place& place = m_places[owner - 1];
    return place.round == m_round ? place.entity : kNullEntity;
}

void SceneSolids::appendHeldBy(Entity character, std::vector<physics::SolidOwner>& out) const {
    for (const auto& [holder, solid] : m_held) {
        if (holder == character) out.push_back(solid);
    }
}

// --- ScenePhysics ----------------------------------------------------------------------------

bool TriggerOverlap::operator<(const TriggerOverlap& o) const {
    const auto key = [](const TriggerOverlap& t) {
        return std::tuple(t.trigger.index, t.trigger.generation, t.other.index, t.other.generation);
    };
    return key(*this) < key(o);
}

void ScenePhysics::setTiles(const project::TilesetLibrary* tilesets) {
    m_world.clear();
    addTilemapCollision(m_scene, m_world, tilesets);
}

void ScenePhysics::placeSolids() { m_solids.rebuild(m_scene, m_world); }

void ScenePhysics::moveBodies(float dt) {
    stepRigidWorld(dt);
    m_solids.rebuild(m_scene, m_world);
    carryRiders();
}

physics::SolidOwner ScenePhysics::ownerInRigidWorld(Entity entity) {
    if (entity.index >= m_owners.size()) m_owners.resize(static_cast<std::size_t>(entity.index) + 1, kNullEntity);
    Entity& had = m_owners[entity.index];
    if (had != entity) {
        if (!had.isNull()) m_rigid.forget(ownerOf(entity));
        had = entity;
    }
    return ownerOf(entity);
}

void ScenePhysics::stepRigidWorld(float dt) {
    bool any = false;
    m_scene.registry().each<PhysicsBody>([&any](Entity, const PhysicsBody&) { any = true; });
    if (!any) {
        if (m_anyBodies) {
            m_rigid.clear();
            m_owners.clear();
            m_known.clear();
            m_anyBodies = false;
        }
        return;
    }
    m_anyBodies = true;

    // Everything there is, as it is now, in the order of the scene (so that it is
    // the same every time): the level and the characters, then the bodies.
    std::vector<Body> bodies;
    std::unordered_map<std::uint32_t, std::size_t> places; // entity index -> bodies
    std::vector<ColliderPiece> pieces;
    std::vector<physics::RigidPiece> rigid;
    const ColliderFinder finder(m_scene);
    for (const Entity e : m_scene.entities()) {
        const Entity body = finder.bodyOf(e);
        if (body == e) {
            places.emplace(e.index, bodies.size());
            bodies.push_back({});
            bodies.back().entity = e;
            bodies.back().turns = m_scene.get<PhysicsBody>(e).turns;
        }
        const ColliderSet set = finder.on(e);
        if (!set.anySolid() || !finder.isSomewhere(e)) continue;
        if (!body.isNull()) {
            Body& b = bodies[places.at(body.index)];
            if (appendBodyPieces(m_scene, body, e, b.pieces)) b.turns = false;
            continue;
        }
        const Transform at = m_scene.worldTransform(e);
        pieces.clear();
        appendCollidersAround(set, at, pieces);
        rigid.clear();
        for (const ColliderPiece& p : pieces) {
            if (!p.isTrigger) rigid.push_back({p.shape, p.oneWay});
        }
        if (const KinematicBody* character = finder.character(e)) {
            const bool onBody =
                character->onGround && m_scene.isAlive(character->ground) && !finder.bodyOf(character->ground).isNull();
            m_rigid.character(ownerInRigidWorld(e), at.position, at.rotation, rigid, onBody);
        } else {
            m_rigid.solid(ownerInRigidWorld(e), at.position, at.rotation, rigid);
        }
    }
    std::erase_if(bodies, [](const Body& b) { return b.pieces.empty(); });
    for (Body& b : bodies)
        describeBody(b, dt);
    m_rigid.step(dt, m_world);
    m_known.clear();
    for (const Body& b : bodies)
        writeBack(b);
}

void ScenePhysics::describeBody(Body& body, float dt) {
    const auto& p = m_scene.get<PhysicsBody>(body.entity);
    const auto& local = m_scene.get<Transform>(body.entity);
    const Transform world = m_scene.worldTransform(body.entity);
    physics::RigidSettings settings;
    settings.gravity = p.gravity;
    settings.bounce = p.bounce;
    settings.friction = p.friction;
    settings.rollingFriction = p.rollingFriction;
    settings.drag = p.drag;
    settings.mass = p.mass;
    settings.maxSpeed = p.maxSpeed;
    settings.turns = body.turns;
    physics::RigidState state{world.position, world.rotation, p.velocity, p.spin, p.onGround};

    // What the last step left is given back as it was, to the last digit: any other
    // place means that somebody moved it.
    if (const auto it = m_known.find(body.entity.index); it != m_known.end() && it->second.entity == body.entity) {
        const Known& known = it->second;
        const Vec2 by = world.position - known.world.position;
        const float turned = wrapAngle(world.rotation - known.world.rotation);
        if (by == Vec2{}) state.position = known.state.position;
        if (turned == 0.0f) state.rotation = known.state.rotation;
        const bool untouched = local.position == known.local.position && local.rotation == known.local.rotation;
        if (untouched && length(by) <= kJump && (turned == 0.0f || body.turns)) {
            // Only what holds it moved: it goes along, like everything that something
            // holds, but at that speed, so that it still meets what is in the way.
            state.position = known.state.position;
            state.rotation = known.state.rotation;
            body.carried = {by * (1.0f / dt), turned / dt};
            state.velocity += body.carried.velocity;
            state.spin += body.carried.spin;
        }
    }
    m_rigid.body(ownerInRigidWorld(body.entity), settings, state, body.pieces, body.carried);
}

void ScenePhysics::writeBack(const Body& body) {
    const physics::RigidState* state = m_rigid.stateOf(ownerOf(body.entity));
    if (state == nullptr) return;
    m_scene.setWorldPosition(body.entity, state->position);
    if (body.turns) m_scene.setWorldRotation(body.entity, state->rotation);
    auto& p = m_scene.get<PhysicsBody>(body.entity);
    p.velocity = state->velocity - body.carried.velocity;
    p.spin = state->spin - body.carried.spin;
    p.onGround = state->onGround;
    m_known.emplace(body.entity.index, Known{body.entity, *state, m_scene.worldTransform(body.entity),
                                             m_scene.get<Transform>(body.entity)});
}

void ScenePhysics::ignoredBy(Entity character, std::vector<physics::SolidOwner>& out) const {
    m_solids.appendHeldBy(character, out);
    m_rigid.passingThrough(ownerOf(character), out);
}

void ScenePhysics::carryRiders() {
    const auto moved = m_solids.moved();
    if (moved.empty()) return;
    std::unordered_map<std::uint32_t, const SceneSolids::Moved*> grounds;
    for (const SceneSolids::Moved& m : moved)
        grounds.emplace(m.entity.index, &m);
    std::vector<physics::SolidOwner> ignored;
    m_scene.registry().each<KinematicBody, Transform>([&](Entity e, KinematicBody& body, Transform& t) {
        if (!body.onGround || body.ground.isNull()) return;
        const auto it = grounds.find(body.ground.index);
        if (it == grounds.end() || it->second->entity != body.ground) return;
        const SceneSolids::Moved& ground = *it->second;
        const Vec2 delta = movementOf(ground, body.groundPoint, m_scene);
        if (delta == Vec2{}) return;
        const auto shape = characterShape(collidersOn(m_scene, e), m_scene.worldTransform(e));
        if (shape.empty()) return;
        // It keeps its place among the things that move with its ground.
        ignored.clear();
        ignoredBy(e, ignored);
        for (const SceneSolids::Moved& m : moved) {
            if (movedWith(m, ground)) ignored.push_back(ownerOf(m.entity));
        }
        physics::MoveOptions options;
        options.ignore = ignored;
        const physics::MoveResult r = m_world.moveShape(shape, delta, options);
        moveWorld(m_scene, e, t, r.moved);
        body.groundPoint += r.moved;
    });
}

void ScenePhysics::moveCharacters(float dt) {
    std::vector<physics::SolidOwner> ignored;
    m_scene.registry().each<KinematicBody, Transform>([&](Entity e, KinematicBody& body, Transform& t) {
        const ColliderSet set = collidersOn(m_scene, e);
        if (set.empty()) return;
        const Gait gait = gaitOf(body, m_scene.tryGet<TopDownController>(e));
        const auto shape = characterShape(set, m_scene.worldTransform(e));
        ignored.clear();
        ignoredBy(e, ignored);
        const Vec2 wanted = body.velocity;
        const physics::MoveResult r = moveBody(m_world, body, shape, gait, dt, ignored);
        moveWorld(m_scene, e, t, r.moved);
        pushWhatItMet(body, wanted, gait != Gait::Walking, r);
        body.ground = body.onGround ? m_solids.entityOf(r.groundOwner) : kNullEntity;
        body.groundPoint = r.groundPoint;
        if (body.ground.isNull()) return;
        if (const Entity on = bodyOf(m_scene, body.ground); !on.isNull()) {
            m_rigid.weighDown(ownerOf(on), r.groundPoint, kCharacterMass);
        }
    });
}

void ScenePhysics::pushWhatItMet(KinematicBody& body, Vec2 wanted, bool floating, const physics::MoveResult& r) {
    std::size_t walls = r.hitCount;
    for (const physics::MoveHit& hit : r.allHits()) {
        const Entity met = m_solids.entityOf(hit.body);
        const auto* p = met.isNull() ? nullptr : m_scene.tryGet<PhysicsBody>(met);
        if (p == nullptr || !p->pushable) continue;
        if (!floating && wanted.y < 0.0f && hit.normal.y > 0.7f) {
            m_rigid.push(hit.body, hit.point, {0.0f, -1.0f}, -wanted.y * kBump);
            continue;
        }
        const Vec2 way = floating ? -hit.normal : Vec2{wanted.x > 0.0f ? 1.0f : -1.0f, 0.0f};
        const float speed = dot(wanted, way);
        if (speed <= 0.0f) continue;
        m_rigid.push(hit.body, hit.point, way, speed);
        // Still walking (into the crate), so it keeps the speed it wanted, unless the
        // crate does not budge.
        if (dot(r.moved, way) < kBudges) continue;
        --walls;
        if (floating) {
            body.velocity += way * std::max(speed - dot(body.velocity, way), 0.0f);
            body.hitWall = walls > 0;
        } else {
            body.velocity.x = wanted.x;
            body.hitWall = false;
        }
    }
}

std::vector<TriggerOverlap> ScenePhysics::triggerOverlaps() const {
    struct Piece {
        Entity entity;
        physics::Convex shape;
        Rect bounds;
    };
    std::vector<Piece> triggers;
    std::vector<Piece> movers;
    const ColliderFinder finder(m_scene);
    std::vector<ColliderPiece> pieces;
    for (const Entity e : m_scene.entities()) {
        const ColliderSet set = finder.on(e);
        if (set.empty() || !finder.isSomewhere(e)) continue;
        const Entity mover = finder.character(e) != nullptr ? e : finder.bodyOf(e);
        if (mover.isNull() && !set.anyTrigger()) continue; // most of a level
        pieces.clear();
        appendColliders(set, m_scene.worldTransform(e), pieces);
        for (const ColliderPiece& p : pieces) {
            if (!p.isTrigger && mover.isNull()) continue;
            (p.isTrigger ? triggers : movers).push_back({p.isTrigger ? e : mover, p.shape, physics::boundsOf(p.shape)});
        }
    }
    // What moves, filed by the squares it is in: each trigger looks only at what is near it.
    // Something very large would be in too many of them: it is compared with everything.
    constexpr float kSquare = 64.0f;
    const auto isLarge = [](const Rect& r) { return !(r.w <= 32.0f * kSquare && r.h <= 32.0f * kSquare); };
    const auto square = [](float at) {
        const float c = std::floor(at / kSquare);
        return c > -1.0e8f ? static_cast<int>(std::min(c, 1.0e8f)) : -100'000'000;
    };
    const auto squares = [&square](const Rect& r, auto&& fn) {
        const int right = square(r.right());
        const int bottom = square(r.bottom());
        for (int y = square(r.top()); y <= bottom; ++y) {
            for (int x = square(r.left()); x <= right; ++x) {
                fn((static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) << 32) | static_cast<std::uint32_t>(y));
            }
        }
    };
    using Filed = std::pair<std::uint64_t, std::uint32_t>; // a square, what is in it
    std::vector<Filed> filed;
    std::vector<std::uint32_t> everywhere;
    // Most triggers have nothing near them: a mark for each square with something in it
    // (some share one) says so at once.
    std::bitset<4096> marks;
    const auto markOf = [](std::uint64_t key) { return static_cast<std::size_t>(key * 0x9e3779b97f4a7c15ull >> 52); };
    for (std::uint32_t i = 0; i < movers.size(); ++i) {
        if (isLarge(movers[i].bounds)) {
            everywhere.push_back(i);
        } else {
            squares(movers[i].bounds, [&](std::uint64_t key) {
                filed.emplace_back(key, i);
                marks.set(markOf(key));
            });
        }
    }
    std::sort(filed.begin(), filed.end());
    std::vector<TriggerOverlap> found;
    const auto compare = [&found](const Piece& trigger, const Piece& mover) {
        if (trigger.entity == mover.entity || !trigger.bounds.intersects(mover.bounds)) return;
        // (Boxes that stand upright are their bounds: exact numbers.)
        if ((physics::uprightBox(trigger.shape) && physics::uprightBox(mover.shape)) ||
            physics::overlaps(trigger.shape, mover.shape)) {
            found.push_back({trigger.entity, mover.entity});
        }
    };
    std::vector<std::uint32_t> near;
    for (const Piece& trigger : triggers) {
        if (isLarge(trigger.bounds)) {
            for (const Piece& mover : movers)
                compare(trigger, mover);
            continue;
        }
        near = everywhere;
        squares(trigger.bounds, [&](std::uint64_t key) {
            if (!marks.test(markOf(key))) return;
            for (auto it = std::lower_bound(filed.begin(), filed.end(), Filed{key, 0});
                 it != filed.end() && it->first == key; ++it) {
                near.push_back(it->second);
            }
        });
        std::sort(near.begin(), near.end());
        near.erase(std::unique(near.begin(), near.end()), near.end());
        for (const std::uint32_t i : near)
            compare(trigger, movers[i]);
    }
    std::sort(found.begin(), found.end());
    found.erase(std::unique(found.begin(), found.end()), found.end());
    return found;
}

std::optional<ScenePhysics::RayHit> ScenePhysics::raycast(Vec2 from, Vec2 to, Entity ignore, bool solidsOnly) const {
    const physics::SolidOwner skip = ignore.isNull() ? physics::kNoOwner : ownerOf(ignore);
    std::optional<RayHit> best;
    if (const auto hit = m_world.raycast(from, to, skip)) {
        best = RayHit{hit->point, hit->normal, hit->distance, m_solids.entityOf(hit->owner)};
    }
    if (solidsOnly) return best;
    // Characters are not among the solids: look at them where they are now.
    physics::CollisionWorld characters;
    std::vector<ColliderPiece> pieces;
    for (const Entity e : m_scene.entities()) {
        if (e == ignore || m_scene.tryGet<KinematicBody>(e) == nullptr) continue;
        pieces.clear();
        appendColliders(m_scene, e, pieces);
        for (const ColliderPiece& p : pieces) {
            if (!p.isTrigger) characters.addShape(p.shape, ownerOf(e));
        }
    }
    if (const auto hit = characters.raycast(from, to); hit && (!best || hit->distance < best->distance)) {
        const std::uint32_t index = hit->owner - 1;
        const auto& all = m_scene.entities();
        const auto who = std::find_if(all.begin(), all.end(), [index](Entity e) { return e.index == index; });
        best = RayHit{hit->point, hit->normal, hit->distance, who != all.end() ? *who : kNullEntity};
    }
    return best;
}

bool ScenePhysics::isBlocked(Entity entity, Vec2 position) const {
    if (m_scene.tryGet<Transform>(entity) == nullptr) return false;
    Transform at = m_scene.worldTransform(entity);
    at.position = position;
    const auto shape = characterShape(collidersOn(m_scene, entity), at);
    return std::ranges::any_of(shape, [this](const physics::Convex& c) { return m_world.overlapsSolid(c); });
}

} // namespace px::runtime
