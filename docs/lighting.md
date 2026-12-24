# Lighting: soft light, shadows, normal maps and colour

Dark places come alive with light that has a shape and things that stop
it: a lantern whose light spreads softly round the player, a spotlight
sweeping a yard, a low evening sun, walls, trees and crates that cast
shadows, and a sky or a lit window that stays bright in the dark.
Since version 0.45.0. Since version 0.46.0, light also follows the
**shape of a drawing** (a rock lit from the left is bright on its left
side: [normal maps](#normal-maps)), coloured glass casts **coloured
shadows** ([coloured shadows](#coloured-shadows)), and light can be
drawn finer than the game's pixels ([light detail](#light-detail)).

![Two pictures. Left: the top-down example in the evening: the walls, the hedge, the trees and the rock cast soft shadows down and to the right. Right: a dark yard under a bright sky: a lantern's warm light with soft-edged shadows of the walls and boxes, a light in green bands, a spotlight, and long shadows from a low sun](images/lighting.png)

The basics (making a level dark, a plain round Light, changing the
darkness from a script) are in [effects.md](effects.md#lighting). This
guide is about the rest: the shape of a light, shadows, layers the
darkness does not cover, normal maps, coloured shadows and light detail.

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
| `height` | how high a point light is above what it lights, in world units ([normal maps](#normal-maps)): low lights catch the sides of things, high ones light their tops | 32 |
| `elevation` | for the sun: degrees above the ground ([normal maps](#normal-maps)); 90 is straight above | 45 |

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
| `size` | the box's width and height, or the circle's width (0: the sprite's size, else its colliders as they are) | 0, 0 |
| `offset` | where the shape is, from the entity's position | 0, 0 |
| `opacity` | how much light it stops: 1 all of it, 0.5 half (glass, leaves) | 1 |
| `height` | times a light's `shadowLength`: taller things cast longer shadows | 1 |
| `selfShadow` | its own picture is darkened too (a solid wall seen from the side); off, it is lit where the light reaches it | off |
| `enabled` | whether it casts shadows | on |
| `color` | the colour of light it lets through ([coloured shadows](#coloured-shadows)): black stops all of it | black |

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

## Normal maps

A **normal map** is a second picture, the same size and layout as a
sprite's (or a tileset's), whose colours say which way each pixel faces:
red how much it faces right, green how much it faces up, blue how much it
faces out of the screen. A flat pixel is light blue (128, 128, 255).
With one, lights in a dark scene light the side of a drawing that faces
them and leave the far side dim, so a round rock looks round and a brick
wall shows its bricks when a torch passes.

Give a sprite or tilemap a normal map with its **normalMap** field (in
the Inspector under Sprite or Tilemap). Things without one are lit as
before: evenly. A normal map only matters where it is dark (a Lighting
in Atmosphere); in daylight nothing changes.

![The normal-map test scene at night: brick, stone, grass and water tiles with their bricks and grooves lit from a wandering lantern's side, round rocks bright on the side facing the light and dark on the other, a flat rock without a normal map, and blue glass casting a blue shadow](images/normal-maps.png)

How lights use it:

- A **point light** is `height` world units above the scene: a low light
  (8 to 16) catches the sides of things facing it, a high one (64 or
  more) lights their tops evenly. The default, 32, is a lantern held up.
- **The sun** shines from `elevation` degrees above the ground, from the
  side its light comes from: a low sun (15 to 30) lights only the sides
  facing it, a high one everything.
- A turned or mirrored sprite turns its normal map with it, so a rock
  turned upside down is still lit from the side the light is on.
- Animated sprites: the normal map is a sheet laid out like the
  picture's, each frame where the picture's frame is.

### Making a normal map

You can draw one in a drawing program, or let Studio guess one:
right-click a picture in **Assets** and choose **Make Normal Map...**, or
press **Make Normal Map...** under a sprite or tilemap in the Inspector.
The **Normal Map** window shows the map and the picture lit by a light
that follows the mouse, with:

- **Strength**: how steep the slopes are.
- **Rounded edges**: picture pixels the outline rounds off over (a rock,
  a coin); 0 keeps it flat to its edge.
- **Bumps**: how much light parts stand out from dark ones (bricks,
  scales, bark). **Dark parts stand out** turns that round (grooves).
- **Smoothing**: softens the guessed shape of busy pictures.
- **Tiles** (for a tileset, ticked by itself for a tilemap): each tile
  on its own, its edges joining the opposite ones, so ground tiles laid
  side by side show no seams.

**Make** saves it next to the picture as `name_normal.png` (with the
picture's look and detail) and gives it to the sprite or tilemap you
opened it from; **Make Again** with other settings replaces that file.
The same picture and settings always make the same map. From the
command line: `px-headless --make-normal-map rock.png --output
rock_normal.png [--strength 2] [--bevel 4] [--bumps 0.5] [--invert]
[--smoothing 0] [--tiles 16x16]`.

## Coloured shadows

A ShadowCaster's **color** is the colour of light it lets through:
black (the default) stops all of it, as before; blue glass lets blue
light through and stops red and green, so a white lamp behind it casts a
blue shadow. Its `opacity` says how much it changes the light: 1 all the
way to its colour, 0.5 halfway. Use it for stained glass, coloured
bottles, leaves (dark green, opacity 0.6), water.

## Light detail

The darkness and lights are drawn into a light picture with one pixel a
game pixel. **Lighting**'s **detail** (1 to 4) draws it finer: 2 is two
by two light pixels a game pixel, so light edges, spotlights' sides and
soft shadows are smooth even in a pixel-art game, on screens with more
pixels than the game. It is never finer than the screen shows (a game
shown at 2x on a phone gets at most 2), nor more than 4096 light pixels
across. Pixel-art games that want chunky light keep 1 (the default).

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
- **Make Normal Map...** in a picture's menu in Assets, and under Sprite
  and Tilemap in the Inspector, opens the **Normal Map** window
  ([making a normal map](#making-a-normal-map)).
- The Inspector shows `normalMap` (Sprite, Tilemap), `height` and
  `elevation` (Light), `color` (ShadowCaster) and `detail` (Lighting).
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

local rock = World.find("Rock")
rock:set("Sprite", "normalMap", "Rock normal map")   -- by its asset name
lamp:set("Light", "height", 12)        -- low: lights the rock's side
crate:set("ShadowCaster", "color", "#3060ffff")      -- blue glass
```

## Multiplayer

The new Light fields, ShadowCaster and a Layer's `lit` reach every player
(protocol 16), and so do normal maps, light heights, light detail and
shadow colours (protocol 17): a server script that turns a spotlight or opens a door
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

**Normal maps**: when something on the screen has one, the world is
drawn once more into a "normal picture" (each thing's normal map, or
black where it has none), and every light is drawn in a picture of its
own and multiplied by how much each pixel faces it. The GPU renderer
works that out on the graphics chip (the log says "Normal maps: shaded
on the graphics chip"); the classic renderer reads the normal picture
back once a frame and works it out on the processor ("Normal maps:
shaded on the processor ..."), with the same arithmetic, so both make
the same picture. Only the parts of a light that fall on normal-mapped
things are shaded (elsewhere a light is drawn as before). Both phone
checks read these lines; on the Android emulator, whose graphics chip is
a program, the normal-map scene shades only its last frame (the one
compared), as the computer picture checks do. A scene shades at
most about a million light pixels a frame on phones and in browsers
(eight million on computers); lights past that are lit evenly, the same
on both renderers.

**Light detail** costs a light picture `detail` x `detail` times as
large.

## Examples

- The **top-down example** is set in the evening: a **Low Sun** in
  Nature casts soft shadows of the walls, the hedge, the trees (circles
  at their trunks) and the rocks (their pictures' outlines) down and to
  the right.
- The **isometric test game**: the trees and rocks cast shadows in the
  hero's lantern and the crystals' glow.
- The **top-down example**'s rocks and trees have normal maps made by
  Studio: in the low sun their sunny sides are brighter.
- The **isometric test game**: its rocks and crystals have normal maps,
  lit by the hero's lantern from the side it is on; its light detail is 2.
- `tests/data/normals`, a test scene for the picture checks: a dark
  room of bumpy tiles with normal maps (tiles), rocks and a turning
  coin (turned and mirrored normal maps), a lantern moving round them,
  a low sun, blue and red glass casting coloured shadows, and light
  detail 2.
- `tests/data/shadows`, a test scene for the picture checks: a bright
  sky over a dark yard (an unlit layer), lit windows between lit layers,
  a lantern carried round in a loop (soft shadows), a turning spotlight,
  a light in four bands, a low sun, and a wall of tiles, a box, a barrel
  (a circle) and an arrow (its picture, darkened itself) that cast
  shadows.

## Limits

- Shadows are flat: a shadow lies on everything behind its caster, as
  seen from above, including things that would stand taller than it.
  A light's `height` is used by normal maps only, not by shadows.
- Normal maps light each pixel by the way it faces only: a pixel does
  not shade the ones behind it (no self-shadowing of bumps), and there
  is no shine (specular light). Things on layers the darkness does not
  cover ignore them. Particles and texts are lit evenly.
- A normal map made by Studio is a guess from the picture's outline and
  its light and dark parts; drawn ones look better for detailed art.
- A sprite turned by an angle that is not a quarter turn has its normal
  map turned by the nearest whole degree, worked out on the processor
  and kept (a slowly turning sprite makes one a degree).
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
