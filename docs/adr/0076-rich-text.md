# ADR 0076: Rich text: tags in a Text's words, bold and slanted letters made by the engine, pictures inside texts

- Status: Accepted
- Date: 2026-12-17

## Context

Milestone 48 asks for "rich text and text effects": colours, bold and
pictures inside a text, and wave, shake and typing-out effects. Games use
them everywhere: dialogue in Undertale and Stardew Valley colours a name
and shows an item's picture, Balatro's cards mix colours and numbers,
a HUD says "12 [coin]". Until now a Text had one colour and one font, and
a picture next to words had to be a separate sprite placed by hand (it
does not move when the words change or wrap). The text layout of
Milestone 47 (ADR 0072-0075) shapes whole paragraphs (joined letters,
right to left, fallback fonts, line breaking), so a style must not cut a
paragraph into pieces shaped apart: an Arabic word coloured in its middle
must stay joined.

Following rule 6 (splitting never cuts anything), the milestone is split
into two parts, each finished and usable on its own: **48a rich text**
(this ADR: tags, colours, bold, slanted, underline, strike-through,
pictures, Studio's buttons, script helpers) and **48b text effects**
(wave, shake, typing out, which builds on 48a's tags).

## Decision

- **Tags in the words, read only when `Text.richText` is on.** A new
  field (written only when on; protocol 20 sends it) keeps every existing
  text exactly as it was: `[10]` in an old score stays `[10]`. The syntax is
  square brackets, as in many engines and games' dialogue tools: `[b]`,
  `[i]`, `[u]`, `[s]`, `[color=NAME|#rgb|#rrggbb|#rrggbbaa]` (`colour` too),
  `[icon=NAME size=N tile=N rect=x,y,w,h]`, closing tags `[/b]`, and `[[`
  for a `[`. Reading never fails: anything that is not a valid tag, and a
  closing tag with nothing open, is shown as written; tags left open last
  to the end. A creator sees their mistake on screen instead of an error,
  and a player's name with a bracket cannot break a text (scripts have
  `RichText.escape` and `RichText.plain`). Limits: 64 pictures, 512-pixel
  pictures, 256-byte tags.
- **`engine/text` reads it** (`parseRichText`): paragraphs of characters
  like the plain layout's, each character with a style number into a list
  of distinct styles (colour, bold, slanted, underline, strike, picture).
  A picture is one character, U+FFFC (Unicode's object replacement
  character), so line breaking treats it as UAX #14 says and the shaper
  gives it its own place.
- **One layout for every text with tags.** The paragraph is shaped whole,
  as before, and each shaped letter takes the style of the character its
  cluster starts at. Joined letters and right-to-left order are therefore
  unchanged by colours. Texts without tags take exactly the paths they
  took before (their pictures are unchanged: the picture checks of every
  earlier scene still pass).
- **Bold and slanted letters are made by the engine.** Fonts come in one
  weight, and a game should not need four font files for one look.
  Smooth outline fonts get new outlines: bold offsets each contour
  outwards by half of a 24th of the em (the ink side found from the
  contour's signed area, so holes shrink) and moves it right by the same,
  the advance growing by a 24th; slanted shears x by 0.2 of y. They are
  drawn into the same picture of letters as the font's letters, under
  their own keys, so they are as sharp as any letter at any size. Pixel
  art (bitmap fonts, the built-in font, pixel-art outline fonts) stays
  pixel art: bold draws the letter again one texel to the right (one more
  texel for every 16 pixels of size), slanted shifts bands of four rows. Both renderers
  draw the same pictures and rectangles: the picture check compares them
  exactly.
- **Lines and pictures are part of the layout.** Underlines and lines
  through words are rectangles (`TextLayout::decorations`, a 14th of the
  em thick, the strike at the middle of the font's `x`), one per run of the
  same colour. Pictures (`TextLayout::icons`) are found by
  `FontCache::icon`: a picture by name or id (all of it or a `rect`), a
  tileset's tile, or the missing-picture checkerboard with a warning once.
  They sit with their middle at the middle of the letters; a taller one
  makes its line taller. Own colours multiply with the text's alpha, so a
  fading text fades its coloured words and pictures too; the shadow covers
  letters, lines and pictures.
- **Studio** gets buttons under a Text with Rich Text on (B, I, U, S,
  Colour, Picture) that put tags around the selected words, a warning for
  pictures the game lacks, and a "Read the Tags" offer for plain texts
  with tags. The logic lives in `engine/editor` (`RichTextEditing.hpp`)
  and is unit tested; the smoke test builds a rich text with it.
- **Checks**: `tests/data/rich-text` (`gpu_pictures_rich-text`, ctest 49)
  and the 15th scene of both phone picture checks, which read the log line
  "Rich text: words in colours, bold, slanted, underlined or struck
  through, and pictures, inside texts". The top-down example has a sign
  with pictures, a coloured bold word and an underline.

## Consequences

- Any text can mix colours, bold, slanted, lines and pictures, in the
  world and on the screen, on every device, in every writing system the
  engine shapes, and old projects are unchanged.
- Bold and slanted letters made from one weight are not as good as a
  font's own bold or italic file; one text cannot switch fonts. A creator
  who wants that imports the other file and uses a second text.
- Pictures in texts are still pictures: no animation, no shaders.
- The player's own words (chat, the objective line, Buttons) do not read
  tags: a player cannot colour their chat.
- 48b builds its effects (wave, shake, typing out, pauses, speeds) on the
  same tags and the same per-letter styles.
