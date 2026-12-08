# ADR 0065: Cameras 2.0: one Camera component with zoom, turning, areas, shake and follow settings

- Status: Accepted
- Date: 2026-12-08

## Context

Milestone 40: "Cameras 2.0: zoom, rotation, several cameras, shake, follow
settings." The test games added three needs: the HD platformer shows its
whole 1280 x 720 world even on the smallest phone (no zoom per screen
size), its camera has no look-ahead (Milestone 34), and the isometric
island has no tilemap, so its camera, which could only stay inside
tilemaps, showed the sea past the edges (Milestone 35).

Before: one camera was used (the first in the scene), with `follow`,
`zoom` and `clampToBounds`; it snapped onto its target every tick; nothing
could turn the view, draw it in part of the screen or shake it. Both
renderers must keep drawing the same pictures (ADR 0061 to 0064), pixel
games must not change, and old scene files must stay byte-identical.

## Decision

- **Everything is a field of the existing Camera component**: `rotation`,
  `offset`, `deadZone`, `smoothing`, `lookAhead`, `bounds`, `enabled`,
  `order`, `area`, `background`, `border`, `borderWidth`; runtime state
  (`position`, look-ahead, shake) is not saved. A new field flag,
  `kFieldWrittenIfChanged` (with `ComponentInfo::defaults()`), writes these
  only when they differ from the default, so existing files are unchanged.
  Scripts change them with `entity:set` like any field; the API adds only
  `Camera.main()`, `Camera.getAll()` and `Camera.shake()`. No separate
  "camera rig" or follow component: one place to look, one thing to
  replicate.
- **Following is drawing, not game state.** `runtime::updateCameras` runs
  each tick (and on clients each picture) from a `CameraStep` (bounds,
  screen size, world zoom, dt, game time): offset, a dead zone box,
  exponential smoothing (`1 - exp(-dt / smoothing)`, the same at any tick
  rate), look-ahead that turns over about half a second, then the clamp to
  the camera's own bounds or the tilemaps', using its area, zoom and turn.
- **Several cameras**: every enabled camera is drawn by `order` in its
  `area` (parts of the screen, rounded to whole game pixels).
  `IRenderer2D::setClip` limits drawing to an area: SDL's clip rectangle
  in the classic renderer; in the GPU renderer the same pixel arithmetic as
  SDL's (viewport offset, floor of the start, ceiling of the size, inside
  the target), recorded by `FrameRecorder` and scaled by `ScaledRenderer`.
  A full-screen single camera never clips, so existing games draw exactly
  the same calls as before. Lights are worked out per camera. The screen
  (HUD) is drawn once, after all views. The main camera is the first
  enabled one in the scene.
- **Turning** happens in `Camera2D` (around the view's middle) and in what
  is drawn: sprites, avatars and tiles turn (each tile around its own
  middle, not snapped, so tiles still meet), particles become small turned
  sprites, texts and world panels stay upright at turned places (readable),
  the visible world is the box around the turned view. No render-target
  rotation of a whole picture: drawing stays one pass, the same in both
  renderers, and pixel art keeps its own sampling.
- **Shake from the game's time**: `scene::shakeCamera` stores strength,
  length and start time; the wobble and a small turn are a fixed function
  of the time left, fading out (fade squared). The same time gives the
  same shake on the server, on clients and in tests; a weaker shake during
  a stronger one is ignored. The player's menu has Screen shake On / Less
  / Off (a factor applied when drawing).
- **World zoom per kind of screen**: `settings.display.worldZoom {phones,
  tablets}` (0.5 to 4) multiplies every camera's zoom on that kind of
  screen, as `screenScale` (ADR 0055) does for screen items. The player
  logs "Cameras: the world at N x its zoom on a K screen".
- **Network**: the Camera's settings and shake replicate (protocol 12);
  position is worked out on each device. A camera following a player's
  character (or nothing) follows the device's own character.
- **Studio** shows every camera's view in the Scene view (turned, zoomed,
  in its area), the selected one's dead zone and bounds, the world-zoom
  settings, and previews phones with their world zoom.

## Consequences

- Creators get minimaps, split screens, radars, tilted and shaking views
  and platformer-style follows without scripts, and games readable on
  phones. The HD platformer, shooter and isometric test games use them; a
  new picture-check scene (`tests/data/camera-views`) checks turned,
  zoomed, shaking views with a minimap and lights in both renderers, on
  computers and on the emulated Android phone.
- Each camera draws the world again: two views cost about twice the
  drawing. A shared world pass for several cameras is left for later.
- A pixel game at an in-between zoom (1.5) can put a screen pixel's middle
  exactly on the edge between two picture pixels; the two renderers may
  break that tie differently (a row or column of pixels). The picture
  checks avoid frames where that happens unturned; under a turned camera
  single tie pixels still happen (1 on Metal, 1 between SDL's Vulkan
  renderer and ours on the Android emulator), so the camera scene allows
  up to 8 differing pixels off Vulkan on computers and on the phones.
- SDL's software renderer leaves thin gaps between turned tiles (it turns
  each picture on its own); only tests and computers without graphics
  acceleration use it.
- Texts in the world do not turn with a turned camera, and the collision
  overlay is not cut to a camera's area: deliberate simplifications,
  documented.
- Not yet tried on a real phone.
