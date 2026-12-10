# Text

Games show text with the **Text** component: a sign in the level, a name
above a character, the score in a corner of the screen. Text is drawn with **outline fonts**
(the shapes of the letters, drawn sharp at any size) or **bitmap fonts**
(pictures of letters at one size), both made in Studio from a normal font
file. Sound is in [audio.md](audio.md); the decisions behind fonts are
[ADR 0035](adr/0035-bitmap-fonts.md) and
[ADR 0072](adr/0072-outline-fonts.md).

## The Text component

Studio: **Create > Text**, or drop a font in the Scene view. Fields:

| Field | Meaning |
|---|---|
| `text` | what it says, UTF-8, at most 2000 bytes; a new line starts a new line |
| `font` | a font asset (an outline font or a bitmap font); none means the built-in pixel font |
| `size` | outline fonts: how tall the letters are, in game pixels (0: the font's own size); bitmap fonts ignore it |
| `scale` | how big, on top of the size; whole numbers keep pixel fonts crisp |
| `color` | the letters' colour |
| `anchor` | which point of the text sits at the entity's position (see below) |
| `align` | how the lines of a text of several lines line up: `left`, `center`, `right` |
| `wrapWidth` | longer lines break at spaces (0: only at new lines) |
| `lineSpacing` | extra pixels between lines |
| `shadow` | a one-pixel drop shadow in this colour (transparent: none) |
| `background` | a box behind the text (transparent: none) |
| `padding` | around the text inside the box |
| `layer` | draw order, like sprites |
| `screen` | part of the screen (the HUD) instead of the world |
| `visible` | drawn or not |

The anchor is one of `top-left`, `top`, `top-right`, `left`, `center`,
`right`, `bottom-left`, `bottom`, `bottom-right` (Studio offers the list).

### In the world

A world text moves with its entity and is drawn among the sprites by its
layer. With anchor `bottom`, a text sits on its entity's position with its
middle: right for a name above a head.

### On the screen (the HUD)

A screen text stays put while the camera moves, and is drawn above the
world (among other screen texts by layer). Its anchor also chooses the point
of the screen it is measured from, and the entity's own position is the
distance from there: anchor `top-right` with position (-6, 6) puts the text
6 pixels in from the top-right corner, whatever the resolution.

In multiplayer, a screen text inside a player's character (a child of the
Player entity) is that player's HUD: only they see it. Other screen texts
are seen by everyone. Studio's Scene view shows screen texts inside the
frame of the game camera, as they will appear.

## Scripts

```lua
local score = World.find("Score")
score.text = "SCORE " .. Game.getScore()  -- what it says
score.textColor = "#ff8000"               -- "#rrggbb" or "#rrggbbaa"
score.visible = false                     -- hides its Text (and its Sprite)
score:set("Text", "size", 24)             -- an outline font's size, in game pixels
```

Only authority scripts change texts; in multiplayer the change is sent to
every player like any other component. The examples' Level Rules script
shows the score in a Text named by its `scoreText` property.

## Fonts

### The built-in font

Every game has **Pixel Default**, an 8-pixel font baked from
[Press Start 2P](https://github.com/google/fonts/tree/main/ofl/pressstart2p)
by The Press Start 2P Project Authors, used under the SIL Open Font
License 1.1 (`engine/render/fonts/OFL.txt`). It has the Latin letters
(with Latin-1 and Latin Extended-A accents), Greek and Cyrillic. It is
compiled into the engine, so a game needs no files for it. Its lines are 10
pixels apart.

### Outline fonts

![Inter at many sizes, kerned pairs, Swedish and Russian letters, a wrapped text, and Press Start 2P as a pixel-art outline font at 8 and 16 pixels](images/outline-fonts.png)

Import a `.ttf` or `.otf` file in Studio (**Assets > Import**, or drop the
file on Studio) and choose **Outline font (any size)**. Studio keeps the
shapes of the letters in one file, `fonts/<name>.pxfont`, and every text can
then ask for its own `size`: 7 pixels for small print, 20 for a title, 80
for a "GAME OVER". The engine draws each letter itself the first time it is
needed at a size, into a picture of letters kept while the game runs, so:

- letters are **sharp on every screen**: a smooth outline font is drawn at
  the screen's own pixels (a 320 x 180 game on a phone that shows each game
  pixel as 3 screen pixels gets letters drawn 3 times as large, not a small
  picture made blurry);
- **kerning** is kept: pairs such as `AV`, `To` or `Wa` sit as close as the
  font's designer wanted (Studio's **Kerning** box; the letters of Latin,
  Greek and Cyrillic);
- **pixel art** fonts stay crisp: tick **Pixel art** and every pixel is
  fully on or off at the game's own pixels, with letters, spaces and
  kerning on whole pixels (Press Start 2P at 8 or 16 pixels looks exactly
  like a pixel font);
- every renderer, phone and computer draws the **same letters**: plain
  arithmetic in the engine, no graphics chip and no system font code.

