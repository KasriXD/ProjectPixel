# ADR 0073: Joined letters and right to left: the font's rules compiled into the outline font, shaped by the engine

- Status: Accepted
- Date: 2026-12-14

## Context

Milestone 47b (ADR 0072): Unicode's bidirectional order, Arabic joining,
the font's substitutions and mark positions compiled into the outline font,
then Indic shaping. Until now layout is one character = one letter, left to
right, with kerning pairs between Latin, Greek and Cyrillic letters.

Doing this right means a real text shaper: Unicode's bidirectional
algorithm (UAX #9), normalization, Arabic joining, and OpenType's layout
tables (GSUB substitutions, GPOS positions, GDEF classes) applied the way
fonts expect, which is the way HarfBuzz applies them (browsers, Android and
most engines use it). The rule from ADR 0035 and 0072 still holds: players'
devices never parse TrueType or OpenType files.

Indic and South-East Asian scripts need a further layer per script
(syllables, reordering, special forms: HarfBuzz's Indic, USE, Khmer,
Myanmar and Thai shapers), each as big as everything here. Rule 6
(splitting never cuts anything) splits the rest of Milestone 47 again:

- **47b (0.47.1)** (this ADR): right to left, joined letters, ligatures,
  marks and kerning in every script, through a general OpenType engine.
- **47c (0.47.2) Indic and South-East Asian scripts**: the script shapers
  on top of 47b's engine (Devanagari, Bengali, Tamil and the other Indic
  scripts, Thai, Lao, Khmer, Myanmar, the Universal Shaping Engine's
  scripts).
- **47d (0.47.3) Chinese, Japanese and Korean**: very large letter sets
  drawn on demand, fallback fonts, line breaking without spaces.

## Decision

- **A new module `engine/text`** (`px::text`, depends on core and project):
  Unicode 15.1 character data generated from ICU's `ppucd.txt` by
  `tools/generate_unicode_tables.py` (categories, bidi classes, mirroring,
  joining types, scripts, combining classes, decompositions and
  compositions, Arabic presentation forms); the bidirectional algorithm
  (`resolveBidi`, `visualOrder`), which passes all 91 707 BidiCharacterTest
  and 770 241 BidiTest cases (samples of both run in the unit tests); and
  the shaper (`shapeRun`, `shapeParagraph`).
- **The font's rules are compiled by the importer** into the `.pxfont`
  (format version 2): letters by number, a character map, GDEF kinds and
  mark classes, sets of letters, GSUB and GPOS lookups of every kind
  (single, multiple, ligature, context and chained context in all three
  formats folded into one form, reverse chaining, single and pair
  positioning with classes, cursive, mark to base, ligature and mark,
  context positioning; extension lookups unwrapped) and, per script, the
  features with their lookups. Lookup flags and mark filtering sets are
  kept. Only letters reachable from the kept characters are kept (forms
  the rules make from them included). Our own reader (`fontbake/Layout.cpp`)
  reads the tables on the creator's computer; anything it cannot read
  becomes a warning, never a crash. Version 1 files are still read (their
  kerning becomes a pair rule).
- **The decoder stays strict**: every letter, set and rule a number names
  must exist, every list is sorted and has no duplicates, every count is
  limited; the unit tests cut files at every length, damage them at random,
  and shape with fonts whose rules call each other in circles.
- **The shaper follows HarfBuzz's behaviour** (8.3) so fonts work as their
  designers tested them: clusters, normalization (decompose, reorder marks,
  recompose; Arabic and Hebrew mark orders), mirroring, Arabic joining
  (with its stages isol/fina/fin2/fin3/medi/med2/init, rlig, calt, liga),
  the zero-width joiner and non-joiner, HarfBuzz's skipping of marks and
  joiners while matching, ligature components and marks attached to them,
  late zeroing of mark advances, fallbacks when a font has no rules
  (Unicode's presentation forms, lam-alef, marks placed by their class).
  It is checked against HarfBuzz itself: `tests/data/shaping` holds texts
  shaped by HarfBuzz (made by `tools/text/make_shaping_cases.py`, which
  needs the system's HarfBuzz; never a dependency of the engine) and the
  engine must give the same letters, clusters and positions. During the
  milestone tens of thousands of random Arabic (two fonts), Hebrew and
  Latin (two fonts) strings matched (Latin apart from accents a font
  lacks). The one deliberate difference: a character the font
  lacks is `?` (or nothing, for a mark), not the font's empty box.
- **Limits** keep hostile fonts and texts bounded: rules 16 deep, a budget
  of steps (at least 16 384, 64 a character), a longest result (8 letters
  a character), context rules of 64 letters.
- **Layout** shapes each paragraph (remembered in a small cache by the
  font's serial number and the text), breaks lines between clusters at
  spaces, then shows each line in reading order (UAX #9 L1 and L2). An
  outline font's atlas holds letters by number, the ones shaping chose.
  Bitmap fonts get the reading order and mirrored brackets (no joining);
  left-to-right texts with bitmap fonts take the old path unchanged, so
  pixel games draw exactly as before.
- **`Text.direction`** (`auto`, `ltr`, `rtl`; written only when not auto)
  sets a paragraph's direction; it replicates (**protocol 19**).
- Studio: Import Font asks which characters to keep (Latin, Greek and
  Cyrillic; accents as marks; Arabic; Hebrew; everything), ticks the ones
  the font is made for with counts, and has a switch for the font's rules;
  the asset tooltip lists the rules and their scripts; the Inspector shows
  `direction`. `px-headless --import-font` takes `--characters all`,
  `--no-shaping`, `--no-kerning`, and `--shape TEXT [--direction]`.
- Noto Sans Arabic and Noto Sans Hebrew (SIL Open Font License) are
  vendored for tests, the fonts picture check scene and the top-down
  example's pixel-art Arabic sign.

## Consequences

- Arabic and Hebrew games read correctly, with the font's own joined
  shapes, ligatures and marks; Latin fonts get their ligatures and kerning
  in every script; the same pixels on every device and renderer.
- Outline fonts are larger with their rules (Noto Sans Arabic with all its
  characters: 0.7 MB) but Inter is smaller than in 0.47.0 (kerning classes
  are kept as classes: 0.28 MB instead of 0.8 MB).
- Shaping costs processor time when a text changes (remembered otherwise).
- One font a text: no fallback fonts until 47d; lines break only at spaces;
  `align` does not follow the direction; Indic and South-East Asian
  scripts wait for 47c; vertical text and optional features are not
  offered.
- Proven against HarfBuzz on three scripts and in both renderers on
  lavapipe and emulated screens only (no real phone yet).
