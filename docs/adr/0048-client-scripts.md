# ADR 0048: Client scripts run in their own VM over the player's own items; messages cross the line; players download no server code

- Status: Accepted
- Date: 2026-12-04

## Context

Milestone 23 asks for scripts that run on each player's computer "with a
clear safety boundary", the services that hold them (Player Screen, Player
Setup, Loads First) and teams. Milestone 22 promised that from here the
players' download would leave out Server Scripts and Server Vault.

Until now every script ran where game state is decided: the single-player
session or the server. Players' computers only drew the world the server
sent. The script system already knew two realms (authority and client) and
marked each API function as available everywhere or only to the authority,
but nothing ran client scripts. The audience is mostly young teens and
adults; whatever runs on a player's computer must be assumed to be changed
by someone.

## Decision

1. **Client services hold each player's own items.** Loads First, Player
   Screen and Player Setup are services (ids 9 to 11) like Milestone 22's.
   Player Screen and Loads First take screen items (Transform, Text, Panel,
   Bar, Button, Tags), scripts and folders; Player Setup takes scripts,
   module scripts and folders. The scene format goes to version 5 (nothing
   in old files changes; the loader adds the services).
2. **One rule decides what each side sees and changes.** A script system
   has a realm. Authority scripts run the scripts of the World and Server
   Scripts and see everything but the client services. Client scripts run
   the client services' scripts, see everything but the server-only
   services, and change only the client services' items. The check is in
   one place (`ScriptSystem::canSee`, `canChange`): a handle to an entity a
   side may not see is `nil`, and every write path (properties, `set`,
   `destroy`, `setParent`, `emit`, `Tween.to`) asks `canChange`. API
   functions get two new marks: client-only (`Players.localPlayer`,
   `Events.toServer`, `Events.onServer`) and "all, client: own items" (the
   writes above). Functions the client must not have are not registered at
   all, as before.
3. **The same code runs alone and online.** `runtime::ClientScripts` runs a
   client VM for one player over a scene. Playing alone, the session runs
   it over its own scene after each tick (the authority VM never sees the
   client items, so the boundary holds on one computer too); online, the
   client runs it over its view of the game. The server's session removes
   the client services' contents; replication neither sends them nor gives
   them network ids, nor destroys them on a client when the first snapshot
   arrives.
4. **Messages cross the line, nothing else.** A message is a name (1 to 64
   characters) and one value (nil, number, boolean, string up to 1000
   bytes, vector): `Events.toServer` / `Events.onPlayer` one way,
   `Events.toPlayer` / `Events.toAllPlayers` / `Events.onServer` the other.
   They are delivered on the receiver's next tick, in order, through the
   event queue (so they share its per-tick delivery budget). Online they
   are reliable protocol messages (`ToServer` = 5, `ToPlayer` = 22;
   protocol version 7), checked again when decoded. Rates are limited per
   player: 30 a second from a player (the script errors past it; the
   server drops the excess of a changed client), 60 a second from the
   server to each player.
5. **The loading screen is a draw filter.** `WorldFilter` takes which
   screen items to show: the Player Screen once loaded, Loads First before.
   A client counts as loaded once the server let it in and its view shows
   the world; only then do Player Setup's and Player Screen's scripts start
   (Loads First's start at once).
6. **Players download no server code.** `project::playerPackage` makes a
   copy of a game without what Server Scripts and Server Vault hold,
   without the scripts of the World, Shared and prefabs (they run on the
   server), and without behaviours nothing left uses. The checker writes it
   (`--player-output`), the platform keeps it beside the full package
   (`versions.player_package_hash`, schema 9), join tickets name it, and the
   full package is served only to the game's owner and moderators. Ids are
   given only to entities that are sent, so both copies have the same
   content hash and a player's copy joins a server running the full game.
7. **Teams are items in Teams.** A team is an entity with a `Team`
   component (colour, auto-assign) whose name is the team's name.
   `Player.team` is the team of a character and, on a multiplayer
   template, the team that spawns from it. Joining players go to the
   auto-assign team with the fewest players; changing team moves the next
   respawn to the new team's start. It replicates with the Player
   component, so clients read teams like the server.

## Consequences

- Creators get a familiar split (a player's screen with its own scripts,
  messages to the server) with a boundary that is enforced the same way
  alone, in Studio and online, so a game that works alone does not leak
  across the line online.
- Client scripts cannot create items or play sounds yet, and messages carry
  one simple value; these can be added without changing the boundary.
- The server never trusts a client script: anything a player asks for comes
  as a message the server's scripts must check. The docs say so.
- A game shared as a file (`--pack`) still contains everything; only the
  platform splits it. Versions published before 0.23 keep serving the full
  package until republished.

## Alternatives considered

- **Client scripts on any entity, marked by a flag.** Rejected: a script's
  side would not be visible in the tree, and a World entity's script would
  need to be both sent and not sent. The services make the side obvious.
- **Letting client scripts change World entities locally (prediction).**
  Rejected for now: a local change the server overwrites a moment later is
  confusing, and it blurs the line this milestone is about.
- **Remote functions with return values.** Rejected for now: a request that
  waits for an answer needs timeouts and failure handling; two messages do
  the same plainly.
- **Serving the player package at the full package's address.** Rejected:
  clients check a download's hash against the name they asked for, which is
  what keeps a download honest.
