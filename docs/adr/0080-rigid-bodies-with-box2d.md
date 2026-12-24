# ADR 0080: Rigid bodies with Box2D, and colliders of every shape

- Status: Accepted
- Date: 2026-12-24

## Context

Until now every collider was a box that never turned, and "physics bodies"
(ADR 0042) were boxes moved by the character code: they fell and slid, but
never rolled, tipped or stood in a believable stack. The test games showed the
gaps: the shooter's tank turns and its collider does not (Milestone 34); the
physics puzzle's ball is a box that bounces but never rolls, and what stands on
a moving body is not carried along (Milestone 35). Milestone 50 asks for a
proven library with circles, polygons, capsules, slopes, stacking, rolling,
friction and bounciness. ADR 0004 planned Box2D v3 behind the `physics` module
for this; ADR 0042 put it off because it was "not deterministic across
compilers, a second collision world to keep in sync, and harder to make agree
with the character controllers".

What has changed: Box2D 3.1 and later work the same on every compiler and
processor when multiplications and additions are not merged. The other two
objections are real, and most of this decision is about them.

What must hold:

- The same game with the same input goes exactly the same way on every
  computer, phone, server and browser (recorded routes, prediction, tests).
- Characters stay **kinematic**: they go exactly where their velocity says
  (ADR 0004). Today's platformers and their recorded routes keep working.
- Scenes, scripts, Studio and the network keep talking about components.
  Nothing outside `engine/physics` knows which library does the work.

## Decision

### Box2D 3.2.0, vendored, behind `px::physics::RigidWorld`

- Box2D (MIT, C17) is vendored unchanged in `third_party/box2d` at a pinned
  commit (`tools/update_box2d.py` fetches and checks it); the build file is our
  own: no merged multiply-add (`-ffp-contract=off`, `/fp:precise`), always
  optimised, plain C instead of SIMD in the browser.
- `RigidWorld` is the only thing that includes it. Its owner **describes the
  whole world before each step** (solids, characters, bodies, in the same order
  every time); the world works out what changed since the last step and what is
  gone. So nothing has to be kept in sync by hand: a script that moves a crate,
  a door that is destroyed, a scene that is reset are all just "what is there
  now".
- Units: 16 pixels are one metre (the size of thing Box2D is tuned for; a power
  of two, so positions come back exactly as they went in). Eight small steps in
  a tick of 1/60 s, whatever the tick rate.
- Solid tiles become outlines in squares of 32 x 32 cells, only near bodies, so
  a body never meets the seam between two tiles, and a level of 10,000 blocks
  costs little.

### Colliders of every shape, for everything

- New components **CircleCollider**, **CapsuleCollider** and
  **PolygonCollider** (3 to 64 corners, may bend inwards; cut into convex
  pieces). All colliders **turn with their entity**, `upright` keeps one level. An
  entity may have one of each; they count together, and so do those of its
  descendants, up to one with a body of its own.
- `engine/scene/Colliders` is the one place that says where a collider is.
  Physics, triggers, rays, overlaps, shadows' outlines, Studio's outlines and
  picking all ask it.
- `engine/physics/Shapes` answers exact questions about convex shapes (gap,
  sweep, ray, cutting polygons) with plain float arithmetic.

### Characters stay ours

- Characters are moved by our own `CollisionWorld` (Mover.cpp), now for every
  shape: they slide along whatever they meet, walk up slopes to 50 degrees,
  stay on the ground downhill. A box among boxes and tiles goes through the old
  arithmetic, digit for digit. Box2D's own character mover was tried on paper
  and left: it has no one-way floors, no slope tiles, and would have changed
  every recorded route.
- In the rigid world a character is a solid that is put where it is every
  tick. What it does to bodies is said in so many words: **`push`** ("this body
  gets going at least this fast here"), **`weighDown`** ("something of mass 1
  stands here"). So pushing feels the way the character code wants, not the way
  a contact between two bodies would have it.
- What a body does to a character: it carries it (also when it turns; a rolling
  ball carries by its middle). One that comes at a character stops there, as at
  a wall; how heavy a character is, and when it is thrown about, is a question
  for Milestone 55 (physics characters).
- Order in a tick: scripts, bodies, solids read again, riders carried,
  controllers, characters move, push and weigh down, triggers.

### Fitting a rigid-body library to levels made of tiles

A solver made for smooth shapes does things players of tile games notice. These
are corrected on top of it, each with a test:

- A crate's own width of hole: Box2D lets a fast crate skim over it, held by its
  far corner. Edges hold a body only from the side it came from.
- What slides from one block to the next, or off a stack onto a ledge at the
  same height, does not stop at a step of a third of a pixel.
- What bumps into a wall is put exactly next to it and falls on freely.
- What lies still is exactly still, and what leans less than 0.05 degrees is
  drawn straight, so pixel art stays pixel for pixel.

### Old games

- Scene format 6: opening an older scene gives its box colliders
  `upright` and its bodies `turns: false`, which is what they were. New things
  turn. The network protocol is 22 (new components and fields).
- Our own templates, Toolbox things, examples and test games were brought up to
  date by hand.

### In Studio

Adding a collider makes it fit the picture; **Fit to Picture** does it again
(size, or the picture's outline for a polygon). A Physics category in the
Toolbox, and the template "Crate Climb".

## Alternatives considered

- **Growing our own box code** (turning boxes, friction, stacks): a solver that
  stacks and rolls well is years of work that Box2D has behind it.
- **Characters as Box2D bodies**: floaty, and every existing game would feel
  different (ADR 0004).
- **Everything in Box2D's world, characters asking it questions**: one world
  instead of two, but the client predicts its own character without the bodies,
  the old box arithmetic would be gone, and one-way and slope tiles would have
  to be rebuilt in it. The two worlds are filled from the same function instead.
- **Rapier** (Rust) or **Chipmunk2D**: another compiler for every phone, or no
  longer maintained.
- **Pixels as metres divided by 32 or 100**: small crates of 16 pixels come out
  too small to stack well.

## Consequences

- Boxes stack, balls roll, planks tip, in side view and seen from above, on
  every platform and exactly the same everywhere: a test compares a fingerprint
  of 480 ticks with 80 tumbling things on every CI platform.
- A few things differ in old games, because bodies are now solid for
  characters too: a falling crate lies on a player's head, crates slide down
  45-degree slopes, pushing is about 5% slower
  ([the guide's list](../physics.md#games-made-before-version-0500)).
- Online, the server moves bodies and players see them a moment later;
  pushing one is corrected on the player's screen (Milestone 56).
- Contact events, shape casts and rays in client scripts (Milestone 51),
  physics materials and dragging corners in the Scene view (52), joints (53),
  ropes (54), steps and moving platforms for characters (55) build on this.
- Known limits: a very fast rolling ball sinks into the ground by up to a
  pixel; something squeezed by a much heavier thing can be pressed through a
  floor one tile thick; tall stacks sink a little.
- One more dependency to keep up to date. px-headless grew from 7.9 to 8.7 MB.
- A whole tick costs about what it did (a level of 10,000 blocks: 1.5 ms
  before and after; the big world of the unit tests: 0.48 ms instead of 0.41; a
  heap of 200 crates, which now lean on each other: 0.12 ms instead of 0.10).
