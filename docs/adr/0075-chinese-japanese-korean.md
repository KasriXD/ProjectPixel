# ADR 0075: Chinese, Japanese and Korean: packed outlines, atlases that let go, fallback fonts, Unicode line breaking

- Status: Accepted
- Date: 2026-12-16

## Context

Milestone 47d, the last part of Milestone 47 (ADR 0072-0074): Chinese,
Japanese and Korean. Their fonts are big: Noto Sans SC has 31 036 letters
and is 8.3 MB as OpenType. In the version 2 `.pxfont` each outline step
took 5 or 9 bytes and the whole font was decoded into memory when it
loaded (17.9 MB for Noto Sans SC). A size's picture of letters stopped
growing at 4096 x 4096, after which new letters were dropped. A text had
one font: a Chinese name in an English scoreboard showed as `?`. Lines
broke only at spaces, and Chinese and Japanese write without them.

## Decision

- **Packed outlines (`.pxfont` version 3).** Each letter's steps are
  written as 2-bit kinds, then the points as differences from the point
  before in zigzag numbers of 1 to 3 bytes. The decoder still checks every
  step (canonical numbers, points inside the box, zero pad bits, a move
  first) but keeps the packed bytes; `OutlineFont::outline(id, scratch)`
  unpacks one letter when it is first drawn. Noto Sans SC: 10.5 MB instead
  of 17.9 MB, opened in a fraction of a second. Versions 1 and 2 are still
  read; Studio writes 3.
- **Kerning cut down to the letters kept.** A pair positioning's class
  matrix keeps only the classes a kept letter is in: a sign's 8 Chinese
  letters made a 161 KB font, now 2.3 KB.
- **Atlases let go of letters.** When a size's picture is full at
  4096 x 4096, it starts again (at most once a scene) with only the
  letters used since the scene began; the old texture is freed two scenes
  later, after anything still drawing with it.
- **Character sets from the national standards.** Studio's Import Font
  offers GB 2312 (level 1 and all), Big5 level 1, JIS X 0208 (level 1 and
  1+2), KS X 1001 Hangul, all Hangul, all CJK ideographs, kana, CJK
  punctuation and "Characters the game's texts and scripts use" (read from
  every scene, prefab and script). The tables are made from Python's
  codecs by `tools/text/make_cjk_sets.py`. The big sets are never ticked by
  themselves.
- **Fallback fonts.** `settings.display.fallbackFonts` lists at most 8
  outline fonts. The shaper chooses a face for each character (the first
  that has it; marks and joiners stay with the letter before them), splits
  runs by face as well as by direction and script, and shapes each run with
  its own font. Layout puts each face's letters on the text's baseline at
  the text's size. `FontCache::get(..., text)` adds the fallbacks only when
  the text has a letter its font lacks, and each face has its own atlas.
  The built-in pixel font and bitmap fonts take fallbacks too (drawn at
  the bitmap font's size).
- **Unicode line breaking.** UAX #14 for Unicode 15.1 (rules LB1-LB31,
  with the number tailoring Unicode's test file uses), from new
  `ppucd.txt` columns (line break class, East Asian width,
  Extended_Pictographic). It passes all 10 274 LineBreakTest cases. Layout
  breaks at the last allowed place, and a word longer than the line still
  breaks where it must.
- **Studio's text boxes** merge the computer's own fonts (Microsoft YaHei
  and others on Windows, Noto CJK or WenQuanYi on Linux) into Dear ImGui's
  fonts. Dear ImGui 1.92 draws each letter only when needed, so this is
  cheap. Studio runs on the creator's computer; players' devices still
  never read font files.
- Noto Sans SC and KR (SubsetOTF 2.004, OFL) are vendored for the tests,
  the fonts scene and the example.

## Consequences

- Games can show Chinese, Japanese and Korean, as smooth or pixel-art
  outline fonts, from a few kilobytes for a sign to megabytes for a whole
  set; players download what the game keeps.
- A texture can be rebuilt mid-game when a size's picture fills up: a
  short stall the first frame it happens (letters redrawn on the
  processor). An atlas still full after its once-a-scene restart drops new
  letters until the next scene, as before.
- Fallback fonts follow the list's order, not the text's language: a
  Japanese name may be drawn in a Chinese font's style. Language tags per
  text may come later.
- Breaking between Thai, Lao, Khmer and Burmese words needs a dictionary:
  still only at spaces. No vertical writing.
- Dear ImGui does not shape: Studio's text boxes show Arabic and Indic
  letters unjoined and in typing order (the Scene view draws them right).
