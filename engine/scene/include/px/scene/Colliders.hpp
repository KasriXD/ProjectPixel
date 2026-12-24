#pragma once

#include "px/core/Math.hpp"
#include "px/physics/RigidWorld.hpp"
#include "px/physics/Shapes.hpp"
#include "px/scene/Scene.hpp"

#include <optional>
#include <vector>

// The colliders of entities (BoxCollider, CircleCollider, CapsuleCollider,
// PolygonCollider) as shapes: the one place that says where they are. The
// physics, the triggers, the rays, Studio's outlines and its picking all go by
// these (docs/physics.md).
namespace px::scene {

// The colliders on one thing (nullptr: none of that kind).
struct ColliderSet {
    const BoxCollider* box = nullptr;
    const CircleCollider* circle = nullptr;
    const CapsuleCollider* capsule = nullptr;
    const PolygonCollider* polygon = nullptr;

    [[nodiscard]] bool empty() const { return !box && !circle && !capsule && !polygon; }
    // Whether one of them blocks (is not a trigger).
    [[nodiscard]] bool anySolid() const;
    [[nodiscard]] bool anyTrigger() const;
    // Whether one that blocks stays upright however its entity turns.
    [[nodiscard]] bool anyUpright() const;
    // Whether turning the entity changes nothing about them.
    [[nodiscard]] bool allUpright() const;
};
[[nodiscard]] ColliderSet collidersOn(const Scene& scene, Entity entity);

// Asks for the colliders of very many entities, one after the other: the same answers as
// collidersOn() and bodyOf(), sooner. For the length of a loop that adds and removes nothing;
// the entities must be alive.
class ColliderFinder {
public:
    explicit ColliderFinder(const Scene& scene);
    [[nodiscard]] ColliderSet on(Entity e) const {
        return {m_boxes.of(e), m_circles.of(e), m_capsules.of(e), m_polygons.of(e)};
    }
    [[nodiscard]] Entity bodyOf(Entity e) const;
    [[nodiscard]] const KinematicBody* character(Entity e) const { return m_characters.of(e); }
    [[nodiscard]] bool isSomewhere(Entity e) const { return m_places.of(e) != nullptr; }

private:
    const Scene& m_scene;
    Registry::All<Transform> m_places;
    Registry::All<BoxCollider> m_boxes;
    Registry::All<CircleCollider> m_circles;
    Registry::All<CapsuleCollider> m_capsules;
    Registry::All<PolygonCollider> m_polygons;
    Registry::All<KinematicBody> m_characters;
    Registry::All<PhysicsBody> m_bodies;
};

// A convex part of colliders. A polygon that bends inwards has several.
struct ColliderPiece {
    physics::Convex shape;
    bool oneWay = false;
    bool isTrigger = false;
};

// Appends the parts of `colliders` in the world, for something that is at `world`.
// Colliders without a size give nothing.
void appendColliders(const ColliderSet& colliders, const Transform& world, std::vector<ColliderPiece>& out);
// The parts of an entity's own colliders where it is now (nothing without a Transform).
void appendColliders(const Scene& scene, Entity entity, std::vector<ColliderPiece>& out);
[[nodiscard]] std::vector<ColliderPiece> collidersOf(const Scene& scene, Entity entity);

// The same parts around the position of something at `world`, before it turns. They
// stay the same while it moves and turns, unless one of them is upright.
void appendCollidersAround(const ColliderSet& colliders, const Transform& world, std::vector<ColliderPiece>& out);

// The outline of a collider in the world, to show it: one corner after the other all
// round (round ones have many).
struct ColliderOutline {
    std::vector<Vec2> points;
    std::optional<Rect> box;    // it is a box that stands upright
    std::optional<Vec2> middle; // a circle's: a line from its first point to it shows how it is turned
    bool isTrigger = false;
    bool oneWay = false;
};
[[nodiscard]] std::vector<ColliderOutline> colliderOutlines(const Scene& scene, Entity entity);

// --- Bodies ----------------------------------------------------------------------------------

// The PhysicsBody that `entity`'s solid colliders are a part of: its own, or the one of
// the closest ancestor (kNullEntity: none). Whatever has a KinematicBody moves on its own.
[[nodiscard]] Entity bodyOf(const Scene& scene, Entity entity);

// Appends the solid parts of `entity`'s colliders around the position of the body they are
// a part of (bodyOf), before that turns. True if one of them stays upright, which keeps
// the whole body from turning.
bool appendBodyPieces(const Scene& scene, Entity body, Entity entity, std::vector<physics::RigidPiece>& out);
// All parts of a body: its own and those of its descendants.
struct BodyShape {
    std::vector<physics::RigidPiece> pieces;
    bool upright = false; // one of them stays upright
};
[[nodiscard]] BodyShape bodyShape(const Scene& scene, Entity body);

} // namespace px::scene
