# Smooth movement

How things move on the screen is a choice of its own, beside the game's
[look](high-resolution.md):

- **Pixel movement**: everything moves, turns and grows by whole **game**
  pixels. On a game scaled 3x, a walking character steps 3 screen pixels at
  a time, the classic pixel-art way. This is how every pixel-art game moved
  before version 0.39.0, and it is still what a Pixel-look game does unless
  you choose otherwise.
- **Smooth movement** (new in version 0.39.0): things move by the
  **screen's own** pixels, between the game's ticks too, and pixel art
  stays sharp while it turns or grows. A character walking at 1.5 game
  pixels a tick glides instead of stepping 1, 2, 1, 2; a spinning saw
  turns evenly; on a 120 Hz phone every picture shows things a little
  further along.

![Pixel art turning and sliding on an iPhone (2.07 screen pixels a game pixel): pixel movement on the left, smooth movement on the right](images/smooth-movement.png)

The game itself is the same either way: positions in scripts, physics,
collisions and multiplayer do not change. Only drawing does.

## Choosing it

In Studio: **File > Project Settings > Display > Movement**:

- **Pixel (by whole game pixels)**
- **Smooth (between pixels)**

Until you choose, Movement follows the [look](high-resolution.md): Pixel
look, pixel movement; Smooth look, smooth movement. Pixel art can move
smoothly too: many pixel-art games keep sharp pixels but glide, and that is
what Smooth movement in a Pixel-look game gives.

In `project.json` it is `settings.display.movement`, `"pixel"` or
`"smooth"`, written only when it differs from what the look gives
([project format](project-format.md)).

To try a game the other way without changing it, start the player with
`--movement smooth` (or `--movement pixel`).

## What smooth movement does

Three things, all only in drawing:

1. **Between pixels.** Everything is placed on whole screen pixels instead
   of whole game pixels: the camera, sprites, tiles, text in the world, the
   game's screen items. On an iPhone showing the game at 2.07x, things move
   in steps of half a game pixel.
2. **Between ticks.** The game runs 60 ticks a second (its tick rate). A
   screen showing 90, 120 or 144 pictures a second would otherwise show the
   same places two pictures in a row and then a jump, which looks like
   stutter. Before each tick the player remembers where everything was;
   each picture then shows everything the part of the way from there to
   now that the time since the tick has gone (it is drawn up to one tick
   behind). Turns go the short way round (350 to 10 degrees passes 0, not
   180); a size that flips (a scale going from 1 to -1) switches halfway
   instead of squashing to nothing;
   a jump of more than 64 units in one tick (a respawn, a door) is shown
   at once, not slid. Things made since the last tick are drawn where they
   are.
3. **Pixel art stays sharp.** See the next section.

Test runs (`--frames`, the playthrough tests, the picture checks) draw
every tick exactly where it is, so they stay the same every time. While
the menu pauses a game, the picture stays where it stopped.

## Pixel art

A pixel-art picture turned by 12 degrees, grown 1.37 times or drawn at a
phone's in-between scale (2.07 screen pixels a game pixel) does not fit
the screen's pixels. Nearest sampling, the pixel-art way, then makes some
picture pixels 2 screen pixels wide and some 3, and a turning sprite's
edges crawl. Smooth sampling would blur it.

With smooth movement, pixel-art sprites (pictures that are not Smooth, see
[pictures](high-resolution.md#smooth-pictures)) are drawn with **pixel-art
sampling**: each picture pixel stays a sharp square, and only where two of
them meet inside one screen pixel are the two mixed, by how much of that
screen pixel each covers. Sprites and avatars use it; tiles keep nearest
sampling (they are drawn on their grid, and mixing would take colour from
the next tile in the tileset). A sprite at a whole scale, on whole screen
pixels and not turned looks exactly as with nearest sampling.

This is SDL's own pixel-art scale mode (`SDL_SCALEMODE_PIXELART`): the
classic renderer uses it, and the [GPU renderer](gpu-renderer.md) has a
pixel-art shader with the same arithmetic in the same order, so both draw
the same pixels ([the picture checks](gpu-renderer.md#picture-checks)
compare them on a turning pixel-art scene, `tests/data/turning-pixels`).

## Online

In a multiplayer game, other players and everything the server moves were
already drawn between the server's snapshots, at full precision; turns now
blend the short way round there too, and flipped sizes switch halfway.
Your own character is predicted on your device every tick; with smooth
movement it is drawn between its last two predicted ticks as well, and a
correction from the server moves both places together, so it never jumps
([multiplayer](multiplayer.md#smooth-movement)).

## In Studio

While you play a game with smooth movement in Studio, the game view is
drawn at the panel's own pixels (up to 4 a game pixel) and between ticks,
so you see what players will. The phone and tablet previews show it too.

## The player's log

When a game starts, the player says how it moves (the phone checks read
this line):

```
Movement: smooth (things move by the screen's pixels, 2.07 a game pixel, drawn between ticks; pixel art stays sharp when turned or scaled)
Movement: pixel (things move by whole game pixels)
```

## Example

The **rotating shooter** test game (`testgames/shooter`,
[test games](test-games.md)) uses smooth movement: its tank, turret, drones
and their blades turn evenly between ticks. `tests/data/turning-pixels` is a
small pixel-art scene of turning, growing and sliding sprites (it is the
picture checks' scene; open it in Studio and play it to see pixel-art
sampling).

## Limits

- Pictures are drawn up to one tick (1/60 s) behind the game, as with any
  drawing between ticks. Input is still read every tick.
- Pixel-art sampling mixes in a pixel of the next frame at the edge of a
  sprite sheet's frame when a sprite is turned or drawn at an odd size
  (frames are packed with no space between them). Leave a transparent
  pixel around each frame if it shows.
- Only places, turns and sizes (Transform) and the camera are drawn between
  ticks. Animation frames, colours, particles and text change on ticks as
  before.
- Not yet tried on a real phone or a 120 Hz screen.
