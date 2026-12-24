# Physics: things that fall, roll, tumble and stack

Crates that topple, balls that roll down a hill, a boulder that crashes
through a tower, planks that tip where you stand on them, barrels to shove
out of the way in a game seen from above: give a thing a **shape** and a
**physics body**, and the engine does the rest. Since version 0.50.0 things
turn and roll, and shapes can be circles, capsules and any outline you like
(before, everything was a box that never turned).

![A boulder has rolled into a tower of crates with a plank on top: the crates and the plank are falling over in all directions, while the hero runs after it](images/physics.png)

There are two kinds of things that move:

| | moves because | for |
|---|---|---|
| **Characters** (KinematicBody, with a controller or a script) | somebody steers it: it goes exactly where its velocity says and stops at walls | heroes, enemies, bullets |
| **Physics bodies** (PhysicsBody) | it is pulled, pushed, hit or stood on | crates, balls, rocks, planks, barrels |

Everything else with a shape stands still: walls, platforms, hills. (A script
or a tween may move those too: a lift takes along whoever stands on it.)

Try it: the **Crate Climb** template (File > New Project) is a small level full of
physics, and the last stretch of the platformer example has a ball and a
stack of crates.

Design: [ADR 0080](adr/0080-rigid-bodies-with-box2d.md). The work is done by
[Box2D](https://box2d.org), the physics library behind many well-known 2D
games.

## Physics bodies

The quickest way: the Toolbox's **Physics** things. For side-view games:
Pushable Crate, Loose Crate, Ball, Barrel, Boulder, Plank and Log; for
top-down games: Pushable Block, Loose Crate, Ball, Barrel and Boulder.

For a thing of your own: select it and press **Physics** on the ribbon's
Insert tab. It gets a **PhysicsBody**, and, when it has no shape yet, a box
as large as its picture. (By hand: a Transform, a [shape](#shapes) that is
not a trigger, and a PhysicsBody.)

| Field | |
|---|---|
| Gravity | how hard it is pulled down, units per second per second. 0: seen from above ([below](#seen-from-above)), or floating |
| Bounce | 0: it stops where it hits; 1: it bounces back as fast as it came |
| Friction | how quickly it stops sliding. High (600 and more): it grips, and rolls instead of sliding; 0: ice |
| Rolling Friction | how quickly a round thing stops rolling on level ground. 0: it rolls on for ever |
| Drag | the share of its speed it loses per second in the air |
| Mass | heavier things are harder to push, throw lighter ones aside, and take less from impulses |
| Max Speed | the fastest it goes, on each axis |
| Pushable | characters push it by walking into it |
| Turns | it rolls, tips over and spins. Off: it keeps the turn it has, whatever happens |

Where friction and slopes meet: a thing lies still on a slope as long as its
friction is more than the part of gravity that pulls it down the slope. With
the normal gravity of 900 and the normal friction of 600 it stays on slopes of
up to about 33 degrees and slides down steeper ones; with a friction of 900 or
more it also stays on 45-degree slopes. (A square crate that may turn tips over
there, as a real one would.) Two things that touch share their frictions, and the
bouncier one decides how much they bounce.

**Turns off** makes a thing that only slides and falls, always level: the
Toolbox's Pushable Crate and Pushable Block are made that way, because a puzzle
is easier to plan with crates that never tip over. Loose Crate is the one that
tumbles.

## Shapes

A thing collides with its **colliders**. There are four kinds (Properties >
Add Component):

| | |
|---|---|
| **Box Collider** | width and height: crates, walls, most characters |
| **Circle Collider** | a radius: balls, coins, wheels, saws |
| **Capsule Collider** | a box with round ends: logs, pills, and characters that should slip past corners |
| **Polygon Collider** | any outline of 3 to 64 corners, also one that bends inwards: hills, ramps, rocks, ships |

![A crate, a ball, a log and a hill in Studio, each with the green outline of its shape: a turned box, a circle, a capsule lying aslant, and the outline of the hill](images/physics-shapes.png)

- **Shapes turn with their thing.** A crate at 20 degrees collides at 20
  degrees; the turning blade of a trap hits where it is drawn. (Tick **Upright**
  on a box, capsule or polygon to keep it level while the picture turns.)
  A thing's scale changes its picture, not its shape.
- **Several shapes make one body.** A thing can have one of each kind, and
  the shapes of its children count too, as long as the child has no body of
  its own: a cart is a box with two circles as children.
- **Is Trigger** makes a shape that blocks nothing and tells scripts who
  touches it (`TriggerEnter`, `TriggerExit`): coins, spikes, pressure plates. A
  trigger notices characters and physics bodies of every shape.
- **One Way** (boxes and polygons) makes a floor that things jump up through
  and land on: planks in the air, a hill in the foreground.

The Scene view draws shapes when **Colliders** is ticked (above the view): green
for solid ones, yellow for triggers.

### Fitting a shape to its picture

Add a collider to a thing with a picture and it is made to fit: a box, circle
or capsule becomes as large as what is drawn (see-through edges do not count),
and a Polygon Collider gets the **outline** of the drawing. After you changed the
picture, press **Fit to Picture** under the collider in Properties.

To change an outline by hand: every corner has its place in Properties;
**x** removes one and **+ corner** adds one in the middle of the longest side.
An outline may bend inwards but not cross itself: a corner cannot be pulled
through another side.

A physics body with an outline that bends inwards works as well; it is built
from several simple pieces inside. Give things as few corners as they need: a
ball is a circle, not a polygon with 30 corners.

A thing that got a box from the **Physics** button and then a Polygon Collider has
**both** shapes: remove the Box Collider if only the outline should count.

## Characters and bodies

- **Pushing.** A character pushes a body by walking into it (if it is
  Pushable), in top-down games also up and down. A body as heavy as itself
  (mass 1) moves nearly as fast as the character walks, one of mass 2 half as
  fast. What is behind it is pushed along and makes it slower. Hit at a corner,
  a thing turns.
- **Standing.** Characters stand on bodies and are taken along: on a crate that
  slides, a log that rolls, a pile that falls over. They weigh as much as a body
  of mass 1: a plank over a barrel is a seesaw.
- **Bodies are solid for characters too.** A crate that falls on somebody's
  head lies there; a boulder that rolls against somebody stops, as at a wall.
  (Heavy things that shove people along come with Milestone 55.)
- **Slopes.** Characters walk up slopes of up to 50 degrees and slip off steeper
  ones, on polygons and turned boxes as on slope tiles.

The shape of a character is its own solid colliders. Shapes on its children (a
shield, a hat) are solid for others and never in its own way. Tick **Upright**
on a hero's shape if a script turns or tilts the hero's picture (the
Toolbox's heroes have it ticked).

## Crates and holes

A crate that falls into a hole just as wide as itself is a classic. Three things
help:

- **Turns off** (or the Toolbox's Pushable Crate). A crate that may turn tips
  as it goes over the edge, and in a hole only a little wider than itself it can
  get stuck aslant.
- Make the hole a little wider than the crate: 48 pixels for a crate of 40.
- A crate that is pushed over a hole falls in even if it is pushed fast: an
  edge holds back what comes from the side it came from, and never lifts it onto
  the far side.

## Seen from above

In a top-down game nothing falls: give bodies **Gravity 0** (the Toolbox's
top-down things have it). Now **Friction** slows them down everywhere, as if they
slid on the floor you look down on: a crate stops soon, a ball (low friction)
runs on. Everything else is the same: they are pushed in every direction, turn
when they are hit at a corner, bounce off walls, and shove each other.

## Pushing things from scripts

`entity:applyImpulse(impulse)` changes a physics body's velocity by impulse /
mass, or a character's velocity by the impulse itself: knock-back, launch
pads, explosions. Y points down, so `Vec2(0, -300)` throws upwards.

With a second argument, the push lands **at a point in the world**: beside the
middle, it also makes the body spin. A bullet that hits a crate's corner:

```lua
function Bullet:TriggerEnter(other)
    if other:hasComponent("PhysicsBody") then
        other:applyImpulse(self.direction * 110, self.entity.position)
    end
    self.entity:destroy()
end
```

`entity.velocity` (units per second) and `entity.spin` (degrees per second,
clockwise) read and set how a body moves; `entity.onGround` tells whether it
rests on something. `entity.position` and `entity.rotation` put it somewhere else
at once.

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
  **entity** (nil for tiles), or nil. Solid tiles, solid things of any shape and
  characters stop it; one-way platforms and triggers do not. `options.ignore`
  sees through one entity (usually the one asking); `options.solidsOnly` sees
  through characters (line of sight).
- `Physics.overlap(position, size)`: every entity with a collider (solid or
  trigger, of any shape) that overlaps the box of that size centred on the
  position.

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

## Games made before version 0.50.0

Old games open as they were: their boxes are **Upright** and their physics
bodies have **Turns** switched off, so nothing starts to tumble by itself. Untick
Upright and tick Turns on what should. A few things are different, because bodies
are now really solid:

- A falling crate stops on a player's head instead of falling through.
- Crates slide down 45-degree slopes (friction 600; raise it to 900 to keep them
  there).
- Pushing a crate is about 5% slower than walking, and a row of crates slower
  still.
- Slope tiles are solid for bodies from every side.
- A jump against the underside of a crate bumps it.

## How fast is it

Things that lie still cost next to nothing. On a computer (one core of a
server, 60 ticks a second, so 16.7 milliseconds for each) a whole tick took:

| | milliseconds |
|---|---|
| the example games and test games | 0.01 to 0.04 |
| a heap of 200 crates | 0.12 |
| 1,000 crates in five rows | 0.6 |
| a world of 1024 x 256 tiles with 2,000 coins, 600 blocks and 300 crates | 0.5 |
| a level of 10,000 blocks, with or without 50 crates | 1.5 |

Real phones have not been measured yet. Cheap ones are many times slower than
a computer: keep it to a hundred or two moving things at once there.

The same game with the same input goes exactly the same way on every computer,
phone and server, down to the last digit.

## Limitations

- **Online, bodies are moved by the server only**: players' screens show where
  they are a moment later, so pushing a crate feels slightly behind, and a
  character that pushes one may be corrected a little. (Predicting them on the
  player's own device is Milestone 56.)
- No joints, ropes or motors yet (Milestones 53 and 54), no contact events for
  scripts except triggers (Milestone 51), and corners of an outline cannot be
  dragged in the Scene view yet (Milestone 52).
- Characters do not climb steps: a loose plank on the ground is pushed, not
  stepped on. Jump. And no body, however heavy, pushes a character (both are
  Milestone 55).
- A thing pressed hard between a wall and something much heavier can be squeezed
  through a floor one tile thick.
- Tall stacks sink a little under their own weight (eight crates: less than half
  a pixel), and a ball that rolls very fast sits up to a pixel deep in the ground.
- Tilemaps do not turn, and particles do not collide.
