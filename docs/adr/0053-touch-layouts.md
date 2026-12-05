# ADR 0053: Touch layouts: the creator's in project.json, each player's per game on top

- Status: Accepted
- Date: 2026-12-06

## Context

Milestone 28: "players move and resize the controls (kept per game);
creators place their own on-screen buttons in Studio". Milestone 27 laid
the touch controls out automatically: a joystick bottom left, a button for
each of the first four actions bottom right. Games differ (a map button
belongs at the top, a game with eight actions needs eight buttons, some
games draw their own), and so do hands (left-handed players, big thumbs,
small phones).

## Decision

1. **One shape for both layouts.** `project::TouchSettings`: whether the
   built-in controls show, the joystick's place and width, and a list of
   buttons (action, label, place, width). Places are shares of the game's
   screen (0..1), which is exact because the game's virtual resolution is
   fixed and letterboxed; widths are millimetres, like the automatic
   sizes. Anything left unset is automatic.
2. **The creator's layout lives in project.json**
   (`settings.touchControls`), written only when changed, validated on
   load (at most 8 buttons, an action once, labels up to 8 letters, sizes
   in range). It travels with the game, online too, since the package
   carries project.json.
3. **A player's layout is kept per game** in the player's preferences
   (`touch-layouts/<game id>.json`, format `px.touchLayout`), and only
   overrides: the joystick's place and width, and each button's place and
   width by action. Players cannot add buttons the game lacks or change
   labels. Unchanged controls follow the creator, so a game update that
   moves a button moves it for players who never touched it.
4. **One layout function.** `runtime::TouchControls` takes both layouts and
   resolves them (player, then creator, then automatic), and always keeps
   controls on the screen and within a share of its height. Studio's
   preview, the player's editor and play use the same code, so the preview
   is what phones show.
5. **The floating joystick follows the joystick's side.** Put on the right
   half, it starts where the right thumb lands there.
6. **Editing in the player** is a mode, opened from the menu: drag to move,
   pinch (or SMALLER / BIGGER) to resize, RESET and DONE at the top. It
   pauses a game played alone; online the player stands still. Back keeps
   the layout.
7. **"Show touch controls" off keeps the pause button**: a game that draws
   its own buttons must still let phone players reach the menu.

## Consequences

- Positions as shares of the screen mean a game that changes its virtual
  resolution's shape moves placed controls proportionally; that is the
  expected result for a game with a new screen shape (Milestone 29 adds
  safe areas and orientations).
- The two-finger pinch could not be driven with real input here (Xvfb has
  one pointer); its code path is small and the buttons do the same.
