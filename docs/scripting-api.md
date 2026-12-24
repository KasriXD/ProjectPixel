# Scripting API reference (version 1)

<!-- Generated from engine/scripting/src/Api.cpp by `px-headless --print-api-reference`.
     Do not edit by hand: the test "API reference document is up to date" fails if this
     file differs from the generated text. -->

Guide and examples: [scripting.md](scripting.md). *Available in*: **all** means authority and client scripts; **authority** means only where game state is decided (single-player session, server: the scripts of the World and Server Scripts); **client** means only client scripts (Loads First, Player Setup, Player Screen: [client-scripts.md](client-scripts.md)); **all (client: own items)** means client scripts may use it only on their own items. *Pure* members have no side effects (data nodes in visual scripting).

## Lifecycle

Functions a behaviour table may define. The engine calls them; see the lifecycle rules in scripting.md.

| Member | Kind | Available in | Description |
|---|---|---|---|
| `function Behaviour:Start()` | event | all | Runs once, before the first Tick, after every entity of the scene exists. Set up state here. |
| `function Behaviour:Tick(dt: number)` | event | all | Runs every simulation tick (60 per second by default). dt is the fixed tick length in seconds. Only behaviours that define Tick cost anything per tick. |
| `function Behaviour:TriggerEnter(other: Entity)` | event | all | A character (KinematicBody) or a physics body started overlapping a trigger collider. Both entities receive it. |
| `function Behaviour:TriggerExit(other: Entity)` | event | all | The overlap ended, or the other entity was destroyed. |
| `function Behaviour:Destroy()` | event | all | The entity is about to be removed. It is still readable here. Not called when the whole session ends. |
| `function Behaviour:PlayerJoined(player: Entity)` | event | all | A player joined; `player` is their character. Every behaviour receives it, after the character's own Start. Playing alone, it runs once for the player at the start. |
| `function Behaviour:PlayerLeft(player: Entity)` | event | all | A player left the game. Their character is still readable here and is removed right after. |
| `function Behaviour:PlayerAway(player: Entity)` | event | authority | A player's app went to the background (a call, the home button) or their connection was lost. Their character stays, standing still, and Player.away is true; the server keeps their place for a minute (docs/multiplayer.md#staying-connected). Pause a turn or wait for them here. |
| `function Behaviour:PlayerBack(player: Entity)` | event | authority | The player came back to their place (their app is in front again, or they reconnected). If they do not come back in time, PlayerLeft follows instead. |
| `function Behaviour:Purchased(player: Entity, product: string)` | event | authority | A player bought a product of the game (docs/store.md), after Store.prompt and their yes. Every behaviour receives it; give them what they bought here. Passes stay theirs (Store.owns); consumables can be bought again. |

## Globals

Global functions.

| Member | Kind | Available in | Description |
|---|---|---|---|
| `Vec2(x: number, y: number): vector` | global, pure | all | Creates a 2D vector (a Luau vector with z = 0). Supports + - * / and the vector library. |
| `print(...: any)` | global | all | Writes a line to the game log, prefixed with the script name. Limited to 100 lines per tick. |
| `warn(...: any)` | global | all | Like print, as a warning. |
| `require(name: string): any` | global | all | What the module script called `name` (its name in the Explorer) returns: its code runs the first time it is required, and every script gets the same value after that. Share functions and tables between scripts this way: `local Utils = require("Utils")`. Errors when there is no module of that name, when modules require each other in a loop, or when the module does not end with `return` and one value. |

## Game

Game state. Changes are authoritative and, in multiplayer, will be replicated to clients.

| Member | Kind | Available in | Description |
|---|---|---|---|
| `Game.addScore(amount: number)` | function | authority | Adds a whole number (may be negative) to the score. |
| `Game.getScore(): number` | function, pure | all | The current score. |
| `Game.getObjective(): string` | function, pure | all | The objective line currently shown on the HUD (empty if none). |
| `Game.setObjective(text: string)` | function | authority | Sets the objective line shown on the HUD (at most 200 characters). |
| `Game.completeLevel(message: string?)` | function | authority | Ends the level successfully and shows the message. |
| `Game.isLoaded(): boolean` | function, pure | all | Whether the game has loaded on this computer (always true for server scripts). The loading screen (Loads First) shows until it has. |
| `Game.time(): number` | function, pure | all | Simulated seconds since the session started (deterministic; not the wall clock). |
| `Game.tickCount(): number` | function, pure | all | Number of ticks simulated so far. |

