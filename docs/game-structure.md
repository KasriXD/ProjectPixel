# Game structure: services, module scripts and require

Every level of a game is a tree. At its top are the **services**, the same in
every level: one for the level itself, one for the sky and darkness, places
for things the level does not show yet, and a place for the scripts that run
the game. Scripts can share code through **module scripts** and `require`.

![The game tree in Studio's Explorer, with Server Scripts selected](images/game-tree.png)

Status: implemented in Milestone 22 (version 0.22); Loads First, Player
Screen, Player Setup and Teams in Milestone 23 (version 0.23). Verified on
Linux (unit tests, the examples and templates played to the end, Studio
driven with the mouse and keyboard) and in CI on Windows and macOS.

## The services

| Service | What it holds | While the game runs |
|---|---|---|
| **World** | The level: everything you place in the Scene view. | Drawn and simulated; its scripts run. |
| **Atmosphere** | Settings: the background colour and the darkness (lights show where it is dark). | The level is drawn with them. |
| **Layers** | Drawing layers: a name and settings for a layer number (parallax, drifting, repeating, tint, hiding, sorting by height). | The level's layers are drawn with them ([layers.md](layers.md)). |
| **Screen Effects** | Effects on the whole picture: glow, colour grading, blur, distortion, an old screen, your own shaders. | They run in order over the drawn picture, each on what the one before made ([screen-effects.md](screen-effects.md)). |
| **Loads First** | The loading screen (texts, panels, bars), and client scripts. | Each player's computer runs its scripts first and shows it until the game has loaded ([client-scripts.md](client-scripts.md#the-loading-screen)). |
| **Shared** | Objects and module scripts for the server and the players' computers. | Not in the level: a script puts a copy in with `World.spawn("Name")`. Its module scripts can be required by every script. |
| **Server Scripts** | Scripts, module scripts and folders. | Its scripts run on the server when the game starts (playing alone: on your computer). Never sent to players. |
| **Server Vault** | Objects and module scripts only the server has. | Not in the level, never sent to players; server scripts put copies in with `World.spawn`. |
| **Player Screen** | Each player's own screen: texts, panels, bars and buttons, and client scripts. | Every player gets a copy, drawn over the level; its scripts run on that player's computer ([client-scripts.md](client-scripts.md)). |
| **Player Setup** | Client scripts, module scripts and folders. | Its scripts run on each player's computer when they join. |
| **Audio** | Settings: the music that plays from the start, and how loud. | It plays for everyone, looping. |
| **Teams** | Teams of players: a name and a colour each. | Players who join are put on the team with the fewest players ([teams.md](teams.md)). |
| **Chat** | Settings: what players may say (anything, quick phrases only, nothing) and the quick phrases. | Players chat while they play ([chat.md](chat.md)). |

Services cannot be deleted, renamed, moved or copied, and each holds only what
it should: Studio refuses a sprite in Server Scripts (*put objects in Server
Vault*) or on the Player Screen, anything but teams in Teams, layers in
Layers or effects in Screen Effects, and anything at
all in Atmosphere, Audio and Chat, which keep settings: click one in the
Explorer to change them in Properties.

The World is the level as it always was: its entities are the scene's
top-level entities. Projects made before version 0.22 open with everything
in the World and the other services empty, and are saved in the new format
([project-format.md](project-format.md#scene-files)).

## Scripts in the tree

There are four ways a script runs:

- **On an entity** (a behaviour; [scripting.md](scripting.md#behaviours-and-instances)):
  *Add Script* in Properties. It runs for that entity: a coin, a door, an
  enemy. `self.entity` is the entity.
- **In Server Scripts**: right-click Server Scripts in the Explorer,
  *Create > Script...*, give it a name. It runs once the game starts, for
  the whole game: the rules, the score, what happens when players join. It
  is written like a behaviour (`Start`, `Tick`, `PlayerJoined`, ...) and its
  `self.entity` is its item in the tree. The Toolbox's rules (*Collect-All
  Rules*) go there by themselves.
- **On each player's computer** (a client script): right-click Player
  Screen, Player Setup or Loads First, *Create > Client Script...*. It sees
  the level but changes only that player's own items, and talks to the
  server's scripts with messages ([client-scripts.md](client-scripts.md)).
- **As a module script**: right-click Shared (or Server Scripts, Server
  Vault, Player Setup...), *Create > Module Script...*. It is not run by
  itself: other scripts ask for it with `require`.

Double-click a script or module script in the Explorer to open it in the
[script editor](studio.md#the-script-editor).

## Module scripts and require

A module script returns one value, usually a table of functions:

```lua
-- Maths, a module script in Shared
local Maths = {}

function Maths.clamp(value, low, high)
    return math.max(low, math.min(high, value))
end

function Maths.distance(a, b)
    return vector.magnitude(a - b)
end

return Maths
```

Any script gets it with `require` and the module's **name in the Explorer**:

```lua
local Maths = require("Maths")

local Speed = { properties = { speed = 80 } }

function Speed:Tick(dt)
    self.speed = Maths.clamp(self.speed + 10 * dt, 0, 200)
end

return Speed
```

- The module's code runs **once**, the first time a script requires it.
  Every script that requires it after that gets the **same** value, so a
  table in a module is shared: a counter in it counts for every script.
- `require` can be called at the top of a script (most common) or inside a
  function. A module can require other modules.
- Renaming the module script in the Explorer changes the name scripts use.
  Two module scripts with the same name are refused (the scene cannot be
  saved until one is renamed).
- Errors say what is wrong: no module of that name (with a suggestion for a
  near spelling), modules that require each other in a loop
  (`a.luau -> b.luau -> a.luau`), a module that does not end with `return`
  and one value, or an error inside the module (with its file and line).
- In the script editor, typing `require("` suggests the scene's module
  scripts. A module script's status line says whether it compiles and
  returns a value.

Where a module script lives decides who may use it. Server scripts can
require every module script but those on the player's side (Loads First,
Player Setup, Player Screen); client scripts every module script but those
in Server Scripts and Server Vault, which players never get. Code both sides
use goes in Shared.

## Objects in Shared and Server Vault

Objects put in Shared or Server Vault (drag them there in the Explorer) are
not in the level while the game runs. A script puts a copy in:

```lua
local Waves = {}

function Waves:Start()
    -- "Bat" is an object in Server Vault: a copy appears at (120, 40).
    local bat = World.spawn("Bat", Vec2(120, 40))
    bat.velocity = Vec2(-30, 0)
end

return Waves
```

`World.spawn` looks for an object of that name in Shared, then in Server
Vault, then for a prefab of that name. The copy is an ordinary entity: its
scripts start at the next tick, and copies made by the same script get the
same ids every time the game is played. Objects you keep in Shared and
Server Vault are edited like any other in Properties; they are not shown in
the Scene view (drag one into the World to see and move it, and back).

## Settings: World, Atmosphere and Audio

- **World**: the *kill plane*, the height below which players respawn.
- **Atmosphere**: the *background* colour, and *darkness* (Insert >
  Darkness, or the checkbox): the level is drawn dark in its colour except
  where lights shine.
- **Audio**: the *music* that plays from the start, for everyone, and its
  volume. Scripts can still change the music with `Sound.playMusic`.

## Order

When the game starts, the World's scripts start first, in the order of the
Explorer, then those in Server Scripts. On each player's computer, Loads
First's scripts start first; once the game has loaded, Player Setup's, then
Player Screen's.

## Limitations

- Each scene (level) has its own services; the game has one tree per scene.
- The players' download from the platform leaves out what Server Scripts
  and Server Vault hold and the scripts of the World and Shared (they run on
  the server); a game file you share yourself (`--pack`) still has
  everything.
- `require` takes a name (text), not a path or an entity.

Design and rationale: [ADR 0047](adr/0047-game-structure.md) and, for the
player's side, [ADR 0048](adr/0048-client-scripts.md).
