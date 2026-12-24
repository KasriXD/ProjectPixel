# Engine guide

How the engine works today. For module boundaries see
[ARCHITECTURE.md](../ARCHITECTURE.md).

## Coordinates and units

- World units: 1 unit = 1 pixel at camera zoom 1. Game logic never deals in
  screen pixels.
- Y points down, matching screen and tilemap row order. Gravity is positive.
- Angles are degrees, clockwise.
- The game renders at a **virtual resolution** set by the project (320x180 in
  the example). The platform layer scales it to the window: whole-number
  scaling with borders (`integer`, crisp pixel art) or aspect-preserving
  fractional scaling (`letterbox`, better for high-resolution art).
- The camera's view origin is snapped to whole screen pixels and sprites and
  tiles are drawn at rounded positions, so pixel art does not shimmer.
  Simulation positions stay fractional.

## Scene model

- **Entity**: a generational handle (`index`, `generation`). Destroyed
  entities' handles become invalid even if the slot is reused.
- **Identity**: every entity has an `EntityInfo` with a GUID and a name. The
  GUID is what files, references (e.g. `Camera.follow`) and, later, network
  replication use. Handles are runtime-only.
- **Components**: plain structs stored per type in dense arrays (sparse sets).
  `Registry::each<A, B>(fn)` visits entities that have all listed components.
  A callback may destroy the entity it is visiting.
- **Hierarchy**: an entity may have a parent. The scene keeps its entities
  in depth-first order (each parent before its children). A `Transform` is
  relative to the parent's; world transforms are computed by composing the
  ancestors' transforms, and entities without a `Transform` (groups) do not
  move their children. Destroying an entity destroys its children. Physics,
  triggers, cameras and rendering work in world space
  ([ADR 0016](adr/0016-scene-hierarchy.md)).
- **Scene**: registry + settings + id index + hierarchy order. Scenes are
  copyable; copies are fully independent (used for restart, Studio's undo
  history and play mode).
- **Component descriptors** describe every component and field (type, range,
  description). The file format, validation, Studio's Properties panel and
  [components.md](components.md) are generated from them
  ([ADR 0014](adr/0014-component-descriptors.md)).

Component reference: [components.md](components.md).

## Simulation

`runtime::GameSession` runs one game. It is created with
`GameSession::create` (or `runtime::startSession` for a loaded project),
which fails with a clear error if the scene's scripts are invalid. It
advances only through `tick(InputFrame)`, one fixed step of `1 / tickRate`
seconds. Each tick runs, in order:

1. **Scripts**: `Start` for new script instances, then tweens advance
   ([scripting.md](scripting.md#tweens)), then `Tick`
   ([scripting.md](scripting.md#execution-order)).
2. **Physics bodies**: `PhysicsBody` entities fall, slide, roll, tip over and
   bounce, among solids and characters as they are now (scripts may have moved
   them); what a moving solid meets is pushed, and what stands on it goes
   along ([physics.md](physics.md)).
3. **Solids**: solid colliders, those of bodies too, are read again for the
   characters; characters standing on something that moved or turned are
   carried by it, through collision.
4. **Character control**: `PlatformerController` reads actions, applies
   acceleration, gravity, jump (with coyote time and jump buffering) and jump
   cut, and flips the sprite. Then `TopDownController` moves in eight
   directions without gravity (`move_left/right/up/down`; diagonals are
   normalised so they are not faster), with separate acceleration and
   deceleration per axis, remembers the facing direction and flips the
   sprite when walking left.
5. **Kinematic movement**: moves each character by `velocity * dt` through
   the collision world, X then Y (along the surface on slopes); sets
   ground/ceiling/wall contacts, records which solid entity it stands on, and
   zeroes velocity into walls. A character walking into a pushable
   `PhysicsBody` pushes it (and the ones behind it), and weighs down the one
   it stands on; both take effect in the next tick's step 2.
6. **Triggers**: overlaps between trigger colliders and moving bodies
   (characters and physics bodies) are compared with the previous tick;
   `TriggerExit`/`TriggerEnter` go to the scripts of both entities.
7. **Kill plane**: respawns players below `killPlaneY` at their spawn point
   (`PlayerRespawned`); scripts respawn players the same way with
   `entity:respawn()`.
8. **Animation**: advances `SpriteAnimation` and updates `Sprite.source`.
9. **Cameras**: follow targets, clamp to level bounds.

After the script and trigger phases, entities destroyed by scripts are
removed and queued script events are delivered. Game rules such as
collecting coins and winning are scripts; the session keeps the
authoritative `GameState` (score, objective, completion, script errors)
and reports changes as `events()` of the last tick.

In a multiplayer session (`SessionOptions::multiplayer`, used by the
server) the scene's Player entities are removed as templates; `addPlayer`
copies one per player (ids derived from the template and the player id,
spread out when players share a spawn point), `setPlayerInput` gives each
player's character its own `InputFrame`, and `tick()` delivers
`PlayerJoined`/`PlayerLeft` to scripts after `Start`. Controllers on
entities without a Player component, and `Input.isDown` without a player,
read every player's input combined. See [multiplayer.md](multiplayer.md).

The client converts real time to ticks with `FixedStepClock` (at most 8 ticks
per frame; a longer stall drops time instead of freezing). Given the same
build, starting scene and input frames, a session produces bit-identical
results; this is covered by a test.

### Input

Gameplay sees **actions** (`jump`), never keys. The project lists actions and
default keys. Each tick receives an `InputFrame` with two bitmasks: actions
held, and actions pressed since the previous tick. The client sets "pressed"
for keys tapped between two ticks, so very short taps are not lost. The same
frames are what a client sends to a multiplayer server.

## Collision

There are two worlds in the `physics` module, both filled with what
`scene/Colliders` says (which shapes an entity has, and where):

- **`physics::CollisionWorld`**, for characters. It holds the solids: grids
  (from solid tilemaps) and shapes (every solid collider without a
  `KinematicBody`: boxes, and convex shapes for circles, capsules, turned
  boxes and the pieces of polygons). `moveShape` sweeps a character's shape
  along X then Y against every solid in the swept area, so fast objects
  cannot pass through thin walls, and slides it along slopes. Surfaces that
  touch exactly count as contacts; what already overlaps a solid can always
  move out. Tile grids are gathered when the session starts and again after
  scripts change tiles; shapes every tick. `raycast` walks the grid cells a
  segment crosses and tests the shapes near it; `physics::findPath` searches
  a grid laid over the world (A*) for a body of a given size
  ([physics.md](physics.md)).
- **`physics::RigidWorld`**, for physics bodies: Box2D behind an interface
  of our own. Before every step it is told all there is (solids, characters,
  bodies); it works out what changed since the last step
  ([ADR 0080](adr/0080-rigid-bodies-with-box2d.md)).

`runtime::ScenePhysics` connects the two with the scene, tick by tick.
Triggers are overlap tests, by their true shapes, between trigger colliders
and what moves (characters and physics bodies). A player's own device
predicts its character among the same solids (`SceneSolids`).

### Big worlds

Shapes are filed in 64-unit buckets, so a move or a query only looks at
those near it, and triggers find nearby bodies the same way; moving
platforms and pushes look things up by entity instead of searching lists.
Tiles become outlines for physics bodies in squares of 32 x 32 cells, only
near a body that moves.
Rendering already skipped off-screen tiles and sprites. Tile maps are sent
to players as runs of equal tiles.

Measured (unoptimised debug build, Linux): a world of 1024 x 256 tiles with
about 2,900 entities (2,000 coin triggers, 600 solid blocks, 300 physics
crates, 40 walkers and a player) takes about 4.5 ms per tick (a tick has
16.7 ms; it was 19.5 ms before things were filed this way); the first
snapshot a joining player receives is 484 KiB. A test keeps it under 16 ms
per tick and 2 MiB. Optimised builds are several times faster: about 0.5 ms.

Limits: tile maps up to 4096 x 4096 tiles, 100,000 entities per scene. Every
player still receives the whole world (there is no "only what is near you"
yet), so very large worlds take a while to join.

## Rendering

- `render::IRenderer2D` is the backend interface: textures, sprites
  (with source rect, rotation, flips, tint), filled and outlined rectangles,
  debug text, frame begin/end. Coordinates are virtual-resolution pixels.
- `render::renderScene` draws tilemaps, sprites, avatars, particles and world
  texts sorted by layer (stable within a layer: tilemaps, then the rest in
  hierarchy order), skipping off-screen sprites, tiles and texts; then the
  darkness and lights of a Lighting component (a light map multiplied over
  the world, [effects.md](effects.md)); then panels and bars in the world;
  then the screen (texts, panels, bars and buttons, [game-ui.md](game-ui.md),
  [text.md](text.md)) by layer.
- `render::ParticleSystem` makes and moves the particles of ParticleEmitter
  components. Each program showing a scene keeps one and updates it every
  frame; particles are never part of the game's state.
- `render::FontCache` loads font assets; the built-in font is compiled in.
  `render::layoutText` turns UTF-8 into placed letters.
- `render::TextureCache` loads texture assets on first use. Failures are
  logged once and drawn as a magenta/black checkerboard.
- The SDL backend (`platform_sdl::SdlRenderer2D`) uses `SDL_Renderer`, which
  chooses Direct3D, Metal, Vulkan, OpenGL or a software renderer per platform
  and batches draw calls.

## Logging

`px::log::{trace,debug,info,warn,error}` with `std::format` syntax. Output goes
to stderr and to sinks registered with `log::addSink` (sinks must not log).
`--verbose` on the apps enables debug messages.
