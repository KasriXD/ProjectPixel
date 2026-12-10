# ADR 0072: Outline fonts: the letters' shapes in the engine's own format, drawn by the engine at any size

- Status: Accepted
- Date: 2026-12-10

## Context

Milestone 47: "Fonts: normal font files (TTF/OTF) at any size; every
writing system (letters joined and ordered correctly, right-to-left,
Chinese, Japanese, Korean)", plus the note from the test games (M34): the
engine's own words on the screen are always the small pixel font, next to
a game's smooth font, and tiny in a 1280 x 720 game.

Until now games carry only bitmap fonts (ADR 0035): Studio bakes a
TrueType or OpenType file into a picture of letters at one size. A text at
another size is that picture scaled, blurry when larger; on a phone that
shows each game pixel as 3 screen pixels even a smooth font at its own size
is a small picture enlarged. Bitmap fonts have no kerning. The reason for
bitmap fonts still holds: players' devices must never parse TrueType or
OpenType files from strangers (complex formats, and stb_truetype is not
made for untrusted files).

The milestone is too big for one part (rule 6: splitting never cuts
anything). It is split into three, each usable on its own:

- **47a (0.47.0) Fonts at any size** (this ADR): outline fonts, sizes,
  kerning, pixel-art outline fonts, the engine's own words in the game's
  font.
- **47b (0.47.1) Joined letters and right-to-left**: Unicode's
  bidirectional order, Arabic joining and the font's substitutions
  compiled into the outline font, mark positioning, then Indic shaping.
- **47c (0.47.2) Chinese, Japanese and Korean**: very large letter sets
  drawn on demand, fallback fonts, line breaking without spaces.

## Decision

- **An outline font** (`*.pxfont`, a `font` asset) is the letters' shapes
  in the engine's own small binary format: measurements in font units,
  each letter's advance, box and outline (moves, lines, quadratic curves),
  and kerning pairs. Studio (and `px-headless --import-font`) makes it from
  a TTF/OTF on the creator's computer with stb_truetype; OpenType's cubic
  curves are split into enough quadratic pieces to stay within half a font
  unit. Kerning comes from OpenType's pair positioning (our own small
  reader of the GPOS table, because stb_truetype skips extension lookups,
  where Inter keeps its pairs) or the old kern table, between the letters
  of Latin, Greek and Cyrillic.
- **A strict decoder** reads it on players' devices: letters and pairs in
  order, points inside their boxes, limits on every count, nothing after
  the end; the unit tests cut the file at every length and damage it at
  random. Package checks decode every outline font, so publishing refuses
  a broken one. No player parses a font file.
- **The engine draws the letters itself**: a signed-area coverage
  rasteriser (the method of font-rs: exact for straight edges, curves
  flattened by a fixed rule), compiled with `-ffp-contract=off`, so every
  device and renderer gets the same pixels. Letters are drawn when first
  needed, into a picture per font, size and detail (`OutlineAtlas`, shelf
  packing, growing from 256 x 64 to 4096 x 4096; letters keep their places
  as it grows, so frames already recorded stay right). Smooth fonts are
  drawn at detail = the screen pixels a game pixel (rounded up, at most 8),
  through the M38 `detail` path, so they are sharp on every screen; pixel
  art fonts use a coverage threshold at the game's pixels, with advances
  and kerning rounded to whole pixels.
- **`FontCache::get(font, size, screenPixels, text)`** gives the text's
  letters as an ordinary `FontData` (so text layout, drawing, both
  renderers and the frame recorder are unchanged) and re-uploads the
  picture when letters were added (a new texture when it grew; outgrown
  ones are freed with the cache). Kerning is kept per picture only between
  the letters drawn so far. Pictures not drawn for 120 scenes are let go
  beyond the 16 newest (a tweened size passes many).
- **`Text.size`** (game pixels, 0 = the font's own; written only when set)
  chooses the size; it replicates (protocol 18) and scripts set it with
  `entity:set("Text", "size", n)`.
- **The engine's own words**: `settings.display.uiFont` (written only when
  set; must name a font asset; Studio refuses to delete it) draws the
  objective line, the control hints, "LEVEL COMPLETE!", the player count
  and the touch buttons' labels with the game's font, about as tall as the
  pixel font's letters. The menu, chat and notices keep the player's font.
- Studio: Import Font offers **Outline font (any size)** first (size,
  pixel art, kerning) and Bitmap font; Project Settings "Font of the
  engine's words"; the asset tooltip says what an outline font holds;
  `.pxfont` files import as fonts. The HD platformer test game uses Inter
  as an outline font for its texts and the engine's words; the picture
  check scene `tests/data/fonts` (also on both phone checks) draws many
  sizes, kerning, Swedish and Russian letters and pixel-art letters.

## Consequences

- Texts are sharp at any size on every screen; kerning makes words look
  as designed; one font file serves every size. Old projects are
  unchanged (bitmap fonts work as before; no field is written unless set).
- An outline font with all of Inter's kerning is about 0.8 MB (0.25 MB
  packed), larger than one bitmap font but smaller than several.
- Drawing letters costs processor time the first time each is needed at a
  size (a few milliseconds for an alphabet), and a picture of letters per
  size and detail in texture memory.
- Writing systems beyond left-to-right Latin, Greek and Cyrillic, and
  ligatures, wait for 47b and 47c; kerning between other letters too.
- The pictures are proven equal in both renderers on lavapipe and
  emulated screens only (no real phone yet).
