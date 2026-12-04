# Game structure: services, module scripts and require

Every level of a game is a tree. At its top are the **services**, the same in
every level: one for the level itself, one for the sky and darkness, places
for things the level does not show yet, and a place for the scripts that run
the game. Scripts can share code through **module scripts** and `require`.

![The game tree in Studio's Explorer, with Server Scripts selected](images/game-tree.png)

Status: implemented in Milestone 22 (version 0.22). Verified on Linux (unit
tests, the examples and templates played to the end, Studio driven with the
mouse and keyboard) and in CI on Windows and macOS.

## The services

| Service | What it holds | While the game runs |
|---|---|---|
| **World** | The level: everything you place in the Scene view. | Drawn and simulated; its scripts run. |
| **Atmosphere** | Settings: the background colour and the darkness (lights show where it is dark). | The level is drawn with them. |
| **Shared** | Objects and module scripts for the server and the players' computers. | Not in the level: a script puts a copy in with `World.spawn("Name")`. Its module scripts can be required by every script. |
| **Server Scripts** | Scripts, module scripts and folders. | Its scripts run on the server when the game starts (playing alone: on your computer). Never sent to players. |
| **Server Vault** | Objects and module scripts only the server has. | Not in the level, never sent to players; server scripts put copies in with `World.spawn`. |
| **Audio** | Settings: the music that plays from the start, and how loud. | It plays for everyone, looping. |
| **Teams** | Teams of players. | Arrives in Milestone 23. |
| **Chat** | Text chat and its settings. | Arrives in Milestone 24. |

Services cannot be deleted, renamed, moved or copied, and each holds only what
it should: Studio refuses a sprite in Server Scripts (*put objects in Server
Vault*), and anything at all in Atmosphere, Audio, Teams and Chat, which keep
settings: click one in the Explorer to change them in Properties.

The World is the level as it always was: its entities are the scene's
top-level entities. Projects made before version 0.22 open with everything
in the World and the other services empty, and are saved in the new format
([project-format.md](project-format.md#scene-files)).

## Scripts in the tree

There are three ways a script runs:

- **On an entity** (a behaviour; [scripting.md](scripting.md#behaviours-and-instances)):
  *Add Script* in Properties. It runs for that entity: a coin, a door, an
  enemy. `self.entity` is the entity.
- **In Server Scripts**: right-click Server Scripts in the Explorer,
  *Create > Script...*, give it a name. It runs once the game starts, for
  the whole game: the rules, the score, what happens when players join. It
  is written like a behaviour (`Start`, `Tick`, `PlayerJoined`, ...) and its
  `self.entity` is its item in the tree. The Toolbox's rules (*Collect-All
  Rules*) go there by themselves.
- **As a module script**: right-click Shared (or Server Scripts, or Server
  Vault), *Create > Module Script...*. It is not run by itself: other scripts
  ask for it with `require`.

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

Where a module script lives decides who may use it. Today every script runs
on the server, so all of them can be required everywhere; when scripts run
on the players' computers (Milestone 23), those can require only the module
scripts in Shared.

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
Explorer, then those in Server Scripts.

## Limitations

- Each scene (level) has its own services; the game has one tree per scene.
- The game's download still contains what Server Scripts and Server Vault
  hold (it is never sent while playing); from Milestone 23 the players'
  download leaves it out.
- `require` takes a name (text), not a path or an entity.
- Teams and Chat are only places in the tree until their milestones.

Design and rationale: [ADR 0047](adr/0047-game-structure.md).
