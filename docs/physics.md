# Physics: bodies, questions about the world, and paths

The engine moves characters (KinematicBody with a controller) and now also
things that fall, slide, bounce and get pushed (**PhysicsBody**). Scripts can
ask what a line hits, what is in an area and how to get around walls, and push
things with impulses. Design: [ADR 0042](adr/0042-engine-power.md).

**Status:** implemented. Unit tests cover falling, landing, bouncing,
sliding to a stop, pushing single crates and rows of crates into a wall,
raycasts against tiles, boxes and characters, overlaps, impulses, triggers
seeing physics bodies, paths around walls (and none into them), and the Chaser
behaviour reaching the player around a wall.

## Physics bodies

Give an entity a **Transform**, a solid **BoxCollider** and a **PhysicsBody**
(the Toolbox has **Pushable Crate** for side-view games and **Pushable Block**
for top-down ones).

| Field | |
|---|---|
| gravity | pull downwards, units per second per second (0 for top-down games and things that float) |
| bounce | 0 stops where it hits; 1 bounces back as fast |
| friction | how quickly it stops sliding on the ground (without gravity: always) |
| drag | share of its speed lost per second in the air |
| mass | heavier things are harder to push and move less from impulses |
| maxSpeed | fastest speed on each axis |
| pushable | characters push it by walking into it |

Bodies are stopped by solid tiles and solid boxes, including other bodies:
characters stand on them (and ride them), push them by walking into them (a
row of up to five crates moves together; heavier ones move slower), and
triggers notice them (a crate on a pressure plate runs its TriggerEnter).
Bodies are boxes: they do not turn over or roll. An entity with both a
KinematicBody and a PhysicsBody moves as a KinematicBody.

## Pushing things from scripts

`entity:applyImpulse(impulse)` changes a PhysicsBody's velocity by impulse /
mass, or a character's velocity by the impulse itself: knock-back, launch
pads, explosions. Y points down, so `Vec2(0, -300)` throws upwards.

```lua
function Bomb:explode()
    for _, thing in Physics.overlap(self.entity.position, Vec2(64, 64)) do
        if thing:hasComponent("PhysicsBody") or thing:hasComponent("Player") then
            local away = thing.position - self.entity.position
            thing:applyImpulse(vector.normalize(away + Vec2(0, -8)) * 250)
        end
    end
end
```

## Questions about the world

- `Physics.raycast(from, to, options)`: the first thing on the line, as a
  table with **position**, **normal** (the side hit), **distance** and
  **entity** (nil for tiles), or nil. Solid tiles (and slopes, as whole
  cells), solid boxes and moving bodies stop it; one-way platforms and
  triggers do not. `options.ignore` sees through one entity (usually the one
  asking); `options.solidsOnly` sees through characters (line of sight).
- `Physics.overlap(position, size)`: every entity whose BoxCollider (solid or
  trigger) overlaps the box of that size centred on the position.

```lua
-- Can the guard see the player?
local hit = Physics.raycast(self.entity.position, player.position, { ignore = self.entity })
local sees = hit ~= nil and hit.entity == player
```

## Paths

`Physics.findPath(from, to, options)` finds a way around walls: the points to
go to, in order, ending at `to`, with straight lines between them that are
clear. nil when there is no way (or `to` is inside a wall). It lays a grid of
the tile size over the level and searches it (A*), then straightens the
result. options: **size** (the body that must fit, default 12 x 12),
**maxNodes** (how hard to look before giving up, default 4000, at most 20000)
and **diagonal** (default true; it never cuts corners).

Paths are for top-down games and things that fly: they know nothing about
gravity or jumping. The Toolbox's **Hunting Beetle** uses the **Chaser**
behaviour, which looks for a new path a few times a second and walks it:

```lua
local path = Physics.findPath(self.entity.position, target.position, { size = Vec2(10, 10) })
if path then
    local towards = path[1] - self.entity.position
    self.entity.velocity = vector.normalize(towards) * 40
end
```

Finding a path costs time: keep maxNodes modest and do not search every tick
for every enemy (the Chaser searches every 0.4 seconds).

## Limitations

- Boxes only: no circles, slopes for bodies, rotation or joints.
- Physics bodies are moved on the server; players' screens show where they
  are, so pushing a crate online feels slightly behind.
- Bodies do not push characters (a falling crate passes through a player).
