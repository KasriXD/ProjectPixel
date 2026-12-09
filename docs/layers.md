# Layers and parallax

Everything a game draws in the world (sprites, tilemaps, avatars,
particles, texts and panels in the world) has a **layer** number. Lower
numbers are drawn first (further back), higher numbers on top. Since
version 0.41.0 a layer can also have a **name and settings of its own**:
it can move slower than the world when the camera moves (**parallax**:
far hills, a sky), drift by itself (clouds), repeat for ever sideways,
be tinted, be hidden, and sort what is on it by height (top-down games).

![The HD platformer at two moments: the hero ran a long way; the hills moved a third as far, the sun hardly at all, and the clouds drifted](images/layers.png)

## Layer numbers

The `layer` field is on the Sprite, Tilemap, Avatar, ParticleEmitter,
Text, Panel, Bar and Button components ([components.md](components.md)).
Things on the same layer are drawn in the order of the tree (Explorer):
the lower one in the list is drawn on top.

| Layer | Typical use |
|---|---|
| -40 | the sky, the sun |
| -30 | far hills or mountains |
| -20 | clouds |
| 0 | the level: ground, characters, things to pick up |
| 20 | things in front of the level: bushes, a fence, rain |

Any whole number from -100000 to 100000 works; leave gaps so you can put
something in between later.

## Layer settings

