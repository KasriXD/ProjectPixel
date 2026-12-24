#pragma once

#include "px/core/Math.hpp"
#include "px/physics/CollisionWorld.hpp"
#include "px/physics/RigidWorld.hpp"
#include "px/project/Tileset.hpp"
#include "px/scene/Scene.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

// The physics of a scene (docs/physics.md): its colliders and tiles as solids,
// its physics bodies as rigid bodies, its characters among them.
namespace px::runtime {

// Everything that blocks characters, apart from the tiles, in a CollisionWorld:
// every solid collider that is not on a character. The game itself and players'
// devices, which predict their own character, both use this, so that a character
// meets the same things in both.
class SceneSolids {
public:
    // Reads them all again. Tiles stay.
    void rebuild(const scene::Scene& scene, physics::CollisionWorld& world);

    // Whose solid (or physics body) this is, as of the last rebuild.
    [[nodiscard]] scene::Entity entityOf(physics::SolidOwner owner) const;
    // Appends the solids of what `character` holds (its descendants): they do not
    // stand in its way.
    void appendHeldBy(scene::Entity character, std::vector<physics::SolidOwner>& out) const;

    // A solid that is somewhere else than at the rebuild before.
    struct Moved {
        scene::Entity entity;
        scene::Entity body; // the physics body it is a part of, if any
        scene::Transform was;
        scene::Transform now;
    };
    [[nodiscard]] std::span<const Moved> moved() const { return m_moved; }

private:
    struct Place {
        scene::Entity entity;
        scene::Transform at;
        std::uint32_t round = 0; // the rebuild that saw it
    };
    [[nodiscard]] Place& placeOf(scene::Entity entity);

    std::vector<Place> m_places; // by entity index: solids and physics bodies
    std::vector<Moved> m_moved;
    std::vector<std::pair<scene::Entity, physics::SolidOwner>> m_held; // character, solid
    std::uint32_t m_round = 0;
};

// One overlap of a trigger with something that moves.
struct TriggerOverlap {
    scene::Entity trigger;
    scene::Entity other; // a character or a physics body
    bool operator==(const TriggerOverlap&) const = default;
    // The order they are reported in, the same on every computer.
    bool operator<(const TriggerOverlap& o) const;
};

class ScenePhysics {
public:
    explicit ScenePhysics(scene::Scene& scene) : m_scene(scene) {}

    // Reads the level's tiles (again): at the start and whenever tilemaps change.
    void setTiles(const project::TilesetLibrary* tilesets);
    // Puts every solid where it is now, without anything moving (at the start).
    void placeSolids();

    // --- A tick ------------------------------------------------------------------------------

    // Before the characters: physics bodies move on by `dt` seconds, solids are taken from
    // where they are now, and those that moved take along whoever stands on them.
    void moveBodies(float dt);
    // Characters move by their velocities, stop at solids, and push the bodies they walk into.
    void moveCharacters(float dt);
    // Every trigger that overlaps a character or a physics body now, in a stable order.
    [[nodiscard]] std::vector<TriggerOverlap> triggerOverlaps() const;

    // --- Questions ---------------------------------------------------------------------------

    // The solids as they were during the last tick.
    [[nodiscard]] const physics::CollisionWorld& world() const { return m_world; }

    struct RayHit {
        Vec2 point{};
        Vec2 normal{};
        float distance = 0.0f;
        scene::Entity entity; // null: tiles
    };
    // The first solid (and, unless `solidsOnly`, character) between two points; never `ignore`.
    [[nodiscard]] std::optional<RayHit> raycast(Vec2 from, Vec2 to, scene::Entity ignore, bool solidsOnly) const;
    // Whether an entity's colliders would be inside something solid at `position`.
    [[nodiscard]] bool isBlocked(scene::Entity entity, Vec2 position) const;

    [[nodiscard]] physics::RigidWorld::Stats bodyStats() const { return m_rigid.stats(); }

private:
    // A physics body after the last step.
    struct Known {
        scene::Entity entity;
        physics::RigidState state{};
        scene::Transform world{}; // ...as the scene gives it back
        scene::Transform local{};
    };
    // One being moved in this step.
    struct Body {
        scene::Entity entity;
        std::vector<physics::RigidPiece> pieces;
        bool turns = true;
        physics::RigidCarry carried{}; // how fast whatever holds it takes it along
    };

    void stepRigidWorld(float dt);
    void describeBody(Body& body, float dt);
    void writeBack(const Body& body);
    // The owner this entity's things have in the rigid world. (Something else may have had
    // it before: entities reuse numbers.)
    physics::SolidOwner ownerInRigidWorld(scene::Entity entity);
    void carryRiders();
    void pushWhatItMet(scene::KinematicBody& body, Vec2 wanted, bool floating, const physics::MoveResult& r);
    // What does not stand in this character's way.
    void ignoredBy(scene::Entity character, std::vector<physics::SolidOwner>& out) const;

    scene::Scene& m_scene;
    physics::CollisionWorld m_world;
    SceneSolids m_solids;
    physics::RigidWorld m_rigid;
    bool m_anyBodies = false;                         // there were some in the last tick
    std::vector<scene::Entity> m_owners;              // by entity index: who had it in the rigid world
    std::unordered_map<std::uint32_t, Known> m_known; // by entity index: the bodies of the last tick
};

} // namespace px::runtime
