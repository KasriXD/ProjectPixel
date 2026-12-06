# ADR 0055: The player's text sized in points; creators scale screen items on phones; Studio previews devices

- Status: Accepted
- Date: 2026-12-06

## Context

Milestone 30: "the HUD and menus scale to the screen; Studio previews games
on phone and tablet screens". The player's own HUD, menu, chat and notices
were drawn with the 8-pixel font in game pixels. For pixel games (320 x 180
at 3x to 6x) that is large enough, but a high-resolution game (1280 x 720)
got 8-pixel letters: tiny on a computer, unreadable on a phone, and menu
rows too short for a thumb. A game's own screen items had the same problem
on phones. Studio could only show a game at its base resolution, so a
creator could not see a notch, Expand, or how small the HUD gets on a phone.

## Decision

1. **The player's own text and menus are laid out in "UI pixels".**
   `render::computeUiScale` (pure, tested) picks how many screen pixels make
   a letter pixel: at least 16 of the system's points per letter (SDL's
   window display scale: about 2.5 mm on phones, 4 mm on computers), a
   whole number (crisp), never below the game's own scale (pixel games
   draw exactly as before) and never so large that the menu stops fitting
   (200 x 112 UI pixels at least). A **Text size** setting (normal, large,
   largest) multiplies it. `render::ScaledRenderer` draws UI pixels through
   the game's renderer; `IRenderer2D::drawDebugTextScaled` draws the debug
   font larger (SDL: the font is drawn once into a texture and then drawn
   with nearest filtering, because changing SDL's render scale would also
   move the viewport). Touches and clicks are turned into UI pixels for the
   menu, chat and store. The touch controls stay in game pixels (sized in
   millimetres, ADR 0052); their labels and the layout editor's words use
   the same letter size. With touch controls the menu's rows are 18 UI
   pixels instead of 12.
2. **Screen items scale per kind of screen, by the creator's choice**
   (`settings.display.screenScale: {"phones", "tablets"}`, 1 to 3). A phone
   is a phone or tablet whose screen's shorter side is under 100 mm.
   Applied through the existing `SceneRenderOptions::screenArea/screenScale`
   (anchors keep items in their corners; buttons hit where drawn), rounded
   to whole screen pixels for games drawn at whole-number scales. Not
   automatic: only the creator knows how big their text is meant to be,
   and an automatic size broke layouts in every rule we tried.
3. **Devices are data** (`render::deviceScreens`): pixel size, density,
   points scale, safe insets upright and sideways, corner radius, cutout.
   Studio's game view previews any of them while playing (presentation,
   Expand, UI scale, screen-item scale, touch controls, frame, notch), and
   `px-player --device NAME` makes a window of that device in points with
   its safe area and density (`WindowSettings::pointsPerInch`, `handheld`).

## Consequences

- Pixel games are unchanged; high-resolution games get a readable menu.
- The player logs "Player text at N screen pixels a letter pixel ..."; the
  Android emulator and iOS simulator checks require it to say "a phone
  screen".
- Device data are approximations of real devices as the systems report them
  (an iPhone's points times 3); a real phone may differ by a few pixels.
- The pause button can still cover a top-right screen item; the previews
  make it visible.
