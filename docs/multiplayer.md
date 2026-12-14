# Multiplayer guide

Several people can play the same game together: one **server** runs the
game, and every player's **client** (a `px-player` window) sends what they
press and shows what the server sends back. Games need no network code:
the Player entities, controllers and scripts that work alone work online.

![Two players in the top-down example, each in their own window](images/multiplayer.png)

Status: **prototype (Milestone 4)**. Verified on Linux with real UDP
between separate processes and windows, and in CI on Linux, Windows and
macOS (the end-to-end tests run there); not yet played across the internet
by people. See [Limitations](#limitations).

This guide covers servers you start yourself (LAN games, Studio's test).
Published games run on servers the **platform** starts, which only admit
players with a signed ticket and keep each player's saved data
([platform.md](platform.md)); everything below applies to them too.

## Try it

**In Studio:** open a project, then *Play > Test Multiplayer > Server + 2
Players*. Studio saves the project, starts a server and two game windows
on this computer, and shows everything they print in *Output*. Click a
window to play in it. *Stop Multiplayer* in the toolbar closes them all.
The project's start scene is what is played.

**From a terminal** (in the build's `apps/` folders, or next to each other
in a package):

```sh
px-server examples/topdown                        # the server (Ctrl+C stops it)
px-player examples/topdown --connect localhost    # a player on the same computer
px-player examples/topdown --connect 192.168.1.20 --name Ada   # from another computer on the network
```

Or without a separate server: one player hosts, others join.

```sh
px-player examples/platformer --host --name Ada            # plays and serves on port 7777
px-player examples/platformer --connect 192.168.1.20:7777  # another computer joins
```

Players who do not have the game get it from the server: `px-player
--connect 192.168.1.20` without a project folder, or the launcher's list of
[games on your network](#games-on-your-network) (phones too). Everyone needs
the same version of the engine, and players who bring their own copy of the
game need the same version of it; a different copy is refused with a
message saying so. The server
uses UDP port **7777** (`--port` changes it). The first time a server
starts, Windows asks whether it may use the network: allow *private
networks* to play with other computers at home (games on one computer work
either way). Joining over the internet needs that port forwarded
to the server; matchmaking and hosted servers come with the platform
(Milestone 6).

| `px-server` option | Meaning |
|---|---|
| `--port N` | UDP port (default 7777) |
| `--max-players N` | players at once, 1-64 (default 8) |
| `--name TEXT` | server name shown to players |
| `--snapshot-rate HZ` | world updates per second (default 30) |
| `--restart-delay S` | seconds after the level is complete before it starts again (default 8; -1: never) |
| `--websocket-port N` | TCP port for browser players (default: the UDP port's number) |
| `--no-websocket` | UDP only |
| `--tls-cert FILE --tls-key FILE` | secure WebSockets (`wss://`), for pages served over HTTPS |
| `--no-share` | do not give the game to players who do not have it |
| `--no-lan` | do not show up in launchers' lists of games on the network |

| `px-player` option | Meaning |
|---|---|
| `--connect ADDRESS[:PORT]` | join a server over UDP; `ws://HOST:PORT/play` or `wss://...` over WebSockets; without a project, the game comes from the server |
| `--host [--port N]` | run a server in this window and play on it (it shows up on the network and gives its game, like `px-server`) |
| `--name NAME` | the name others see above your character (default: your login name; at most 24 characters) |

In a game, the top right shows how many are playing and names float above
the other players; F1 adds ping, bandwidth and prediction statistics. If
the connection ends, the window says why.

### Browsers

Browsers cannot use UDP, so every server also listens for **WebSockets** on
the TCP port with the same number (path `/play`). Browser and desktop
players are in the same game, with the same protocol and checks
([ADR 0024](adr/0024-websockets-for-browsers.md)). Desktop players can use
WebSockets too:

```sh
px-server examples/topdown                                   # UDP 7777 and WebSockets on TCP 7777
px-player examples/topdown --connect ws://localhost:7777/play
```

The usual way to play in a browser is the platform's `/play` page
([platform.md](platform.md#browsers)). Over WebSockets everything arrives
in order: a lost packet delays the ones after it, so browser players notice
a lossy network more than UDP players.

### Games on your network

Phones and computers on the same Wi-Fi find games hosted there without
typing anything: the launcher's **On your network** list shows each game
with its server's name, players and where it runs, and tapping one joins
it ([launcher.md](launcher.md#on-your-network)). A player who does not have
the game gets it from the server first; a player who has it (from an
earlier visit) starts at once. Design: [ADR 0050](adr/0050-phones-join-online-games.md).

![The launcher's first page, with a game hosted on this computer under On your network](images/launcher-network.png)

What shows up there: `px-server` and `px-player --host` (unless started
with `--no-lan`), and Studio's *Test Multiplayer* when *Phones Join* is on
([studio.md](studio.md#testing-on-a-phone)). Platform servers never do;
their games are on the platform.

How it works:

- **Finding.** Servers answer short questions on their own UDP game port.
  The launcher asks the network's broadcast addresses and this computer on
  ports 7777 to 7792, and every address of its own network (up to 254) on
  ports 7777 to 7780; the second way finds games from iPhones (which may
  not send broadcasts) and from emulated phones (on Android, 10.0.2.2, the
  computer an emulator runs on, is asked every time too). A server that
  answers at two addresses is listed once, at the address it answered at
  first, unless this computer's address (or 10.0.2.2 on Android) answers:
  that one is kept. Questions are padded so an
  answer is never larger than its question; servers answer only addresses
  of local networks (10/8, 172.16/12, 192.168/16, 169.254/16, 100.64/10
  and this computer), at most 50 a second. A server on another port, or a
  network that keeps devices apart (guest Wi-Fi), needs the address typed
  (*Or type an address*).
- **Getting the game.** Before saying Hello, the player asks the server for
  the players' download (the game without its server scripts,
  [client-scripts.md](client-scripts.md)) in pieces of 128 KiB over the
  encrypted connection, checks its hash, keeps it (by hash; the newest
  eight games stay) and joins with it. A server gives the game to four
  players at a time, each for at most ten minutes. `--no-share` turns it
  off (then players need their own copy).

### Staying connected

Phones go to the background (a call, the home button, another app), walk
out of Wi-Fi, switch to mobile data and go through tunnels. A player who
drops out like that does not lose their game
([ADR 0051](adr/0051-staying-connected.md)):

![Connection lost: the player's window reconnects while the server keeps their place](images/reconnecting.png)

- **The server keeps their place for a minute.** When a player's
  connection is lost (not when they leave), their character stays where it
  was, standing still, with `(AWAY)` after its name for the others, and
  their score, items and saved data stay with it. A full server keeps the
  seat for them. After 60 seconds without them the place goes, as if they
  had left.
- **Going to the background says so.** The app tells the server it went
  away (the others see `(AWAY)` at once, its character stands still) and,
  when it is in front again, that it is back. Phones stop apps in the
  background, so the connection usually ends while it is there; coming
  back then reconnects.
- **The player's program reconnects by itself.** When its connection is
  lost, or the server has said nothing for 5 seconds (another network, a
  tunnel, an app that was asleep), the window shows *Connection lost,
  reconnecting* and tries again after 1, 2, 3 and then every 5 seconds, for
  up to 55 seconds. Servers started by hand know the player by the key
  their first Welcome gave; a new connection with that key even replaces an
  old one the server still thinks is alive (a phone that changed networks).
  Platform servers know the player by their account: the player's program
  asks the platform for a fresh ticket back to the same server (`POST
  /api/v1/me/rejoin`, [platform.md](platform.md#coming-back)). Back in, the
  view carries on from the server's next update.
- **What is not kept**: a player who leaves (the menu's *Leave*, closing
  the window) leaves at once; refusals (the server is full, a different
  copy of the game, kicked) are not retried.

Scripts on the server hear `PlayerAway(player)` and `PlayerBack(player)`,
and `player:get("Player", "away")` says whether a character's player is
away now: pause a turn, or keep a race from waiting for someone who is
answering a call. The top-down example's level rules do this:

```lua
-- Says in the chat who stepped away and who is back.
local Away = {}

function Away:PlayerAway(player)
    Chat.send(player.playerName .. " stepped away")
end

function Away:PlayerBack(player)
    Chat.send(player.playerName .. " is back")
end

return Away
```

In Studio's multiplayer test, **F4** in a player window goes away and comes
back, and **F6** loses its connection (it reconnects), to try this without
a phone ([studio.md](studio.md#testing-multiplayer)). `ServerOptions::holdSeconds`
(60) sets how long a place is kept.

## Making games for several players

**Players and spawn points.** In a multiplayer game the scene's entity with
a `Player` component is a template: everyone who joins gets their own copy
of it (with its children and scripts), placed where the template stands.
Put several Player entities in a scene to have several spawn points;
players take turns over them. Players who share a spawn point are placed
side by side. With [teams](teams.md), a Player entity whose team is set is a
start for that team's players. Each character is moved by its own player's
keys. Alone, the same scene plays exactly as before.

**Scripts run on the server.** Every behaviour of the World and every
script in Server Scripts runs once, on the server, for everybody. Scripts
in Player Screen, Player Setup and Loads First are
[client scripts](client-scripts.md): they run on each player's computer,
change only that player's own items, and talk to the server's scripts with
messages. Things that work for any player:

- triggers report every player: a coin collected by anyone disappears for
  everyone, `other:hasComponent("Player")` is true for every character;
- `entity:respawn()`, `entity.spawnPoint` work per character, so
  checkpoints are personal;
- `Game.addScore`, `Game.setObjective`, `Game.completeLevel` are shared by
  all players (co-operative play);
- sounds and music reach every player, or one with `Sound.playFor` and
  `Sound.playMusicFor`; a screen Text inside a character is only its
  player's HUD ([audio.md](audio.md#multiplayer), [text.md](text.md)).

New for multiplayer ([API reference](scripting-api.md)):

| Member | Use |
|---|---|
| `function Behaviour:PlayerJoined(player)` | a player joined; `player` is their character (alone: called once at the start) |
| `function Behaviour:PlayerLeft(player)` | a player left; the character is removed right after |
| `function Behaviour:PlayerAway(player)`, `PlayerBack(player)` | a player's app went to the background or their connection was lost, and they came back ([below](#staying-connected)) |
| `Players.getAll()`, `Players.count()` | the characters in the game |
| `entity.playerName`, `entity.playerId` | who controls a character |
| `Input.isDown(action, player)`, `Input.wasPressed(action, player)` | one player's input; without `player`: any player's |

```lua
-- Greets players and counts them on the HUD.
local Lobby = {}

function Lobby:PlayerJoined(player)
    Game.setObjective(player.playerName .. " JOINED - " .. Players.count() .. " PLAYING")
end

function Lobby:PlayerLeft(player)
    Game.setObjective(player.playerName .. " LEFT")
end

return Lobby
```

```lua
-- A chest that the player standing at it opens with "use" (add a "use"
-- action in File > Project Settings). Needs a trigger BoxCollider.
local Chest = {
    properties = { points = 10 },
}

function Chest:TriggerEnter(other)
    if other:hasComponent("Player") then
        self.visitor = other
    end
end

function Chest:TriggerExit(other)
    if other == self.visitor then
        self.visitor = nil
    end
end

function Chest:Tick()
    if self.visitor and Input.wasPressed("use", self.visitor) then
        Game.addScore(self.points)
        self.entity:destroy()
    end
end

return Chest
```

**When the level is complete** the server shows the message to everyone,
counts down and starts the level again with the same players
(`--restart-delay`).

## How it works

```
 client (px-player)                                  server (px-server)
 ------------------                                  ------------------
 keys -> input frame every tick ---- Input ------->  input buffer per player
 (last 16 unconfirmed frames each time, unreliable)        |
                                                     GameSession.tick() (scripts, physics)
 snapshot history <---------------- Snapshot ------  capture world, encode the change
   |                (30/s, unreliable, a change      from what this client confirmed
   |                 from a state it confirmed)
   +-> others: drawn ~100 ms in the past, blended between two snapshots
   +-> own character: predicted from unconfirmed inputs with the server's movement code
```

**Joining.** The client sends *Hello* (engine version, protocol version,
a hash of the game, the player's name). The server checks all of them,
creates the player's character and answers *Welcome* (player id, tick
rate, snapshot rate), or *Reject* with the reason.

**Input.** Every client tick (60 per second by default) the client sends
its newest input frames: which actions are held and which were pressed. It
repeats the frames the server has not used yet, so a lost message costs
nothing. The server keeps a small buffer per player (two frames) so uneven
arrival does not cause stalls, and uses one frame per tick. If a player's
input runs late anyway, the server keeps their held keys for that tick and
lets that player's buffer grow by a frame (up to eight, about 130 ms); after
five calm seconds it shrinks again. If a backlog builds up, frames are
merged (presses are kept) to catch up.

**What is never sent.** Before anything else, the server and every client
take what Shared and Server Vault hold out of the level, the same way, so
they start from the same world ([game-structure.md](game-structure.md)).
Snapshots leave out what Server Scripts holds: players' computers never see
the server's scripts. The server's session has no player's own items (Player
Screen, Player Setup, Loads First): each player's computer keeps its own, and
network ids are given only to what is sent, so a player whose download has
no server scripts ([client-scripts.md](client-scripts.md#what-players-download))
has the same world as the server.

**Snapshots.** After a tick the server captures the replicated components
of every entity (`net/Replication.cpp`: which components and fields replicate
is one table on top of the [component descriptors](components.md)). Each
client gets the difference between that state and the newest state it has
confirmed, field by field: unchanged entities cost nothing, a moving
character a few dozen bytes. If a client has confirmed nothing yet (or the
level restarted), the difference is from the initial scene, which the
client loads from its own copy of the project. Entities created later
(the players' characters) are sent in full once.

**Sounds.** The sounds of a tick go to each player in one reliable message,
without those meant for someone else; the client plays each when its view
reaches that tick, and its own character's at once. Music (everyone's and
each player's own) is part of the game state in every snapshot
([audio.md](audio.md#multiplayer)).

**Interpolation.** A client draws other entities two snapshot intervals
plus two ticks in the past (about 100 ms), blending positions between the
snapshots around that moment, so movement is smooth even when snapshots
arrive unevenly. Positions, turns and sizes arrive as full-precision
numbers and are blended between pixels; turns go the short way round (350
to 10 degrees passes 0) and a size that flips sign switches halfway. A jump
of more than 64 units is drawn as a teleport.

**Prediction.** The own character must react at once, so the client runs
the same controller and collision code as the server (`runtime/Movement.hpp`)
on the inputs the server has not confirmed. Each new snapshot says which of
its inputs the server has used; the client restarts from the server's state
of the character, replays the rest, and fades any difference out over
0.1 s. Things the client does not simulate (moving platforms carrying the
character, springs and other scripts) are corrected that way after a round
trip.

**Bandwidth** in the examples: about 3 kB/s from the server to each player
and under 2 kB/s back.

### Smooth movement

In a game with [smooth movement](smooth-movement.md) the own character is
drawn between its last two predicted ticks, the part of the way the time since the last
tick has gone, like everything in a game played alone. A correction from
the server moves both predicted places by the same amount (the fading
smoothing takes the difference away), so the character never jumps; a
correction of more than 64 units is shown at once. With pixel movement the
character is drawn where it is predicted now, as before. Nothing sent over
the network changes for it.

### Cameras

Cameras' settings replicate like other components (protocol 12): a server
script that zooms, turns, switches or shakes a camera changes it for every
player ([cameras](cameras.md)). Where each camera is placed is worked out
on each device: a camera that follows a player's character (or nothing)
follows that device's own character there, and a shake is worked out from
the game's time, so it looks the same everywhere. A client script's changes
and shakes stay on its own device.

### Layers

Layers' settings (the Layer items in the Layers service) replicate too
(protocol 13): a server script that hides a layer or changes its parallax
or tint changes it for every player ([layers](layers.md)). A layer that
drifts (`scroll`) drifts by each device's own game time, so the clouds of
two players may be at slightly different places. A client script may
change layers for its own device only.

### Lights and shadows

Lights' shapes (spotlights, the sun, bands), shadow casters and a layer's
`lit` setting replicate (protocol 16): a server script that turns a
spotlight or switches off a door's ShadowCaster changes it for every
player ([lighting](lighting.md)). Shadows themselves are worked out on
each device from what it shows.

### Protocol

Messages start with a type byte; numbers are little-endian, most are
variable-length (`net/Bytes.hpp`). Protocol version 19 (`net/Protocol.hpp`;
version 3 is the [encrypted](#encryption) one, version 4 adds sounds and
music, 6 the store, 7 client scripts' messages, 8 chat, 9 getting the game
from the server, 10 coming back after a lost connection, 11 analog movement
and vibration, 12 cameras' settings and shakes replicated, 13 layers
replicated, 14 sprites' shaders and settings, 15 screen effects, 16 lights'
shapes, shadow casters and layers the darkness does not cover, 17 normal
maps, lights' height and shadows' colour, 18 a text's size, 19 a text's
direction):

| Message | Direction | Delivery | Content |
|---|---|---|---|
| Hello | client -> server | reliable | magic, protocol version, engine version, game hash, name, connect token (version 2; empty outside the platform) |
| Input | client -> server | unreliable | newest snapshot received, newest input sequence number, up to 32 frames: actions held and pressed, and (version 11) how far the stick is pushed, two signed bytes the server keeps within a circle ([analog movement](input-devices.md#analog-movement)) |
| Goodbye | client -> server | reliable | (leaving) |
| Welcome | server -> client | reliable | player id, tick rate, snapshot interval, server name |
| Reject | server -> client | reliable | reason code and text (version 2 adds "not authorized" and "saved data unavailable", version 3 "server unverified"), then the connection is closed |
| Snapshot | server -> client | unreliable | level epoch, tick, baseline tick, newest input used, world change |
| Sounds | server -> client | reliable | tick, up to 64 sounds: asset id, volume, pitch, entity, place (version 4) |
| StorePrompt | server -> client | reliable | a purchase question: id, product, name, description, price, kind, test (version 6, [store.md](store.md)) |
| StoreAnswer | client -> server | reliable | the player's yes or no to their own open question (version 6) |
| StoreResult | server -> client | reliable | how it ended, with a text for the player (version 6) |
| ToServer | client -> server | reliable | a client script's message: name (1-64 bytes) and one value (nil, number, boolean, string up to 1000 bytes, vector); at most 30 a second are heard (version 7, [client-scripts.md](client-scripts.md)) |
| ToPlayer | server -> client | reliable | a server script's message to this player, the same shape (version 7) |
| ChatSay | client -> server | reliable | what the player typed in the chat (up to 600 bytes; the server checks and cleans it; version 8, [chat.md](chat.md)) |
| ChatReport | client -> server | reliable | a report about a player (their number) and a reason; the server adds what they said (version 8) |
| ChatLine | server -> client | reliable | a line in the chat: kind (player, game, note), speaker, name, text, name colour (version 8) |
| PackageRequest | client -> server | reliable | before Hello: a piece of the game (offset, length up to 128 KiB; length 0 asks only for size and hash). Servers that do not give their game answer Reject "not shared" (version 9) |
| PackageData | server -> client | reliable | the download's size and hash, the offset and the bytes (version 9) |
| Away | client -> server | reliable | the app went to the background (or came back): the player shows as away (version 10, [staying connected](#staying-connected)) |
| Vibrate | server -> client | reliable | strength (0-255) and length (1-2000 ms): the server's scripts make this player's phone or gamepad vibrate, at most one a tick (version 11, [vibration](input-devices.md#vibration)) |

Version 10 also adds a **resume key** to Welcome (and whether the player
got their old place back) and to Hello (presented when reconnecting), and
whether each player is away to the game state.

Questions and answers of the [network search](#games-on-your-network) are
not game messages: they are single UDP datagrams (`net/Lan.hpp`) that the
transport answers before ENet sees them.

The game hash covers the engine and protocol versions, the replication
format, the project id, tick rate, input actions and the initial scene
(without its Player templates). Changing the protocol means raising
`kProtocolVersion`; changing which components or fields replicate changes
the hash by itself.

The transport (`net/Transport.hpp`) is an interface with reliable and
unreliable messages. Desktop builds use UDP through ENet
([ADR 0018](adr/0018-multiplayer-networking.md)); servers also accept
WebSockets, which browser builds use: each WebSocket message is a type
byte (0 data, 1 disconnect with a 32-bit reason) and the payload
([ADR 0024](adr/0024-websockets-for-browsers.md)).

### Encryption

Every connection is encrypted, on UDP and WebSockets alike
([ADR 0030](adr/0030-encrypted-game-traffic.md)). A secure layer
(`net/Secure.cpp`) sits between the transport and the messages above:

| Message | Content |
|---|---|
| ClientHello (0xC1) | `PXSC`, version 1, the client's fresh X25519 key |
| ServerHello (0xC2) | version, the server's fresh X25519 key, its identity key (or zeros) |
| Data (0xD0 reliable, 0xD1 unreliable) | 8-byte counter, the message encrypted with XChaCha20-Poly1305, 16-byte tag |

Both sides hash the two hellos (BLAKE2b) and derive one key per direction
from the shared secrets (the fresh keys, and the server's identity key when
it has one). Counters never repeat; unreliable messages may arrive late or
out of order but not twice (a 128-message window). A connection that sends
more than 16 messages that do not decrypt is closed. The overhead is 25
bytes per message.

**Who the server is.** The platform makes an identity key for each game
server it starts and puts the public half in the ticket (`serverKey`); the
player refuses a server that cannot prove it holds it ("the server could
not prove it is the one you were sent to"). A server you start yourself
makes a key and prints it ("Game traffic is encrypted; the server's key is
..."): give it to players as `--server-key` (keep it with
`--identity-file FILE`). Without `--server-key`, traffic is still
encrypted, but a player cannot tell who is at the other end.

Players and servers of other versions cannot play together (0.9.0 brought
encryption, protocol 3; 0.10.0 sounds, protocol 4; 0.16.0 the store, protocol 6): an old player gets a
readable "update your player" rejection.

## Testing

| Test | What it does |
|---|---|
| `unit_tests` (`test_multiplayer.cpp`) | players joining and leaving a session, per-player input, the scripting API, and the example scripts on this page |
| `unit_tests` (`test_net.cpp`) | encoding, every kind of world change, fuzzed decoders, the loopback network |
| `unit_tests` (`test_netgame.cpp`) | server and clients over a simulated network: moving and seeing each other, prediction without corrections, the top-down level completed through a lossy link, leaving, full server, a different game copy, restarts, garbage and silent connections |
| `net_simulated_playthrough` | three clients, 60 ms latency, 15 ms jitter, 5 % loss; client 1 plays the top-down route; the server must see the level completed |
| `net_udp_localhost` | the same machinery over real UDP sockets |
| `server_starts_and_stops` | `px-server` runs and exits cleanly |
| `unit_tests` (`test_websocket.cpp`) | the WebSocket transport: messages both ways, disconnect reasons, a full server; a UDP player and a WebSocket player in one game |
| `unit_tests` (`test_secure.cpp`) | encryption both ways, replayed, changed and reordered messages, the server's identity (right, wrong, a substituted handshake), answers to older players |
| CI *Encrypted game traffic on the wire* | captures a real game on loopback and checks that no player name, script text or other plaintext appears (`tools/net/capture_check.py`) |
| CI *Browser cross-play* | headless Chromium plays the top-down route on a platform game server while a desktop bot is there over UDP (`tools/browser/crossplay.sh`) |
| `unit_tests` (`test_netgame.cpp`, `test_multiplayer.cpp`) | a lost player's place kept and taken back (same player, same position), away shown to the others, a new connection replacing an old one, the place ending after the hold, a goodbye keeping nothing; `PlayerAway`/`PlayerBack` and away characters standing still |
| `net_reconnect_localhost` | `px-server` and a bot over real UDP; the bot says nothing for 12 s and must come back to its place (`--vanish-at`, `--vanish-for`, `--expect-resumed`) |
| `unit_tests` (`test_lan.cpp`) | network search questions and answers (padding, limits, broken answers), local addresses, which addresses a sweep asks, a beacon's rules; a server found over real UDP with its players; a player getting the game (the players' download, checked) and joining with it; a player who has it stopping after the hash; the wrong server key; servers that do not share; four at a time; `downloadGame` over real UDP |
| `tools/launcher/launcher_check.sh` (Linux CI) | the launcher lists a `px-server` game, joins it and gets the game from it |
| CI *Android app (emulator)*, *iOS app (simulator)* | the phone apps find a game on the computer, get it and play with a desktop bot; join server 1 of a platform game from its list (`tools/android/online_check.sh`, `tools/ios/online_check.sh`) |

Two tools help with networking work:

```sh
# A server and N clients in one process, over a simulated network; client 1 plays a route.
px-headless examples/topdown --net-test --clients 3 --latency 80 --jitter 20 --loss 5 \
    --input-script examples/topdown/tests/full_run.input --expect-level-complete
# A scripted bot that joins a real server.
px-headless examples/topdown --connect localhost --name Bot --input-script route.input
```

`--net-test` prints, per client, the snapshots used and dropped, prediction
corrections, bandwidth and how far the predicted character ended from the
server's (`--udp` uses real sockets instead of the simulation).

## Limitations

- **Servers you start yourself are open:** anyone who can reach the port can
  join (and gets the game, unless `--no-share`), and names are not verified (platform servers check signed tickets,
  [platform.md](platform.md#joining-a-game)). Their traffic is encrypted,
  but players know who they talk to only with `--server-key`. Run your own
  servers only among people you trust ([security.md](security.md)).
- Score and objective are shared; per-player values are kept with saved
  data (`Data.get` / `Data.set`), which only platform servers store between
  visits.
- Client scripts send the server only messages (and input); they cannot
  spawn items or play sounds ([client-scripts.md](client-scripts.md#limitations)).
- Every client receives every entity; very large levels will need interest
  management.
- Players do not collide with each other.
- Browser players use WebSockets (TCP): over a lossy network they stutter
  more than UDP players.
- `--frames N` online counts ticks played on the server; scripted routes
  (`--input-script`) are reliable for the top-down example, not for the
  platformer's tight jumps.
- Studio's test uses the start scene of the saved project, not unsaved
  changes; a server already using port 7777 makes the test fail (its error
  is shown in Output).
