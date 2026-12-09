# Client scripts: the player's screen, setup and loading screen

Most scripts run on the **server**: the one place that decides what happens,
so nobody can cheat by changing their own copy of the game. **Client
scripts** run on **each player's own computer** instead. They are for what
belongs to one player: their screen (a coin counter, a shop window, a
message), their loading screen, effects only they see. Three services hold
them:

| Service | What goes in it | When its scripts run |
|---|---|---|
| **Loads First** | The loading screen (texts, panels, bars) and its client scripts. | First, while the game loads on the player's computer. |
| **Player Setup** | Client scripts, module scripts and folders. | When the player has joined and the game has loaded. |
| **Player Screen** | The player's own screen: texts, panels, bars, buttons, and the client scripts that run them. | Right after Player Setup's. Every player gets a copy of everything in it. |

![A client script in Player Setup showing the player's team and the coins the server told it about](images/client-scripts.png)

Status: implemented in Milestone 23 (version 0.23). Verified on Linux (unit
tests, a server and players over the loopback network, the platform handing
players a download without server scripts, Studio driven with the mouse and
keyboard) and in CI on Windows and macOS.

## The safety line

A player's computer is theirs: someone can change the game on it. So the
engine draws a clear line, and it is the same playing alone, in Studio and
online:

- **Client scripts see the level** (the World): players, positions, texts,
  anything the server sends. They **change only their own items**: what is
  in Loads First, Player Setup and Player Screen (and the layers in Layers,
  for their own screen only: [layers](layers.md#scripts)). Setting a position,
  destroying, tweening or `set` on anything else stops with an error: *client
  scripts change only their own items ... ask the server's scripts with
  Events.toServer*.
- **Client scripts cannot decide game state**: no score, no saved data, no
  store, no spawning, no sounds for others. Those functions do not exist in
  client scripts (`Game.addScore` is `nil`); the [API
  reference](scripting-api.md) marks each function **authority** (server
  only), **client** (client only), **all**, or **all (client: own items)**.
- **The server never sees a player's own items**, and **players never get
  the server's scripts**: what is in Server Scripts and Server Vault, and the
  scripts of the World and of Shared, are left out of what players download
  from the platform ([below](#what-players-download)).
- **The server checks what players send.** A changed game can send any
  message, so a server script should check it (is the player near the shop?
  do they have the coins?) before acting on it.

## Making one

Right-click **Player Screen** in the Explorer and choose *Create > Text* (or
*Panel*, *Bar*, *Button*): it appears at the top-left of the game's screen,
and in the Scene view inside the game's frame. Then right-click Player Screen
again, *Create > Client Script...*, and name it. The new script starts like
this:

```lua
local Screen = {}

function Screen:Start()
    -- Runs once on the player's computer: Players.localPlayer() is your character.
    Events.onServer("message", function(text)
        print(text)
    end)
end

function Screen:Tick(dt)
    -- Runs every frame on the player's computer.
end

return Screen
```

A client script is written like any other ([scripting.md](scripting.md)):
`Start`, `Tick`, `PlayerJoined` and `PlayerLeft` work, and so do `World.find`,
`Players.getAll`, `Input.isDown`, `Input.moveVector`, `Input.vibrate` (this
device: [vibration](input-devices.md#vibration)), `Tween.to` on its own items and
`require` of module scripts in Shared or on the player's side. Studio checks
scripts on the player's items as client scripts, and the API panel says
where each function works.

Two functions exist only in client scripts:

- `Players.localPlayer()`: this player's character (or `nil` while there is
  none).
- `Events.toServer` and `Events.onServer`: messages to and from the server
  ([below](#messages-between-the-server-and-players)).

`Game.isLoaded()` works everywhere: on the server it is always `true`.

Find the player's own items with `World.find("Name")` or through
`self.entity` (a script on an item), and hide or show them with
`entity.visible` (which now works for panels, bars and buttons too).

## Messages between the server and players

The server and a player's computer talk with **messages**: a name and one
value (nil, a number, a boolean, a string of up to 1000 bytes, or a vector).

```lua
-- In Server Scripts: the server's side.
local Shop = {}

function Shop:Start()
    Events.onPlayer("buy", function(player, item)
        -- Check what players send: a changed game can send anything.
        if item ~= "sword" or (Data.get(player, "coins") or 0) < 10 then
            Events.toPlayer(player, "shop", "You cannot buy that")
            return
        end
        Data.increment(player, "coins", -10)
        Events.toPlayer(player, "shop", "Bought a sword!")
        Events.toAllPlayers("news", player.playerName .. " bought a sword")
    end)
end

return Shop
```

```lua
-- A client script on a Text in Player Screen: the player's side.
local ShopText = {}

function ShopText:Start()
    Events.onServer("shop", function(text) self.entity.text = text end)
end

function ShopText:Tick(dt)
    if Input.wasPressed("jump") then
        Events.toServer("buy", "sword")
    end
end

return ShopText
```

| Where | Send | Receive |
|---|---|---|
| Client script | `Events.toServer(name, value)` | `Events.onServer(name, function(value) ... end)` |
| Server script | `Events.toPlayer(player, name, value)`, `Events.toAllPlayers(name, value)` | `Events.onPlayer(name, function(player, value) ... end)` |

- A message arrives on the other side's **next tick**, in the order sent.
  Playing alone it never leaves your computer; online it travels over the
  game's encrypted connection.
- `player` is the sender's character. To point at an entity, send its
  `entity.id` and look it up with `World.findById` on the other side.
- `Events.off(id)` stops listening (every `on...` returns an id).
- **Limits**: a name is 1 to 64 characters; a player's computer sends at
  most 30 messages a second, and the server each player at most 60 (going
  over is an error in the script that sent it; a changed game that sends
  more is not heard). For things that change all the time, such as
  positions, use what the server already sends: the level itself.

## The loading screen

Put texts, panels and bars in **Loads First**: online, each player sees them
while their game connects and gets the level from the server, instead of the
Player Screen. Client scripts in Loads First run first, so they can animate
it:

```lua
-- A client script on a Text in Loads First.
local Loading = {}

function Loading:Tick(dt)
    self.entity.text = "LOADING" .. string.rep(".", math.floor(Game.time() * 3) % 4)
end

return Loading
```

Once the game has loaded (`Game.isLoaded()` is `true`), the loading screen
is hidden, Player Setup's and Player Screen's scripts start, and the Player
Screen shows. Playing alone (and in Studio's Play) the game is loaded at
once, so the loading screen is not shown; test it with the Test tab's
*Multiplayer* buttons (*2 Players*), which start a server and player
windows.

## What players download

When you publish a game, the platform keeps two copies: the full game for
its servers, and a **players' download** without the server's code: what
Server Scripts and Server Vault hold, the scripts of the World, of Shared and
of prefabs (only the server runs and spawns them), and every script nothing
left uses. Players' computers get only that copy; the full one goes only to
the game's owner. Both show the same level, so a player with the players'
copy joins a server running the full game.

Versions published before 0.23 have only the full copy, which players keep
getting until the game is published again.

## Teams

Teams are in their own guide: [teams.md](teams.md).

## Limitations

- Client scripts cannot create new items (`World.spawn` is the server's):
  make the items you need in Player Screen and show or hide them.
- Client scripts cannot play sounds yet; the server plays them for a player
  with `Sound.playFor`.
- A message carries one simple value, not a table: send a string (for
  example numbers joined with commas) or several messages.
- In client scripts `PlayerLeft` gets the character after it has gone
  online: read what you need (such as the name) in `PlayerJoined`.
- The loading screen shows only online, while the game connects.

Design and rationale: [ADR 0048](adr/0048-client-scripts.md).