A layer gets a name and settings from a **Layer item in the Layers
service** (in the Explorer, next to World and Atmosphere). Its name is the
layer's name; its `number` says which layer it is for. A layer without an
item is drawn as before: with the world, in its number's place. Every
setting is a field of the Layer component
([components.md](components.md#layer)), and only fields you change are
saved:

| Setting | What it does |
|---|---|
| **number** | Which layer these settings are for. |
| **parallax** | How far the layer moves with the camera, sideways and up or down. 1: with the world. 0.5: half as far, so it looks far away. 0: not at all; it stays on the screen like a sky. 1.5: further than the world, so it looks close, in front. |
| **anchor** | Where the camera's middle is when the layer looks exactly as you placed it. Set it to where the camera starts (or the middle of the level), and place the layer's pictures around it. |
| **zoomRate** | How much a camera's zoom reaches the layer: 1 fully, 0.5 half as much (a camera at 4x shows it at 2x), 0 not at all (a sky that never grows). |
| **scroll** | World units a second the layer drifts by itself: clouds, fog, a moving starfield. |
| **repeat** | Repeats the layer's pictures every this many world units, sideways and/or up or down, so a short strip of hills or clouds fills any width. 0: once. |
| **visible** | Off hides everything on the layer (and its lights): a roof when the player walks into a house. |
| **tint** | Multiplies the colours of everything on the layer: a blue-grey makes far mountains look further away; a see-through tint fades the layer. |
| **sortByY** | Things lower on the screen are drawn in front of things higher up, for top-down games: walk behind a tree, then in front of it. Tilemaps are sorted by rows of tiles, so a character stands between the rows. |
| **lit** | On (the default): the Atmosphere's darkness covers the layer and lights light it. Off: it keeps its own colours in the dark: a sky at dusk, lit windows at night ([lighting.md](lighting.md#layers-the-darkness-does-not-cover)). |

If two Layer items have the same number, the first one in the tree
counts.

### A parallax background, step by step

1. Put the hills picture on layer -30 (a Sprite with `layer` -30, or a
   Tilemap of hill tiles).
2. In the Explorer, right-click the Layers service and add a **Layer**
   (or click **New Layer** in the Layers window), name it "Far Hills",
   and set its `number` to -30.
3. Set `parallax` to `[0.3, 1]`: the hills move a third as far sideways
   as the world, and with it up and down.
4. Set `anchor` to where the camera starts, so the hills are where you
   placed them at the start.
5. If the level is wider than the hills, set `repeat` to the width of the
   hills picture, `[1024, 0]`. Place the picture between the anchor and
   one repeat to the right of it.

Clouds that drift: their own layer with `parallax` `[0.5, 0.8]`, `scroll`
`[-14, 0]` (14 units a second to the left) and `repeat` `[2100, 0]`.

## Draw order

- **Between layers**: by number, lower first.
- **On one layer**: the order of the tree. In Studio, right-click
  something in the Explorer and use **Order**: **Bring to Front**
  (Ctrl+Shift+]), **Bring Forward** (Ctrl+]), **Send Backward** (Ctrl+[),
  **Send to Back** (Ctrl+Shift+[). These move it among the things next to
  it in the tree (its siblings), and can be undone.
- **By height**: a layer with `sortByY` sorts what is on it by where it
  stands (its position: give a sprite its pivot at its feet), every frame.
  Things at the same height keep the tree's order, tilemap rows first.
- **Screen items** (texts, panels, bars and buttons on the screen) use
  their layer only to order themselves on the screen; layer settings
  (parallax, tint, ...) are for the world.

## In Studio

- **The Layers window** (View > Layers, or the **Layers** button on the
  View tab): every layer in use, front first, with:
  - an **eye** to hide a layer in the Scene view while you edit (the game
    still draws it), and a **lock** so clicks in the Scene view do not
    pick what is on it (a background you do not want to move by mistake);
    **Show and unlock all** undoes both;
  - the layer's **name** (click to select its Layer item and change its
    settings in Properties), or **Name it** for a number without one;
  - how many **things** are on it (click to select them all) and its
    parallax;
  - **New Layer** and **Parallax preview**.
- **Parallax preview** (View > Parallax Preview, the View tab, or the
  checkbox on the Scene view's toolbar): the Scene view shows each layer
  moved by its parallax as you pan, the way the game will look from
  there. Off (the default), everything is shown where it is placed, which
  is easier for building. Clicking, dragging, the box selection and tile
  painting work in both: what you click is what you get. While playing,
  layers always move, drift and repeat.
- **Move to Layer** (right-click in the Explorer): put the selection on a
  layer in use (with its name), or **One Layer Up** / **One Layer Down**.
- **Properties**: a `layer` field shows the layer's name next to its
  number, with a list of the named layers to choose from.

## Scripts

`Layers.get(name or number)` finds a layer's item, `Layers.getAll()` lists
them ([scripting-api.md](scripting-api.md#layers)). Change a layer like any
entity:

```lua
-- The roof disappears while the player is inside the house.
Layers.get("Roof"):set("Layer", "visible", false)

-- Dusk: fade the sky to orange over 3 seconds.
Tween.to(Layers.get("Sky"), {["Layer.tint"] = "#ff9a5c"}, 3)

-- A storm: the clouds rush by.
Layers.get("Clouds"):set("Layer", "scroll", Vec2(-120, 0))
```

Server scripts change layers for everyone (the settings travel to the
players: network protocol 13). Client scripts may change layers too, for
their own device only (a layer only one player sees). Scripts cannot add
or remove a Layer item's Layer component.

## Phones and multiplayer

Layers work the same on phones, with every camera
([cameras](cameras.md)): zoom (and the world zoom on phones), turning,
several cameras (each draws every layer through its own view) and shake.
Parallax is drawn between ticks with [smooth movement](smooth-movement.md),
like the camera. Drifting (`scroll`) is each device's own: it follows the
game's time on that device and stops while the game is paused, so two
players' clouds may be at slightly different places.

## Examples

- **HD platformer** (`testgames/hd-platformer`): the sun far away (it
  hardly moves), the hills at a third of the world's speed and repeating,
  and clouds that drift and repeat.
- **Layers scene** (`tests/data/layers`): a pixel game with tinted,
  repeating far mountains (with a lamp light on them), drifting clouds,
  the ground with a fence sorted by height, a bush in front of everything
  and a hidden layer. It is part of the
  [GPU renderer's picture checks](gpu-renderer.md#picture-checks), on
  computers and phones.

## Limits

- **Layers only change the picture.** Collisions, clicks on things and
  scripts use where things are placed. Keep solid things (ground, walls,
  enemies) on layers without parallax (1, the default), or a player will
  bump into things that are drawn elsewhere.
- Repeat copies are pictures only: Studio picks the original, not its
  copies. A repeating layer draws at most 256 copies at once.
- The Atmosphere's darkness ([lighting](effects.md#lighting)) covers
  every layer unless its **lit** setting is off: then the layer keeps its
  own colours in the dark (a sky, lit windows;
  [lighting.md](lighting.md#layers-the-darkness-does-not-cover)).
- A tint changes the colours of everything on its layer the same way; it
  does not blur or fade with distance.
- Pixel art on a layer with a parallax that is not a whole number moves by
  whole game pixels at its own speed, so a slow layer can step one pixel
  while the world moves several (as in most pixel games). With smooth
  movement it slides smoothly.
