# ADR 0045: Studio's look: themes with a palette, icons by kind, guides read inside Studio

- Status: Accepted
- Date: 2026-12-02

## Context

The founder found Studio's grey-blue colours "depressing", wanted more colour
in text and panels, and wanted the guides (Learn, Help) to open inside Studio
instead of the browser, which takes players out of the editor. Studio drew its
own parts (start page cards, the toolbar, the help line) with colours written
into the code, and the guides were Markdown files shown as web pages in the
download.

## Decision

1. **Themes**: `ui::applyTheme` sets Dear ImGui's colours, the text colours
   other code already used (`ui::kAccentColor` and friends, now set by the
   theme) and a small palette (`ui::palette()`) that Studio's own drawing
   uses instead of fixed colours. Three themes: Pixel (colourful, the
   default), Dark (the old look) and Light. Sections get a colour per
   category, the same in every panel.
2. **Icons by kind**: the Explorer and Assets show one of Studio's pixel icons
   for what each thing is, chosen from its components (the most telling
   first) or its asset type. On the light theme, icons without colours of
   their own are drawn in the text colour.
3. **Guides inside Studio**: `editor::markdown` reads the subset of Markdown
   the guides use (headings, paragraphs, nested lists, tables, code, quotes,
   pictures, links, bold, italic and code spans) into blocks; it has no UI
   and is unit tested, including against every guide. Studio's `GuideView`
   lays the blocks out with Dear ImGui (wrapped styled text, tables,
   pictures) in a Guide panel or the start page. The download carries the
   Markdown files next to the web pages.

We did not take a Markdown library: the subset is small, our guides are the
only input, and a reader we test against them can stay strict about what it
shows (no HTML, no remote pictures).

## Consequences

- New guides work in Studio as long as they keep to that subset; the test
  fails if a link points to a section that does not exist.
- Colours written into new UI code should come from the palette or the
  ImGui style, or they will look wrong on the light theme.
- The guide reader lays out the whole guide every frame; the longest guides
  (about 500 lines) are fast enough, but much longer ones would want caching.
