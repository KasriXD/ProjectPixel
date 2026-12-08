# ADR 0064: Smooth movement: a movement setting, drawing between ticks, pixel-art sampling in both renderers

- Status: Accepted
- Date: 2026-12-08

## Context

Milestone 39: "Smooth movement: positions between pixels, smooth rotation
and scaling, multiplayer smoothing at that precision." The test games
(Milestone 34) found that the camera always snapped to whole game pixels,
so the HD platformer moved in steps. Milestone 38 placed everything on
whole screen pixels in the Smooth look (`Camera2D::snap`); what was left:

- The game runs in fixed ticks (60 a second) and is drawn as it was at the
  last tick. A screen showing more pictures a second than that (90, 120 and
  144 Hz phones and monitors), or a frame that comes between two ticks,
  shows the same places twice and then a jump: stutter. `FixedStepClock`
  already knew how far the time was between two ticks (`alpha()`), unused.
- Pixel-art pictures are sampled nearest. Turned, grown by an odd amount
  or shown at a phone's in-between scale (2.07 screen pixels a game pixel),
  some picture pixels become 2 screen pixels wide and some 3, and turning
  edges crawl. Smooth sampling would blur pixel art.
- Online, other players were already drawn between snapshots with full
  float positions, but turns blended the long way round (350 to 10 degrees
  went through 180) and sizes that flip sign squashed through zero. The own
  character was drawn where its prediction was at the last tick.
- Both renderers must keep drawing the same pictures (ADR 0061 to 0063),
  and pixel games must not change.

## Decision

1. **A movement setting beside the look**: `settings.display.movement`,
   `"pixel"` or `"smooth"`, optional; unset, it follows the look
   (`DisplaySettings::movementOrLook()`), so every existing game moves as
   before. Written only when it differs from what the look gives. Studio:
   Project Settings > Display > Movement. The player: `--movement
   pixel|smooth` (passed on by the launcher, taken by the Android app) and
   a log line "Movement: smooth (...)" / "Movement: pixel (...)" that the
   phone checks read. The "Look: ..." line no longer talks about movement.
2. **Smooth movement is drawing only**, three parts:
   - placed on whole screen pixels (`Camera2D::snap` = the game's scale), as
     the Smooth look did in 0.38.0;
   - **between ticks**: `runtime::TickBlend` remembers every Transform and
     camera position before the last tick of a frame; a picture moves them
     the clock's `alpha()` of the way from there to now
     (`blendTransforms`: positions straight, turns the short way round with
     `lerpAngle`, a scale that flips sign switches halfway, a move of more
     than 64 units shown at once), draws, and puts every value back
     exactly. Entities made since are drawn where they are; another scene
     or a restart is drawn as it is (`forget`). Scripts, physics and the
     network never see a blended value. Test runs (`--frames`) use the tick
     itself (alpha 1), so they stay deterministic; a paused game keeps the
     last alpha. In Studio's play mode the same blend is applied only
     around drawing the scene (never while panels can edit it);
   - **pixel-art sampling** for pixel-art (nearest) sprites and avatars:
     `Camera2D::smoothPixelArt` sets `SpriteDraw::smoothPixels` (recorded by
     the frame recorder). The classic renderer uses SDL 3.4's
     `SDL_SCALEMODE_PIXELART`; the GPU renderer has a third shader,
     `pixelart.frag.glsl`, with SDL's `GetPixelArtUV` arithmetic in the same
     order, the picture size pushed as a fragment uniform as SDL works it
     out, the smooth sampler and `textureGrad`, in four more pipelines;
     draws are batched by sampling. Tiles stay nearest (mixing would take
     colour from the next tile of the tileset).
3. **Online**: `blendTransforms` replaces the replica's own blend (turns
   and flips fixed for everything replicated). `GameClient::updateView(now,
   tickProgress)` draws the own character between its last two predicted
   ticks; a reconciliation moves the earlier place by the same correction
   as the current one, so nothing jumps (a correction over 64 units resets
   it). With pixel movement the progress is 1: as before. No message
   changes (protocol 11).
4. **Studio**: with smooth movement the game view is drawn at the panel's
   own pixels (up to 4 a game pixel) through a `ScaledRenderer` (which now
   passes lights on, scaled), with `snap` and pixel-art sampling, so play
   mode and the phone previews show what players see.
5. **Checks**: unit tests (`lerpAngle`, `blendTransforms`, `TickBlend`,
   the setting, pixel-art flags through the scene renderer and the frame
   recorder, the replica's turn and flip, the own character between
   ticks online); a new picture check scene, `tests/data/turning-pixels`
   (made by `tools/generate_test_games.py`: pixel-art sprites turned, grown
   1.37 times and sliding by 13/60 of a pixel a tick, letterboxed), in
   `gpu_pictures_turning-pixels` and in both phone picture checks; Studio's
   smoke test plays the example with smooth movement for a few frames.
6. **The example**: the rotating shooter test game moves smoothly.

## Consequences

- Pixel games are unchanged unless their creator chooses Smooth movement:
  the same snapping, sampling and drawing at the tick.
- Pictures are drawn up to one tick (1/60 s) behind the game with smooth
  movement (the usual price of drawing between ticks). Input is still read
  every tick.
- Pixel-art sampling reads neighbouring picture pixels: at the edge of a
  frame in a sprite sheet with no space between frames, a turned or oddly
  sized sprite can mix in a pixel of the next frame (frames padded by the
  atlas, Milestone 58, will fix it; until then a transparent pixel around
  each frame does).
- Only Transforms and camera positions are blended; animation frames,
  colours, particles and text change on ticks. Tweens and physics bodies
  move through Transforms, so they are blended too.
- The turning pixel art is equal in both renderers on lavapipe at every
  scale checked, the in-between ones included; it has not run on a real
  phone, a real graphics chip or a 120 Hz screen.
