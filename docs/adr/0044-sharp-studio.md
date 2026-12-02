# ADR 0044: A sharp Studio: hard pixels for pixel art, real interface fonts compiled in

- Status: Accepted
- Date: 2026-12-02

## Context

The founder found Studio blurry on a 1440p screen at 100% scaling: the Scene
view, the Toolbox's pictures and the text. Screenshots showed Windows was not
stretching the window. Two causes were found:

1. Dear ImGui's SDL_Renderer backend sets every texture it draws to smooth
   (linear) filtering unless a draw callback asks for nearest. Pixel art in
   the UI was smoothed, and because the backend changes the texture itself,
   project textures shown in Properties or Assets stayed smooth when the 2D
   renderer later drew the scene with them.
2. Studio used Dear ImGui's built-in font, a small coding font that reads as
   low quality at larger sizes.

## Decision

1. Pixel art in Studio's UI goes through `ui::addPixelImage`, which puts the
   picture on whole screen pixels and wraps it in the backend's
   `DrawCallback_SetSamplerNearest` / `SetSamplerLinear`. Enlarged pictures
   use whole-number scales where they fit. Photo-like pictures (template and
   project pictures, shrunk) stay smooth.
2. `SdlRenderer2D` remembers each texture's own filtering and sets it before
   each draw, so a UI library touching a texture cannot change how the game
   draws it.
3. Inter (interface) and JetBrains Mono (scripts and Output), both SIL Open
   Font License 1.1 without reserved names, are subset to Latin, Greek,
   Cyrillic and common symbols, converted to TrueType by
   `tools/subset_ui_fonts.py`, vendored in `third_party/fonts` and compiled
   into Studio (about 390 KB). Dear ImGui 1.92 draws them at the exact pixel
   size needed. The licences ship in the download's notices.

## Consequences

- Studio looks the same on every computer, with no font files to install.
- Adding a character outside the subset (for example CJK) means re-running
  the subset script with more ranges, which makes Studio bigger.
- Any new picture drawn in the UI must use `ui::addPixelImage` (or wrap its
  own draw) to stay sharp.
