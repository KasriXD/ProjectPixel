# Lighting: soft light and shadows

Dark places come alive with light that has a shape and things that stop
it: a lantern whose light spreads softly round the player, a spotlight
sweeping a yard, a low evening sun, walls, trees and crates that cast
shadows, and a sky or a lit window that stays bright in the dark.
Since version 0.45.0.

![Two pictures. Left: the top-down example in the evening: the walls, the hedge, the trees and the rock cast soft shadows down and to the right. Right: a dark yard under a bright sky: a lantern's warm light with soft-edged shadows of the walls and boxes, a light in green bands, a spotlight, and long shadows from a low sun](images/lighting.png)

The basics (making a level dark, a plain round Light, changing the
darkness from a script) are in [effects.md](effects.md#lighting). This
guide is about the rest: the shape of a light, shadows, and layers the
darkness does not cover.

Everything here works the same on every computer and phone: shadows are
worked out on the processor once, as triangles, and both renderers draw
the same triangles the same way, so the [GPU renderer](gpu-renderer.md)
and the classic one make the same picture.

## The shape of a light

A **Light** has these fields besides its colour, radius, intensity,
offset and flicker:

| Field | | Default |
|---|---|---|
| `kind` | `"point"`: light from a point, round (a lamp, a torch, a lantern); `"sun"`: light from far away over the whole view, all going one way | `"point"` |
| `cone` | degrees it shines across: 360 all round, less makes a **spotlight** | 360 |
| `angle` | degrees: where a spotlight points (0 right, 90 down); for the sun, the way its light goes | 0 |
| `coneSoftness` | how soft a spotlight's sides are: 0 sharp, 1 fading all the way from its middle line | 0.25 |
| `softness` | how soft its round edge is: 1 fades from the middle to the edge (the old look), 0 a hard circle | 1 |
| `steps` | 0 smooth; 1 to 16: the light falls off in that many **bands**, like light in pixel art | 0 |
| `size` | how big the light itself is (world units; for the sun, degrees): bigger lights cast **softer shadows**, 0 sharp ones | 4 |
| `shadows` | whether shadow casters block it | on |
| `shadowLength` | how far shadows reach behind things, in world units; 0: to the edge of the light (the sun: to the edge of the screen) | 0 |

A spotlight turns with its entity: give the entity a rotation (or a
script that turns it) and the cone turns too. A flipped sprite, or one
turned round with a negative scale, points its spotlight the other way,
so a character's flashlight follows the way they face.

**The sun** lights everything at once (it has no radius). Its `angle` is
the way its light falls: 90 is straight down the screen, 45 down and to
the right. With a `shadowLength` its shadows are as long as that; a
long `shadowLength` with an angle near the horizontal is a sunset.
Dark levels with a weak sun (intensity 0.3 to 0.6) and a light
**ambient** colour make evenings: everything is lit, with soft shadows.

Old projects keep their look: none of these fields is saved until you
change it, and a light with the defaults is drawn exactly as before.

## Shadow casters

Give anything a **ShadowCaster** and lights behind it, as seen from the
lights, are blocked: it casts a shadow.

| Field | | Default |
|---|---|---|
| `shape` | `"box"` (turned with the entity), `"circle"`, `"picture"` (the outline of the sprite's picture: see-through parts let light through) or `"tiles"` (a tilemap's solid tiles) | `"box"` |
| `size` | the box's width and height, or the circle's width (0: the sprite's size, else the box collider's) | 0, 0 |
| `offset` | where the shape is, from the entity's position | 0, 0 |
| `opacity` | how much light it stops: 1 all of it, 0.5 half (glass, leaves) | 1 |
| `height` | times a light's `shadowLength`: taller things cast longer shadows | 1 |
| `selfShadow` | its own picture is darkened too (a solid wall seen from the side); off, it is lit where the light reaches it | off |
| `enabled` | whether it casts shadows | on |

Which shape to use:

- **box** for crates, doors and buildings. With a size of 0 it is the
  size of the sprite.
- **circle** for trees, barrels and pillars. A tree in a top-down game
  looks best with a small circle at its trunk (`size` 12, `offset` 0, 10),
  not its whole leafy top.
- **picture** for anything with a shape of its own: rocks, statues,
  characters. The outline is worked out from the picture once (at most
  256 corners, small steps smoothed over) and kept; an animated sprite
  uses the outline of the frame it shows.
- **tiles** for walls and platforms made of tiles. Neighbouring solid
  tiles join into one outline, so a long wall is one shape; slopes cast
  sloped shadows; tiles that are not solid in the tileset (one-way
  planks, decoration) let light through.

A light inside a shadow caster is hidden by it, all round: keep lights
just outside walls (a torch on a wall: put the light's `offset` a few
pixels in front of it).

### Soft shadows

A shadow has a dark middle, where none of the light reaches, and soft
edges, where part of it does. The bigger the light's `size`, the wider
the soft edges. A `size` of 0 makes sharp shadows, as in old pixel-art
games; a `size` of 8 to 16 makes a lantern's shadows soft.

## Layers the darkness does not cover

A **Layer** item ([layers.md](layers.md)) has a **lit** setting, on by
default. Turn it off and the darkness does not cover that layer: it is
drawn in its own colours, and lights do not change it. Use it for:

- a sky behind a dark level, so it stays bright at dusk;
- lit windows on a house at night;
- glowing signs, stars, the moon;
- a game's own darkness drawn as a picture.

Layers are drawn in their order as always: a dark layer in front of an
unlit one darkens what it covers. So the bright sky can be behind dark
hills, and a lit window in front of a dark house (put the window on a
layer of its own with a higher number than the house).

## In Studio

- **The Toolbox**, Effects: **Spotlight** (a light in a cone pointing
  down), **Sunlight** (a low sun with long shadows), **Shadow Block** (a
  block that stops light), as well as Torch and Darkness.
- **Insert > Shadows** (on the ribbon, next to Light and Darkness) gives
  the selected thing a ShadowCaster, or makes a new one.
- **The Inspector** shows every field above, with the choices for `kind`
  and `shape`.
- **The Scene view** draws the selected light's reach (a circle, or the
  spotlight's cone), how big the light itself is, and for the sun an
  arrow: "sunlight falls this way". A selected shadow caster shows its
  outline in purple: what lights see of it.
- **The Layers window** (View > Layers) has a **Lit** column: untick it
  to keep a layer bright in the dark.
- The Scene view shows lights and shadows while you edit (turn
  **Lighting** off on the View tab to see everything plainly).

## From a script

Lights and shadow casters are components: change them like any other.

```lua
local lamp = World.find("Lamp")
lamp:set("Light", "cone", 40)          -- a narrower beam
lamp:set("Light", "angle", 90)         -- pointing down
Tween.to(lamp, {["Light.angle"] = 180}, 2)   -- sweep it round

local crate = World.find("Crate")
crate:addComponent("ShadowCaster")
crate:set("ShadowCaster", "opacity", 0.5)

Layers.get("Sky"):set("Layer", "lit", false)
```

## Multiplayer

The new Light fields, ShadowCaster and a Layer's `lit` reach every player
(protocol 16): a server script that turns a spotlight or opens a door
(turning its ShadowCaster off) changes it for everyone. Shadows are
worked out on each device from what it sees.

## Where it runs

Both renderers draw lights with shadows the same way: each light is drawn
in a picture of its own with its shadows over it in black, then added to
the light map. The log says "Shadows: drawn ..." the first time a light
with shadows is drawn, and "Layers the darkness does not cover: drawn
..." the first time such a layer is; the phone checks (the Android
emulator and the iPhone simulator) read these lines. A renderer that
cannot make those pictures draws lights without shadows (a spotlight
as a round light) and darkens every layer, as before (the log says
why).

Lights without anything to stop them, spotlights aside, cost what they
did before. A light with shadows costs a picture of its own size each
frame it is drawn.

## Examples

- The **top-down example** is set in the evening: a **Low Sun** in
  Nature casts soft shadows of the walls, the hedge, the trees (circles
  at their trunks) and the rocks (their pictures' outlines) down and to
  the right.
- The **isometric test game**: the trees and rocks cast shadows in the
  hero's lantern and the crystals' glow.
- `tests/data/shadows`, a test scene for the picture checks: a bright
  sky over a dark yard (an unlit layer), lit windows between lit layers,
  a lantern carried round in a loop (soft shadows), a turning spotlight,
  a light in four bands, a low sun, and a wall of tiles, a box, a barrel
  (a circle) and an arrow (its picture, darkened itself) that cast
  shadows.

## Limits

- Shadows are flat: a shadow lies on everything behind its caster, as
  seen from above, including things that would stand taller than it.
  There is no height for lights or for what they fall on.
- Two see-through shadows (opacity under 1) over each other make it
  darker than either; two shadows that stop all of the light do not.
- Soft edges are worked out from the edges of the light, as most 2D
  games do: a good likeness of a big light, not an exact one.
- Proven the same in both renderers on lavapipe (the Linux test
  machines) and, once CI shows it, the macOS and Windows test machines
  and the Android emulator; never on a real phone or graphics chip.
  Their speed on real phones is unmeasured.
- On a layer with its own view (parallax, repeat, drifting), lights and
  shadow casters meet only when they are on the same view.
- Studio's previews other than the Scene and Game views (the shader
  editor's) do not show shadows.