## World

Finding entities in the running scene.

| Member | Kind | Available in | Description |
|---|---|---|---|
| `World.find(name: string): Entity?` | function, pure | all | The first entity with this name (in hierarchy order), or nil. |
| `World.atmosphere(): Entity?` | function, pure | all | The Atmosphere service (docs/game-structure.md), whose darkness scripts can read and change: `World.atmosphere():set("Lighting", "ambient", "#202040")`, or tween "Lighting.ambient" for a sunset. It cannot be destroyed or moved, and takes no other component. nil in a scene without services. |
| `World.findById(id: string): Entity?` | function, pure | all | The entity with this id, or nil. |
| `World.findWithTag(tag: string): {Entity}` | function, pure | all | All entities with the tag, in hierarchy order. |
| `World.tileAt(position: vector): number?` | function, pure | all | The tile number at a world position (from the tilemap drawn on top there), or nil where there is no tile. |
| `World.tileHasTag(position: vector, tag: string): boolean` | function, pure | all | True if a tile at the world position has the tag in its tileset (e.g. "water"; see docs/tilesets.md). |
| `World.setTile(position: vector, tile: number, tilemap: Entity?): boolean` | function | authority | Changes the tile at a world position (-1 empties it) in `tilemap`, or in the tilemap drawn on top there. Solid tiles block from the next movement on. Returns false when no tilemap covers the position. |
| `World.spawn(prefab: string, position: vector?, parent: Entity?): Entity` | function | authority | Creates a copy of an object in Shared or Server Vault, or else of a prefab (by its name in the Explorer or the project), in the level and returns its root. It is placed at `position` (world; default: the parent's position, or [0, 0]), under `parent` if given. The entities exist at once; their scripts start at the next tick. At most 1000 entities can be spawned per tick. |

## Input

Input actions defined in the project's `input.actions`.

| Member | Kind | Available in | Description |
|---|---|---|---|
| `Input.isDown(action: string, player: Entity?): boolean` | function, pure | all | True while the action is held this tick: by `player` (a character) if given, otherwise by any player. Unknown action names are errors. |
| `Input.wasPressed(action: string, player: Entity?): boolean` | function, pure | all | True on the tick the action went down (for `player`, or for any player). |
| `Input.moveVector(player: Entity?): Vec2` | function, pure | all | Where the player is pushing, as a vector at most 1 long (right and down positive): a touch joystick's or gamepad stick's direction and how far it is pushed, or else the move_ actions (a diagonal is 1 long). For `player` (a character) if given, otherwise any player. Built-in controllers already walk slower when it is pushed only part of the way (docs/input-devices.md#analog-movement). |
| `Input.vibrate(strength: number, seconds: number?, player: Entity?)` | function | all | Makes the phone (or the gamepad) vibrate: `strength` from 0 to 1, for `seconds` (default 0.1, at most 2). On the server, `player`'s device, or everyone's without it; in client scripts and playing alone, this device. Players who turned vibration off feel nothing; computers without a vibrating device ignore it (docs/input-devices.md#vibration). |

## Camera

The views of the game: the main camera, all of them, shakes (docs/cameras.md). A camera's settings (zoom, rotation, area, follow settings) are its Camera component's fields: `entity:set("Camera", "zoom", 2)`.

| Member | Kind | Available in | Description |
|---|---|---|---|
| `Camera.main(): Entity?` | function, pure | all | The main camera: the first enabled Camera in the world (sounds are heard from it). Change its settings with entity:set, e.g. `Camera.main():set("Camera", "zoom", 2)`. |
| `Camera.getAll(): {Entity}` | function, pure | all | Every camera in the world, enabled or not, in the scene's order: turn one on and the others off to switch views. |
| `Camera.shake(strength: number, seconds: number?, camera: Entity?)` | function | all | Shakes the view `strength` world units (0 to 1000) for `seconds` (default 0.4, at most 10), fading out; every enabled camera, or only `camera`. A weaker shake than the one going on is not noticed. On the server every player sees it; in client scripts only this device. Players can make shakes weaker or turn them off in the menu (docs/cameras.md#shake). |

## Layers

Drawing layers (docs/layers.md): the Layer items in the Layers service, by name or number. A layer's settings (parallax, drifting, repeating, tint, hidden) are its Layer component's fields: `Layers.get("Hills"):set("Layer", "parallax", Vec2(0.3, 0.3))`.

| Member | Kind | Available in | Description |
|---|---|---|---|
| `Layers.get(layer: string | number): Entity?` | function, pure | all | The layer with this name or number (its Layer item in the Layers service; the first one), or nil. Change how it looks with entity:set, e.g. `Layers.get("Clouds"):set("Layer", "scroll", Vec2(-20, 0))`, or tween "Layer.tint" to fade it. Client scripts may change layers too, for this device only. |
| `Layers.getAll(): {Entity}` | function, pure | all | Every layer (the Layer items in the Layers service), in the order of the tree. |

## ScreenEffects

Screen effects (docs/screen-effects.md): the glow, colour grading, blur, distortion, old screen and shader effects in the Screen Effects service, by name. An effect's settings are its component's fields: `ScreenEffects.get("Night"):set("ColorGrade", "enabled", true)`.

| Member | Kind | Available in | Description |
|---|---|---|---|
| `ScreenEffects.get(name: string): Entity?` | function, pure | all | The screen effect with this name in the Screen Effects service (the first one), or nil. Turn it on or off or change it with entity:set, e.g. `ScreenEffects.get("Blur"):set("Blur", "enabled", true)`, or tween "ColorGrade.saturation". Client scripts may change effects too, for this device only. |
| `ScreenEffects.getAll(): {Entity}` | function, pure | all | Every screen effect in the Screen Effects service, in the order they are worked out. |

## Players

The people playing. Each has a character: a copy of the scene's Player entity in multiplayer, the scene's Player entity when playing alone.

| Member | Kind | Available in | Description |
|---|---|---|---|
| `Players.getAll(): {Entity}` | function, pure | all | Every player character (entities with a Player component), in the order they joined. |
| `Players.count(): number` | function, pure | all | How many player characters there are. |
| `Players.localPlayer(): Entity?` | function, pure | client | The character of the player whose computer runs this client script (nil until it has spawned). |

## Teams

Teams of players: the teams in the Teams service, by name (docs/teams.md). A character's team is `entity.team`.

| Member | Kind | Available in | Description |
|---|---|---|---|
| `Teams.getAll(): {string}` | function, pure | all | The names of the teams in Teams, in order. |
| `Teams.color(team: string): string` | function, pure | all | A team's colour, as "#rrggbbaa". |
| `Teams.players(team: string): {Entity}` | function, pure | all | The characters of the players on a team. |

## Data

Saved player data: values kept for each player between visits (docs/platform.md#saved-player-data). Loaded before PlayerJoined, saved while they play and when they leave.

| Member | Kind | Available in | Description |
|---|---|---|---|
| `Data.get(player: Entity, key: string): any?` | function, pure | authority | The value saved for `player` (a character) under `key`, or nil. On the platform saved data is kept per game and account; played locally it lasts until the program closes. |
| `Data.set(player: Entity, key: string, value: any?)` | function | authority | Saves a number, boolean, string or vector for `player` under `key`; nil removes it. Keys are 1-50 letters, digits, '_', '-' or '.'; a player has at most 200 values (64 KiB) per game. |
| `Data.increment(player: Entity, key: string, amount: number?): number` | function | authority | Adds `amount` (default 1) to a saved number (missing counts as 0) and returns the new value. |

## Groups

The groups a player is in and their role in each (docs/scripting.md#groups): on the platform their real groups, loaded with their saved data before PlayerJoined; elsewhere the project's test groups.

| Member | Kind | Available in | Description |
|---|---|---|---|
| `Groups.of(player: Entity): { {id: number, name: string, role: string, rank: number} }` | function, pure | authority | The groups `player` (a character) is in, as tables with the group's number, its name, the name of the player's role and its rank (1 to 255; 255 is the owner). On the platform these are the player's real groups (only their main group and the game's own group when they keep their groups to themselves); elsewhere they are the project's test groups (Project Settings > Groups When Testing). |
| `Groups.rankIn(player: Entity, group: number): number` | function, pure | authority | The rank of `player`'s role in the group with this number (1 to 255; 255 is the owner), or 0 when they are not in it. The number is on the group's page (its address ends in #group=NUMBER). |
| `Groups.roleIn(player: Entity, group: number): string?` | function, pure | authority | The name of `player`'s role in the group, or nil when they are not in it. |
| `Groups.isIn(player: Entity, group: number): boolean` | function, pure | authority | Whether `player` is in the group with this number. |

## Leaderboard

Leaderboards declared in project.json (`leaderboards`): each player's best score, shared between everyone who plays the game on the platform (docs/leaderboards.md).

| Member | Kind | Available in | Description |
|---|---|---|---|
| `Leaderboard.submit(player: Entity, board: string, score: number): boolean` | function | authority | Records a score for `player` (a character) on a leaderboard declared in project.json; each player keeps their best. Returns true when the score is their new best. On the platform the scores of every player of the game are kept; played locally they last until the program closes. |
| `Leaderboard.best(player: Entity, board: string): number?` | function, pure | authority | The player's best score on the board, or nil. |
| `Leaderboard.rank(player: Entity, board: string): number?` | function, pure | authority | The player's place on the board (1 is best; equal scores share a place), or nil without a score. |
| `Leaderboard.top(board: string, count: number?): { {rank: number, name: string, score: number} }` | function, pure | authority | The best `count` (default 10, at most 100) scores, best first, as tables with rank, name and score. On the platform the list is refreshed from it every few seconds. |

## Store

Things the game sells for Pixels, declared in project.json (`products`): passes (bought once, kept) and consumables (bought again and again). The engine asks the player; the platform charges the published price. In Studio and when playing alone, purchases are tests: nothing is charged (docs/store.md).

| Member | Kind | Available in | Description |
|---|---|---|---|
| `Store.prompt(player: Entity, product: string): boolean` | function | authority | Asks the player whether to buy a product declared in project.json (`products`); the engine shows the question with the price, not the game. If they buy it, Purchased(player, product) runs. Returns false when nothing is asked: they own that pass already, or are being asked about something else. |
| `Store.owns(player: Entity, product: string): boolean` | function, pure | authority | Whether the player has a pass (bought before, here or on the website). Always false for consumables. |
| `Store.price(product: string): number` | function, pure | authority | The product's price in Pixels, as declared in project.json. |

## Sound

Sound effects and music (docs/audio.md). Sounds are named by their asset name, as Studio shows it (e.g. "Coin"). Volume 1 (the default) plays a sound as recorded, up to 4; pitch is 0.25..4 (2 is an octave up and twice as fast). At most 32 sounds start per tick; more are an error. In multiplayer every player hears them unless they are played for one player.

| Member | Kind | Available in | Description |
|---|---|---|---|
| `Sound.play(name: string, volume: number?, pitch: number?)` | function | authority | Plays a sound (by its name in the project) for everyone, the same everywhere. volume 1 is as it is (0 to 4); pitch 2 is an octave up and twice as fast (0.25 to 4). At most 32 sounds start per tick. |
| `Sound.playAt(name: string, position: vector, volume: number?, pitch: number?)` | function | authority | Plays a sound from a point in the world: full volume while it is on screen, fading out beyond, and panned to its side. |
| `Sound.playFor(player: Entity, name: string, volume: number?, pitch: number?)` | function | authority | Plays a sound only `player` (a character) hears, the same everywhere: a reward, a warning. |
| `Sound.playMusic(name: string, volume: number?, fadeSeconds: number?)` | function | authority | Plays music for everyone, looping, fading over from the music before (default 1 second). The same music again only changes its volume. |
| `Sound.playMusicFor(player: Entity, name: string?, volume: number?, fadeSeconds: number?)` | function | authority | Plays music only `player` hears instead of everyone's (an area of the level, a boss). nil puts them back on everyone's music. |
| `Sound.stopMusic(fadeSeconds: number?)` | function | authority | Fades everyone's music out (default 1 second). |
| `Sound.music(): string` | function, pure | authority | The name of everyone's music now (empty: none). |

## Events

Custom events between scripts, and messages between the server and the players' computers (docs/client-scripts.md). Values must be serializable; a message to or from a player's computer carries one nil, number, boolean, string (up to 1000 bytes) or vector, and its name is 1 to 64 characters. A player's computer sends at most 30 a second; the server each player at most 60.

| Member | Kind | Available in | Description |
|---|---|---|---|
| `Events.emit(name: string, value: any?)` | function | all | Queues an event. Listeners run after the current phase, in registration order. value must be nil, number, boolean, string, vector or Entity. |
| `Events.on(name: string, handler: (value: any?) -> ()): number` | function | all | Registers a listener and returns its id. Listeners registered by a behaviour are removed when its entity is destroyed or its script fails. |
| `Events.off(id: number): boolean` | function | all | Removes a listener (of Events.on, Events.onServer or Events.onPlayer). Returns false if it did not exist. |
| `Events.toServer(name: string, value: any?)` | function | client | Sends a message to the server's scripts (Events.onPlayer gets it with this player's character). It arrives on the server's next tick. |
| `Events.onServer(name: string, handler: (value: any?) -> ()): number` | function | client | Calls `handler` with each message of that name the server sends this player (Events.toPlayer, Events.toAllPlayers). Returns an id for Events.off. |
| `Events.toPlayer(player: Entity, name: string, value: any?)` | function | authority | Sends a message to one player's client scripts (Events.onServer). |
| `Events.toAllPlayers(name: string, value: any?)` | function | authority | Sends a message to every player's client scripts (Events.onServer). |
| `Events.onPlayer(name: string, handler: (player: Entity, value: any?) -> ()): number` | function | authority | Calls `handler` with the sender's character and the value of each message of that name a player's client scripts send (Events.toServer). Check what players send: a changed client can send anything. Returns an id for Events.off. |

## Chat

Text chat (docs/chat.md): lines from the game, and the messages players send, for chat commands. Everything said goes through the word list.

| Member | Kind | Available in | Description |
|---|---|---|---|
| `Chat.send(text: string)` | function | authority | Says something in the chat from the game, to everyone (the word list applies). |
| `Chat.sendTo(player: Entity, text: string)` | function | authority | Says something in the chat from the game, to one player only. |
| `Chat.onMessage(handler: (player: Entity, text: string) -> ()): number` | function | authority | Calls `handler` with the speaker's character and the text (as others see it, words hidden) of each chat message players send; for chat commands. Returns an id for Events.off. |

## RichText

Texts with tags (docs/text.md#rich-text): a Text whose richText is on reads `[b]`, `[i]`, `[u]`, `[s]`, `[color=gold]` and `[icon=coin]` in its words. These help scripts write such texts.

| Member | Kind | Available in | Description |
|---|---|---|---|
| `RichText.escape(text: string): string` | function, pure | all | The text written so that a Text with richText shows it as it is: each `[` doubled. Use it for words players typed (a name, a chat line) inside a rich text: `entity.text = "[b]" .. RichText.escape(name) .. "[/b] joined"`. |
| `RichText.plain(text: string): string` | function, pure | all | The words of a rich text without its tags (pictures left out): `RichText.plain("[b]Hi[/b] [icon=coin]")` is `"Hi "`. For counting letters, logs and chat. |

## Physics

Questions about the world: what a line hits, what is in an area (docs/physics.md). PhysicsBody components fall, slide, bounce and are pushed by the engine itself.

| Member | Kind | Available in | Description |
|---|---|---|---|
| `Physics.raycast(from: vector, to: vector, options: table?): table?` | function, pure | all | The first thing on the line from `from` to `to`: solid tiles, solid things of any shape (physics bodies too) and, unless options.solidsOnly, characters. nil if nothing. The answer has position, normal (the side hit), distance and entity (nil for tiles). options.ignore: an entity to see through (usually the one looking). One-way platforms and triggers never stop it. |
| `Physics.overlap(position: vector, size: vector): {Entity}` | function, pure | all | Every entity with a collider (solid or trigger, of any shape) that overlaps the box of `size` centred on `position`. |
| `Physics.findPath(from: vector, to: vector, options: table?): {vector}?` | function, pure | all | A way around walls from `from` to `to`: the points to walk to, in order, ending at `to` (straight lines between them are clear). nil when there is none or `to` is inside a wall. For top-down games and things that fly (it knows nothing of gravity). options: size (the body that must fit, default Vec2(12, 12)), maxNodes (how hard to look, default 4000, at most 20000), diagonal (default true). |

## Tween

Tweens change values smoothly over time: doors that slide, coins that bob, text that fades. They advance with the simulation (deterministic) before Tick, so what they change replicates like any other change.

| Member | Kind | Available in | Description |
|---|---|---|---|
| `Tween.to(entity: Entity, goals: table, seconds: number, options: table?): number` | function | all (client: own items) | Changes values smoothly to the goals over `seconds`, e.g. `Tween.to(door, {position = Vec2(0, -32)}, 0.5)`. Goals: position (in the world), localPosition, rotation, scale, tint, alpha (0-1, Sprite or Text), textColor, or "Component.field" for any number, vector or colour field ("Light.radius"). Options: easing (linear, inQuad, outQuad (default), inOutQuad, inCubic, outCubic, inOutCubic, inSine, outSine, inOutSine, inBack, outBack, inOutBack, outBounce, outElastic), delay (seconds), loops (more runs; -1 forever), yoyo (every other run goes back), done (a function called with the entity when it ends). A new tween of the same value replaces the old one. Returns its id. At most 4096 at once. |
| `Tween.cancel(tween: any): number` | function | all (client: own items) | Stops a tween (by its id) or every tween of an entity where they are; done is not called. Returns how many stopped. |
| `Tween.isPlaying(id: number): boolean` | function, pure | all | Whether the tween is still running (or waiting for its delay). |

## Entity

An `Entity` is a handle to a scene entity. Properties need the named component; accessing a destroyed entity is an error except `isValid()`. Authority scripts assign writable properties of anything they see; client scripts only those of their own items (Player Screen, Player Setup, Loads First).

| Member | Kind | Available in | Description |
|---|---|---|---|
| `entity.id: string` | property (read-only), pure | all | Stable unique id (from the scene file). |
| `entity.name: string` | property (read-only), pure | all | Display name. |
| `entity.position: vector` | property (read/write), pure | all | World position (Transform). Y points down. Assigning teleports the entity; its children move with it. |
| `entity.localPosition: vector` | property (read/write), pure | all | Position relative to the parent (the Transform's own value). Same as position for entities without a parent. |
| `entity.rotation: number` | property (read/write), pure | all | World rotation in degrees, clockwise (Transform). |
| `entity.localRotation: number` | property (read/write), pure | all | Rotation relative to the parent, in degrees. |
| `entity.scale: vector` | property (read/write), pure | all | Scale relative to the parent (Transform). Negative values mirror. |
| `entity.parent: Entity?` | property (read-only), pure | all | The parent entity, or nil for top-level entities. Change it with setParent. |
| `entity.velocity: vector` | property (read/write), pure | all | Velocity in units per second (KinematicBody or PhysicsBody). Players' devices are not told how fast physics bodies move: there it is 0 for them. |
| `entity.onGround: boolean` | property (read-only), pure | all | True if the body is standing or lying on something (KinematicBody or PhysicsBody). |
| `entity.spin: number` | property (read/write), pure | all | How fast a PhysicsBody turns, in degrees per second, clockwise. |
| `entity.visible: boolean` | property (read/write), pure | all | Whether the entity is drawn (its Sprite, Text, Panel, Bar or Button). |
| `entity.flipX: boolean` | property (read/write), pure | all | Mirrors the Sprite horizontally. |
| `entity.text: string` | property (read/write), pure | all | What the entity's Text says. Assign to change it (at most 2000 bytes), e.g. `self.entity.text = "Coins: " .. coins`. |
| `entity:skipTyping()` | method | all (client: own items) | Shows the whole of a Text that is typing out (docs/text.md#typing-out): when the player taps to hurry a talking character. It stays whole until its text changes or `restartTyping` is called. |
| `entity:restartTyping()` | method | all (client: own items) | Types the entity's Text out again from its first letter (changing the text does this by itself). |
| `entity:isTyping(): boolean` | method, pure | all | Whether the entity's Text is still typing out: letters still to come, or a [pause] after the last one. False for a Text with a typingSpeed of 0. E.g. tap once to `skipTyping`, again for the next line. |
| `entity.textColor: string` | property (read/write), pure | all | The colour of the Text as "#rrggbbaa"; assign "#rrggbb" or "#rrggbbaa". |
| `entity.soundPlaying: boolean` | property (read/write), pure | all | Whether the entity's AudioSource plays. Assign to start or stop it. |
| `entity.animation: string` | property (read-only), pure | all | Asset name of the animation clip the Animator is playing (empty if none). |
| `entity.spawnPoint: vector` | property (read/write), pure | all | Where a Player respawns (its starting position unless changed). Set it in a checkpoint to make the player come back there. |
| `entity.playerName: string` | property (read-only), pure | all | The name of the player controlling this character (playing alone: the character's name). |
| `entity.team: string` | property (read/write), pure | all | The team this character's player is on (a team's name; "" for none). Server scripts can change it; the character respawns at its new team's start when it next respawns. |
| `entity.playerId: number` | property (read-only), pure | all | The id of the player controlling this character in multiplayer (1, 2, ...; 0 when playing alone). |
| `entity:isValid(): boolean` | method, pure | all | False once the entity has been destroyed. Other members raise an error on destroyed entities. |
| `entity:destroy()` | method | all (client: own items) | Removes the entity and its children at the end of the current phase (after the running handlers). |
| `entity:respawn()` | method | authority | Sends a Player back to its spawn point and stops it, as when it falls off the level (counts as a respawn). Use it for hazards and enemies. Errors for entities without a Player component. |
| `entity:hasTag(tag: string): boolean` | method, pure | all | True if the entity's Tags component contains the tag. |
| `entity:hasComponent(name: string): boolean` | method, pure | all | True if the entity has the named component, e.g. "Player" (see docs/components.md). |
| `entity:emit(count: number?)` | method | all (client: own items) | A burst of `count` particles (default 10, at most 500) from the entity's ParticleEmitter, even when it is not emitting: an explosion, a puff of dust, coins sparkling. |
| `entity:setShaderParam(name: string, value: any)` | method | all (client: own items) | Changes one of the sprite's shader settings (a `param` of its shader, docs/shaders.md#params): a number, a vector, or text like "#ff8800" (a colour) or "1, 0.5, 0". E.g. `entity:setShaderParam("flash", 1)` when the player is hit. |
| `entity:getShaderParam(name: string): any` | method, pure | all | The sprite's shader setting with this name: a number, or the setting's text ("#ff8800", "1, 0.5"); nil when the sprite does not set it (its shader's starting value is used). |
| `entity:applyImpulse(impulse: vector, at: vector?)` | method | authority | Pushes a PhysicsBody (its velocity changes by impulse / mass) or a character's KinematicBody (by impulse: knock-back, launch pads). Y points down: Vec2(0, -300) throws it up. With `at`, a point in the world, the push lands there: beside its middle, it also makes the body spin. |
| `entity:get(component: string, field: string): any` | method, pure | all | Reads any field of a component by name, as in docs/components.md: numbers, booleans, text, vectors, colours ("#rrggbbaa"), assets (by name), entities and lists of text. E.g. `entity:get("Light", "radius")`. |
| `entity:set(component: string, field: string, value: any)` | method | all (client: own items) | Changes any field of a component by name, checked like a scene file (ranges, choices, lengths). Assets are given by name. E.g. `entity:set("Sprite", "tint", "#ff0000")`. |
| `entity:addComponent(component: string): boolean` | method | authority | Adds a component with its default values (and any it needs). False if the entity has it already. Not Scripts, Player or PrefabInstance. |
| `entity:removeComponent(component: string): boolean` | method | authority | Removes a component. False if the entity does not have it; an error if another component needs it. Not Transform, Scripts, Player or PrefabInstance. |
| `entity:playAnimation(name: string?)` | method | authority | Plays the animation clip with this asset name from its start (needs an Animator). A looping clip plays until another is chosen; a clip that does not loop plays once, then the Animator chooses again (idle, run, ...). nil goes back to the automatic choice at once. |
| `entity:playSound(name: string, volume: number?, pitch: number?)` | method | authority | Plays a sound from the entity, following it while it plays (louder on screen, panned to its side). |
| `entity:getChildren(): {Entity}` | method, pure | all | The entity's direct children, in hierarchy order. |
| `entity:setParent(parent: Entity?)` | method | all (client: own items) | Moves the entity (with its children) under another entity, or to the top level with nil. It stays where it is in the world. Errors if the parent is the entity itself or one of its descendants. |
