# ADR 0059: Test games: generated like the examples, played to the end in ctest and on phones

- Status: Accepted
- Date: 2026-12-06

## Context

Milestone 34: "Test games 1: a smooth high-resolution platformer and a
top-down shooter with rotating sprites, as far as the engine allows today;
what they cannot do yet is written down for the milestones below." From
then on, rule 4 of the list says every milestone keeps the test games
passing, also on phones, and adds its feature to them where it fits. The two
examples are pixel games (320 x 180); nothing checked smooth art, a large
virtual resolution, a smooth font or sprites turning to any angle in a
whole game.

## Decision

1. **Generated, like the examples.** `tools/generate_test_games.py` writes
   `testgames/hd-platformer` and `testgames/shooter`: the pictures are drawn
   by `tools/testgames/art.py` (Pillow, at 4x and shrunk, so edges are
   smooth), the Luau scripts are in `tools/testgames/scripts/` (the
   platformer reuses the starter library's scripts with their library ids),
   the HUD font is baked from Inter with `px-headless --bake-font --smooth`,
   and the projects are saved through `px-headless --resave`. Ids come from
   names (uuid5), so regenerating changes nothing. They live in their own
   `testgames/` folder, not `examples/`: the examples are what a beginner
   starts from, the launcher lists them and "Start website" publishes them.
2. **What the engine has today, nothing new in it.** The HD platformer is a
   1280 x 720 letterboxed game with linear-filtered textures, the smooth
   font, slopes, one-way planks and the library's moving platform, spring,
   checkpoint, hazards and goal. The shooter turns sprites with
   `Transform.rotation` (body and turret are children of the tank, the
   turret aims by script), spawns bullets and drones from prefabs, and uses
   particles, events and a screen Text inside the player's character as a
   personal health bar. Both are landscape games with `"fit": "expand"`.
   Their HUD sits in the top centre, away from the engine's objective line,
   the Chat button and the pause button.
3. **Played to the end, everywhere.** Each has a recorded route
   (`tools/testgames/inputs/<game>-full_run.input`, copied to the game's
   `tests/` by the generator). ctest plays both to the end with sound and
   no script errors, checks both against the budgets for cheap phones,
   plays the shooter with two players over a lossy simulated network, and
   opens both in the real player on the smallest phone screen. The Android
   emulator and the iOS simulator join both from a px-server on the CI
   computer, turn sideways and play them (`online_check.sh`). The Windows
   download carries them in `test games/`.
4. **Gaps go to the milestones that close them**, as "From the test games
   (M34)" notes under those items in ROADMAP.md, and in docs/test-games.md.

## Consequences

- Every later milestone runs both games in ctest and on the phone checks;
  a change that breaks smooth art, rotation, the font, prefabs or
  multiplayer in a whole game fails.
- The platformer's route is exact tick by tick: changing its level, the
  moving platform's timing or the controller's numbers means recording the
  route again. The shooter's is forgiving (the turret aims itself).
- The platformer is not played in multiplayer in ctest: riding a moving
  platform is not predicted on the player's device (written down for
  Milestone 55), and the route's timing is not met over a network.
- What the games show of the engine's limits (tile lines with smooth
  filtering, no mipmaps, pixel-snapped camera, no parallax, pixel-font
  engine HUD, boxes that do not turn, no aiming input) is now written down
  where each will be fixed.
