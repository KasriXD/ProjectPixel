#pragma once

#include "px/core/Math.hpp"
#include "px/physics/CollisionWorld.hpp"
#include "px/project/Tileset.hpp"
#include "px/runtime/Input.hpp"
#include "px/scene/Colliders.hpp"
#include "px/scene/Components.hpp"
#include "px/scene/Scene.hpp"

#include <span>
#include <vector>

// Character movement and cameras as plain functions, shared by the
// authoritative simulation (GameSession) and by network clients, which
// predict their own character with exactly the same code.
namespace px::runtime {

// The standard actions the built-in controllers read, resolved once.
struct CharacterActions {
    ActionId left = kInvalidAction;
    ActionId right = kInvalidAction;
    ActionId up = kInvalidAction;
    ActionId down = kInvalidAction;
    ActionId jump = kInvalidAction;

    [[nodiscard]] static CharacterActions from(const ActionSet& actions);
};

// One tick of side-view control: running, gravity, jumps (with coyote time,
// jump buffering and jump cut). Mirrors the sprite when moving left.
void stepPlatformerControl(scene::PlatformerController& c, scene::KinematicBody& body, scene::Sprite* sprite,
                           const InputFrame& input, const CharacterActions& actions, float dt);

// One tick of top-down control: eight directions at the same speed, no gravity.
void stepTopDownControl(scene::TopDownController& c, scene::KinematicBody& body, scene::Sprite* sprite,
                        const InputFrame& input, const CharacterActions& actions, float dt);

// What moves when a character moves: its solid colliders, in the world (its triggers if it
// has nothing else).
[[nodiscard]] std::vector<physics::Convex> characterShape(const scene::ColliderSet& colliders,
                                                          const scene::Transform& world);
// How a character gets along.
enum class Gait {
    Walking,  // on floors, under ceilings
    Drifting, // seen from above: it slides along whatever it meets, and goes on that way
    Steered,  // the same, but somebody steers it: along a wall it still wants to go where it is steered
};
[[nodiscard]] Gait gaitOf(const scene::KinematicBody& body, const scene::TopDownController* controller);

// Moves a character of this shape by velocity * dt through the collision world. Updates the
// contact flags and stops its velocity into whatever it hit. `ignore`: solids (or physics
// bodies) that do not stop it. Returns how far it went and what it met.
physics::MoveResult moveBody(const physics::CollisionWorld& world, scene::KinematicBody& body,
                             std::span<const physics::Convex> shape, Gait gait, float dt,
                             std::span<const physics::SolidOwner> ignore = {});

// Clears motion state after a teleport (respawn).
void resetMotion(scene::KinematicBody* body, scene::PlatformerController* platformer);

// Union of the world bounds of all tilemaps (empty if there are none).
[[nodiscard]] Rect tilemapBounds(const scene::Scene& scene);

// Adds the tiles of every solid tilemap to `world` as grids. With
// `tilesets`, each tile blocks as its tileset says (solid, none, one-way,
// slopes); without, every tile is solid.
void addTilemapCollision(const scene::Scene& scene, physics::CollisionWorld& world,
                         const project::TilesetLibrary* tilesets = nullptr);

// Poses an avatar from how its body moves (standing, walking, jumping, falling), turns
// it the way it goes and advances its frame by `dt`. `platformer`: side view (jumps,
// left and right); otherwise top-down (four directions). Without a body it stands.
void animateAvatar(scene::Avatar& avatar, const scene::KinematicBody* body, bool platformer, float dt);

// What the cameras are moved with (updateCameras).
struct CameraStep {
    Rect bounds{};                 // the level's: the union of its tilemaps
    Vec2 viewSize{320.0f, 180.0f}; // the screen, game pixels (each camera shows its area of it)
    float viewZoom = 1.0f;         // the world shown this many times larger (zoom per screen size)
    float dt = 0.0f;               // seconds since the last step (0: place them)
    float time = 0.0f;             // the game's time now, seconds (shakes)
};

// Moves every Camera on by `step.dt` (docs/cameras.md): towards its target
// (the followed entity, or the camera's own place) plus its offset and
// look-ahead, through its dead zone and smoothing, kept inside its bounds
// (or the level's) when clampToBounds is set, and shaken.
void updateCameras(scene::Scene& scene, const CameraStep& step);

} // namespace px::runtime
