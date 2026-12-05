# ADR 0051: A lost player's place is kept for a minute; their program reconnects by itself

- Status: Accepted
- Date: 2026-12-05

## Context

Milestone 26 asks that phones stay connected: "going to the background and
back, network changes, reconnecting, pausing and resuming; chat with the
phone's keyboard". Until now a player whose connection ended was removed at
once: their character vanished, their score and items went, and their
window said *Disconnected*. Phones end connections all the time: Android
and iOS stop apps in the background (a call, the home button), and a phone
that moves from Wi-Fi to mobile data sends from a new address, which the
server's UDP transport (ENet) sees as a stranger; the old connection then
times out after up to ten seconds. Platform tickets can be used once.

SDL delivers the app's lifecycle events (going to the background, coming
back) on the system's own thread on Android, on the game's thread on iOS,
where the app may not run another frame before it is suspended.

## Decision

1. **Lost is not left.** The server tells the two apart: a goodbye, a
   refusal or a kick ends a player's game; a connection that times out or
   drops without a word keeps their place for `holdSeconds` (60): the
   character stays in the world, standing still, marked `Player.away`, with
   their data, and counts toward the server's players (a full server keeps
   the seat). After the hold the place goes as if they had left.
2. **Coming back.** Servers started by hand give each player a random
   resume key in the Welcome (protocol 10); a Hello that presents it gets
   that place back. A Hello with the key of a connection the server still
   thinks is alive replaces it (the phone changed networks before the old
   connection timed out). Platform servers go by the account in the
   ticket; the player's program gets a fresh ticket from `POST
   /api/v1/me/rejoin`, which returns one for the session that holds them,
   however they joined, without counting another play.
3. **The program reconnects by itself.** A lost connection, or 5 seconds
   without anything from the server, starts reconnecting: after 1, 2, 3
   and then every 5 seconds, for 55 seconds (inside the server's hold).
   `GameClient::reconnect` keeps the view, the client scripts and the chat;
   only what the old connection knew (snapshots, inputs not yet confirmed,
   prediction) starts over. Refusals are never retried.
4. **Away.** Going to the background sends `Away` (and coming back, `Away`
   false) when the game's thread can send it; the server marks the player
   away (`PlayerAway`/`PlayerBack` for server scripts, `(AWAY)` on name
   tags). Lifecycle events only set flags handled on the game's thread,
   except on the main thread itself, where they are handled at once.
5. **Chat on phones.** Typing starts the system's text input as a chat
   line (sentences, corrections, Enter sends); the box moves to the top of
   the screen with a Send button while the on-screen keyboard is up, shows
   the word being composed, and closes when the keyboard is put away.
6. **Tested where it happens.** CI makes the emulated Android phone type
   in the chat with its keyboard, go to the background for 15 seconds and
   lose its network for 12 (airplane mode), and the simulated iPhone go
   behind another app; each must be back in its place. A real-UDP ctest
   (`net_reconnect_localhost`) has a bot fall silent for 12 seconds.
   Studio's multiplayer test windows go away (F4) and lose their
   connection (F6) on purpose.

## Consequences

- A call, a tunnel or a network change costs a player a few seconds, not
  their game; other players see who is away and scripts can wait for them.
- For a minute an empty character can stand in the world, and a server can
  be "full" with someone who will not come back.
- Servers started by hand know a returning player only by the key their
  program kept: if the app itself was closed (or killed by the system), the
  player joins as someone new while their old place waits out the minute.
  Platform servers recognise the account either way.
- Not covered: browsers do not reconnect yet (the page would need to fetch
  the fresh ticket), playing alone keeps no progress when the system ends
  the app (Saves 2.0, Milestone 83), and real phones on real networks are
  not tested (Milestone 33).