The size Studio asks for is the size texts use when they ask for none (and
the size the engine's own words use, below). The letters kept are Latin
(ASCII, Latin-1, Latin Extended-A), Greek, Cyrillic and a few punctuation
marks; joined and right-to-left writing and Chinese, Japanese and Korean
come in the next parts of [Milestone 47](../ROADMAP.md). A text that grows
smoothly (a size tweened from 10 to 40) gets a picture for each whole size
it passes; pictures not drawn for two seconds are let go.

From the command line:

    px-headless --import-font MyFont.ttf --output fonts/myfont.pxfont [--size 16] [--pixel] [--threshold 128] [--characters 20-7E,A0-FF]

(add it to `project.json` as a `font` asset; `--characters` takes
hexadecimal characters and ranges, `--threshold` is how much of a pixel a
pixel-art letter must cover to be on).

### The engine's own words

The engine writes a few words on the game's screen itself: the objective
line (`Game.setObjective`), the control hints at the start, "LEVEL
COMPLETE!", the number of players online and the touch buttons' labels.
They use the small pixel font unless the game chooses one of its fonts in
**Project Settings > Font of the engine's words** (`settings.display.uiFont`):
an outline font is drawn at the size of those words (letters about as tall
as the pixel font's) and sharp on every screen. A touch button's word is
only a few game pixels tall, so a pixel-art outline font is drawn there
at the screen's pixels instead of the game's. A bitmap font chosen here
is scaled to that size (the touch buttons keep the pixel font). The player's own menu, chat and notices keep the
player's font.

### Bitmap fonts

Choose **Bitmap font (one size)** when importing. Studio asks for a size in pixels
and whether the edges are smooth, then makes two assets in `fonts/`: the
letters as a picture (a texture asset) and the font (`*.font.json`) that
says where each letter is. Pixel mode turns every pixel fully on or off,
which keeps pixel fonts crisp at any scale; smooth mode keeps soft edges, for
fonts shown at the size they were made at. The letters made are Latin
(ASCII, Latin-1, Latin Extended-A), Greek, Cyrillic and a few punctuation
marks; the font's own name and the file are written into the font as its
source. Check that the font's licence allows embedding it in a game.

**Detail** (1x to 4x in Studio) makes the letters that many times larger in
the picture and draws them at the size you asked for: a 24-pixel font with
2x detail is a 48-pixel picture of letters, drawn as large as a 24-pixel
font. Screens that show the game larger than its own size (most phones)
then get sharp letters instead of blurry ones. In a game with the Smooth
look, Studio starts at smooth edges and 2x detail
([high-resolution.md](high-resolution.md#detail)).

From the command line:

    px-headless --bake-font MyFont.ttf --size 16 --output fonts/myfont [--smooth] [--line-height 18] [--detail 2]

writes `fonts/myfont.png` and `fonts/myfont.font.json` (add both to
`project.json`: a texture, then a font naming it with `"texture"`).

Characters a font lacks are shown as `?`, and so is broken UTF-8.

### The font file

```json
{
  "format": "px.font",
  "formatVersion": 1,
  "texture": "a texture asset id",
  "size": 8,
  "lineHeight": 10,
  "ascent": 8,
  "source": "what it was made from",
  "glyphs": [[65, 108, 19, 7, 7, 0, 0, 8]]
}
```

Each glyph is `[codepoint, x, y, width, height, offsetX, offsetY, advance]`:
the letter's rectangle in the texture, where its top-left goes relative to
the pen at the top of the line, and how far the pen then moves. Fonts have at
most 20000 glyphs and sizes up to 1024 pixels.

A font made with more detail has `"detail": 2` (1 to 8; written only when
not 1). All its sizes are then in the picture's pixels, and the text is laid
out with each of them divided by the detail.

### The outline font file

`*.pxfont` files start with `PXOF` and a version (1), then the font's
measurements in font units (units per em, ascent, descent, line gap),
whether it is smooth, its pixel-art threshold, its own size, the source
text, each letter (its codepoint, how far the pen moves, the box around
it, its outline as moves, lines and quadratic curves), and the kerning
pairs; numbers are little-endian. Engines read it strictly: letters and
pairs in order, every point inside its letter's box, at most 65 535
letters, 4 096 outline steps a letter and 65 536 pairs, 32 MiB, nothing
after the end; anything else refuses the file with a message that names
it. See [project-format.md](project-format.md#outline-fonts).

## Why games carry no font files

Games never carry TrueType or OpenType files. Font files are complicated
programs for a rasterizer, and stb_truetype (which bakes fonts in Studio and
`px-headless --bake-font`) is not made for files from strangers. Players'
devices only read a picture and a list of rectangles; the upload check
checks every rectangle is inside its picture, and the picture is stored
again as PNG like every image. Outline fonts keep that rule: Studio reads
the font file on the creator's computer and writes only the letters'
outlines in the engine's own small format, which players' devices read
with a strict decoder (tested with damaged files) and draw with the
engine's own code. See [security.md](security.md).

## Limitations

- A bitmap font has one size (make another for another size, or use an
  outline font). No bold or italic of the same font (import each file).
- Left-to-right scripts only so far: no Arabic or Hebrew shaping, and no
  Chinese, Japanese or Korean in the built-in font or an outline font yet
  (the next parts of Milestone 47); a bitmap font can hold them, up to its
  limits.
- Kerning is kept only between Latin, Greek and Cyrillic letters, and only
  pair kerning (no ligatures such as "fi").
- Outline fonts' letters are drawn on the processor the first time each is
  needed at a size (a few milliseconds for a whole alphabet); a size's
  picture of letters stops growing at 4096 x 4096 pixels.
- Texts do not rotate with their entity.
- Clicking a text in the Scene view selects it by its position handle, not
  by its letters.
- The player's own menu, chat and notices always use the small pixel font
  (the engine's words on the game's screen can use the game's font, above).
