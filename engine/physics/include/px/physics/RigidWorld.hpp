#pragma once

#include "px/core/Math.hpp"
#include "px/physics/CollisionWorld.hpp"
#include "px/physics/Shapes.hpp"

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

// Rigid bodies: things that fall, slide, roll, tumble, bounce, stack and get
// pushed. Box2D does the work (docs/adr/0080-rigid-bodies-with-box2d.md); this
// interface speaks the engine's units (game pixels, seconds, degrees, Y pointing
// down), and nothing outside engine/physics sees Box2D.
//
// Every tick the owner describes the world as it is: the level's solids, the
// characters, the bodies. The world works out what changed since the last time
// (a door that moved, a crate a script put elsewhere) and steps. The same calls
// give the same results on every computer, phone and server.
namespace px::physics {

// A part of something's shape, given around its position, before turning.
struct RigidPiece {
    Convex shape;
    bool oneWay = false; // of a solid: a floor that is open from below and from the sides
    bool operator==(const RigidPiece&) const = default;
};

// How a body behaves.
struct RigidSettings {
    float gravity = 900.0f;        // units/s^2 downwards; 0: seen from above (it slows down everywhere)
    float bounce = 0.0f;           // share of its speed it bounces back with
    float friction = 600.0f;       // units/s^2 of slowing while sliding on a level floor
    float rollingFriction = 40.0f; // units/s^2 of slowing while rolling on a level floor
    float drag = 0.0f;             // share of its speed lost per second in the air
    float mass = 1.0f;
    float maxSpeed = 800.0f; // units/s on each axis
    bool turns = true;
    bool operator==(const RigidSettings&) const = default;
};

// Where a body is and how it moves.
struct RigidState {
    Vec2 position{};
    float rotation = 0.0f; // degrees, clockwise
    Vec2 velocity{};       // of its middle (its centre of mass)
    float spin = 0.0f;     // degrees per second, clockwise
    bool onGround = false; // resting on something, the way its gravity pulls
    bool operator==(const RigidState&) const = default;
};

// How whatever holds a body moves and takes it along.
struct RigidCarry {
    Vec2 velocity{};
    float spin = 0.0f;
    bool operator==(const RigidCarry&) const = default;
};

// What a body's shape makes of its mass.
struct RigidMass {
    Vec2 centre{};        // the centre of mass, around its position, before turning
    float inertia = 0.0f; // how hard it is to turn, for a mass of 1 (units^2)
};
[[nodiscard]] RigidMass massOf(std::span<const RigidPiece> pieces);

class RigidWorld {
public:
    RigidWorld();
    ~RigidWorld();
    RigidWorld(const RigidWorld&) = delete;
    RigidWorld& operator=(const RigidWorld&) = delete;

    // --- Before each step: everything there is, in the same order every time -----------------

    // Part of the level: it is where it is put. One that moved since the last
    // step takes the bodies on it along (moving platforms) and pushes those in
    // its way; one that jumped far is just somewhere else.
    void solid(SolidOwner owner, Vec2 position, float rotation, std::span<const RigidPiece> pieces);
    // A character: solid for bodies, moved by its owner. While it stands on a
    // body, bodies under its feet are not held down by it (`standsOnBody`).
    // A body that is put into one (thrown from its hand), or one that is put into
    // a body, goes through it until they have parted (passingThrough).
    void character(SolidOwner owner, Vec2 position, float rotation, std::span<const RigidPiece> pieces,
                   bool standsOnBody);
    // A body. State that differs from what the last step left is a change by
    // its owner: it is put there, or moves like that from now on. As much of its
    // speed as `carried` is not its own: neither drag nor the friction of things
    // without gravity takes any of that.
    void body(SolidOwner owner, const RigidSettings& settings, const RigidState& state,
              std::span<const RigidPiece> pieces, const RigidCarry& carried = {});
    // In this step, `body` gets going so that its part at `point` moves along
    // `direction` (of length 1) at least this fast: a character pushes it. Its
    // friction on the ground is made up for.
    void push(SolidOwner body, Vec2 point, Vec2 direction, float speed);
    // In this step, something as heavy as a body of `mass` stands on `body` at `point`: a
    // plank tips, a seesaw swings. (Not on what floats, nor on what rests on nothing.)
    void weighDown(SolidOwner body, Vec2 point, float mass);

    // --- The step ----------------------------------------------------------------------------

    // `dt` seconds, with `level`'s solid tiles as well. Whatever was not
    // mentioned since the last step is gone.
    void step(float dt, const CollisionWorld& level);

    // --- After it ----------------------------------------------------------------------------

    // nullptr: no body of that owner.
    [[nodiscard]] const RigidState* stateOf(SolidOwner owner) const;
    // False while a body lies still: nothing about it changes.
    [[nodiscard]] bool isAwake(SolidOwner owner) const;
    // Appends the bodies that go through this character for now.
    void passingThrough(SolidOwner character, std::vector<SolidOwner>& out) const;
    // The next thing of this owner is another one, not the one there was.
    void forget(SolidOwner owner);
    // Nothing is simulated and nothing remembered any more.
    void clear();

    struct Stats {
        int bodies = 0; // all
        int awake = 0;  // moving ones
        int solids = 0;
        int tileShapes = 0; // outlines of solid tiles near bodies
    };
    [[nodiscard]] Stats stats() const;

    struct Impl;

private:
    std::unique_ptr<Impl> m_impl;
};

} // namespace px::physics
