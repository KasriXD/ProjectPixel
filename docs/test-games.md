# The test games

The test games are small, finished games that show what Project Pixel can
do beyond pixel art, and check that it keeps working. Every change to the
engine has to keep them playing, on computers and on phones.

![The HD platformer (left) and the rotating shooter (right)](images/test-games.png)

| Game | Folder | What it shows |
|---|---|---|
| **HD Platformer** ("Sunset Heights") | `testgames/hd-platformer` | Smooth art at 1280 x 720 (not pixel art): a hero with idle, run, jump and fall animations, slopes, planks you can jump up through, gems, spikes, a spinning saw, a checkpoint, a moving platform, a spring and a finish line. Its words use a smooth font. |
| **Rotating Shooter** ("Arena") | `testgames/shooter` | Sprites that turn to any angle: a tank whose body turns the way it drives, a turret that turns to aim at the nearest drone, bullets flying at any angle, drones that turn to chase you and spinning blades. Three waves of drones, particles when they explode, a health bar only you see. Two or more players can play together. |

## Playing them

- **In Studio**: File > Open, choose the game's folder, press **Play**. In
  the Windows download they are in the `test games` folder.
- **From the command line**:

  ```sh
  px-player testgames/hd-platformer
  px-player testgames/shooter
  ```

  Add `--device iphone-14-pro` to see them as on a phone (see
  [input-devices.md](input-devices.md#screen-shapes)).
- **Together**: start `px-server testgames/shooter`, then join from the
  launcher (On your network) on a computer or a phone.

Controls: arrows or WASD move, Space jumps (platformer) or fires (shooter).
On a phone: the joystick on the left, the button on the right. The
shooter's turret aims by itself (see [What they cannot do yet](#what-they-cannot-do-yet)).

## How they are checked

Each test game has a recorded playthrough in its `tests/full_run.input`
(the same format as [input scripts](input-scripts.md)): the platformer's
route jumps the pit, the spikes and the saw, rides the moving platform and
takes the spring to the finish; the shooter's drives around with the fire
button held until all 15 drones are down. These run every time the tests
run:

| Check | What must happen |
|---|---|
| `testgame_<game>_playthrough` | The recorded route completes the level with no script errors, and the game makes sound. |
| `testgame_<game>_budgets` | The game stays within the [budgets for cheap phones](performance.md#budgets). |
| `testgame_shooter_multiplayer` | Two players over a slow, lossy simulated network clear the arena. |
| `testgame_<game>_on_a_phone` | The real player opens the game on the smallest phone screen (320 points across) and draws it with no errors. |
| Android and iPhone (CI) | The emulated Android phone and the simulated iPhone each join both games from a computer on the network, hold them sideways and play them ([tools/android/online_check.sh](../tools/android/online_check.sh), [tools/ios/online_check.sh](../tools/ios/online_check.sh)). |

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
built `px-headless` (it makes the smooth font and saves the games the way
Studio does). If you change a level, run its playthrough again: a route is
exact, tick by tick.

## What they cannot do yet

Building the test games showed what the engine cannot do yet. Each is
written down under the milestone that will add it in
[ROADMAP.md](../ROADMAP.md) ("From the test games"):

- **Smooth pictures** (Milestone 38): smooth tiles pick up a thin line from
  the next tile in the picture; a 1280 x 720 game shrunk onto a small phone
  has no mipmaps.
- **Movement between pixels** (39): the camera snaps to whole game pixels.
- **Camera zoom** (40): a game cannot zoom in on small screens.
- **Parallax** (41): the hills, sun and clouds move with the world.
- **The engine's own words** (47): the objective line and control hints are
  always the small pixel font.
- **Turning colliders** (50): the tank turns, its box collider does not.
- **Moving platforms in multiplayer** (55): riding a platform or a spring is
  corrected on the player's device instead of predicted.
- **Atlas padding** (58), **HUD corners** (69), **many bullets** (92),
  **aiming with the mouse, the right stick or a second thumb** (93) and a
  **limit on one sound playing many times at once** (117).

The next test games (Milestone 35) are a physics puzzle and an isometric
game.
