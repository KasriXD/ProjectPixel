# ADR 0063: High-resolution mode: the Smooth look, picture detail, mipmaps made on the processor, tile borders

- Status: Accepted
- Date: 2026-12-08

## Context

Milestone 38: "High-resolution mode: a smooth high-resolution mode beside
the pixel-perfect one; smooth scaling, filtering and mipmaps; sharp on
high-DPI screens." The HD platformer test game (Milestone 34) found two
gaps: smooth (linear) tiles pick up a thin line from the next tile in the
picture, and a 1280 x 720 game shrunk to a small phone (0.25x) has no
mipmaps to shrink it cleanly.

What was there already:

- Pictures could be filtered (`filter: "linear"`, per texture), and the
  game could be scaled smoothly (`scaling: "letterbox"`), but a picture
  always had one picture pixel per game pixel, so on a screen that shows
  the game at 2x or 3x (phones, 4K monitors) smooth art was blurred.
- Both renderers (ADR 0061, 0062) must draw the same pictures, checked
  pixel by pixel. SDL's classic renderer (`SDL_Renderer`) has no mipmaps
  at all, and its texture sampling cannot be told to use them.
- Everything is placed on whole game pixels (sprites, tiles, the camera),
  which is right for pixel art and makes smooth art move in visible steps
  on large screens.

## Decision

1. **A look per game**: `settings.display.look`, `"pixel"` (the default,
   unchanged) or `"smooth"`. Studio's Project Settings has it (changing it
   also sets the scaling to match), with a count of pictures that do not
   match and a button that makes them all match. Pictures imported later
   follow the look.
2. **Detail per picture**: an asset's `detail` (1 to 8, picture pixels per
   game pixel; written only when not 1). The game is laid out in game
   pixels as before; detail only changes how many picture pixels one game
   pixel takes: new sprites are sized picture / detail, a tilemap cell is
   the tile size times the detail, a font's letters are laid out at
   1 / detail (`px-headless --bake-font ... --detail N`, Studio's font
   window). A sprite's Source and animation frames stay in picture pixels.
   Studio: the picture's menu in Assets (Smooth, Detail), the tooltip, the
   palette and tileset editor.
3. **Mipmaps made on the processor, the same for both renderers**: every
   smooth (linear) picture gets up to 7 smaller copies, each half the size
   of the one before (`assets::makeMipLevels`: an average of the pixels
   each covers, weighted by how opaque they are, so see-through edges do
   not darken). Each copy is a texture of its own; a drawing picks the copy
   by how much smaller it is on the screen
   (`assets::mipLevelFor`: the copy `floor(log2(ratio))` when the ratio is
   at least 2, the screen scale included) and draws the matching part of
   it (`assets::mipSource`), with linear filtering. The classic renderer
   reads its scale from `SDL_GetRenderScale`, the GPU renderer from its
   target; both make the same choice, so the pictures stay equal. (The
   graphics chip's own mipmaps were not used: SDL's classic renderer cannot
   use them, and trilinear filtering would blend copies differently on
   every chip.) Pixel-art pictures get no copies.
4. **Tile borders**: a smooth tileset whose tiles are whole picture pixels
   is laid out again when it is loaded (`TextureCache::tiles`, `TileSheet`):
   each tile in a slot of its own (a multiple of 8 pixels) with an
   8-pixel border repeating its edge pixels, enough for the copies down to
   1/8. Tilemaps draw from that sheet. Pixel-art tilesets are drawn from
   the picture as before (the same source rectangles, exactly).
5. **Smooth movement**: in the Smooth look the camera, sprites, tiles,
   text and the game's buttons are placed on whole **screen** pixels
   (`Camera2D::snap` = the game's scale on the screen) instead of whole
   game pixels. Only drawing changes; the simulation, scripts and
   multiplayer are the same in both looks. The player logs "Look: smooth
   (...)" or "Look: pixel (...)" at the start; the phone picture checks
   read it.
6. **Checks**: the `gpu_pictures_*` ctests play the smooth games on a small
   phone too (android-small, the HD game shrunk to 0.44x, where copies are
   used), both renderers exact there; unit tests for the copies, the
   choice, tile sheets, detail, fonts and the project format; an SDL test
   that a picture drawn at an eighth of its size comes from its copy.
7. **The example**: the HD platformer test game uses the Smooth look and
   2x pictures and font (its art drawn into each tile's own cell).

## Consequences

- Smooth games are sharp on phones and large screens and shrink cleanly on
  small ones; pixel games are unchanged (the picture checks prove every
  pixel the same).
- Smooth pictures take a third more memory for their copies, and 2x detail
  four times the memory; the budgets count both. A tileset with borders is
  a second copy of the tileset in memory.
- Choosing a copy per drawing is a step (no blending between two copies):
  a picture that slowly shrinks changes copy at a point, and very fine
  patterns can show it. Tiles drawn smaller than 1/8 can show a faint line
  again.
- Studio's own previews (Assets, palette) are drawn by Dear ImGui without
  the copies, and the player's menus, chat and HUD keep the built-in pixel
  font.
- Nothing has run on a real phone or a high-DPI monitor (no real phone
  yet); the small-phone pictures are checked with emulated screens.
