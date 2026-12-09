# ADR 0070: Soft light and shadows: light shapes, shadow casters and layers the darkness does not cover; shadows as triangles worked out on the processor and drawn the same way by both renderers

- Status: Accepted
- Date: 2026-12-09

## Context

Milestone 45: "Lighting: soft light and shadows: soft lights,
shadow-casting objects, shadows", with Milestone 41's note: layers the
darkness does not cover (a sky or a lit window stays bright). Until now a
Light was a soft round spot added into a light map that multiplies the
world (ADR for Milestone 17, docs/effects.md); nothing stopped light, and
the darkness covered every layer. Both renderers must keep drawing the
same pictures (the `gpu_pictures_*` checks), old projects must look
exactly as before, pixel games must stay sharp, and everything must work
on phones, where the classic renderer (older Android, browsers) has no
custom shaders.

## Decision

- **Light shapes** (new Light fields, all written only when changed, so
  older lights are drawn exactly as before): `kind` `"point"` or
  `"sun"` (from far away, over the whole view, one way), `cone` and
  `angle` (a spotlight; turned and mirrored with its entity),
  `coneSoftness`, `softness` (0 a hard circle, 1 the old fade), `steps`
  (bands for pixel art), `size` (how big the light itself is: soft
  shadow edges; the sun's in degrees), `shadows`, `shadowLength`. A light
  of a softness other than 1 or with steps is drawn from a light picture
  made once on the processor (`lightPicture`, 128 x 128, kept by the
  TextureCache).
- **ShadowCaster** (a new component, Effects): `shape` `"box"`,
  `"circle"`, `"picture"` (the outline of the sprite's picture,
  `pictureOutlines`: alpha 128 or more, straight runs joined, small steps
  smoothed, at most 256 corners, kept per picture and frame) or `"tiles"`
  (a tilemap's solid tiles joined into outlines, `gridOutlines`; slopes as
  triangles; kept by the tiles' contents), `size`, `offset`, `opacity`,
  `height` (times a light's shadowLength), `selfShadow`, `enabled`.
  `render::shadowOutlines` gives the world outlines (Studio draws them).
- **Shadows are triangles worked out on the processor**
  (`engine/render` `Shadows.cpp`), in light-map units: for each caster in
  a light's reach, the edges facing away from the light are chained and
  pushed away from it (to `shadowLength`, else to the edge of the light's
  area): the dark part, in black at the caster's opacity. A light with a
  size gets a soft edge at each end of a chain: a wedge between the rays
  from the two sides of the light, drawn from a penumbra picture (256 x
  256, darkness changing along lines from its point) and cut out of the
  dark part. A spotlight is the dark fan outside its cone, with soft
  sides from the same picture. `selfShadow` darkens the caster's own
  picture (or shape). Everything is cut to the light's area.
- **Drawing it the same way in both renderers.** New `IRenderer2D`
  calls: `drawTriangles(texture, corners, blend)` (classic:
  `SDL_RenderGeometry`; GPU: each triangle as a quad with its last corner
  twice, through the same pipelines and the same arithmetic as other
  quads), and **light cells**: `beginLightCells(size)` (a picture that
  only grows, the same sizes in both renderers, cleared to opaque black),
  in which each light with shadows or a cone is drawn in a cell of its
  own (its light added, then its shadows over it in black), then
  `endLightCells` and `addLightCell(cell, at)` add each cell into the
  light map (add blending, nearest sampling, pixel for pixel). Lights
  with nothing to stop them are drawn as before. FrameRecorder records
  all of it (and swallows drawing for cells the real renderer refused);
  ScaledRenderer and TintedRenderer pass it on.
- **Layers the darkness does not cover**: `Layer::lit` (on by default,
  written only when off). When a scene uses one and the renderer can
  (`canKeepLights`), `renderScene` builds the light map first and keeps
  it (`keepLights`), draws the lit layers before the first unlit one and
  lays the light map over them (`applyLights`), draws unlit layers
  straight, and draws each run of lit layers after an unlit one into a
  see-through picture of its own (`beginLitLayers`: transparent, colours
  come out multiplied by their see-through-ness), multiplies the light
  map in, and lays it over what is drawn with premultiplied blending
  (`endLitLayers`; classic `SDL_BLENDMODE_BLEND_PREMULTIPLIED`, GPU a
  Premultiplied pipeline). Otherwise everything is as before: the light
  map over everything at the end.
- **Scripts, multiplayer, Studio**: the new fields are ordinary
  component fields (`set`, `Tween`, `addComponent("ShadowCaster")`). Light
  fields, ShadowCaster and Layer `lit` replicate: **protocol 16**. Studio:
  Inspector fields with choices; Scene view gizmos for the selected
  light's reach, cone, size and the sun's direction, and the selected
  caster's outline; Insert > Shadows; the Layers window's Lit column; the
  Toolbox's Spotlight, Sunlight and Shadow Block.
- **Logs** for the phone checks: "Shadows: drawn ..." and "Layers the
  darkness does not cover: drawn ..." the first time each happens.

## Consequences

- Shadows and unlit layers look the same in both renderers: the new
  picture check scene (`tests/data/shadows`, ctest
  `gpu_pictures_shadows`, ctest now 46) and the top-down example (an
  evening sun with shadows of walls, trees and rocks) and the isometric
  test game (trees and rocks in the lantern's light) are compared picture
  by picture, and the Android and iOS picture checks run the shadows
  scene and read the log lines. The top-down example is now judged like
  the other lit scenes against OpenGL ES on Android (within one colour
  step: each interface rounds the multiplication its own way).
- The shadow geometry costs processor time per light and caster each
  drawn frame (outlines of pictures and tiles are kept); each light with
  shadows costs a picture of its size. Speed on real phones is
  unmeasured.
- Shadows are flat (no heights): a shadow lies on everything behind its
  caster as seen from above; see-through shadows over each other darken
  more; soft edges are the usual 2D likeness of a big light, not an
  exact one. A light inside a caster is hidden all round.
- On a layer with its own view (parallax, repeat, drift), lights and
  casters meet only on the same view.
- A renderer that cannot make the cells or the see-through pictures draws
  lights without shadows and darkens every layer, as before, with a
  warning in the log.
