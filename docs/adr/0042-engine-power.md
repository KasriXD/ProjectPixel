# ADR 0042: Engine power: effects drawn per screen, physics on the kinematic world, UI as input

- Status: Accepted
- Date: 2026-12-02, updated 2026-12-24

## Context

The founder's next milestone was "engine power: particles, lighting, game UI,
physics, pathfinding, tweens, bigger worlds". Each could be a large system
on its own (a particle editor, a lighting engine, a UI framework, a rigid-body
library). The engine has constraints those systems must respect: a
deterministic, server-authoritative simulation; scenes replicated by
component descriptors (ADR 0014, ADR 0018); one renderer interface on top of
SDL_Renderer that also runs in browsers and on phones (ADR 0003); untrusted
scripts with limits (ADR 0010).

## Decision

1. **Scripts reach every component** through the descriptors:
   `entity:get/set(component, field)`, `addComponent`, `removeComponent`,
   with the same checks as scene files. New components are scriptable
   without new bindings.
2. **Tweens** live in the script system and advance each tick before `Tick`,
   on any number, vector or colour field. They are deterministic and their
   results replicate like any change.
3. **Physics bodies** extend the existing kinematic collision world instead
   of adding a rigid-body library: `PhysicsBody` boxes with gravity, bounce,
   friction, drag and mass, solid for everything else, pushed by characters
   (rows of up to five). Raycasts and overlaps answer scripts. Rotation and
   joints are not needed by the games people make today (ADR 0004 still holds
   if they become needed). (Since [ADR 0080](0080-rigid-bodies-with-box2d.md)
   physics bodies are rigid bodies moved by Box2D: they turn, stack and lean on
   each other.)
4. **Paths**: A* on a grid laid over the collision world (cell = tile size)
   for a body of a given size, straightened by line-of-sight checks, with a
   node limit. Top-down only.
5. **Particles and lighting are only drawn.** Particles are simulated by each
   screen (`render::ParticleSystem`), never in the game state; bursts are a
   replicated running count. Lighting is a light map (a render target) of the
   ambient colour plus additive soft circles, multiplied over the world; the
   HUD and world UI are drawn after it. Renderers that cannot do it skip it.
6. **Game UI**: `Panel`, `Bar` and `Button` components placed like Text.
   A button press *is* an input action, so buttons work in multiplayer and
   with scripts without any new protocol.
7. **Bigger worlds**: spatial buckets for collision boxes and triggers,
   lookups instead of list searches, run-length tile maps on the network.

## Alternatives considered

- **Box2D (or another rigid-body engine)**: rolling and stacking for free,
  but not deterministic across compilers, a second collision world to keep in
  sync, and harder to make agree with the character controllers.
- **Particles in the game state**: every particle replicated; far too much
  traffic for something only decorative.
- **Shader-based lighting with normal maps**: nicer, but SDL_Renderer has no
  custom shaders everywhere (the browser and some phones), and pixel art
  games rarely need it.
- **A retained UI framework (layouts, focus, text input)**: much larger;
  panels, bars and buttons cover HUDs and simple menus now.
- **Interest management** (sending each player only what is near them):
  the real fix for very large worlds, but it touches joining, spawning and
  scripts' view of the world; left for later.

## Consequences

- 7 new components (PhysicsBody, ParticleEmitter, Lighting, Light, Panel,
  Bar and Button), all saved, replicated, documented and
  editable through the descriptors; new Toolbox objects (Torch, Darkness,
  Sparkles, Pushable Crate, Pushable Block, Hunting Beetle, Health Bar,
  Button).
- The replication schema changed (new components and tile runs): players and
  servers must be the same version, as before.
- Bodies do not push characters, lights cast no shadows, and every player
  still receives the whole world. (Lights do since ADR 0070; bodies carry
  characters since ADR 0080, and will push them with Milestone 55.)
