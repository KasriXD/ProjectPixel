# Cameras

A **Camera** decides what part of the world players see. Since version
0.40.0 a camera can zoom, turn, follow in several ways, stay inside bounds
of its own and shake, and a game can have **several cameras** at once: a
minimap in a corner, a radar, a picture-in-picture or a split screen.

![A turned, zoomed camera following the arrow with a minimap in the corner (left); the rotating shooter's radar (right)](images/cameras.png)

Everything here is a field of the Camera component
([components.md](components.md#camera)): set it in Studio's Inspector, in
the scene file or from a script with `entity:set("Camera", "zoom", 2)`.
Only fields you change are saved, so older games stay exactly as they were.

## Zoom and turning

- **zoom**: 2 shows the world twice as large (half as much of it), 0.5
  twice as much. Pixel games stay crisp at whole zooms (2, 3); in-between
  zooms (1.5) make some pixels a screen pixel wider than others.
- **rotation**: degrees the camera is turned clockwise; the world turns the
  other way around the middle of the view. Sprites, tiles, avatars and
  particles turn with the world; texts and panels in the world stay upright
  at their turned places (so they stay readable); the screen (the HUD) never
  turns. Tiles are turned each around its own middle so they still meet
  exactly.

Turn a camera from a script to tilt the view on a big hit, a ship rolling
or a dream sequence:

```lua
Camera.main():set("Camera", "rotation", 10)
```

## Following

A camera with **follow** set to an entity keeps it in view; without it, the
camera stays where its own entity is. How it follows:

| Field | What it does |
|---|---|
| `offset` | Where the view's middle is from the followed entity (world units): `[0, -40]` shows more above a platformer's hero. |
| `deadZone` | A box (width, height) around the middle where the entity can move without the view moving: small hops and steps do not shake the view. |
| `smoothing` | Seconds the view takes to catch up (about two thirds of the way in that time); 0 snaps at once. 0.1 to 0.3 feels soft. |
| `lookAhead` | How far (x, y) the view goes ahead of the way the entity moves, so players see what is coming. It turns to the other side over about half a second when the entity turns back, and stays ahead while it stands still. |

Following is part of drawing, not of the game: physics, scripts and
multiplayer do not depend on where the camera is.

## Bounds

With **clampToBounds** on (the default), the view stays inside the
level: the tilemaps' area, or the camera's own **bounds** (x, y, width,
height in world units) when it has them. Bounds of its own are for worlds
without tilemaps (the isometric test game's island is made of sprites) or
to keep the view out of a part of the level. A view larger than the bounds
is centred on them. The bounds take the camera's zoom, turn and area into
account. Studio shows a selected camera's bounds and dead zone in the
Scene view.

## Several cameras

Every enabled camera is drawn, each in its **area** of the screen, given as
parts of it: `[0, 0, 1, 1]` is all of it (the default), `[0.75, 0.05, 0.2,
0.2]` a small view at the top right, `[0, 0, 0.5, 1]` and `[0.5, 0, 0.5,
1]` a split screen. Areas are rounded to whole game pixels, so views side
by side meet exactly.

- **order**: higher cameras are drawn on top of lower ones (cameras with
  the same order: in the scene's order).
- **background**: a colour filled behind the view in its area first
  (see-through: the cameras below show where the world has nothing).
- **border** and **borderWidth**: a frame around the view, inside its area.
- **enabled**: a camera that is off is not drawn. Switch views by turning
  one on and the others off.

The **main camera** is the first enabled camera in the scene: the HUD's
world positions, sounds (they are heard from it) and touch aiming use it.
The game's screen items (texts, panels, bars, buttons on the screen) are
drawn once, over all the views.

A minimap: a second camera with a small zoom, an area in a corner, a higher
order, a background and a border, following the hero:

```json
"Camera": {"follow": "<the hero's id>", "zoom": 0.18, "order": 1,
           "area": [0.82, 0.14, 0.16, 0.28], "background": "#0c1220",
           "border": "#9fe8ff", "borderWidth": 2}
```

Each view draws the whole world again, so every camera costs about as much
as the first one to draw; keep minimaps few on phones.

## Shake

Scripts shake the view with `Camera.shake(strength, seconds, camera)`:
`strength` is how far the view moves (world units), `seconds` how long
(0.4 when left out); it shakes every enabled camera, or only the camera
given. The shake fades out, and turns the view a little too. A weaker
shake while a stronger one is still going is not noticed.

```lua
Camera.shake(6, 0.35) -- an explosion
```

A shake is worked out from the game's own time, so it is the same on every
device and in every test run. In multiplayer a shake from a server script
shakes every player's view; from a client script only that player's.
Players can make shakes weaker or turn them off: the player's menu has
**SCREEN SHAKE: ON / LESS / OFF** (for people who feel sick from moving
views; [input-devices.md](input-devices.md#settings)).

## Phones

A game made for a computer screen can be hard to read on a phone: the HD
platformer shows 1280 x 720 of its world, and on a small phone everything
is tiny. **World zoom on phones** and **on tablets** (Studio: File >
Project Settings > Display; in `project.json`, `settings.display.worldZoom
{phones, tablets}`, from 0.5 to 4, [project format](project-format.md))
multiply every camera's zoom on that kind of screen: 1.5 shows the world
1.5 times closer, so less of the level fits and everything is larger.
Computers always show the cameras' own zoom. The player says what it
chose when a game starts (the phone checks read this line):

```
Cameras: the world at 1.50x its zoom on a phone screen
```

The game's screen items have their own setting for phones
([game-ui.md](game-ui.md#phones-and-tablets)); the player's own text sizes
itself ([input-devices.md](input-devices.md#text-size)).

## Smooth movement

With [smooth movement](smooth-movement.md), a camera's place, zoom and
turn are drawn between ticks too (a turn goes the short way round), and
pixel art seen through a turned or zoomed camera keeps sharp pixels.

## In Studio

- **Inspector**: every camera setting, with a description of each.
- **Scene view**: every camera's view (where it starts, or where it is
  while playing), turned and sized by its zoom and area, labelled "camera
  view", "camera view 2" and so on ("(off)" when disabled); the selected
  camera's dead zone and bounds.
- **Project Settings > Display**: World zoom on phones and tablets.
- **Phone and tablet previews** while playing show the world zoom of that
  kind of screen ([studio.md](studio.md#phone-and-tablet-previews)), and
  every camera in its area.

## Examples

- **HD platformer** (`testgames/hd-platformer`): look-ahead, a dead zone,
  smoothing, and the world 1.5 times closer on phones.
- **Rotating shooter** (`testgames/shooter`): a radar (a second camera in
  the top-right corner) and a shake when a drone explodes.
- **Isometric island** (`testgames/isometric`): bounds of its own, around
  the island.
- **Camera views** (`tests/data/camera-views`): a turned, zoomed, shaking
  camera that follows with look-ahead, and a minimap with a border, with
  lights. It is part of the
  [GPU renderer's picture checks](gpu-renderer.md#picture-checks), on
  computers and phones.

Layers can move slower or faster than the world under every camera
(parallax backgrounds): see [layers](layers.md).

## Limits

- Each camera draws the world again: two cameras cost about twice the
  drawing.
- Texts and panels in the world stay upright under a turned camera
  (deliberately, to stay readable), and the collision overlay (F3) is
  drawn turned but not cut to a camera's area.
- A pixel game at an in-between zoom (1.5) can have screen pixels whose
  middle falls exactly on the edge between two picture pixels; there the
  GPU renderer and the classic renderer may pick different ones (one row
  or column of pixels; seen in 12 of 518400 pixels in a test). Even under
  a turned camera such ties happen (1 pixel seen on a Mac and 1 on the
  Android emulator), so the picture checks allow up to 8 of them there.
- SDL's software renderer (only used where a computer has no graphics
  acceleration, and in some tests) draws turned tiles with thin gaps
  between them; the GPU and classic renderers on Vulkan, Direct3D, Metal
  and OpenGL do not.
- Not yet tried on a real phone.
- Cameras can make a split screen for two characters, but two players on
  one device (two gamepads, or two people at one keyboard) come with
  Milestone 110 (Split screen).
