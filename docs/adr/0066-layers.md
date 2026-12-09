# ADR 0066: Layers and parallax: Layer items in a Layers service, each layer drawn through its own view

- Status: Accepted
- Date: 2026-12-08

## Context

Milestone 41: "Layers and parallax: drawing layers, parallax backgrounds,
draw-order control, with Studio tools." The test games added one need:
the HD platformer's hills, sun and clouds were plain sprites in the world,
moving with it, and its clouds drifted by a visual script that moved their
Transforms (Milestone 34).

Before: every drawable (Sprite, Tilemap, Avatar, ParticleEmitter, Text,
Panel, Bar, Button) had an `int layer`; things were drawn by layer, then
in the order of the tree. A layer had no name and no settings, and Studio
had no way to change the order within a layer but dragging in the
Explorer. Both renderers must keep drawing the same pictures (ADR 0061 to
0065), every camera of Milestone 40 (zoom, turning, several cameras,
shake, the world zoom on phones) must work, the picture must blend between
ticks (ADR 0064), pixel games must not change, and old scene files must
stay byte-identical.

## Decision

- **Layer numbers stay**; a layer gets a name and settings from a **Layer
  item** (an entity with only a `Layer` component, its name the layer's
  name) in a new **Layers service** (the twelfth service, id 12, kind
  `layers`, after Atmosphere). Fields: `number`, `parallax`, `anchor`,
  `zoomRate`, `scroll`, `repeat`, `visible`, `tint`, `sortByY`; all but
  `number` written only when changed (`kFieldWrittenIfChanged`). The first
  item with a number counts. A layer without an item is drawn exactly as
  before. No per-sprite parallax field: a layer is the unit people think
  in ("the far hills"), one place to change it, one thing to replicate.
  The loader adds the missing service, so old files load unchanged.
- **Each layer is drawn through its own view** (`scene::layerView`):
  centre = anchor + (camera centre - anchor) x parallax - scroll x time,
  zoom = camera zoom ^ zoomRate. A parallax of exactly 1 keeps the
  camera's own centre (no rounding through the anchor), so a layer that
  only has a name, a tint or sorting draws exactly the same calls. The
  view inherits the camera's turn, area and shake (shake moves the centre,
  so it is scaled by parallax), and each camera draws every layer through
  its own view. `TickBlend` blends the camera, so layers blend with it.
  Nothing moves in the scene: parallax is a drawing transform only.
- **Repeat** draws the layer again at offsets of `repeat`
  (`scene::layerCopies`: the copies that touch the visible box, one more
  on each side, at most 256), each copy through the layer's view moved by
  the offset. **Tint** wraps the renderer in a `TintedRenderer` that
  multiplies colours ((a x b + 127) / 255; white is skipped, so untinted
  layers are unchanged). **Hidden** layers (`visible` false, or Studio's
  eye) are skipped with their lights.
- **Sort by height** (`sortByY`): what is on the layer is drawn by its
  position's y; tilemaps are split into rows, keyed by each row's bottom,
  so a character stands between rows of trees. The sort is stable (tree
  order, tilemap rows first, on ties).
- **Lights** follow the layer of their entity's drawable (and its copies);
  a light on its own is in the plain world. The darkness still covers
  every layer; a per-layer "unlit" setting is left to Milestone 45
  (lighting 2.0), noted there.
- **Drifting is each device's own**: `scroll` uses the drawing time the
  player already keeps for effects (stopped while paused, exact in
  `--frames` runs), not the network tick, so it needs nothing sent.
- **Network and scripts**: Layer items replicate like other components
  (protocol 13). `Layers.get(name or number)` and `Layers.getAll()` find
  them; `entity:set` and tweens (`"Layer.tint"`) change them; client
  scripts may change Layers items for their own device. Scripts cannot add
  or remove a Layer component.
- **Studio**: a Layers window (every layer in use: eye, lock, name,
  "Name it", things on it, parallax, New Layer); a parallax preview in the
  Scene view (off by default, so building stays where things are placed;
  always on while playing), with clicks, drags, the box selection and tile
  painting mapped through the layer's view (`editor::LayerViews`) so what
  you click is what you see; Order (bring to front, forward, backward, to
  back, Ctrl+(Shift+)] and [) and Move to Layer (layers in use, one up or
  down) in the Explorer; the Inspector's `layer` field shows layer names.

## Consequences

- Creators get parallax backgrounds, endless scrolling skies and clouds,
  tinted distance, roofs that hide and top-down sorting without scripts.
  The HD platformer's sun, hills and clouds use layers (its drift script is
  gone); a new picture-check scene (`tests/data/layers`, a pixel game:
  tinted repeating mountains with a light, drifting clouds, a fence sorted
  by height, a layer in front, a hidden layer) is exact in both renderers,
  on computers and on the emulated Android phone.
- Collisions, clicks and scripts use where things are placed, not where a
  parallax layer draws them: solid things belong on layers without
  parallax (documented).
- Repeat copies are pictures only (Studio picks the original). A repeating
  layer costs one drawing pass per copy on screen.
- Drifting layers can be at slightly different places on two players'
  screens (each device's own time), which is fine for decoration.
- Pixel art on a slow layer steps by whole game pixels at its own speed.
- Not yet tried on a real phone.
