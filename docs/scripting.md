# Scripting guide (API version 1)

Games customise behaviour with **Luau** scripts attached to entities. Luau
is the language; the functions scripts call (`Game`, `World`, `Entity`, ...)
are Project Pixel's own gameplay API. Full API list:
[scripting-api.md](scripting-api.md) (generated from the engine source).

Status: implemented in Milestone 2. Verified on Linux (GCC, Clang,
AddressSanitizer), Windows (MSVC in CI, MinGW under Wine) and macOS (CI).

## Quick start

1. Write a behaviour, e.g. `scripts/spinner.luau`:

   ```lua
   local Spinner = {
       properties = {
           speed = 90, -- degrees per second; scenes can override this
       },
   }

   function Spinner:Tick(dt)
       self.entity.rotation += self.speed * dt
   end

   return Spinner
   ```

2. List it in `project.json`:

   ```json
   { "id": "<new guid>", "type": "script", "name": "Spinner", "path": "scripts/spinner.luau" }
   ```

3. Attach it to an entity: in Studio, select the entity, choose **Add
   Script** in the Properties panel and pick it (Properties then lists its
   values). In a scene file the same looks like:

   ```json
   "Scripts": [ { "script": "<the script's asset id>", "properties": { "speed": 180 } } ]
   ```

4. Run `px-player`. While it runs, edit the script and press **F5**: the
   project, scenes and scripts are reloaded from disk without recompiling
   or restarting the program. If the new version has an error, the current
   game keeps running and the error is shown on screen.

Scripts that run the whole game (rules, score) go in **Server Scripts**, and
code that scripts share goes in **module scripts**, which they get with
`require("Name")`: see [game-structure.md](game-structure.md).

Studio's [script editor](studio.md#the-script-editor) colours Luau,
suggests the API (and your script's properties and the components' fields)
as you type, marks the line of an error and lists the whole API beside the
code.

The example project has three scripts worth reading:
[coin.luau](../examples/platformer/scripts/coin.luau) (trigger + score),
[moving_platform.luau](../examples/platformer/scripts/moving_platform.luau) (Tick + movement),
[level_rules.luau](../examples/platformer/scripts/level_rules.luau) (events + win condition).

The starter library behind Studio's Toolbox has more, each short and
commented, in [library/scripts](../library/scripts):
[hazard.luau](../library/scripts/hazard.luau) (sends the player back with `entity:respawn()`),
[checkpoint.luau](../library/scripts/checkpoint.luau) (moves `entity.spawnPoint`),
[key.luau](../library/scripts/key.luau) and [lock_block.luau](../library/scripts/lock_block.luau)
(one script opening others through an event),
[patrol.luau](../library/scripts/patrol.luau), [spring.luau](../library/scripts/spring.luau),
[goal.luau](../library/scripts/goal.luau) and [sign.luau](../library/scripts/sign.luau).

## Behaviours and instances

A script file is a **module**: its top-level code runs once when the game
loads, and it must `return` a **behaviour table**. The table may contain:

- lifecycle functions (`Start`, `Tick`, `TriggerEnter`, `TriggerExit`, `Destroy`),
- a `properties` table of defaults,
- any helper functions (`function Coin:award() ... end`).

Every script attached to an entity (its `Scripts` component) gets its own
**instance**: a table whose fields are `entity` (the owning Entity) plus
every property, and which inherits the behaviour's functions. Inside
handlers `self` is the instance, so per-entity state lives on `self`
(`self.collected += 1`). An entity can have several scripts (up to 16), for
example a `Coin` and a `Bob` behaviour; each is a separate instance with its
own properties, and they run in the order they are attached.

**Properties** are how scenes configure a behaviour without code. Defaults
are declared in `properties`; the values set in the scene (Studio's
Properties panel, or `properties` in the file) override them.
Allowed types are number, boolean, string and vector (`Vec2(x, y)` in Luau,
`[x, y]` in JSON). A scene that sets an undeclared property or the wrong type
fails to load with a message like:

```
Entity 'Moving Platform': scripts/moving_platform.luau has no property 'sped' (did you mean 'speed'?)
```

This strictness is deliberate: Studio's property inspector and visual
scripts rely on it.

## Lifecycle

