# ADR 0074: Indic and South-East Asian scripts: HarfBuzz's script shapers on the engine's own shaper

- Status: Accepted
- Date: 2026-12-14

## Context

Milestone 47c (ADR 0073 split Milestone 47): the scripts of India and
South-East Asia. Their letters combine into clusters and move: a vowel
sign typed after a consonant is drawn before it, a RA at the start of a
cluster becomes a reph drawn over its end, Khmer and Burmese write
consonants under others, and Thai's SARA AM splits in two. OpenType fonts
for these scripts do not hold the whole answer. They expect a shaper to
find the clusters (syllables), give each letter a role and a place, move
letters, and apply the font's features in a fixed order, one cluster at a
time, with pauses between stages. HarfBuzz has five such shapers (Indic,
Khmer, Myanmar, Thai/Lao, and the Universal Shaping Engine for about 70
other scripts). Fonts are made and tested against it, and browsers,
Android and most engines use it.

47b built a general OpenType engine (`engine/text`, a port of HarfBuzz
8.3's generic and Arabic shapers) and the tools to compare it with
HarfBuzz. The rule from ADR 0035, 0072 and 0073 still holds: players'
devices never parse TrueType or OpenType files.

## Decision

- **Port HarfBuzz 8.3's five script shapers** onto 47b's engine, faithfully:
  `ShaperIndic.cpp` (with its per-script configs, old and new Indic
  specifications, vowel constraints, initial and final reordering),
  `ShaperKhmer.cpp` (Khmer and Myanmar), and `ShaperUse.cpp` (the Universal
  Shaping Engine, including its Arabic-joining scripts, and Thai/Lao with
  SARA AM and the old private-use fallback for fonts without Thai rules).
  The planner gained what they need: GSUB pauses with callbacks, stages,
  per-syllable features, manual ZWJ/ZWNJ, "would substitute" checks, and
  three ways of zeroing mark widths.
- **The same answers, quirks included.** Where HarfBuzz 8.3 does something
  surprising, the engine does it too, because fonts and players see
  HarfBuzz's results. One example: in a set of more than four contextual
  rules, HarfBuzz looks at the next letter or two first with a stricter
  matcher, so a ZWJ there stops a rule that would otherwise apply
  (Burmese ဉ‍န). This is copied and tested.
- **Unicode data from the same sources.** `tools/generate_unicode_tables.py`
  adds the Indic syllabic and positional categories (UCD 15.1) and
  Microsoft's Universal Shaping Engine additions (`ms-use`, from HarfBuzz
  8.3's source, pinned by hash). These are turned into HarfBuzz's Indic,
  Khmer, Myanmar and USE categories and positions. The vowel constraints
  (letters shown with a dotted circle) come from HarfBuzz's list.
- **Syllable grammars as written.** HarfBuzz writes its syllable machines
  in Ragel. `Syllables.cpp` keeps those grammars as text, so they can be
  compared line by line, and turns them into state machines when first
  used, instead of copying generated tables nobody can read.
- **No new file format or protocol.** The `.pxfont` format 2 already holds
  any GSUB/GPOS lookups. The importer now also keeps these scripts'
  features (`nukt akhn rphf rkrf pref blwf abvf half pstf vatu cjct cfar
  pres abvs blws psts haln`, `rvrn`, `stch`). It also follows HarfBuzz in
  two choices: a feature named twice counts its first record, and a script
  without a default language uses one tagged `dflt`. Fonts imported before
  are read as they were.
- **Checked against HarfBuzz.** `tools/text/make_shaping_cases.py` shapes
  400 random texts in each of 15 scripts with the system's HarfBuzz
  (a tool for making test data only, never shipped). The fonts are Noto
  Sans for each script, vendored unhinted in `third_party/fonts/noto` (OFL).
  `tests/test_shaping.cpp` checks every glyph, cluster and position.
  Outside the tests, 20 000 texts a script (16 scripts, also Javanese with
  a font not vendored) gave no difference at all.
- **Studio**: the Import Font window offers each of these writing systems
  (`CharacterSet::needsRules`, outline fonts only: a bitmap font cannot
  combine letters). The sets include the joiners, the dotted circle and
  the danda. Sets a font lacks fold under "Other writing systems".

## Consequences

- Hindi, Bengali, Punjabi, Gujarati, Odia, Tamil, Telugu, Kannada,
  Malayalam, Sinhala, Thai, Lao, Khmer, Burmese, Balinese and the other
  USE scripts show as in a browser, in any font made for them, on every
  device the same way, in smooth and pixel-art outline fonts.
- The shaper's code is about three times bigger (5 000 lines, from 1 600). Its speed is unmeasured on real
  phones; shaped paragraphs are remembered (`shapeParagraph`'s cache), so
  a text is shaped once, not every frame.
- Tied to HarfBuzz 8.3's behaviour. A later HarfBuzz may change a
  shaper (it does every few years); the test data says which version it
  matches.
- Lines still break only at spaces. Thai, Lao, Khmer and Burmese write
  without spaces between words; breaking there needs a dictionary (left
  for later; noted in docs/text.md).
- Fonts for these scripts are big (Noto Sans Devanagari is about 0.3 MB as
  a `.pxfont`), because their rules reach letters no character maps to;
  importing only the needed writing system keeps every letter the rules
  reach.
- Only the 15 vendored scripts are checked in the tests. The other USE
  scripts (Tibetan, Mongolian, Javanese, and so on) go through the same
  shaper but have no font here (Javanese was compared outside the tests
  only). Mongolian vertical writing is not offered. Chinese, Japanese and
  Korean, fallback fonts and line breaking are 47d.
