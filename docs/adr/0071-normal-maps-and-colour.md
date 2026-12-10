# ADR 0071: Lighting: normal maps, coloured shadows and light detail; a normal picture shaded by one program on the graphics chip or the processor

- Status: Accepted
- Date: 2026-12-10

## Context

Milestone 46: "Lighting: normal maps and colour: lighting that follows the
shape of a drawing, coloured light at high resolution". After Milestone 45
lights have shapes and shadows (ADR 0070), but a lit sprite is lit evenly:
a round rock looks flat whichever side the lantern is on. Shadows are
black; the light map has one pixel a game pixel, so in a game shown at 3x
on a phone the edges of lights are blocky even in a smooth game. Both
renderers must keep drawing the same pictures (the `gpu_pictures_*`
checks), old projects must look exactly as before, pixel games stay
first-class, and everything must work on phones, where the classic
renderer (older Android, browsers) has no custom shaders.

## Decision

- **Normal maps**: `Sprite.normalMap` and `Tilemap.normalMap`, a texture
  laid out as the picture (a sheet as the picture's sheet), the usual
  colours (red right, green up, blue out; flat is 128, 128, 255). Both are
  written only when set, so old projects stay byte-identical.
- **The normal picture**: when something drawn has a normal map and the
  scene is dark, `lightScene` asks the renderer for a normal picture
  (`beginNormals`, light-map sized) and draws the lit layers again into
  it through a `NormalsRenderer` wrapper: sprites and tiles with a normal
  map in its colours (white tint, their alpha), everything else black
  (blue under a quarter means "no normal map": lit fully), Add and
  Multiply sprites skipped. A turned or mirrored sprite's normal map has
  its colours turned on the processor (`turnNormals`, by the nearest whole
  degree, exact for quarter turns), kept by the TextureCache like a
  material; tiles under a turned camera the same way through `tiles(...,
  normalTurn)`. The same bytes go to both renderers.
- **Shading**: with a normal picture, every light is drawn in a light
  cell (ADR 0070), then `shadeLightCell` multiplies the cell by how much
  each pixel faces the light: a built-in program in the shading language
  (`normalShadeProgram`, ADR 0068): `dot(n, towards) / (|n| |towards|)`,
  towards the light `height` world units above the scene (point lights)
  or from `elevation` degrees (the sun). The GPU renderer bakes it with
  material.frag.glsl into a pooled picture and multiplies the cell; the
  classic renderer reads the normal picture back once a frame and runs
  the same program with `shading::bake` on the processor (the M43
  machine, the same arithmetic step by step), into a streaming texture
  drawn with SDL's multiply blend. A per-scene budget of shaded light
  pixels (1M on phones and browsers, 8M elsewhere) is decided in
  `lightScene`, so both renderers shade the same lights. Logs: "Normal
  maps: shaded on the graphics chip" / "... on the processor".
- **Light heights**: `Light.height` (world units, 32) and
  `Light.elevation` (degrees, 45), used by normal maps only.
- **Coloured shadows**: `ShadowCaster.color` (black by default: the exact
  old triangles). Another colour puts its triangles in their own lists
  (`tintedSolid`, `tintedSoft`), drawn with multiply into the light's
  cell: corners `(1 - op) + op * colour`, soft edges from a picture whose
  colour is its alpha, so they fade to white.
- **Light detail**: `Lighting.detail` 1 to 4, light-map pixels a game
  pixel, at most the screen's own pixels (`SceneRenderOptions::
  screenPixels`, rounded up; the player and Studio's game view set it) and
  4096 a side. Lights and shadows are drawn through `detailedCamera`
  (zoom, viewport, offset times detail); `beginLights(size, ambient,
  detail)` makes the map `ceil(size * detail)` and `applyLights` reads it
  back over the game's size. Detail 1 is the old map.
- The frame recorder records the detail, the normal picture and the
  shading (a replay drops them with the rest of the lighting when the
  target cannot light); the scaled and tinted renderers pass them on.
- **Protocol 17**: the new fields replicate.
- **Studio**: the **Normal Map** window (Assets > Make Normal Map...,
  Inspector under Sprite and Tilemap): `assets::makeNormalMap` guesses a
  map from a picture (its outline rounded off over `bevel` pixels, light
  parts standing out by `bumps`, `strength`, `smoothing`, `invert`, and
  `tiles` W x H: each tile on its own, edges wrapping, so tiles show no
  seams), previewed lit by a light that follows the mouse; Make saves
  `name_normal.png` next to the picture (its look and detail) and gives
  it to the sprite or tilemap, one undo step; Make Again rewrites it.
  `px-headless --make-normal-map` does the same from the command line
  (the test game generator uses it).

## Consequences

- A rock is bright on the lantern's side; a brick wall shows its bricks;
  glass casts its colour; light edges are smooth in a pixel game shown at
  2x or more if the creator asks for detail.
- Everything without a normal map, without a shadow colour and at detail
  1 is drawn exactly as before (the earlier picture checks are unchanged
  but for the examples that now use the features).
- A scene with normal maps costs a second drawing of the lit layers, a
  light-map-sized picture, a cell per light and, on the classic renderer,
  a read-back and the program on the processor for each lit pixel each
  drawn frame (bounded by the budget). Unmeasured on real phones.
  On software graphics (lavapipe) the shading was most of a frame's time
  (a quarter of a second in the normals scene), so the picture checks
  shade by normals on the frame they keep only, like screen effects
  (`px-player --effects-on-last-frame`): the shading keeps nothing from
  one frame to the next.
- No specular light, no self-shadowing of bumps, no normal maps for
  particles and texts; turned sprites at other than quarter turns use
  normal colours turned on the processor by whole degrees.
- Proven equal in both renderers on lavapipe; the macOS, Windows and
  Android runs are CI's; never on a real graphics chip.
