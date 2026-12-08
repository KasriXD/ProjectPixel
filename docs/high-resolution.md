# High-resolution games

Project Pixel makes two kinds of games look their best:

- **Pixel art** (the **Pixel** look): every pixel sharp, the game scaled up
  by whole numbers (2x, 3x, 4x), everything moving by whole game pixels.
  This is how every game looked before version 0.38.0, and it is still the
  default. Nothing about it has changed.
- **High-resolution art** (the **Smooth** look, new in version 0.38.0):
  drawn or painted art with soft edges, like Hollow Knight, Stardew
  Valley's portraits, Cuphead or Balatro. The game scales smoothly to any
  screen, pictures shrink cleanly on small phones, stay sharp on screens
  with many pixels, and things move by the screen's own pixels.

![The HD test game on a small phone (left), and Studio's picture menu with Smooth and Detail (right)](images/high-resolution.png)

## Choosing the look

In Studio: **File > Project Settings > Display > Look**:

- **Pixel art (pixel-perfect)**: scaling by whole numbers.
- **Smooth (high resolution)**: scaling to fit any window or screen.

Changing the look also sets **Scaling** to match (you can still change
Scaling by itself afterwards). Pictures and fonts you import or make later
follow the look: in a smooth game they are smooth.

If some pictures do not match the look, the window says how many and offers
**Make all pictures smooth** (or **Make all pictures pixel art**). That
changes every picture at once; you can change single pictures back
afterwards (see the next section).

In `project.json` the look is `settings.display.look`, `"pixel"` or
`"smooth"` ([project format](project-format.md)).

## Smooth pictures

Each picture is either **smooth** or **pixel art** by itself. Right-click a
picture in **Assets** and tick or untick **Smooth**:

- **Smooth** pictures are filtered: drawn larger or smaller than they are,
  their pixels blend into each other, like a photo.
- **Pixel art** pictures keep every pixel sharp and square.

A smooth game can still have pixel-art pictures, and a pixel game can have
a smooth background. Hover over a picture in Assets to see which it is.

## Detail

Screens differ a lot. A 1280 x 720 game fills a laptop at about 1x, but an
iPhone 14 Pro shows it at 1.6x and a 4K monitor at 3x. A picture made at
the game's own size then gets blurry on those screens, because each of its
pixels is spread over several of the screen's.

**Detail** fixes that: give the picture more pixels than its size in the
game. With **2x detail**, a 64 x 64 sprite in the game is a 128 x 128
picture. The game is laid out exactly as before (the sprite is still 64 x
64 game pixels), but screens with more pixels get the extra ones.

Right-click a picture in Assets and choose **Detail** (1x, 2x, 3x, 4x or
8x). What follows the detail:

- **New sprites** of the picture are sized in game pixels: a 128 x 128
  picture with 2x detail makes a 64 x 64 sprite.
- **Tilemaps**: a tile of 64 x 64 game pixels takes 128 x 128 pixels of a
  2x tileset. Keep the tilemap's tile size in game pixels; Studio's tile
  palette and the tile properties window follow the detail.
- **Animations and a sprite's Source** stay in the picture's own pixels
  (they pick a part of the picture).

**Fonts** have detail too. When Studio makes a font (drop a `.ttf` or
`.otf` file on Studio), choose **Detail**: the letters are made that many
times larger and drawn at the size you asked for, so text stays crisp on
phones. In a smooth game the font maker starts at 2x. `px-headless
--bake-font FONT.ttf --output NAME --size 24 --smooth --detail 2` does the
same from the command line ([text](text.md#fonts)).

How much detail? **2x** is a good choice for a smooth game: phones show
most games at 1.5x to 3x. More detail costs memory (4x the pixels at 2x
detail; the [memory budget](performance.md#memory) counts it) and download
size.

## Mipmaps

A large picture drawn much smaller than it is, a 1280 x 720 game on a small
phone, or a 2x picture on a laptop, could sparkle and flicker as it moves:
each screen pixel would show one picture pixel out of many.

So every **smooth** picture comes with **smaller copies**, each half the
size of the one before (called mipmaps): 1/2, 1/4, 1/8 and so on, down to a
single pixel. When a picture is drawn at less than half its size, the
renderer draws from the copy nearest the size it has on the screen, never
smaller. Each pixel of a copy is the average of the pixels it covers, so
shrinking stays smooth and steady.

You do not do anything for this: it is automatic for smooth pictures.
Pixel-art pictures have no copies and are drawn exactly as before.

The copies take a third more memory. Studio's [budgets](performance.md#budgets)
and `px-headless --budgets` count them.

## Clean tile edges

A smooth tileset is drawn with smooth filtering, which blends each pixel
with its neighbours. At the edge of a tile, the neighbour is the next tile
in the picture, so without care a thin line of the next tile shows along
the edges.

Project Pixel prevents that by itself: a smooth tileset is laid out again
when it is loaded, each tile in its own slot with a border of its own edge
pixels around it (8 picture pixels, enough for the smaller copies down to
1/8). Tilemaps draw from that layout. Pixel-art tilesets are drawn from the
picture itself, exactly as before.

Two things are still yours to watch in the art:

- **Keep each tile inside its cell.** A stroke that runs past the cell's
  edge in the picture shows in the next tile (the border repeats what is at
  the edge, whatever it is).
- **Tile sizes in whole picture pixels.** A tile of 64 game pixels at 2x
  detail is 128 picture pixels. A tile size that is not a whole number of
  picture pixels is drawn from the picture itself, without borders (the log
  says so).

## Smooth movement

How things move is a setting of its own, **Movement**, that follows the
look until you choose ([smooth movement](smooth-movement.md)). In the Pixel
look, everything is placed on whole **game** pixels: on a game scaled 3x,
things move in steps of 3 screen pixels, the pixel-art way.

In the Smooth look, everything is placed on whole **screen** pixels
instead: on an iPhone showing a game at 1.64x, things move in steps of 1
screen pixel (0.61 game pixels), smoothly, and between the game's ticks
too. The camera, sprites, tiles, text in the world and the game's screen
items all follow it, so a name tag never shakes against its character.

The game itself does not change: positions in scripts, physics and
multiplayer are the same in both looks. Only where things are drawn
changes.

The player's log says which look a game has, and how it moves, when it
starts:

```
Look: smooth (smooth pictures shrink through their smaller copies)
Movement: smooth (things move by the screen's pixels, 1.64 a game pixel, drawn between ticks; pixel art stays sharp when turned or scaled)
```

## Both renderers draw the same

The [GPU renderer](gpu-renderer.md) and the classic renderer make the same
smaller copies on the processor, choose the same copy for each drawing and
lay out tilesets the same way, so they still draw the same pictures. The
picture checks play the smooth test games on a small phone too, where the
copies are used ([picture checks](gpu-renderer.md#picture-checks)).

## Example

The **HD platformer** test game (`testgames/hd-platformer`,
[test games](test-games.md)) uses all of it: the Smooth look, 2x pictures
(its 64-pixel tiles are 128 picture pixels), a 2x font, smooth tiles with
clean edges and smooth movement. Open it in Studio to look at its pictures'
Smooth and Detail settings.

## Limits

- The smaller copies are made by averaging (a box filter). Very fine
  patterns can still show a little shimmer between two copies; that is how
  mipmaps work everywhere.
- Studio's previews of pictures (Assets, the tile palette) are drawn by Dear
  ImGui without the smaller copies.
- Tiles keep clean edges down to 1/8 of their size; smaller than that, a
  faint line of the next tile can show (the copies are then smaller than
  the borders).
- Text drawn by the player's own menus, chat and HUD uses the built-in
  pixel font, sized in whole screen pixels in both looks.
