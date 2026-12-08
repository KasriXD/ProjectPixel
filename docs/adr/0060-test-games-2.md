# ADR 0060: Test games 2: a physics puzzle and an isometric island, made by scripts on today's engine

- Status: Accepted
- Date: 2026-12-08

## Context

Milestone 35: "Test games 2: a physics puzzle and an isometric game, the
same way as Milestone 34: as far as the engine allows today, gaps written
under the later milestones." After it, all four test games are permanent
checks, also on phones (rule 4). The engine has box physics bodies
(`PhysicsBody`: gravity, bounce, friction, mass, pushable; impulses from
scripts; rows of crates pushed together) but no circles, joints or
rotation, and it draws sprites in order of an integer `layer` with no idea
of depth, height or isometric maps.

## Decision

1. **Made like the first two** ([ADR 0059](0059-test-games.md)): the same
   generator (`make_physics_puzzle`, `make_isometric`), art drawn at 4x in
   `tools/testgames/art.py`, own scripts in `tools/testgames/scripts/`,
   recorded routes in `tools/testgames/inputs/`. Nothing new in the engine.
2. **The physics puzzle ("Crate Lab", 960 x 540, 48-pixel tiles)** uses
   only `PhysicsBody` and scripts: a crate pushed into a slot onto a
   pressure plate (a script weighing the box above it with
   `Physics.overlap`, counting only physics bodies, with a short delay
   before it goes off so a bouncing ball does not flicker it) that opens a
   gate (a solid box moved by a tween); a button that drops crates from a
   chute (at most three) to stack against a ledge one jump too high; a
   switch whose piston kicks a steel block four times as heavy as a crate
   (`applyImpulse`, so it moves a quarter as fast) into an acid pit, where
   it becomes the stepping stone; a bouncing ball (bounce 0.75) pushed into
   a wide slot, because a rolling ball rolls over a narrow one. The plates'
   and switches' lit pictures are hidden child sprites.
3. **The isometric game ("Isle of Lights", 960 x 540)** does isometry in
   scripts. A module script `Iso` (written by the generator with the map in
   it) holds the map (18 x 14 cells of 128 x 64 diamonds, heights 0 to 2),
   the projection (screen = origin + ((x - y) * 64, (x + y) * 32 - z * 32))
   and the draw order: things standing at (x, y) get `layer` =
   (x + y) * 100 + 50, raised cells (i + j + 1) * 100, and what stands on
   a raised cell is drawn after it. Flat ground is drawn first, back to
   front. The character has no built-in controller: its script turns the
   stick into a map direction (two arrows at once walk along a map axis),
   blocks water, trees and rocks, climbs one height step at a time (stairs
   onto the plateau), hops with jump (its shadow stays on the ground), and
   picks the facing frame. Crystals and the portal check the walkers' map
   positions, which the walkers share through the module.
4. **Checked like the first two**, everywhere: `testgame_<game>_playthrough`
   (with sound), `_budgets`, `_on_a_phone`, and both new games in
   `testgame_<game>_multiplayer` (two clients, 60 ms, 5 % loss) and in the
   Android and iPhone online checks.
5. **The gaps go under the milestones that fix them** ("From the test
   games (M35)"): circles and rolling (50), bodies carried by bodies below
   them (50), a physics debug view (52), joints instead of scripted gates
   and pistons (53), bodies that push characters (55), bodies predicted
   online (56), depth and heights done by scripts (103), no isometric
   tilemaps (104), the camera's bounds only from tilemaps (40), paths only
   on square grids (86), and an isometric character built in, predicted
   online (103).

## Consequences

- Every engine change is now also tried on physics bodies a player
  depends on (a route that needs the crate in its slot, the block in its
  pit) and on a game with no tilemap, no controller and ~145 sprites
  sorted by script.
- In multiplayer the physics puzzle is corrected about 45 times over its
  route (standing on and pushing bodies is not predicted); the isometric
  character is not predicted at all (it moves when the server's snapshot
  arrives, about the latency late). Both still finish together.
- The isometric map is ~140 separate sprite entities, written by the
  generator: a creator cannot paint it in Studio, and changing the map
  means changing the generator (and the route).
- On the smallest phone the physics puzzle's start puts the hero under the
  floating joystick's resting place (it moves away once played).
