# The test games

The test games are small, finished games that show what Project Pixel can
do beyond pixel art, and check that it keeps working. Every change to the
engine has to keep them playing, on computers and on phones.

![The HD platformer and the rotating shooter (top), the physics puzzle and the isometric island (bottom)](images/test-games.png)

| Game | Folder | What it shows |
|---|---|---|
| **HD Platformer** ("Sunset Heights") | `testgames/hd-platformer` | Smooth art at 1280 x 720 (not pixel art) in the Smooth look, its pictures and font at 2x detail ([high-resolution games](high-resolution.md)): a hero with idle, run, jump and fall animations, slopes, planks you can jump up through, gems, spikes, a spinning saw, a checkpoint, a moving platform, a spring and a finish line. Its words use Inter as an [outline font](text.md#outline-fonts), drawn sharp at any size, and so do the engine's own words (objective, hints, touch buttons; since 0.47.0). Its camera looks ahead the way the hero runs, lets small hops happen inside a dead zone and catches up smoothly; phones see the world 1.5 times closer ([cameras](cameras.md), since 0.40.0). The sun, the far hills and the clouds are on [layers](layers.md) of their own that move slower than the world (parallax), the hills repeat sideways and the clouds drift by themselves (since 0.41.0). |
| **Rotating Shooter** ("Arena") | `testgames/shooter` | Sprites that turn to any angle: a tank whose body turns the way it drives, a turret that turns to aim at the nearest drone, bullets flying at any angle, drones that turn to chase you and spinning blades, all with [smooth movement](smooth-movement.md) (between pixels and between ticks, since 0.39.0). The tank's [shape](physics.md#shapes) turns with it, so it fits through the gap in the bunker's wall only lengthwise, and barrels and crates lie around that its bullets and its front push about (since 0.50.0). Three waves of drones, particles and a camera shake when they explode, a radar in the top-right corner (a second camera, since 0.40.0), a health bar only you see. Two or more players can play together. |
| **Physics Puzzle** ("Crate Lab") | `testgames/physics-puzzle` | Things that fall, slide, bounce and get pushed: push a crate into a slot onto a pressure plate to open a gate; step on a button to drop crates and stack two to climb a ledge too high to jump; step on a switch so a piston kicks a heavy steel block into an acid pit, then use it as a stepping stone; push a ball that rolls and bounces onto the last plate. Its bodies are [rigid](physics.md#physics-bodies) since 0.50.0: the ball rolls, dropped crates tumble, and the steel block tips over the edge of the pit. |
| **Isometric Island** ("Isle of Lights") | `testgames/isometric` | A world seen from an angle (2.5D): diamond-shaped ground, a raised plateau you climb by stairs, trees you walk behind and in front of, a bridge to a small island, hopping (your shadow stays on the ground). Find six crystals to open the portal. Its scripts work out what is drawn in front (see [How the isometric island works](#how-the-isometric-island-works)). |

## Playing them

- **In Studio**: File > Open, choose the game's folder, press **Play**. In
  the Windows download they are in the `test games` folder.
- **From the command line**:

  ```sh
  px-player testgames/hd-platformer
  px-player testgames/shooter
  px-player testgames/physics-puzzle
  px-player testgames/isometric
  ```

  Add `--device iphone-14-pro` to see them as on a phone (see
  [input-devices.md](input-devices.md#screen-shapes)).
- **Together**: start `px-server testgames/shooter` (or any of them), then
  join from the launcher (On your network) on a computer or a phone.

Controls: arrows or WASD move, Space jumps (platformer, physics puzzle),
fires (shooter) or hops (isometric island). On the island, two arrows at
once walk along the ground's lines. On a phone: the joystick on the left,
the button on the right. The shooter's turret aims by itself (see
[What they cannot do yet](#what-they-cannot-do-yet)).

## How they are checked

Each test game has a recorded playthrough in its `tests/full_run.input`
(the same format as [input scripts](input-scripts.md)): the platformer's
route jumps the pit, the spikes and the saw, rides the moving platform and
takes the spring to the finish; the shooter's drives around with the fire
button held until all 15 drones are down; the physics puzzle's solves all
four rooms; the island's collects the six crystals (climbing the plateau
for one, hopping on the bridge) and walks into the portal. These run every
time the tests run:

| Check | What must happen |
|---|---|
| `testgame_<game>_playthrough` | The recorded route completes the level with no script errors, and the game makes sound. |
| `testgame_<game>_budgets` | The game stays within the [budgets for cheap phones](performance.md#budgets). |
| `testgame_<game>_multiplayer` | Two players over a slow, lossy simulated network finish the shooter, the physics puzzle and the island. |
| `testgame_<game>_on_a_phone` | The real player opens the game on the smallest phone screen (320 points across) and draws it with no errors. |
| Android and iPhone (CI) | The emulated Android phone and the simulated iPhone each join all four games from a computer on the network, hold them sideways and play them ([tools/android/online_check.sh](../tools/android/online_check.sh), [tools/ios/online_check.sh](../tools/ios/online_check.sh)). |

To run one by hand:

```sh
px-headless testgames/shooter --input-script testgames/shooter/tests/full_run.input --ticks 1800 --expect-level-complete
```

## Changing them

The test games are made by a script, like the examples: edit
`tools/generate_test_games.py` (the levels and objects),
`tools/testgames/art.py` (the pictures, drawn at four times the size and
shrunk for smooth edges), `tools/testgames/scripts/` (the Luau scripts) or
`tools/testgames/inputs/` (the recorded routes), then run

```sh
python3 tools/generate_test_games.py
```

and commit what it writes. It needs Pillow (`pip install pillow`) and a
built `px-headless` (it imports the outline fonts and saves the games the way
Studio does). If you change a level, run its playthrough again: a route is
exact, tick by tick. The island's map is `ISLE_ROWS` in the generator,
which writes it into the Iso module script.

## How the isometric island works

The engine has no isometric maps yet (Milestones 103 and 104), so the
island does it with scripts, which is also a way to make one today:

- The **Iso** module script (in Shared) holds the map, a grid of letters
  (`g` grass, `H` plateau, `u` stairs, `T` tree, `~` water...), and the sum
  that turns a map point into a screen point: each cell is a diamond 128
  pixels wide and 64 high, and each height step lifts it 32 pixels.
- **What is drawn in front** is decided by the Sprite `layer`: the further
  down the map something stands (its map x + y), the higher its layer. The
  flat ground is drawn first; the plateau's blocks, trees, crystals and the
  character are sorted together, and the character on the plateau is drawn
  after the block under it.
- The **Iso Walker** script moves the character on the map, not on the
  screen: it stops at water, trees and rocks, climbs one height step at a
  time, picks the picture facing the way it walks, and keeps its shadow on
  the ground when it hops.
- **Dusk** (since 0.36.0): the Atmosphere's Lighting makes the island a
  little dark (ambient `#8c84b4`); the character carries a warm light, each
  crystal glows, and the portal lights up when it opens (`isle_rules`
  turns its Light on). The lights are part of the
  [GPU renderer's picture checks](gpu-renderer.md#picture-checks).
- **Shadows** (since 0.45.0): trees (a circle at the trunk) and rocks
  have a ShadowCaster, so they cast soft shadows in the character's
  lantern and the crystals' glow ([lighting.md](lighting.md)).

## What they cannot do yet

Building the test games showed what the engine cannot do yet. Each is
written down under the milestone that will add it in
[ROADMAP.md](../ROADMAP.md) ("From the test games"):

- ~~**Movement between pixels** (39)~~: done in 0.38.0 and 0.39.0, see
  [smooth movement](smooth-movement.md).
- ~~**Camera zoom** (40)~~: done in 0.40.0: the HD platformer shows the
  world 1.5 times closer on phones (1.2 on tablets) and its camera looks
  ahead the way the hero runs ([cameras](cameras.md)).
- ~~**Parallax** (41)~~: done in 0.41.0: the sun, hills and clouds are
  on [layers](layers.md) that move slower than the world.
- ~~**The engine's own words** (47)~~: done in 0.47.0: the HD platformer's
  objective line, hints and touch buttons use its own font
  ([text](text.md#the-engines-own-words)).
- ~~**Turning colliders** (50)~~: done in 0.50.0: the tank's collider turns
  with it ([shapes](physics.md#shapes)).
- **Moving platforms in multiplayer** (55): riding a platform or a spring is
  corrected on the player's device instead of predicted.
- **Atlas padding** (58), **HUD corners** (69), **many bullets** (92),
  **aiming with the mouse, the right stick or a second thumb** (93) and a
  **limit on one sound playing many times at once** (117).
- ~~**Round things and stacks** (50)~~: done in 0.50.0: the ball is round and
  rolls, crates turn, and what lies on a moving crate goes along
  ([physics](physics.md)).
- **A physics debug view** (52): you cannot see the shapes the physics uses
  while playing.
- **Joints** (53): the gates and the piston are moved by scripts, not
  hinges or sliders.
- **Bodies that push characters** (55): a sliding block stops at a player
  instead of pushing them.
- **Physics in multiplayer** (56): standing on and pushing crates is
  corrected on the player's device (about 40 times over the puzzle).
- **Depth and heights** (103): the island's scripts sort what is drawn in
  front and work out heights; the character has no built-in isometric
  movement, so online it is not predicted (it moves when the server says).
- **Isometric tilemaps** (104): the island is about 140 separate sprites
  written by the generator; nobody can paint it in Studio.
- ~~**Camera limits** (40)~~: done in 0.40.0: the island's camera has
  bounds of its own, the land and a cell of sea around it
  ([cameras](cameras.md#bounds)).
- **Paths** (86): `Physics.findPath` knows square grids, not the island's
  diamonds and heights.
