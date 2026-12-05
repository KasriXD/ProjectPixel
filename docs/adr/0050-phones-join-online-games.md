# ADR 0050: Phones find games on the network by asking, get the game from the server, and pick platform servers from a list

- Status: Accepted
- Date: 2026-12-05

## Context

Milestone 25 asks that "the Android and iPhone apps join platform and local
games from the launcher, with a server list on the phone; online play
tested between an emulated phone and a computer". Most players are on
phones (founder decision, 2026-12-05). Before this milestone the apps
could log in to a platform and play its games, but nobody had joined one
from a phone; and a phone could not join a game hosted on a computer at
all: `px-player --connect` needed a copy of the game's folder, which a
phone does not have, and nothing on the phone could find the computer.

Constraints:

- iPhones refuse to send broadcasts unless Apple grants the app a special
  permission (`com.apple.developer.networking.multicast`); reaching other
  devices on the Wi-Fi needs only a line in `Info.plist` and the player's
  yes.
- An emulated Android phone sits behind the emulator's own network; it
  reaches the computer at 10.0.2.2, and broadcasts do not cross.
- Platform games come from the platform (bought, checked, versioned);
  games hosted on a computer have no platform.
- The game protocol is encrypted (ADR 0030); a server may be anywhere.

## Decision

1. **Servers answer questions on their game port.** A small datagram
   (`PXLQ`, padded to 320 bytes) asks; the answer (`PXLA`, never longer
   than the question) says the game's title, the server's name, players,
   room, engine and protocol version, whether the server gives its game
   away (with the download's size and hash) and its key. The UDP transport
   hands these datagrams to a `LanBeacon` before ENet sees them, so no
   second port is needed and several servers on one computer each answer
   on their own port. Answers go only to local addresses (127/8, 10/8,
   172.16/12, 192.168/16, 169.254/16, 100.64/10), at most 50 a second: a
   server cannot be used to send strangers more than they sent.
2. **The launcher asks everything it can reach cheaply**: the broadcast
   addresses on ports 7777 to 7792, this computer on the same ports, and
   every address of its own network (a /24 at most) on ports 7777 to 7780.
   The last one is what makes iPhones work without Apple's permission and
   what finds the computer from an emulator (on Android 10.0.2.2 is asked
   too). It is the busiest, so the launcher does it every third round
   (rounds are 10 seconds apart, while the list is on screen). Addresses
   the search cannot reach are typed (*Or type an address*).
3. **Servers give their game to players who do not have it.** A player
   asks for pieces of the players' download (`project::playerPackage`: no
   server scripts, ADR 0048) before saying Hello, over the same encrypted
   connection (protocol 9: `PackageRequest`, `PackageData`). The first
   question asks only for the size and hash, so a player who has that
   game already stops there (games are kept by hash, the newest eight). The
   player checks the hash of what arrived, then joins with it; the server
   checks the content hash at Hello as for anyone. A server gives the game
   to four players at a time, each for at most ten minutes; the Hello
   timeout restarts with each piece asked for.
4. **Who shares and answers.** `px-server` and `px-player --host` do both
   unless told not to (`--no-share`, `--no-lan`). Studio's *Test
   Multiplayer* does neither unless the creator turns on *Phones Join*:
   unpublished work stays on the computer unless asked. Platform servers
   never do (the game server ignores both options when it checks platform
   tokens): their games come from the platform, which sells and checks
   them.
5. **Platform games: a server list.** `GET /api/v1/games/{id}/servers`
   lists the game's ready servers of the latest version as "Server 1",
   "Server 2" (the lowest number free when a server starts), with players,
   room, *full*, *you* and the friends there; servers holding someone the
   player blocked, or who blocked them, are left out, and friends are named
   only when they let friends join. `POST
   /api/v1/games/{id}/servers/{n}/join` gives a ticket to that server with
   the same checks as *Play* (published, not hidden, bought) plus room and
   blocks. The launcher and the website show the list on the game's page.
6. **Tickets name the address the player used.** Without `--public-host`
   the platform tells each player to reach game servers at the host they
   reached the platform at: a phone on the Wi-Fi that opened
   `http://192.168.1.20:8730` is sent to `192.168.1.20`, an emulator to
   10.0.2.2, the computer itself to 127.0.0.1. Public platforms keep
   setting `--public-host`.
7. **Tested where the phones are.** CI runs the Android app on an emulator
   and the iOS app on a simulator against programs on the same machine:
   each finds a `px-server` game in the launcher, gets the game from it and
   plays with a desktop bot, then logs in to a `px-platform` and joins
   server 1 of a game from its list, where a desktop bot plays. On
   Android, other apps can start the player with arguments, so the online
   ones (`--open lan:N`, `--open server:ID:N`, a login, `--platform` for
   10.0.2.2 or the phone itself) are taken only in test runs (`--frames`).

## Consequences

- A phone on the same Wi-Fi as a computer running `px-server`, `px-player
  --host` or Studio's test (with *Phones Join*) finds the game in its
  launcher and plays it without having it; creators can try their game on
  their own phone before publishing.
- The search sends a few hundred small datagrams every 30 seconds while
  the list is on screen; some networks (guest Wi-Fi, "client isolation")
  stop devices from reaching each other at all, which no search can fix.
  The address can be typed instead.
- Games given by servers are copies the players' devices keep (the
  players' download, as platform games already are). Creators who do not
  want that run their servers with `--no-share`.
- Not covered: real phones on real Wi-Fi (Milestone 33 puts a test app on
  the founder's phone), going to the background, network changes and
  reconnecting (Milestone 26), IPv6-only networks, and games on other
  networks than the local one (that is what platforms are for).