| Event | When | Arguments |
|---|---|---|
| `Start()` | once, at the beginning of the first tick after the instance exists; every scene entity already exists | |
| `Tick(dt)` | every tick, after all `Start`s of that tick | fixed tick length in seconds |
| `TriggerEnter(other)` | something that moves (a character or a [physics body](physics.md)) begins to overlap a trigger collider; **both** entities receive it | the other Entity |
| `TriggerExit(other)` | the overlap ends, or the other entity is destroyed | the other Entity |
| `Destroy()` | just before the entity is removed (it is still readable) | |
| `PlayerJoined(player)` | a player joined (alone: once, at the start); every started instance receives it | the player's character |
| `PlayerLeft(player)` | a player left; their character is removed right after | the player's character |
| `PlayerAway(player)` | multiplayer, on the server: the player's app went to the background or their connection was lost; their character stands still and `Player.away` is true ([multiplayer.md](multiplayer.md#staying-connected)) | the player's character |
| `PlayerBack(player)` | the player came back to their place; if they do not, `PlayerLeft` follows instead | the player's character |

Behaviours only pay for what they define: an instance without `Tick` costs
nothing per tick.

### Execution order

Within one tick (`GameSession::tick`):

1. `Start` for every instance that has not started, in **hierarchy order**
   (the order of Studio's Explorer panel: parents before children), and for
   an entity's several scripts in attachment order.
2. `PlayerLeft`, `PlayerJoined`, then `PlayerAway`/`PlayerBack` for players
   who left, joined, went away or came back since the last tick (multiplayer; the characters of new players have had their
   own `Start` in step 1).
3. `Tick` for every started instance, in the same order.
4. Moving solids carry the bodies standing on them.
5. Platformer and top-down controllers (each character with its own
   player's input), then kinematic movement and collision.
6. Trigger overlaps are compared with the previous tick: exits first, then
   enters, each in a stable order; each pair is delivered to the trigger's
   script, then to the other entity's script.
7. Kill plane, sprite animation, cameras.

After phases 1, 2, 3 and 6 the engine **flushes**: entities destroyed during
the phase are removed together with their children (partners get
`TriggerExit`; the entity and then each descendant get `Destroy`), then
queued custom events are delivered. Flushing repeats until nothing is left
(bounded by the event limit).

Consequences worth knowing:

- `entity:destroy()` is deferred: the entity stays valid until the phase ends.
- Events sent with `Events.emit` are delivered after the phase, never
  re-entrantly inside `emit`.
- Order depends only on the scene, so a game behaves identically every run.

### Errors and failure policy

- **Load-time errors stop the game from starting** (like a broken scene
  file): syntax errors, a module that errors or does not return a table,
  non-function lifecycle fields, unknown or mistyped properties, a script
  attachment that refers to a missing asset. Messages name the file and line.
- **Runtime errors disable only the failing instance.** The error is logged
  with script, entity, event, `file:line` and a traceback, counted in
  `GameState::scriptErrors`, raised as a `ScriptError` game event and shown
  on screen by `px-player`. The instance receives no further callbacks and
  its event listeners are removed; everything else keeps running.
  One broken coin does not stop the game, and a broken `Tick` does not
  flood the log 60 times a second.
- Misspelled lifecycle functions (`function Coin:Tik()`) produce a warning
  at load, because they would otherwise silently never run.
- When a session ends (restart, reload, quit), instances are released
  without calling `Destroy`.

## Sandbox

Scripts are untrusted: they come from creators and will be downloaded by
players. The sandbox is enforced by the engine, not by convention.

**Not available to scripts** (tested in `tests/test_scripting.cpp`):
`io`, `os`, `debug`, `package`, `load`/`loadstring`, `dofile`,
`loadfile`, `getfenv`, `setfenv`, `collectgarbage`, `gcinfo`, `newproxy`.
(`require` is the engine's own: it finds the game's module scripts by name
and nothing else; [game-structure.md](game-structure.md#module-scripts-and-require).)
There is no file, network, process, clock or environment access of any
kind. Native code generation (JIT) is not compiled in.

**Available:** the Luau base library (minus the above), `string`, `table`,
`math`, `utf8`, `bit32`, `buffer`, `vector`, `coroutine`, and the engine API.

**Isolation:**

- Every built-in and engine table is read-only (`math.floor = nil` fails),
  and so are the shared string and vector metatables.
- Each script file has its own global environment: a global set by one
  script is invisible to others. (`_G` is the shared, read-only table.)
- `Entity` values are opaque handles with a locked metatable; scripts
  cannot add fields to them or replace their behaviour.
- Bytecode is only produced by the engine's compiler from source. The VM
  never loads bytecode from elsewhere (Luau does not verify bytecode).

### Resource limits

All limits live in `scripting::ScriptLimits` and are per session (one VM):

| Limit | Default | When exceeded |
|---|---|---|
| Memory for all scripts | 64 MiB | the allocation fails, the running callback errors with "out of memory", garbage is collected, the instance is disabled |
| Steps per callback (loop iterations + calls) | 5,000,000 | the callback errors with "exceeded its CPU budget"; catching that error with `pcall` does not help, every later step fails too |
| Wall-clock time per callback | 0.5 s | as above ("ran longer than 500 ms"); backstop for slow non-looping code |
| Event deliveries per tick | 10,000 | remaining events are dropped and an error is reported |
| `print`/`warn` lines per tick | 100 (1,000 chars each) | further lines are dropped with one notice |
| Script source size | 1 MiB | the project fails to load |
| Call depth | 20,000 nested calls (Luau) | "stack overflow" error |

The step limit is **deterministic**: the same script fails at the same
point on every machine, which matters for servers and replays. The
wall-clock limit is not deterministic and only exists as a safety net.

### What the sandbox does not (yet) protect against

Be clear about the remaining risks:

- **Total CPU per tick.** Limits are per callback, so 10,000 instances each
  using most of their budget can still stall a tick. A per-tick budget
  belongs with server hosting (Milestone 4/6).
- **Luau VM bugs.** The VM is a dependency; a bug in it could escape the
  sandbox. Mitigations: keep Luau updated (`tools/update_luau.py`), run game
  servers in isolated containers (Milestone 6), fuzz the script loader.
- **Engine API bugs.** Each binding validates its arguments, but new API
  must be reviewed with the same care (see CONTRIBUTING.md).
- **Host memory outside the VM.** Entity handles and queued events are
  bounded by the scene size and the event limits, not by the 64 MiB cap.

## Determinism

Simulation results must not depend on the machine (replays, tests,
server/client agreement). Scripts get only deterministic inputs:
`Game.time()` is simulated time, not the clock; there is no `os.time` or
`os.clock`; `math.random` is seeded from the session seed. The scripted
example level is replayed twice in a test and must end bit-identical; it
also ends at the same position on Linux and Windows builds.

## Multiplayer: realms and authority

Scripts run in a **realm**:

- **Authority**: where game state is decided: the session when playing
  alone, the server (`px-server`, or a player's `--host` window) in
  multiplayer. The World's behaviours and the scripts in Server Scripts run
  here.
- **Client**: each player's own computer. The scripts in Player Screen,
  Player Setup and Loads First run here
  ([client-scripts.md](client-scripts.md)): they see the level but change
  only that player's own items, and talk to the server with messages.

Every API member is marked *all*, *authority*, *client* or *all (client: own
items)* in [scripting-api.md](scripting-api.md). Functions a realm may not
use are **not registered at all** there, and every write is checked: client
scripts change only their own items, and server scripts never see them. The
line is the same playing alone, in Studio and online.

| | Realm | Why |
|---|---|---|
| `Game.addScore`, `Game.setObjective`, `Game.completeLevel`, `Data`, `Store`, `World.spawn`, `Sound` | authority only | score, saved data, purchases and the level are trusted state |
| `entity:destroy()`, `entity:set(...)`, assigning `entity.position` etc., `Tween.to` | all (client: own items) | the level's state comes from the server; a player's own screen is theirs |
| `Players.localPlayer()`, `Events.toServer`, `Events.onServer` | client only | a player's computer and its link to the server |
| `Events.toPlayer`, `Events.toAllPlayers`, `Events.onPlayer` | authority only | the server's link to the players' computers |
| `Chat.send`, `Chat.sendTo`, `Chat.onMessage` | authority only | the chat is checked where the game is decided ([chat.md](chat.md)) |
| queries (`World.find`, `entity.position`, `Game.getScore`, `Input.isDown`, `Teams.getAll`) | all | reading is safe; on clients they read what the server sent |
| `Events.emit/on/off` | all | each VM has its own event bus; only `toServer` / `toPlayer` cross between them |

Players: each player's character is an entity with a `Player` component.
`Players.getAll()` lists them, `entity.playerName` and `entity.playerId`
say who controls one, `entity.team` which [team](teams.md) they are on,
`Input.isDown(action, player)` reads one player's input (without `player`:
any player's), `Input.moveVector(player)` how far their stick or touch
joystick is pushed ([analog movement](input-devices.md#analog-movement)),
`Input.vibrate(strength, seconds, player)` makes their phone or gamepad
[vibrate](input-devices.md#vibration), and `PlayerJoined`/`PlayerLeft`
announce arrivals. Playing
alone, the same calls see the one local player. See
[multiplayer.md](multiplayer.md#making-games-for-several-players).

## API versioning

- The engine provides scripting API version 1
  (`project::kScriptApiVersion`). Projects declare the version they target
  in `settings.scripting.apiVersion`; a project that needs a newer version
  is refused with a message asking to update the engine.
- Adding functions, properties or events is backwards compatible and keeps
  the version.
- Renaming, removing or changing the meaning of a member is a breaking
  change: it requires a new API version, and the old version must keep
  working for existing projects (or be migrated) until it is retired.

## Performance notes

- Lifecycle handlers are resolved once per behaviour; calls do no string
  lookups.
- An Entity handle is created once per entity and reused, so reading
  `self.entity` allocates nothing; positions are native Luau vectors
  (no allocation).
- Measured (test "Performance: scripted Tick cost stays small"): 1,000
  instances with a `Tick` that reads and writes rotation and position, plus
  5,000 instances without `Tick`: about 0.7 ms per tick in an optimised
  build (6 ms in a debug build). Script memory: about 1.2 MiB.
- Trigger detection checks every trigger against every moving body each
  tick. That is fine at the current scale; a spatial broadphase is needed
  before large worlds.

## Saved player data

`Data.get(player, key)`, `Data.set(player, key, value)` and
`Data.increment(player, key, amount?)` keep numbers, booleans, text and
vectors for each player between visits. On the platform they are stored per
game and account and loaded before `PlayerJoined`; played locally they last
until Studio or the player closes (Studio keeps them between plays). They
are authority-only, like `Game`. Limits and details:
[platform.md](platform.md#saved-player-data).

```lua
function Coin:TriggerEnter(other)
    if other:hasComponent("Player") then
        Data.increment(other, "coins", self.value)
    end
end
```

## Leaderboards

`Leaderboard.submit(player, board, score)`, `Leaderboard.best`,
`Leaderboard.rank` and `Leaderboard.top` work with the boards the project
declares; on the platform the best of each account is shared by everyone
who plays the game. Authority-only. Details:
[leaderboards.md](leaderboards.md).

## Groups

`Groups.of(player)` lists the [groups](website.md#groups) a player is in,
each `{id, name, role, rank}`; `Groups.isIn(player, group)`,
`Groups.rankIn(player, group)` (0 when not in it) and
`Groups.roleIn(player, group)` (the role's name, or nil) ask about one
group by its number (the end of its page's address, `#group=NUMBER`).
Ranks go from 1 (new members) to 255 (the owner). Authority-only.

```lua
function Door:PlayerJoined(player)
    if Groups.rankIn(player, self.group) >= 50 then
        Chat.sendTo(player, "Testers may go through the blue door.")
    end
end
```

- **Online** (on the platform), they are the player's real groups, read
  when they join. A player who hides their groups shows only their main
  group and the game's own group. At most 100 groups.
- **In Studio and playing on this computer** every player is in the
  project's **test groups**: *Project Settings > Groups When Testing*
  (number, name, role and rank of up to 10 groups; `testGroups` in
  [project.json](project-format.md#projectjson)). A game server without a
  platform (`px-server` on its own) uses them too.

The top-down example's `makers_welcome.luau` greets members of the example
group by their role.

## The store

`Store.prompt(player, product)` asks a player whether to buy something the
project sells (`products`); the engine shows the question, never the game.
After a yes, every behaviour hears `Purchased(player, product)`.
`Store.owns` tells passes they have; `Store.price` the price.
Authority-only. In Studio and playing alone purchases are tests. Details:
[store.md](store.md).

## Any component

Every component field in [components.md](components.md) can be read with
`entity:get(component, field)` and, by authority scripts, changed with
`entity:set(component, field, value)`: numbers, booleans, text, vectors,
colours (`"#rrggbbaa"`), assets (by name), entities and lists of text.
Values are checked like a scene file (ranges, choices, lengths), and a
misspelt name gets a "did you mean" hint.

```lua
local lamp = World.find("Lamp")
lamp:set("Light", "radius", 96)
lamp:set("Sprite", "texture", "Lamp On")   -- an image, by its asset name
print(lamp:get("Light", "color"))          -- "#ffecc8ff"
```

`entity:addComponent(name)` adds a component with its default values (and the
ones it needs); `entity:removeComponent(name)` removes one (not Transform,
Scripts, Player or PrefabInstance; an error if another component needs it).
`World.setTile(position, tile)` changes a tile (-1 empties it); solid tiles
block from the next movement on, for doors, digging and building.

## Tweens

`Tween.to(entity, goals, seconds, options)` changes values smoothly: positions,
rotations, scales, colours, transparency and any number, vector or colour field
(`"Light.radius"`, `"Bar.value"`). They advance with the simulation before
`Tick`, so they are deterministic and their results replicate like any change.

```lua
-- A door slides up, waits, comes back down, then says so.
Tween.to(door, { position = door.position + Vec2(0, -32) }, 0.6, {
    easing = "outQuad", yoyo = true, loops = 1, delay = 0.2,
    done = function() Game.setObjective("The door closed again") end,
})
-- A coin bobs forever.
Tween.to(coin, { localPosition = Vec2(0, -3) }, 0.8, { easing = "inOutSine", loops = -1, yoyo = true })
```

Goals: `position` (in the world), `localPosition`, `rotation`, `scale`,
`tint`, `alpha` (0-1, Sprite or Text), `textColor` and `"Component.field"`.
Easings: linear, inQuad, outQuad (the default), inOutQuad, inCubic, outCubic,
inOutCubic, inSine, outSine, inOutSine, inBack, outBack, inOutBack, outBounce
and outElastic. A newer tween of the same value takes over from an older one;
`Tween.cancel(id or entity)` stops tweens without calling `done`. At most 4096
run at once.

## Physics, paths, effects and game UI

`Physics.raycast`, `Physics.overlap`, `Physics.findPath`,
`entity:applyImpulse` and `entity.spin` are in [physics.md](physics.md);
`entity:emit` (particle bursts) and lighting in [effects.md](effects.md);
panels, bars and buttons in [game-ui.md](game-ui.md).

## Cameras

`Camera.main()` is the main camera, `Camera.getAll()` every camera, and
`Camera.shake(strength, seconds)` shakes the view. Zoom, turn, follow
settings and where a view goes on the screen are Camera fields, changed
with `entity:set`: [cameras.md](cameras.md).

```lua
Camera.main():set("Camera", "zoom", 1.5)
Camera.shake(6, 0.35)
```

## Layers

`Layers.get("Clouds")` (or a layer number) finds a layer's item in the
Layers service, `Layers.getAll()` lists them. Parallax, drifting,
repeating, the tint and hiding are Layer fields, changed with `entity:set`
or a tween: [layers.md](layers.md#scripts).

```lua
Layers.get("Roof"):set("Layer", "visible", false)
Tween.to(Layers.get("Sky"), {["Layer.tint"] = "#ff9a5c"}, 3)
```

## Sound and text

`Sound.play`, `Sound.playAt`, `entity:playSound`, `Sound.playFor` and the
music functions start sounds by asset name; `entity.soundPlaying` starts and
stops an AudioSource. Authority-only; in multiplayer the server sends each
player the sounds meant for them. `entity.text` and `entity.textColor`
change what a Text component shows, and `entity.visible` hides it; a text
that types out letter by letter has `entity:skipTyping()`,
`entity:restartTyping()` and `entity:isTyping()`. Details:
[audio.md](audio.md) and [text.md](text.md).

```lua
function Coin:TriggerEnter(other)
    if other:hasComponent("Player") then
        Sound.playAt("Coin", self.entity.position)
        World.find("Score").text = "SCORE " .. Game.getScore()
    end
end
```

## Visual scripting

Visual scripts (`*.graph.json`) are behaviours made of nodes. They compile to
Luau and run exactly like scripts, so they mix freely with Luau behaviours on
the same entity and talk to them through properties and `Events`. Every
function, method and property in the API is a node. See
[visual-scripting.md](visual-scripting.md).

## Hierarchy

Entities can have a parent (drag them onto each other in Studio's Explorer,
or `parent` in the scene file). In scripts:

- `entity.position` and `entity.rotation` are **world** values; assigning
  them moves the entity in the world (its children follow).
- `entity.localPosition` and `entity.localRotation` are relative to the
  parent (the `Transform` values); `entity.scale` is always relative.
- `entity.parent` is the parent or `nil`; `entity:getChildren()` lists the
  direct children; `entity:setParent(other)` (authority only) re-parents the
  entity and keeps it where it is in the world.
- `entity:destroy()` also destroys the children.

For entities without a parent nothing changed: world and local values are
the same, so version 1 scripts behave exactly as before.

## Limitations of version 1
- Scripts cannot create entities yet (needs prefabs, Milestone 3/5).
- Scripts can read and write only the members listed in the API reference;
  component access is not generic yet.
- No script debugger or breakpoints; errors carry file, line and traceback.
- Moving solids carry bodies standing on them but do not push bodies
  sideways.
