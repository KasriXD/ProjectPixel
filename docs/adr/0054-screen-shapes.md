# ADR 0054: The game drawn inside the safe area; Expand grows its screen; each game chooses how phones are held

- Status: Accepted
- Date: 2026-12-06

## Context

Milestone 29: "notches and safe areas, tall and wide phones, tablets,
portrait or landscape chosen per game". Until now SDL's logical
presentation scaled the game into the whole window: under a notch on a
phone held sideways, games lost their edges (and the touch controls and
HUD there); the phone app was locked sideways; a 16:9 game on a 20:9 phone
or a 4:3 tablet had wide borders, with no way for a game to use them.

## Decision

1. **Our own presentation, inside the safe area.** `render::computePresentation`
   (pure, tested) fits the game's resolution into the window's safe area
   (`SDL_GetWindowSafeArea`) at whole-number scales or any scale, centred.
   `SdlPlatform` applies it with SDL's render scale and viewport (the
   viewport clips; logical presentation is off), and again whenever the
   window's pixel size, safe area or display scale changes. SDL's
   coordinate conversion already accounts for scale and viewport, so
   touches and the mouse keep arriving in game pixels. The borders are
   black.
2. **Expand is per game** (`settings.display.fit: "expand"`): the game's
   screen grows on the longer side only (never squeezes the other), up to
   twice as long, and `SdlPlatform::screenSize()` reports it. The player
   gives it to the session's or the network client's cameras
   (`setViewSize`), draws and lays out the HUD and touch controls for it.
   Gameplay is unchanged: only how much of the world is seen. Bars stay the
   default, because a game designed around its exact view (a puzzle that
   must not show what is next) should not change by itself.
3. **Orientation is per game** (`settings.display.orientation`, default by
   the resolution's shape). Android: `Activity.setRequestedOrientation`
   through JNI, with the user-respecting values (USER_LANDSCAPE,
   USER_PORTRAIT, FULL_USER) so the rotation lock is kept within what the
   game allows. iOS: Info.plist allows every way, SDL's orientations hint
   narrows it, and iOS 16's `requestGeometryUpdate` turns the screen
   (`IosHaptics.mm`). The launcher is held sideways.
4. **Touch controls size by the short side**, so a game held upright gets
   the same controls as one held sideways.
5. **Trying shapes on a computer**: `px-player --window-size WxH
   --safe-area L,T,R,B`.

## Consequences

- Screenshots read the game's area only (no borders).
- Players on wider screens see a little more of the world in Expand games;
  creators who mind keep borders.
- Studio previews games at their base resolution; previewing phone and
  tablet shapes is Milestone 30.
