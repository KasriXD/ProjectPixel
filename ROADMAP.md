# Roadmap

Status key: **Done** (implemented and verified), **Partial**, **Planned**.
"Verified" always names where it was verified.

## Current focus

Milestones 0-26 are done. Milestone 26 (phones stay connected) made a
dropped connection cost seconds instead of the game: the server **keeps a
lost player's place for a minute** (character, score, data, seat; shown as
`(AWAY)`), and the player's program **reconnects by itself** (after a lost
connection or 5 seconds of silence; servers started by hand know the player
by a resume key, platform servers by the account and a fresh ticket from
`POST /me/rejoin`); a new connection replaces an old one the server still
thinks is alive (a phone that changed networks). Going to the background
shows the player as away; server scripts hear **`PlayerAway`/`PlayerBack`**
and read `Player.away`. **Chat on phones** opens at the top of the screen
with a Send button, above the keyboard, showing the word being composed.
Studio's multiplayer test windows go away (F4) and drop their connection
(F6) on purpose. Next: Milestone 27 (touch controls: built in).

Milestone 25 (phones join online games) made the
Android and iPhone apps **play online with computers**. The launcher lists
**games on your network** (hosted by `px-server`, `px-player --host` or
Studio's test with *Phones Join*), found by asking the Wi-Fi's broadcast
addresses, this computer and every address of the network (iPhones may not
broadcast; emulated phones reach the computer at 10.0.2.2); a player who
does not have the game **gets it from the server** (the players' download,
checked by its hash, kept for next time). Platform games have a **server
list** on their page in the launcher and on the website (with friends on
each server, without servers holding blocked people); tickets point at the
address the player reached the platform at. In CI an emulated Android phone
and a simulated iPhone each join a computer's game on the network and a
platform game's server from its list, playing with a desktop bot.

Milestone 24 (text chat) added **chat in games**:
a chat box (Enter) and quick phrases (Tab), with words on the platform's
word list, links, email addresses and phone numbers hidden with `#`, a rate
limit, **mute** and **report** (the report carries what that player said,
as the game server heard it, to the platform's moderators), and blocks
from the platform kept apart. The creator chooses on the Chat service's page
what players may say: anything, **quick phrases only** (the safe choice for
young players) or nothing. Server scripts speak and hear with `Chat.send`,
`Chat.sendTo` and `Chat.onMessage`.

Milestone 23 (client scripts and players) added
**client scripts**: scripts in **Player Screen** (each player's own screen),
**Player Setup** and **Loads First** (the loading screen) that run on each
player's own computer. They see the level but change only that player's own
items, and talk to the server's scripts with **messages**
(`Events.toServer`, `Events.toPlayer`, `Events.toAllPlayers`), limited in
size and rate; the line is enforced the same way alone, in Studio and
online. **Teams** (a name, a colour, auto-assign) put joining players on the
smallest team and spawn them at their team's start. The platform now gives
players a **download without the server's scripts**; the full game goes only
to its servers and its owner.

Milestone 22 (game structure) made every level a
**tree of services** under our own names, with their own icons: **World**
(the level), **Atmosphere** (background and darkness), **Shared** and
**Server Vault** (objects and module scripts kept out of the level, copied in
with `World.spawn`; the Vault's never sent to players while they play),
**Server Scripts** (scripts that run the game on the server), **Audio** (the
music from the start), and **Teams** and **Chat** for the next milestones.
**Module scripts** share code with `require("Name")`. Old projects are
converted when opened; the examples' rules are in Server Scripts and their
music in Audio.

Milestone 21 (script editor 2.0) replaced the
plain Script panel with a **code editor**: Luau in colour, **suggestions
while typing** (the API after `Game.` and the other groups, an entity's
properties and methods, the script's own properties after `self.`, event
handlers, components and their fields), **errors at their line** (a dot,
a wavy underline and the message on the mouse; errors while playing too),
help on the mouse for API names, **find and replace**, indentation and
closing brackets as you type, and an **API panel** beside the code that puts
a call or a whole handler in the script.

Before it, fixes from the founder's review of Milestone 20
(0.20.1 and 0.20.2): the website's pages fill the width beside the sidebar, the search
box is in the very middle of the top bar, the browser game fills a 16:9 box
with black bars (not the game's colour) and keeps its size after full screen,
and Studio's Output sits under the Scene view between the side columns.

Milestone 20 (look and feel) gave Studio
**themes** (Pixel, the colourful default; Dark; Light) with a colour for each
section in the Toolbox and Properties, **icons for each kind of thing** in
the Explorer and Assets, and a **guide reader**: the guides open inside
Studio (a Guide panel, or Learn on the start page) with their pictures,
tables and links.

Milestone 19 (polish pass) made Studio **sharp**
(pixel art drawn with hard pixels everywhere, Inter and JetBrains Mono drawn
at their exact size), gave it a **profile button** (avatar and name, or Log
In), **closable panels** reopened from View, **Output across the bottom**,
**?** cards on Toolbox items and components, a **right-click menu in the
Scene view** (the Explorer's, with **Group**), **WASD** to move the view and
tools on **1 to 6**; the website's top bar is compact, with search in the
middle and an **account menu** (portrait and name) at the right.

Milestone 18 (Studio 2.0) gave Studio a **start
page** (Home, Templates, My Projects with pictures, Learn), eight
**templates** (two empty levels, an obby, a coin rush, a dark dungeon, a
physics playground and the two examples) made into a project in one dialog,
a **tabbed toolbar** (Home, Insert, Test, View, Publish) with pixel icons,
and **explanations**: every tooltip has a title and shortcut, the help line
and the **Help** panel show what the mouse is over, and Properties can
explain every field.

Milestone 17 (engine power) gave scripts every
component (`entity:get/set`), **tweens**, **physics bodies** (crates that fall,
bounce and get pushed), raycasts and area queries, **paths** around walls,
**particles**, **darkness and lights**, and **panels, bars and buttons**
(buttons press input actions, so they work online), plus faster big worlds;
the Toolbox has a Torch, Darkness, Sparkles, pushable crates, a Hunting
Beetle, a Health Bar and a Button.

Milestone 16 (the store) lets creators **sell
their games** (a price set on the game's page; people buy once and keep
it) and **things inside them**: passes (kept) and consumables (bought
again), declared in Studio's Project Settings and offered by scripts with
`Store.prompt` or the Toolbox's **Shop Sign**. The engine draws the
question, never the game. Creators get 70% of every sale and see sales and
earnings on a new **Creations** page. Pixels are still test money; buying
Pixels and cashing out wait for the launch.

Milestone 15 (Website 3.0) moved your own pages
into a **sidebar** like Roblox's (a drawer on phones), added a **search
box** that looks in games, people, the catalog or communities,
**messages** between friends (with blocks, the word list and reports),
**Pixels+** (three plans with Pixels every month, a bigger daily reward and
a badge), **Pixel packs**, an **Inventory**, and a Pixels page without a
history (administrators look it up on Moderation). Packs and Pixels+ are
free in test mode until the launch.

Milestone 14 (Website 2.0) gave members a
**home page** ("Hey, name", friends with those playing and online first,
Continue, Recommended), **Charts** (trending, playing now, most played, most
liked, new), richer **people's pages** (status, banner, favourite games,
numbers, likes and friends, with privacy choices) and **community
settings** (join requests, news-only posting, rules, a banner, the game it
is about, a pinned post).

Milestone 13 gave everyone a **2D avatar**
(24 x 32 pixels, 10 skin colours, 95 items drawn in code) dressed from a
**Catalog**, and **Pixels**, a test currency with a ledger: a daily
reward, buying items and administrators giving or taking Pixels.
Games show each player as their own avatar (the Avatar component, Avatar
Heroes in the Toolbox), in the player app, the browser and multiplayer.
Real money (buying Pixels, paying creators) waits for the launch.

Milestone 12 made the platform a website:
anyone can look at the games, a page for each game (with likes) and each
person, communities with posts, owners and moderators, reports and a
Moderation page, and a word list; `Start website` in the Windows download
runs it on your own computer with the example games on it, and the first
account is its administrator. Releases now happen by themselves when the
version changes. Recommended next: use the website for a while with two or
three people (on one Wi-Fi), then make the engine more capable by making
two or three real games with it.

Milestone 11 made the first minutes easy: a
ready-to-run Windows download (no compiling) on the Releases page, a plain
[start guide](docs/start-here.md), a step-by-step tutorial inside Studio,
the player opening on the games on this computer, and double-click
`Build.cmd` / `Studio.cmd` / `Play.cmd` for the repository. Recommended
next: the founder and two or three friends start from the download with
only the guide, and say where they got stuck.

Milestone 10 gave games sound and text: effects
and music started by scripts or sound sources, heard from where they
happen, sent to each player in multiplayer and stored as QOA by the
platform; text in the world and on the screen with a built-in pixel font
and fonts made in Studio; both examples have sound and a score on screen.
Recommended next: hear it on real speakers and phones, then a real server
with real people (below).

Milestone 9 made the platform ready for the
internet: every game connection is encrypted (and players check the game
server's key from their ticket), game servers and upload checks lock
themselves into a sandbox with processor and memory limits, accounts get
email confirmation, password resets, deletion and a data download, and
operators get online backups with restore, `/healthz` and Prometheus
metrics, certificates renewed without a restart, a container image, a
Compose file, a systemd unit and a deployment guide. CI builds the image
and plays through it. Running it on a real server with a real domain and
inviting people is still the most valuable next step (devices, networks
and mail delivery are where the remaining unknowns are), then Milestone 11
(see "Recommended adjustments" below).

## Blockers and open items

| Item | Impact | Resolution |
|---|---|---|
| Not yet run on real macOS hardware (CI passes) | Rendering/input on Macs unconfirmed | A Mac check when one is available. Windows: played on a Windows 11 PC (2026-10-23) |
| No real gamepad, touch screen or phone tried yet (Milestone 7 checks are automated) | Feel of the controls, layouts on real screens, notches, performance on phones unconfirmed | Founder: a gamepad on the PC; the CI-built APK on an Android phone; `/play` on a phone's browser |
| Browser play not yet tried by a person | Input feel, audio policies, page integration unconfirmed | Founder: start px-platform with `--web-player` (the CI artifact `px-player-web`) and open `/play` |
| The launcher and friends not yet used by people other than in automated runs (and by its developer on Linux) | Whether players find games and friends easily, how it feels on a phone | Two or three people make accounts, add each other, join and invite from a PC, a phone's browser and the Android app |
| Multiplayer played only on one computer (separate processes over real UDP) and in simulated networks so far | Behaviour over Wi-Fi and the internet (latency spikes, NAT, firewalls) unconfirmed | Founder runs Studio's *Test Multiplayer*, then `px-server` on one PC and `px-player --connect` from another on the same network |
| The platform not yet deployed on a public server (CI runs the container image, certificates are development ones, mail goes to a local SMTP server) | Let's Encrypt issuance, real mail delivery (SPF/DKIM), NAT and firewalls on the way to game servers unconfirmed | Founder: a small VPS with a DNS name, `docker compose -f deploy/compose.yaml up -d` ([deployment.md](docs/deployment.md)), a mail service, then people joining from home networks and phones |
| Sound not yet heard by a person (CI mixes it and checks it is not silent; the player's device path runs on SDL's disk and dummy drivers) | Loudness, balance between effects and music, the feel of positional sound, browser and phone audio rules unconfirmed | Founder: play both examples with sound on a PC, in a browser and on a phone; change the volumes in the menu |
| The website not yet used by several people at once (CI drives it in a browser, desktop and phone sizes) | How communities, reports and moderation feel with real people; whether the word list refuses innocent words | Founder: *Start website*, share it on the Wi-Fi, two or three people make accounts, start a community and report something |
| The Windows download and the start guide not yet tried by someone new | Whether a beginner gets from the download to a first game without help | Founder and two or three friends: download from the Releases page, follow *Start Here* only, note where they hesitate |
| Studio used only by its developers and the founder (Windows 11) so far | Usability problems for new creators unknown | Two or three creators build a small level and report friction; the Toolbox tutorial in docs/studio.md is the script |

---

## Milestone 0: Repository and engineering foundation (**Done**)

- [x] Environment inspection (Ubuntu 24.04, GCC 13, Clang 18, CMake 3.28, Ninja)
- [x] Repository structure, module layout, CMake presets
- [x] C++20, warnings (and warnings-as-errors preset), sanitizer preset
- [x] Dependency management: pinned + hashed downloads, vendored single headers ([ADR 0002](docs/adr/0002-dependency-management.md))
- [x] Application entry points (`px-player`, `px-headless`)
- [x] Automated tests (doctest + CTest)
- [x] Logging with sinks; `Result`/`Error` error handling
- [x] Build documentation (README, CONTRIBUTING)
- [x] CI on GitHub Actions: Linux GCC/Clang/ASan+UBSan/headless, Windows MSVC, macOS; all passing

## Milestone 1: Engine prototype 0.1 (**Done** on Linux)

- [x] Window creation and application loop (SDL3 main callbacks)
- [x] Keyboard input mapped to named actions; taps shorter than a tick are not lost
- [x] 2D rendering foundation behind `IRenderer2D`; SDL_Renderer backend
- [x] Texture loading (PNG/JPEG/BMP/TGA) with size limits; missing-texture placeholder
- [x] Sprites, sprite animation, tilemaps, layers, pixel-perfect integer scaling
- [x] Camera with follow and level-bounds clamping
- [x] Scene representation and entity/component system with stable ids
- [x] Collision: solid tiles and boxes, triggers; no tunnelling
- [x] Platformer controller: acceleration, variable jump, coyote time, jump buffering
- [x] Collectibles, kill plane and respawn, level-complete state, HUD
- [x] Versioned project and scene formats with strict validation and migration hook
- [x] Example platformer loaded entirely from project files
- [x] Tests: 51 unit test cases; scripted full playthrough; windowless client smoke test
- [x] Verified visually on Linux: X11 + OpenGL (Mesa) and offscreen + software renderer
- [x] Windows build (MinGW-w64) runs under Wine: tests, playthrough, client with Direct3D renderer
- [x] Clean under AddressSanitizer + UBSan (leak detection on); Release builds clean with `-Werror`

Deliverable met: a playable 2D game loaded from project files with a
controllable character, solid platforms and collectible objects.

## Milestone 2: Gameplay and scripting (**Done**)

- [x] Luau 0.743 vendored (Common, Ast, Bytecode, Compiler, VM) with license,
      pinned commit and update script ([ADR 0009](docs/adr/0009-luau-integration.md))
- [x] `px_scripting` module: one sandboxed VM per session, read-only globals,
      per-script environments, no OS/file/process/debug access, deterministic `math.random`
- [x] Limits: memory cap (allocator), deterministic CPU step budget per
      callback plus wall-clock watchdog, event and log limits; restricted
      operations tested as blocked
- [x] `Script` and `Tags` components; script assets; scene format 2 with a
      migration for the removed `Collectible` component
- [x] Lifecycle `Start`, `Tick`, `TriggerEnter`, `TriggerExit`, `Destroy`;
      documented execution order, deferred destroy, per-instance fail-stop
      ([ADR 0010](docs/adr/0010-script-execution-model.md))
- [x] Gameplay API v1: `Game`, `World`, `Input`, `Events`, `Entity`, `Vec2`;
      one binding table generates the reference ([docs/scripting-api.md](docs/scripting-api.md))
- [x] Realms: authority-only API absent from client VMs, tested ([ADR 0011](docs/adr/0011-script-realms.md))
- [x] Errors with file, line, entity and event, in the log and on screen
- [x] Example: coins, win condition and a moving platform are Luau scripts;
      moving solids carry riders
- [x] Hot reload (F5) of scripts and scenes in `px-player`
- [x] Visual-scripting design ([docs/visual-scripting.md](docs/visual-scripting.md))
- [x] Tests: 24 new test cases (75 total); all CI configurations pass
- [x] Browser feasibility: WebAssembly build of engine, Luau and SDL3 in CI
      ([ADR 0012](docs/adr/0012-browser-runtime.md))

Deliverable met: game behaviour is customised by Luau scripts loaded from
project files, without recompiling the engine.

Follow-ups (not blocking): multiple scripts per entity, `require` for shared
modules, spawning entities from scripts, structured parameter metadata for
visual nodes, per-tick total CPU budget for servers, trigger broadphase.

## Milestone 3: Native Studio foundation (**Done**)

- [x] Scene hierarchy: parent links, depth-first order, local transforms with
      computed world transforms, subtree copy/destroy, cycle and depth checks;
      physics, rendering, cameras and scripts work in world space
      ([ADR 0016](docs/adr/0016-scene-hierarchy.md))
- [x] Component descriptors drive the file format, validation, the inspector
      and the generated [component reference](docs/components.md)
      ([ADR 0014](docs/adr/0014-component-descriptors.md))
- [x] Multiple behaviours per entity (`Scripts` list); scene format 3 with
      migration from 2; scripts can read and change the hierarchy
- [x] `px_editor`: UI-free editor model with projects, assets, scene
      documents, snapshot undo/redo, selection by id, picking, clipboard and
      play mode ([ADR 0015](docs/adr/0015-studio-architecture.md))
- [x] Studio (`px-studio`, Dear ImGui docking, [ADR 0013](docs/adr/0013-studio-ui-dear-imgui.md)):
      project creation (empty or template) and opening, recent projects
- [x] Explorer panel (entity tree): drag-and-drop parenting and reordering, rename,
      create presets, duplicate, copy/paste as text (also between projects that share assets), delete, search
- [x] Scene viewport: real renderer, pan/zoom, grid and snapping, click and
      box selection, move with undo, tile paint/erase/pick, collider and
      camera overlays, drag-and-drop of images, scripts and scenes
- [x] Properties panel generated from descriptors; add/remove components with
      requirements; scripts with typed properties and reset; live values while playing
- [x] Asset browser: import (dialog, typed path or drop), new script/scene,
      rename, find uses, delete with usage check
- [x] Script editor with live compile feedback; external changes detected
- [x] Save/load with validation and canonical files; unsaved-changes prompts
- [x] Play/pause/step/stop on a copy of the scene with the real `GameSession`
- [x] Output panel (log sink) with filters, repeat folding, open-at-line for script errors
- [x] Tests: 28 new test cases (103 total), a Studio smoke test in CTest;
      the editor model builds and plays a game from an empty project in a test
- [x] Verified: a game built in Studio from an empty project (import, paint,
      player, coins with a new script, save, play) runs unchanged in
      `px-player` and `px-headless`; Studio runs under Wine (Direct3D) and in
      CI on Windows (MSVC) and macOS
- [x] Prefabs: done in Milestone 5 together with spawning entities from
      scripts

Deliverable met: a creator can build and save a simple game using the editor
rather than manually editing project files ([walkthrough](docs/studio.md#tutorial-your-own-art-and-behaviour)).

Known limitations: one entity at a time in Properties, whole-scene undo
snapshots, plain-text script editor, rotation/scale ignored by colliders and
tilemaps ([details](docs/studio.md#limitations)).

### Studio hardening (after Milestone 3, **in progress**)

Driven by the founder's first session on Windows 11:

- [x] Crash when clicking *Stop* fixed; play and project changes now happen
      between frames
- [x] Standard layout familiar to Roblox Studio users: Explorer above
      Properties on the right, Assets on the left, Output below the scene;
      the previous arrangement remains as *View > Layout > Classic*
- [x] `windows` CMake preset that uses the newest installed Visual Studio or
      Build Tools (2022 or 2026); Windows build steps in the README
- [x] New projects go into the folder used last time (remembered per user)
- [x] Game types chosen on the welcome screen: **platformer** and
      **top-down** (new `TopDownController`, 8-direction movement), each with
      an example level, default input and player; project format 2 stores
      the choice. More kinds (e.g. racing, puzzle grid) need a controller,
      art and library entries each
- [x] **Toolbox** panel: a starter library of 32 images and behaviours and 28
      ready-made objects (heroes, ground and walls, coins, gems, keys and
      locks, hazards, enemies, springs, moving platforms, checkpoints,
      exits, signs, scenery) that can be clicked or dragged into any
      project, empty ones included ([format](docs/library-format.md)); new
      scripting API `entity:respawn()`, `entity.spawnPoint`,
      `Game.getObjective()`
- [ ] A toolbar with large Move/Rotate/Scale, Insert and Play buttons;
      rotate and scale handles in the Scene view
- [ ] Editing several selected entities at once in Properties
- [ ] Animation frame picker for sprite sheets
- [ ] Let creators add their own items to the Toolbox (their saved objects;
      later the marketplace of Milestone 8)
- [ ] Feedback from two or three more creators

## Milestone 4: Multiplayer prototype (**Done**)

Verified on Linux (server and player windows as separate processes over
UDP, on one computer), with a Windows build (MinGW, under Wine) joining a
Linux server (the top-down level played to the end through the network,
with no prediction corrections; a Linux and a Windows window in one game),
and by end-to-end tests in CI on Linux, Windows and macOS. Guide: [docs/multiplayer.md](docs/multiplayer.md); design:
[ADR 0018](docs/adr/0018-multiplayer-networking.md).

- [x] Transport chosen and behind an interface: UDP via ENet 1.3.18
      (vendored), plus an in-process loopback network with simulated
      latency, jitter, loss and duplication; WebSocket/WebTransport for
      browsers fits the same interface later
- [x] Wire protocol v1 (hello/welcome/reject, input, snapshots, goodbye)
      with strict decoders, fuzzed under AddressSanitizer
- [x] Dedicated server `px-server` built on the headless runtime; listen
      server in `px-player --host`
- [x] Session lifecycle: version and game-copy checks, player limit, hello
      timeout, leaving and disconnects, level restart after completion
- [x] Player spawning: the scene's Player entities are templates and spawn
      points; deterministic ids; players sharing a spawn stand side by side
- [x] Server-authoritative `GameSession` with per-player input buffers
      (jitter absorption, catch-up)
- [x] Snapshot replication: generic over the component descriptors,
      per-field deltas against each client's acknowledged state
- [x] Clients: interpolation of other entities; prediction and smoothed
      reconciliation of the own character with the server's movement code
- [x] Scripting API for players: `PlayerJoined`/`PlayerLeft`, `Players`,
      `entity.playerName/playerId`, per-player `Input`
- [x] Local multi-client test tools: Studio's *Test Multiplayer* (server +
      1-4 windows, output in Studio), `px-headless --net-test` (N clients,
      simulated network, report) and `--connect` (bots)

Next for multiplayer (not part of the prototype):

- [ ] Client-side behaviours (presentation) and client-to-server requests
      validated by server scripts (like Roblox RemoteEvents)
- [ ] Per-player state in the API (score, inventory) and team support
- [x] Connect tokens from the platform (Milestone 6); encryption and per-client rate limits still planned
- [ ] Interest management for large worlds; lag compensation for shooting
- [ ] A browser transport (WebSocket or WebTransport) for web clients

## Milestone 5: Visual scripting and expanded engine (**Done**)

Verified on Linux (GCC, Clang), in CI on Linux (GCC, Clang, AddressSanitizer
+ UBSan, headless), Windows (MSVC), macOS and WebAssembly, and with the
MinGW-w64 build under Wine 9 (unit tests, playthrough, network test); each
tool was used in Studio on Linux.

- [x] Prefabs ([docs/prefabs.md](docs/prefabs.md), ADR 0019): saved entity
      trees; copies in scenes with derived ids; *Apply To Prefab* updates every
      copy in every scene by a three-way merge, so each copy keeps its own
      changes; revert; copies survive copy/paste, duplicate and undo
- [x] Spawning: `World.spawn(prefab, position?, parent?)`, deterministic ids,
      per-tick limits; spawned entities replicate to multiplayer clients
- [x] Animation clips ([docs/animation.md](docs/animation.md)): clip assets
      from sprite sheets, an `Animator` that picks idle/run/jump/fall from
      the controller, `entity:playAnimation` from scripts, an animation editor
      with a frame picker and preview
- [x] Tilesets ([docs/tilesets.md](docs/tilesets.md)): per-tile collision
      (solid, none, one-way, two slopes) and tags, `World.tileAt` /
      `World.tileHasTag`; one-way `BoxCollider`s; ground snapping on slopes;
      tileset editor; rectangle and bucket-fill tile tools
- [x] Visual scripting ([docs/visual-scripting.md](docs/visual-scripting.md),
      ADR 0020): graphs compiled to Luau, so they share the VM, sandbox,
      limits and realms; the node catalog is generated from the API
      reference; problems and runtime errors name the node; graph editor in
      Studio with typed pins, filtered add menu, undo and a Luau view
- [x] Examples use all of it: prefab coins and gems spawning a sparkle,
      animated heroes, slopes and one-way planks in the platformer, water
      tagged in the top-down tileset, clouds drifting by a visual script

Next for these tools (not part of the milestone):

- [ ] Graph functions/sub-graphs, comments and groups, execution
      highlighting while playing; `require` for Luau modules
- [ ] Nested prefab editing (open a prefab on its own canvas) and a view of a
      copy's own changes
- [ ] Animation events (a frame calls a script), blend of clips for
      top-down directions
- [ ] Auto-tiling rules in tilesets

## Milestone 6: Platform backend and publishing (**Done**: the core loop)

Scope agreed with the founder: the core loop end to end; profiles, friends
and fuller moderation tools later. Verified in CI on Linux (GCC, Clang,
AddressSanitizer + UBSan, headless), Windows (MSVC) and macOS, and with the
MinGW-w64 build under Wine 9, where an end-to-end test publishes the
examples, starts real game servers through the platform, plays on them over
UDP and checks the saved data; used on Linux with px-platform, Studio's
Platform panel, px-player and px-headless bots.

- [x] `px-platform` ([docs/platform.md](docs/platform.md), ADR 0021): C++
      service in this repository, HTTP/JSON API, SQLite, rate limits
- [x] Accounts: Argon2id passwords, 30-day session tokens stored as hashes,
      a login shared by Studio and the player
- [x] Game packages (`*.pxpkg`) and publishing with versions: every upload
      is checked in a separate, limited process (everything loads, images
      re-encoded, two seconds simulated); content-addressed storage
- [x] Catalog: public/unlisted/private games, search, popular, playing now,
      recently updated; a web page listing the games
- [x] Game servers on demand (ADR 0022): the platform starts px-server
      processes, fills seats, stops empty servers; signed, single-use,
      60-second connect tokens checked by the servers; one game at a time
      per player
- [x] Saved player data (ADR 0023): `Data.get/set/increment`, loaded before
      joining, saved while playing and on leaving, limits; kept between plays
      in Studio
- [x] Moderation: reports, hide games (servers stop), ban accounts, audit log
- [x] Clients: Studio's Platform panel (log in, publish, your games, play,
      report, moderation), `px-player --platform --play`, `px-headless`
      `--publish` / `--play` / `--pack` / `--check-package`

Next for the platform (not part of the milestone):

- [ ] HTTPS in the clients and encrypted game traffic (keys in the token)
- [ ] A player launcher (log in, browse, play) without Studio; thumbnails
- [ ] Game servers in containers on separate hosts; PostgreSQL; several
      service instances
- [ ] Profiles and avatars, friends and invitations, playing together on
      purpose (parties, server choice)
- [ ] Email verification, password reset, two-factor authentication,
      account deletion; text filtering
- [ ] Data shared between players (leaderboards), data of offline players

## Milestone 7: Cross-platform clients (**Done**: browser cross-play, HTTPS, input devices, mobile builds)

Scope agreed with the founder: browser cross-play first, with HTTPS; Android
and iOS apps built in CI, not tested on devices. Verified in CI on Linux
(GCC, Clang, AddressSanitizer + UBSan, headless), Windows (MSVC), macOS,
WebAssembly, Android and iOS, and with the MinGW-w64 build under Wine 9 (all
186 unit tests, including HTTPS, WebSockets and the browser page).

- [x] HTTPS ([ADR 0025](docs/adr/0025-tls-with-mbed-tls.md)): Mbed TLS in
      the platform (`--https-port`, `--dev-certificate`) and every client,
      with the system's certificate stores; tested with a development
      certificate
- [x] WebSockets for browsers ([ADR 0024](docs/adr/0024-websockets-for-browsers.md)):
      game servers listen for UDP and WebSockets at once (`wss://` with
      TLS); desktop players can use either
- [x] Browser play on the platform: the `/play` page (log in, catalog,
      play) and the WebAssembly player loading the game package; strict
      content security policy. CI: headless Chromium plays the top-down
      route on a platform server while a desktop bot is there over UDP,
      over HTTP and HTTPS
- [x] Gamepads ([input-devices.md](docs/input-devices.md)): buttons stand for
      the usual keys, so every game works with a pad; the stick in 8 sectors
- [x] Touch controls generated from a game's actions (direction pad, up to
      four buttons, pause); shown on touch; `--touch` to try with a mouse
- [x] Player settings menu (Esc, Start, pause button): VSync, frame limit,
      scaling, FPS, touch controls; saved per device; pauses when alone
- [x] Android app ([ADR 0026](docs/adr/0026-mobile-apps.md)): Gradle + NDK,
      the player as `libmain.so`, the game in the APK's assets; CI builds a
      release APK (arm64-v8a, x86_64) and starts it on an emulated phone
- [x] iOS app: an app bundle from Xcode with the game inside; CI runs it on a
      simulated iPhone (UIKit, Metal)

Next for the clients (not part of the milestone):

- [x] A launcher in the desktop and mobile apps (log in, browse, play), the
      platform client enabled on phones (Milestone 8)
- [ ] Testing on real phones, gamepads and browsers by people; safe areas
- [ ] Store builds (signing, icons, review rules); compressed web downloads
- [ ] WebTransport for browsers on lossy networks; encrypted UDP

## Milestone 8: Launcher and social (**Done**)

Scope agreed with the founder: a player launcher in the desktop, mobile and
browser apps (log in, browse, play), profiles, friends, joining friends'
games, and leaderboards shared between players; no money yet. Verified in
CI on Linux (GCC, Clang, AddressSanitizer + UBSan, headless), Windows
(MSVC), macOS, WebAssembly, Android and iOS, and with the MinGW-w64 build
under Wine 9.

- [x] Launcher in px-player ([ADR 0029](docs/adr/0029-launcher-in-the-player.md),
      [launcher.md](docs/launcher.md)): Dear ImGui in the player's window,
      handed to the game and back; log in or the saved login, games with
      pictures, a game's page with leaderboards, friends, profile, games on
      this device; keyboard, gamepad and touch (drag to scroll). CI: every
      page, playing and joining a friend from it, the saved login, against
      a real platform
- [x] The same in the browser: the `/play` page with game pages,
      leaderboards, friends, profile, joining and inviting while playing;
      links never start the player. CI: headless Chromium with the real
      WebAssembly player, computer and phone sizes
- [x] Phones: the Android and iOS apps include the platform client and the
      launcher; the bundled game plays from it (CI: emulator and simulator)
- [x] Game pictures: 320x180, made from any picture in the separate check
      process; Studio sends the open scene's view when publishing,
      `px-headless --thumbnail`, served with an ETag
- [x] Profiles and friends ([ADR 0027](docs/adr/0027-friends-presence-and-blocking.md),
      [social.md](docs/social.md)): 16 portraits, about text, who may join;
      requests, presence (online, playing what) for friends only
- [x] Joining friends and invitations (from the launcher, the browser and
      the game's menu, `--invite`); blocking keeps players off one game
      server; reports about accounts with dismiss, clear profile, ban
- [x] Leaderboards ([ADR 0028](docs/adr/0028-leaderboards.md),
      [leaderboards.md](docs/leaderboards.md)): declared in `project.json`,
      `Leaderboard.submit/best/rank/top` for authority scripts, a memory
      copy on platform servers refreshed every 15 s, each account's best on
      the platform; the examples and the Toolbox's *Best Time* submit the
      fastest run

Next for social (not part of the milestone):

- [ ] People using it on real devices and networks
- [ ] Chat with filtering and moderation; notifications outside the apps
- [ ] Leaderboard periods (daily, weekly), a leaderboard editor in Studio
- [ ] A font with more scripts in the launcher; theming

## Milestone 9: Internet readiness (**Done**)

Scope agreed with the founder: encrypted game traffic, game servers
isolated with CPU and memory limits, email verification and password
reset, account deletion, backups, a deployment guide with container images,
server health metrics. Verified in CI on Linux (GCC, Clang, AddressSanitizer
+ UBSan, headless), Windows (MSVC), macOS, WebAssembly, Android and iOS, in
a container built from the Dockerfile, and with the MinGW-w64 build under
Wine 9.

- [x] Encrypted game traffic ([ADR 0030](docs/adr/0030-encrypted-game-traffic.md),
      [multiplayer.md](docs/multiplayer.md#encryption)): X25519 handshake and
      XChaCha20-Poly1305 for every message on UDP, WebSockets and loopback;
      the game server's identity key in the join ticket, refused when it
      does not match; protocol 3 with a readable answer to older players.
      CI: unit tests (replays, tampering, a substituted handshake) and a
      packet capture of a real game with no plaintext
- [x] Isolated game servers ([ADR 0031](docs/adr/0031-game-server-isolation.md),
      [security.md](docs/security.md#game-servers)): seccomp (no programs,
      processes, debugging, mounts, foreign signals) and Landlock (files
      read-only as listed, TCP to own ports and the platform, no signals
      out) entered before game code runs; clean environment, file and
      process limits; a processor watch stops servers that stay over their
      share; the same for upload checks. Tested in a forked child, with
      platform-started servers, and inside Docker (Landlock 7)
- [x] Accounts ([ADR 0032](docs/adr/0032-accounts-and-email.md),
      [accounts.md](docs/accounts.md)): email confirmed by a link, password
      resets by email (never saying who exists), password changes ending
      other sessions, deleting an account (in the apps too) and downloading
      its data; an SMTP client with TLS/STARTTLS on Mbed TLS or `.eml`
      files; on the `/play` page (which now works without a browser player)
      and in the launcher. CI: a fake SMTP server in unit tests, the page
      with mail through aiosmtpd with STARTTLS
- [x] Operations ([ADR 0033](docs/adr/0033-deployment-and-operations.md),
      [deployment.md](docs/deployment.md)): online backups (SQLite backup API
      plus the files the copy refers to and the key), daily and on demand,
      restore with checks; `/healthz`; `/metrics` (requests, accounts, games,
      game servers, mail, backups, certificate expiry, process); trusted
      proxies for rate limits; renewed certificates taken into use without
      a restart
- [x] Deployment: a Dockerfile (with and without the browser player),
      `deploy/compose.yaml` with certbot, a hardened systemd unit, the
      guide. CI: the image built and played through
      (`tools/deploy/container_check.sh`)

Next for operations (not part of the milestone):

- [ ] A real public deployment (see the blockers table)
- [ ] Separate hosts for game servers; PostgreSQL when one SQLite file is
      not enough
- [ ] Two-factor authentication; text filtering; HSTS
- [ ] Off-site backups built in (S3-compatible storage)

## Milestone 10: Game audio and text (**Done**)

Scope agreed with the founder: sound effects and music (mixing, the Luau
API, importing and listening in Studio, browser and phone audio rules) and
text (fonts, labels, simple UI, scores on screen). Verified in CI on Linux
(GCC, Clang, AddressSanitizer + UBSan, headless), Windows (MSVC), macOS,
WebAssembly, Android (emulator) and iOS (simulator), and with the MinGW-w64
build under Wine 9 (its mix of the top-down run is bit-identical to
Linux's). Sound itself was checked by mixing without a device and through
SDL's disk driver, not yet by ear.

- [x] Sound files ([audio.md](docs/audio.md), [ADR 0034](docs/adr/0034-audio.md)):
      WAV (PCM 8-32 bit, float, extensible), Ogg Vorbis (stb_vorbis) and QOA
      (our own decoder, fuzzed), limits checked before decoding, long sounds
      streamed; QOA and WAV writing
- [x] Mixer: 32 voices (the oldest effect makes room), effects and music
      buses, pan, pitch, ramped volume, fades, a soft limiter; placement
      by the camera (on screen, or a range)
- [x] Scripts: `Sound.play`, `playAt`, `playFor`, `playMusic`,
      `playMusicFor`, `stopMusic`, `music`, `entity:playSound`,
      `entity.soundPlaying`; 32 sounds a tick; nodes in visual scripts
- [x] AudioSource component (loops and one-shots, positional or not)
- [x] Multiplayer: a reliable Sounds message per player (protocol 4),
      played when the view reaches their tick (the own character's at
      once); music and sources in the game state
- [x] Player: SDL audio device (none is fine), volume, music and effects
      settings, silent in the background, iOS's silent switch
- [x] Text component ([text.md](docs/text.md), [ADR 0035](docs/adr/0035-bitmap-fonts.md)):
      UTF-8 layout, wrapping, alignment, nine anchors, scale, colour,
      shadow, background; world texts by layer, the HUD on top and only to
      its player; `entity.text`, `entity.textColor`, `entity.visible`
- [x] Fonts: the built-in Pixel Default (Press Start 2P baked at 8 px,
      OFL); bitmap fonts made in Studio or with `px-headless --bake-font`
      from TrueType/OpenType (stb_truetype, Studio and tools only)
- [x] Studio: importing sounds, making fonts, listening, sounds in play
      mode, Text and Sound Source presets, choice lists and multi-line text
      in Properties, the HUD inside the game camera's frame
- [x] Platform: every sound re-encoded as QOA in the upload check (60
      minutes per game), fonts checked
- [x] Examples: generated effects and music (`tools/examples/make_sounds.py`),
      the score on the HUD, a hint in the world; the playthrough tests mix
      the sound and fail on silence (`px-headless --audio-out --expect-sound`)

Next for sound and text (not part of the milestone):

- [ ] Hear it on real speakers, in browsers and on phones (blockers table)
- [ ] The engine's own HUD and menus in the pixel font
- [ ] Effects on sounds (reverb, filters), sliding pitch
- [ ] Kerning, right-to-left text, picking texts by their letters in Studio

## Milestone 11: Easy start (**Done**)

Scope chosen by the founder ("it's really hard to understand how to start
the game or Studio"): a ready-to-run Windows download, double-click start
files, a step-by-step first-level tutorial inside Studio, clearer first
screens, and a simple guide ([ADR 0036](docs/adr/0036-ready-to-run-downloads.md)).

- [x] [docs/start-here.md](docs/start-here.md): get the programs, play,
      make a first game, play together, share online, fix problems, words;
      with pictures; first in the README, in Studio's Help menu and in the
      download
- [x] Windows download (`tools/package/make_package.py`): the programs,
      examples, library, the guides as web pages, *Start Here*, *Play
      together* helpers, third-party notices; the C++ runtime linked in.
      Built by CI with `Build.cmd` on every push (artifact), run from an
      unzipped copy (player, launcher, playthrough, Studio's tutorial),
      checked to need only Windows' own DLLs; put on the Releases page for
      version tags
- [x] Icons and version details for the Windows programs
- [x] `Build.cmd`, `Studio.cmd`, `Play.cmd`: find CMake and the compiler,
      say what to install when they are missing
- [x] Studio: *Start the Tutorial* on the welcome screen and in Help; a
      tutorial window whose steps tick off from the scene and from playing,
      winning and saving; Help opens the guides as web pages in the download
- [x] Player: the first screen starts with *Play now* (the games on this
      computer) before logging in to a platform
- [x] Studio's Scene view: the HUD drawn inside the camera frame it shows
- [x] Tests: the tutorial model with real Toolbox objects; Studio from the
      welcome screen through the whole tutorial; the download in CI

Not done: signing the programs (SmartScreen asks once), an installer,
downloads for macOS and Linux.

## Milestone 12: The website (**Done**)

Scope chosen by the founder: "a website where you can log in and see all
the public games, with your own profile, communities, etc.", that they can
host on their own PC for testing before the engine work continues
([ADR 0037](docs/adr/0037-website-communities-and-moderation.md),
[guide](docs/website.md)).

- [x] The website at `/play` (and `/`): anyone can look around; playing,
      liking, posting and friends lead to logging in and back
- [x] Games: kinds (platformers, top-down), sorting by likes, likes on a
      game's page, its maker edits the title and description there
- [x] People's pages: portrait, bio, games, communities, add friend, block,
      report
- [x] Communities: start one (name, description, picture), join and leave,
      posts (newest first, older on request), owners and moderators who
      remove posts and remove or ban people, handing a community over,
      editing and deleting it; hidden between people who blocked each other
- [x] Reports about posts and communities with a copy of what was
      reported; a Moderation page for administrators (posts, communities,
      games, people), banning by name, what moderators did, a badge with the
      number of open reports; *Show again* for hidden games and communities
- [x] A word list for names, titles, descriptions, bios, community names and
      posts (built in, plus `blocked-words.txt`, reloaded when it changes)
- [x] `--first-account-admin` and `--examples`; `project.json` can carry a
      `description`; `thumbnail.png` in a project folder is its picture
      (Studio, `px-headless --publish` and the examples)
- [x] *Start website* in the Windows download (with the browser player in
      `web-player/`) and `Website.cmd` in the repository
- [x] Studio: the description in Project Settings, the project's
      `thumbnail.png` as the picture, *Open on the Website*
- [x] Releases happen by themselves when the version on `main` changes
- [x] Tests: the word list, likes and kinds, communities, roles, bans,
      blocks, reports and moderation, account deletion handing communities
      over, the examples on a new website (C++ against a real platform); the
      website in headless Chromium at computer and phone sizes; the website
      started from the unzipped download on Windows with a bot playing an
      example through a game server

Verified: on Linux (all tests, also under ASan+UBSan; the website in
headless Chromium) and in CI run 46709725562 (all 14 jobs, including the
website in a browser at both sizes and, on Windows, the website started
from the unzipped download with a bot finishing the platformer on a game
server); CI then made the release v0.12.0 with its zip by itself.

Not done: chat, replies, notifications, pictures in posts, community
moderators' own report queue, more than English in the word list; putting
the website on the internet (Milestone 9's deployment guide still applies).

## Milestone 13: Avatars, Catalog and Pixels (**Done**)

Scope chosen by the founder: "your own 2D avatar that games that need
avatars can use in game, where you can upgrade your looks and outfit via a
catalog", and a currency "like Robux", with buying it and cashing out left
for the launch ([ADR 0038](docs/adr/0038-avatars-and-pixels.md),
[guide](docs/avatars.md)).

- [x] The avatar module: 24 x 32 figures with side, front and back views
      (standing, walking, jumping, falling), 10 skins and 95 items in 9
      kinds, all drawn by `tools/make_avatar_items.py`; looks as text,
      sheets put together in a fixed order with an outline
- [x] The `Avatar` component: it animates and turns from how the entity
      moves; in a player's character it wears that player's look; drawn
      from one texture per look; picked and selected in Studio
- [x] Looks travel to games: in join tickets (`pxct2`) and in the hello
      message (protocol 5); kept when a level restarts; the player app and
      Studio remember the logged-in account's avatar for offline play
- [x] Pixels: a ledger with the balance after every change, a daily
      reward, a welcome gift if a website wants one (off by default), buying items (one at a
      time, never below 0), administrators giving and taking with an audit
      entry; account deletion and the data download include them
- [x] The website: Catalog (search, kinds, sorting, try on, buy), the
      Avatar editor (skins, wardrobe, turn, walk, save, undo), the wallet,
      avatars on people's pages, Give or take Pixels on the Moderation page
- [x] Toolbox: Avatar Hero for platformers and top-down games
- [x] Tests: catalog, looks, sheets, poses and frames, tokens and hello,
      players wearing their avatars over the network and from tickets,
      Pixels (gift, daily, buying, eight purchases at once, wearing only
      what you own), the renderer; the website in headless Chromium

Verified: on Linux (all tests, also under ASan+UBSan; the website in
headless Chromium at computer and phone sizes) and in CI run 46742198922
(all 14 jobs); CI then made the release v0.13.0 with its zip by itself.

Not done: buying Pixels with money, paying creators, paid games and
in-game purchases, creators' own items, scripts changing avatars, trading.

0.13.1, after the founder's test: the walk drawn again (the body dips as a
foot lands, shoulders stay put and the hands swing); online, the own
avatar walks, turns and stops with its predicted movement instead of a
snapshot later; leaving a game from its menu on the website goes back to
the game's page; no welcome gift by default; buying asks with a normal
button, not a red one.

## Milestone 14: Website 2.0 (**Done**)

Scope chosen by the founder: "a better home page with a 'hey your name', a
friends row with the online friends first, a continue row of the games you
recently played, a recommended row based on what games you like", charts,
"more options to change in your profile, more settings you can change in
your community" ([ADR 0039](docs/adr/0039-website-home-and-charts.md),
[guide](docs/website.md#home-and-charts)).

- [x] Plays recorded per person and game, and per game per day (database
      version 6, migrated on start)
- [x] Home: hello with the avatar and the daily reward, friends (playing,
      online, offline) with their avatars and Join, Continue with Play,
      Recommended with a reason for each game
- [x] Recommendations from likes and plays (people who like what you like,
      friends, the kinds you play, popularity), worked out on the platform
- [x] Charts: trending (7 days), playing now, most played, most liked, new;
      one kind; one chart ranked to 50; `sort=trending` and `sort=new`
- [x] People's pages: banner colour, status, numbers, favourite games (up to
      6), liked games and friends (each can be hidden), avatar
- [x] Communities: anyone / ask to join / closed, members / news-only
      posting, rules, a banner, the game it is about (listed on the game's
      page), a pinned post, a Requests tab
- [x] Members start on Home; You under your name; the menu on its own row
      on narrower screens
- [x] Tests: home, recommendations' order and reasons, friends' order,
      charts, profiles and privacy, community settings and requests, pins
      (C++ against a real platform); the new pages in headless Chromium at
      computer and phone sizes; a version-5 website upgraded

Verified: on Linux (all tests, also under ASan+UBSan; the website in
headless Chromium at computer and phone sizes; a 0.13 website's data
upgraded to version 6) and in CI run 46761472576 (all 14 jobs; the iOS job
on a second attempt, after no macOS runner was free the first time); CI
made the releases v0.13.1 and v0.14.0 by itself.

Not done: chat, notifications, groups' own pages for games (beyond linking),
time played, reviews.

## Milestone 15: Website 3.0 (**Done**)

Scope chosen by the founder: "the list of things on the left like Roblox
does", "a search bar where you can click what category you want to search
in", messages, "our own version of Roblox Plus with 3 tiers that give
different amounts of Pixels", and a Pixels page with only ways to get
Pixels, the daily reward and a Pixels+ tip, no history
([ADR 0040](docs/adr/0040-website-sidebar-messages-and-pixels-plus.md),
[guide](docs/website.md#what-is-on-it)).

- [x] The sidebar (your name, Home, Profile, Messages, Friends, Avatar,
      Inventory, Communities, Pixels+, Settings, Moderation, Log out) with
      counts; a drawer behind a menu button on narrow screens, with the
      counts on the button; a slimmer top bar
- [x] Search in four places from one box (keyboard and mouse), a results
      page with tabs
- [x] Messages between friends: conversations, unread counts, Enter to
      send, older messages, Report; who may message you; blocks hide
      conversations; the word list; administrators remove reported ones
- [x] Pixels+: three plans, Pixels every 30 days given once per period
      (moving up gives the difference), a bigger daily reward, a badge on
      names, posts and the sidebar
- [x] Pixel packs; a test store (free) that `--no-test-store` closes
- [x] The Pixels page without a history; administrators look up anyone's
      Pixels on Moderation
- [x] Inventory by kind
- [x] Database version 7 (migrated on start); account deletion and the data
      download cover messages and Pixels+
- [x] Tests: messages (friends only, policy, unread, blocks, word list,
      reports), Pixels+ (periods, upgrades, daily bonus, badge), packs, the
      closed store, the admin lookup (C++ against a real platform); the
      sidebar, drawer, search, messages, inventory, packs and Pixels+ in
      headless Chromium at computer and phone sizes

Verified: on Linux (all tests, also under ASan+UBSan; the website,
accounts and (up to playing) social browser tests at computer and phone
sizes) and in CI run 46787404556 (all 14 jobs, including the social test
with the browser player at both sizes); CI made the release v0.15.2.

Not done: real payments, messages to people who are not friends, group
conversations, messages pushed instantly, Trade, gift cards.

0.15.1 and 0.15.2: only the latest search's results are shown (two quick
searches could finish out of order); the page never gets wider than the
screen with wider fonts (checked at 390, 700, 1030 and 1100 px with a wide
font on every page); the browser tests wait without eval, which the page's
content security policy refuses when the browser player is installed.

## Milestone 16: The store (**Done**)

Scope chosen by the founder: "paid games and in-game purchases with
Pixels", with real money still for the launch
([ADR 0041](docs/adr/0041-paid-games-and-in-game-purchases.md),
[guide](docs/store.md)).

- [x] Products in `project.json` (passes and consumables, up to 50), edited
      in Studio's Project Settings (Store); kept with each published version
- [x] `Store.prompt`, `Store.owns`, `Store.price` and the `Purchased` event
      (authority only); the engine draws the question in px-player, the
      browser player and Studio (keys, gamepad, mouse, touch); one open
      question per player; playing alone pauses; test purchases outside the
      platform
- [x] Network protocol 6: the question, the player's own answer, the result
- [x] Game servers charge through the platform at the published price;
      passes are known before `PlayerJoined`
- [x] Paid games: a price on the game's page, Buy instead of Play on cards
      and pages, no seat (or joining a friend) without buying
- [x] Passes on the game's page (Store); consumables only in the game
- [x] 70% to the creator (`--creator-share`), one ledger transaction per
      sale; creators get their own things free
- [x] Creations: games, prices, copies and things sold, earnings, latest
      sales
- [x] Pixels history kinds: Bought a game, Bought a pass, Bought in a game,
      Sold
- [x] The Toolbox's Shop Sign (a Shop behaviour)
- [x] Database version 8; account deletion and the data download cover
      purchases

Verified: on Linux (all tests, also under ASan+UBSan; the website and
accounts browser tests at computer and phone sizes, the social test up to
playing) and in CI run 46902209361 (all 14 jobs); CI made the release
v0.16.0. The CI run of 0.15.3 failed once on a slow iOS simulator and
passed when run again.

Not done: real payments and cashing out, refunds, gifting games, sales and
discounts, prices changed without publishing.

## Milestone 17: Engine power (**Done**)

Scope chosen by the founder: "particles, lighting, game UI, physics,
pathfinding, tweens, bigger worlds"
([ADR 0042](docs/adr/0042-engine-power.md); guides:
[physics](docs/physics.md), [effects](docs/effects.md),
[game UI](docs/game-ui.md), [scripting](docs/scripting.md#tweens)).

- [x] Scripts read and change any component field by name, add and remove
      components, and change tiles (`World.setTile`)
- [x] Tweens: positions, rotations, scales, colours, transparency and any
      number, vector or colour field; 15 easings, delay, loops, yoyo, done
- [x] PhysicsBody: gravity, bounce, friction, drag, mass; characters stand on
      and push bodies (rows of up to five); triggers see them; impulses
- [x] Physics.raycast and Physics.overlap
- [x] Physics.findPath (A* with clearance, straightened) and the Chaser
      behaviour
- [x] ParticleEmitter with bursts from scripts (`entity:emit`), drawn by each
      screen, previewed in Studio
- [x] Lighting and Light (flicker, intensity, offset); the HUD and world UI
      stay lit; a Lights switch in Studio
- [x] Panel, Bar and Button; buttons press input actions in px-player (mouse,
      fingers, taps) and Studio's game view (mouse), per player in
      multiplayer
- [x] Big worlds: spatial buckets for collision and triggers, lookups
      instead of searches, tile maps sent as runs (a 1024 x 256 tile world
      with about 2,900 things: 19.5 to 4 ms per tick, first snapshot 611 to
      363 KiB, debug build)
- [x] Toolbox: Torch, Darkness, Sparkles, Pushable Crate, Pushable Block,
      Hunting Beetle, Health Bar, Button

Verified: on Linux (all tests, also under ASan+UBSan; a px-player screenshot
of the top-down example made dark, with a torch, the hero's light, flame
particles, a health bar over the beetle and a HUD panel, bar and button) and
in CI run 46928098957 (all 14 jobs); CI made the release v0.17.0. Pressing
game buttons with a real mouse or finger has not been tried by hand yet, and
lighting has not been looked at in the browser or on phones.

Not done: rigid bodies that rotate and roll, shadows, a UI layout system and
text boxes, sending each player only the part of the world near them,
platformer pathfinding (jumps), visual-script nodes made for tweens'
callbacks.

## Milestone 18: Studio 2.0 (**Done**)

Scope chosen by the founder: "a start page, templates, a tabbed toolbar,
explanations", in the spirit of Roblox Studio
([ADR 0043](docs/adr/0043-studio-2.md); guides: [templates](docs/templates.md),
[Studio](docs/studio.md#the-start-page)).

- [x] Templates as data: level templates built from Toolbox objects with tile
      maps drawn as text, and copy templates (the examples); checked when
      loaded; `px-studio --new-project DIR --template ID`
- [x] Eight templates with pictures: Empty Platformer, Empty Top-down, Obby,
      Coin Rush, Dark Dungeon, Crate Climb, Sunny Hills, Garden Quest
- [x] Start page: a sidebar (Home, Templates, My Projects, Learn), template
      cards with a Create dialog (name, folder), recent projects with
      pictures (the project's thumbnail, or what its camera showed when last
      saved or closed), right-click to show or forget, the guides
- [x] Tabbed toolbar: Home, Insert (objects, light, particles, physics,
      darkness, game UI, Toolbox categories, import), Test (play, pause,
      step, multiplayer), View (panels, grid, snap, colliders, lighting,
      layout), Publish; 45 pixel icons compiled in; can be hidden to its tabs
- [x] Explanations: tooltips with a title and shortcut, a help line at the
      bottom, a Help panel (F1) with the last explanation and what the
      selected entity is made of, *Explain Every Property* in Properties
- [x] Tests: every template made, reloaded and played; the format's errors; a
      bot finishes Crate Climb; Studio's smoke tests go through every toolbar
      tab, Insert, the Templates page, the Create dialog and a template's game

Verified: on Linux (all tests, also under ASan+UBSan; screenshots of the
start page, the Create dialog, every toolbar tab and the editor with the
Dark Dungeon template, under a virtual display) and in CI run 46956947577
(all 14 jobs); CI made the release v0.18.0. The toolbar and Help panel have not been used with a real
mouse yet; hover explanations were checked through the code paths only.

Not done: saving your own project as a template from Studio, templates with
their own art and scripts that are not whole-folder copies, a toolbar that
folds groups into menus on narrow windows, rotate and scale handles in the
Scene view.

## Milestone 19: Polish pass (**Done**)

From the founder's review of Studio 2.0 and the website, on a 1440p screen
([ADR 0044](docs/adr/0044-sharp-studio.md); guides: [Studio](docs/studio.md),
[website](docs/website.md)).

- [x] Sharp Studio: Dear ImGui's renderer smoothed every picture it drew,
      and changed shared textures to smooth for the Scene view too; pixel art
      is now drawn with hard pixels on whole screen pixels (Scene view, game
      view, Toolbox, tile palette, animation and tileset editors, icons, the
      launcher's portraits), the 2D renderer sets each texture's own
      filtering before drawing it, and enlarged pictures use whole-number
      scales
- [x] Inter (interface) and JetBrains Mono (scripts, Output), subset and
      compiled in, drawn at their exact size instead of Dear ImGui's built-in
      font
- [x] Studio's profile button at the right of the menu bar: your avatar and
      name, or Log In; opens the account
- [x] Every panel but the Scene view can be closed and opened again from
      View or the toolbar; Studio remembers which are open; one close button
      per panel
- [x] Output across the whole bottom; the Help panel only when asked for (F1)
- [x] **?** cards: on Toolbox items and on component titles in Properties
- [x] The Scene view's right-click menu is the Explorer's (with Group and
      Ungroup); right-click on empty space creates something there or pastes;
      `SceneDocument::groupSelection` and `ungroup`, one undo step each
- [x] WASD moves the Scene view (Shift: faster); tools moved to 1 to 6
- [x] Website: name and links on the left, search in the middle, Pixels and
      an account menu (portrait and name: Profile, Avatar, Settings, Log out)
      on the right; the portrait only on narrow screens
- [x] A search box race fixed (typing straight after a search kept its menu
      hidden; it made the website browser test fail now and then)

Verified: on Linux (all tests, also under ASan+UBSan; Studio screenshots
enlarged to check for hard pixels; the website's top bar at 900, 1100, 1440
and 2560 pixels wide, logged in and out, with the menu open; the website and
accounts browser tests on desktop and phone) and in CI run 46974034700 (all
14 jobs); CI made the release v0.19.0. Not yet looked at on the founder's 1440p Windows screen.

## Milestone 20: Look and feel (**Done**)

From the founder's review: more colour, and the guides inside Studio
([ADR 0045](docs/adr/0045-studio-look-and-guides.md); guide:
[Studio](docs/studio.md#themes)).

- [x] Themes: Pixel (deep blue and purple, gold headings; the default), Dark
      and Light, in View > Theme, remembered; Studio's own drawing (start
      page, toolbar, help line, profile button, Toolbox) takes its colours
      from the theme
- [x] A colour for each section: Toolbox categories and components in
      Properties (by their category)
- [x] Icons for each kind of entity in the Explorer (hero, camera, tile map,
      darkness, light, particles, UI, text, sound, physics, sprite, trigger,
      block, script, group, empty) and each kind of asset in Assets; eight new
      icons
- [x] A guide reader: `editor::markdown` (headings, lists, tables, code,
      quotes, pictures, links, styles; unit tested against every guide and
      its links), drawn in a Guide panel beside the Scene view or in Learn on
      the start page, with Back, Forward, Guides, Contents and Open in
      browser; Help, Learn, the Help panel and component **?** cards open it
- [x] The download carries the guides' Markdown for the reader

Verified: on Linux (all tests, also under ASan+UBSan; screenshots of the
editor and the start page in all three themes and of the guide reader at a
section; a package made and checked from the Linux build) and in CI run
47000491115 (all 14 jobs); CI made the release v0.20.0. The themes have not been seen on the founder's
screen yet; the founder can switch in View > Theme.

## Fixes after Milestone 20 (0.20.1, 0.20.2) (**Done**)

From the founder's review on a 2560-pixel-wide screen.

- [x] Website: pages use the whole width beside the sidebar (no 64rem
      column), game rows grow with the screen, empty-state boxes and people
      lists fill the width
- [x] Website: the search box in the exact middle of the top bar (both sides
      as wide as the wider one, when the bar has room)
- [x] Browser game: a 16:9 box sized by the page, the canvas filling it; the
      game fills the box (fit, not whole-number scaling, in the browser);
      the borders are black in every player instead of the game's
      background colour; the box is the same after full screen
- [x] Studio: Output under the Scene view, between Toolbox/Assets and
      Explorer/Properties (layout version 6)
- [x] 0.20.2: in full screen on a screen of another shape the canvas keeps
      the game's shape (black bars), found by the new CI check (box 548x308,
      full screen 1100x800, back to 548x308)

Verified: on Linux (all tests, also under ASan+UBSan; the website at 1100,
1280, 1440, 1920 and 2538 pixels wide with the search box measured; the
website and accounts browser tests on desktop and phone; Studio screenshot of
the layout). The browser player cannot be built here; CI's browser game test
now checks the 16:9 box, that the canvas fills it, and the full-screen round
trip: in CI run 47197611368 it measured the box at 548x308 (16:9), the
canvas filling it, and the same box after full screen and back.

## Milestone 21: Script editor 2.0 (**Done**)

From the founder's review: "scripting looks bad (no colour or autocomplete)"
([ADR 0046](docs/adr/0046-own-code-editor.md); guide:
[Studio](docs/studio.md#the-script-editor)).

- [x] `editor::code::CodeText` (no UI, unit tested): lines, cursor and
      selection, moves by character, word, line and page; indentation from
      the blocks on Enter, `end`/`else`/`}` moved back as typed, brackets and
      quotes closed (and wrapping a selection), Backspace by indentation
      level and empty pairs, comment toggling, indent/outdent, delete and
      duplicate lines, formatting; undo with typing grouped by words; find
      (case, whole words), replace and replace all
- [x] `editor::code` Luau knowledge (no UI, unit tested): colours per token
      (long strings and comments across lines), block structure, suggestions
      by context from the API reference, the components' fields and the
      script's properties and names, the API member under the mouse, the
      script's table name, the line of an error about a script
- [x] Studio's `CodeEditorView`: colours from the theme (all three),
      line numbers, current line, selection, bracket pair, error dots and
      wavy underlines (compile errors as you type, errors while playing in
      orange), suggestion list with what each is and does, help on the mouse,
      mouse selection (click, drag, double-click words, triple-click and line
      numbers for lines), the keys of other code editors
- [x] Find and replace bar (Ctrl+F, Ctrl+H, F3): matches marked and counted
- [x] API panel beside the code: every API group (handlers first) and
      component, searchable, with descriptions; double-click puts a call or a
      whole handler (before the script's `return`) in the script
- [x] Smoke test: types with suggestions, takes `addScore`, finds it, undoes
      it all; `--script-screenshot` for the guide's picture

Verified: on Linux (all tests, also under ASan+UBSan; screenshots in the
Pixel and Light themes; Studio driven with real key presses and the mouse
under Xvfb: typing with closing brackets and indentation, `end` moved back,
Ctrl+/, Ctrl+F with typing in the find box, Enter and Escape there, Tab on
selected lines, hover help). Driving it with real keys found two problems,
fixed before release: Escape in the code left it for the window around it,
and the find box lost what was typed after Ctrl+F (SDL text input stopped and
started as the key went up). In CI run 47219283182 (all 14 jobs; the macOS
job was run again after it waited too long for a machine); CI made the
release v0.21.0. Not yet used on the founder's Windows PC.

## Milestone 22: Game structure (**Done**)

From the founder's review: a structure of services like other platforms',
"with different names and icons" ([ADR 0047](docs/adr/0047-game-structure.md);
guide: [game structure](docs/game-structure.md)).

- [x] Services in every scene, in order, with fixed ids: World, Atmosphere,
      Shared, Server Scripts, Server Vault, Audio, Teams, Chat (`Service`
      component; `scene/Services.hpp`: what each holds, the tree's rules,
      which entities are in the world)
- [x] Scene format 4: services added to old scenes, broken trees refused,
      music settings; services never in prefabs or pastes
- [x] While playing: Shared's and Server Vault's contents out of the level
      (the same on servers and clients), copied in by `World.spawn` (before
      prefabs; the same ids every run); Server Scripts' scripts run and are
      never in snapshots; the World's scripts start first; music from Audio
- [x] Module scripts (`ModuleScript` component) and `require(name)`: run
      once, the same value for every script, modules requiring modules;
      errors for unknown names (with a suggestion), loops, missing return
      values and errors inside; unique names
- [x] Services hidden from scripts, but `World.atmosphere()` for the darkness
- [x] Studio: the Explorer as the game tree with an icon per service (nine
      new icons), menus by service (*Script...*, *Module Script...*, folders,
      objects), drops onto services, services that cannot be deleted, renamed,
      moved or copied; Properties pages for each service (kill plane,
      background and darkness, music, new script buttons); only the world in
      the Scene view; scripts checked with the scene's module scripts;
      `require("` suggests them
- [x] Toolbox: rules go into Server Scripts, Darkness onto the Atmosphere
- [x] Old projects converted on opening; the examples (rules in Server
      Scripts, music in Audio) and every template converted and played

Verified: on Linux (all tests, also under ASan+UBSan; both examples' and
every template's projects played; Studio driven with real clicks and keys
under Xvfb: a module script made from Shared's menu, a server script from
Server Scripts' menu typing `require("Maths")`, saved, played, printing what
the module returned; Delete on a service refused). Driving it found one
problem, fixed: the Enter that confirmed the name was also typed into the
script that opened. In CI run 47245821237 (all 14 jobs); CI made the release
v0.22.0. Not yet used on the founder's Windows PC.

## Milestone 23: Client scripts and players (**Done**)

Scripts on each player's computer with a clear safety boundary
([ADR 0048](docs/adr/0048-client-scripts.md); guides:
[client scripts](docs/client-scripts.md), [teams](docs/teams.md)).

- [x] Services Loads First, Player Screen and Player Setup (screen items,
      client scripts, module scripts), and Teams with Team items; scene
      format 5
- [x] The safety line: client scripts see the level but change only the
      player's own items; server scripts never see them; functions marked
      server, client, all, or all (client: own items) in the API reference
- [x] Client scripts run alone (after each tick, over the session's scene)
      and online (over the client's view): Loads First's at once, Player
      Setup's and Player Screen's once the game has loaded;
      `Players.localPlayer()`, `Game.isLoaded()`, PlayerJoined and
      PlayerLeft in client scripts
- [x] Messages: `Events.toServer` / `Events.onPlayer`, `Events.toPlayer` /
      `Events.toAllPlayers` / `Events.onServer`; one simple value, names up
      to 64 characters, strings up to 1000 bytes, 30 a second from a
      player and 60 to each player; new protocol messages (version 7)
- [x] The loading screen (Loads First) shows online until the game has
      loaded; the player's screen after
- [x] Teams: auto-assign to the smallest team, team starts (`Player.team` on
      a template), `player.team`, `Teams.getAll`, `Teams.color`,
      `Teams.players`; replicated to players
- [x] The players' download: the checker makes a copy without the server's
      scripts (`--player-output`), the platform keeps both, join tickets name
      the players' copy and the full one goes only to the owner; both copies
      have the same content hash
- [x] Studio: icons and menus for the new services (*Client Script...*,
      Text, Panel, Bar, Button, Team), Properties pages, a team list for a
      Player's team, a client script template, scripts on the player's items
      checked as client scripts, where each function works in the API panel;
      `entity.visible` for panels, bars and buttons

Verified: on Linux (all tests, also under ASan+UBSan; client scripts alone
and with a server and two players over the loopback network; a player with
the players' download joining a server running the full game; the platform
handing out the players' copy and refusing the full one to others; the
guides' examples run as tests). Studio driven with real clicks and keys
under Xvfb: a team made with *New Team*, a client script made from Player
Setup's menu (checked as a client script), and Play showing the player's
team and the coins a server script sent. In CI run 47284756353 (all 14
jobs); CI made the release v0.23.0. Not yet used on the founder's Windows
PC.

## Milestone 24: Text chat (**Done**)

Chat in games with the word filter, mute, report and the creator's settings
([ADR 0049](docs/adr/0049-chat.md); guide: [chat](docs/chat.md)).

- [x] The chat is decided where the game is: `GameSession::say` checks the
      creator's setting, the limits (200 bytes, 3 messages in any 5
      seconds) and cleans the text; servers relay; playing alone the same
      code runs on the player's computer
- [x] The word filter: the platform's word list moved into the engine and
      hides matched words with `#` (look-alikes and spelled-out words too);
      links, email addresses and numbers of 7 digits or more are hidden; the
      platform's own list reaches its game servers (`--blocked-words`)
- [x] The creator's settings (`settings.chat`): anything, quick phrases only,
      or off, and the game's own quick phrases; a page on the Chat service in
      Studio
- [x] The chat box in the player: Enter to type, Tab for the quick phrases,
      the touch screen's Chat button, the last lines over the game, notes
      for refusals; click a name to mute or report; `/mute`, `/unmute`,
      `/report`, `/help`; `--say TEXT`
- [x] Blocks: join tickets carry whom a player blocked (`pxct3`, up to 40);
      the server passes no chat between them (matchmaking already keeps
      them apart)
- [x] Reports: the server adds the reported player's last lines and sends
      them to the platform with its server key; they appear among the
      reports about accounts; servers without a platform log them
- [x] Scripts: `Chat.send`, `Chat.sendTo`, `Chat.onMessage`; Studio's
      Output shows chat while playing and has a *Say in chat* box
- [x] Protocol 8: `ChatSay`, `ChatReport`, `ChatLine`

Verified: on Linux (all tests, also under ASan+UBSan; chat, limits, blocks
and reports between a server and three players over the loopback network;
real game servers started by the platform, with a report reaching its
moderators; the guide's example run as a test). Two player windows on a
local server driven with real keys and clicks under Xvfb: a message typed
with a phone number arrived hidden, a quick phrase sent with Tab, Up/Down
and Enter, a name clicked to report (a note came back) and to mute (the
next line did not show). Studio: the chat setting changed with a click
(written to project.json, and removed again at the default), and in Play a
chat command typed into Output answered by a server script. In CI run
47308410457 (all 14 jobs; the iOS simulator job passed on its second
attempt after a cold simulator timed out on the first); CI made the release
v0.24.0. Not yet used on the founder's Windows PC.

## Milestone 25: Phones join online games (**Done**)

The Android and iPhone apps join platform and local games from the launcher,
with a server list on the phone; online play tested between an emulated
phone and a computer ([ADR 0050](docs/adr/0050-phones-join-online-games.md);
guides: [multiplayer](docs/multiplayer.md#games-on-your-network),
[launcher](docs/launcher.md#on-your-network)).

- [x] Games on your network: servers answer the launcher's questions on
      their UDP game port (before ENet sees them; padded questions, answers
      only to local addresses, 50 a second); the launcher asks the broadcast
      addresses and this computer (ports 7777-7792) and every address of its
      network (7777-7780; on Android also 10.0.2.2), and lists title,
      server, players and where it runs; *Or type an address*; *Your name*
- [x] Getting the game from the server: protocol 9 (`PackageRequest`,
      `PackageData`) before Hello, over the encrypted connection; the
      players' download (no server scripts), checked by its hash, kept by
      hash (the newest eight); four players at a time, ten minutes each;
      `px-player --connect` without a project does the same
- [x] Who shares: `px-server` and `px-player --host` (`--no-share`,
      `--no-lan`), Studio's *Test Multiplayer* with *Phones Join* (off by
      default); never platform servers
- [x] Server list for platform games: `GET /games/{id}/servers` and `POST
      /games/{id}/servers/{n}/join` (Server 1, 2, ... with players, room,
      friends who let friends join; servers with blocked people left out);
      on the game's page in the launcher and on the website
- [x] Tickets point at the address the player reached the platform at
      (without `--public-host`): a phone on the Wi-Fi, an emulator (10.0.2.2)
- [x] Phones: iOS asks for the local network (`NSLocalNetworkUsageDescription`);
      on Android other apps may pass the online test options only in test
      runs; `--open lan:N`, `--open server:ID:N`
- [x] CI: the emulated Android phone and the simulated iPhone find a
      `px-server` game on the computer, get it and play with a desktop bot,
      then join server 1 of a platform game from its list with a desktop bot
      there (`tools/android/online_check.sh`, `tools/ios/online_check.sh`);
      the Linux launcher check joins a server from the list and a game on
      the network

Verified: on Linux (all tests, also under ASan+UBSan; the search finding a
server over real UDP; a player getting the game and joining with it over
the simulated network; four at a time; the platform's list with friends,
blocks, full servers and the address in tickets). Under Xvfb with real
clicks and typing: the launcher listed a `px-server` game under *On your
network*, a name was typed, the game clicked, got from the server (200
KiB) and played; a platform game's page showed *Server 1* with a bot, and
*Join* put the player there (2 players); Studio's test with *Phones Join*
clicked on was joined from a launcher's list (the game got from the test
server, two players). The first CI run (47479984813) found two faults, both
fixed: behind the emulator's address translation answers arrived from the
wrong address (10.0.2.3:7780 instead of 10.0.2.2:7777), so each question
now names the address it went to; and a launcher test run waited forever
for a search whose list had left the screen. In CI run 47481481415 (all 14
jobs) the emulated Android phone got the game from 10.0.2.2:7777 and played
with the desktop bot, then joined server 1 at 10.0.2.2:28400; the
simulated iPhone did both at 127.0.0.1. The first run had already made the
release v0.25.0 (from the commit before the fixes), so 0.25.1 carries them:
CI run 47483377770 (all 14 jobs, the phone checks again included) made the
release v0.25.1.
The MinGW build compiles (`-Werror`); Wine fails to start any program in
this container, so the Windows tests ran only in CI (Visual Studio). Not
yet tried on a real phone or real Wi-Fi.

## Milestone 26: Phones stay connected (**Done**)

Going to the background and back, network changes, reconnecting, pausing
and resuming; chat with the phone's keyboard
([ADR 0051](docs/adr/0051-staying-connected.md); guides:
[multiplayer](docs/multiplayer.md#staying-connected), [chat](docs/chat.md#on-phones)).

- [x] Lost is not left: a connection that times out or drops keeps the
      player's place for 60 s (`ServerOptions::holdSeconds`): the character
      stands still, `Player.away`, data kept, the seat counted; afterwards
      it goes as if they left
- [x] Coming back: protocol 10 resume keys (Welcome, Hello); a new
      connection with the key replaces a live old one; platform servers by
      account, with a fresh ticket from `POST /me/rejoin` (not another play)
- [x] The player's program reconnects by itself (lost, or 5 s of silence;
      1, 2, 3, then every 5 s for 55 s), keeping the view and client
      scripts; *Connection lost, reconnecting* on screen; refusals not retried
- [x] Background and back: the `Away` message, `(AWAY)` name tags,
      `PlayerAway`/`PlayerBack` for server scripts; lifecycle events handled
      on the game's thread (Android sends them from its own)
- [x] Chat with the phone's keyboard: sentences and corrections, the box at
      the top with Send, the composed word underlined, closing with the keyboard
- [x] Studio: F4 (away) and F6 (lose the connection) in the multiplayer
      test windows; the top-down example says who stepped away in the chat
- [x] Tests: network tests (kept place, takeover, expiry, away), the
      session's events, the platform rejoin, `net_reconnect_localhost` over
      real UDP; CI: the Android emulator types in the chat, spends 15 s in
      the background and 12 s in airplane mode, the iOS simulator 15 s
      behind another app, each back in its place

Verified: on Linux (all tests, also under ASan+UBSan, including the
real-UDP reconnect test; the Windows build with MinGW). Under Xvfb with real
input: a touch-mode player tapped Chat, typed with the box at the top and
tapped Send (the server got the line); a player frozen for 12 s came back
to its place ("came back after 12 s"), and with the server frozen for 8 s
the window showed *Connection lost, reconnecting* and got back in; in
Studio's 2-player test, F4 in window P1 showed `P1 (AWAY)` and "P1 stepped
away" in the other window, and F6 had P1 back in its place in 0.2 s. In CI
run 47549305600 (which made the release v0.26.0) the Android emulator's
keyboard chat reached the server ("Keeper: hello from android"), the phone
came back 7 s after leaving the background and reconnected 10 s after
airplane mode (2 tries); the simulated iPhone was not suspended behind the
other app, so it stayed connected, shown as away and then back. The same
run's macOS job failed the reconnect test: in 12 s of silence the slow
runner's server had not yet given up on the connection, so the bot now
stays silent for 20 s; CI run 47551398462 passed all 14 jobs. Not yet
tried on a real phone.

## Next milestones: the ultimate 2D platform (agreed 2026-12-05)

The founder's goal: Project Pixel can make **every kind of 2D game, and some
2.5D**, not only pixel games: the kinds of games on Steam's most popular 2D
lists (Terraria, Stardew Valley, Hollow Knight, Celeste, Undertale, Vampire
Survivors, Balatro, RimWorld, Cuphead, Age of Empires II...), on **phones as
well as computers**, with a stronger website. Launch (real servers, real
money) waits until this list is done.

**Founder decisions (2026-12-05)**

- Games are made for the Project Pixel platform and played on it; there is
  no export to stand-alone apps. **Creators own the IP of their games**: they
  may make the same game with the same assets in any other engine.
- Mobile is most players: every milestone works on phones.
- Launch, voice chat, and making games on a phone or in a browser are on
  hold.
- Out of reach by choice: games whose core is a special engine of its own
  (Noita's every-pixel simulation, Factorio's scale) and true 3D
  (Inscryption); the 2.5D milestones cover fake depth only.

**Rules for every milestone**

1. It works on phones (Android and iPhone) as well as on computers, or it is
   not done.
2. Pixel games stay a first-class mode: nothing that works today gets worse.
3. Each feature comes with Studio tools, docs, tests and an example.
4. The test games (Milestones 34 and 35) keep passing, and get the new
   feature where it fits.
5. Verified as before: all tests, ASan+UBSan, the Windows build, real-input
   runs, CI; then the concise report.
6. **Splitting never cuts anything.** Big features are split into parts so
   each gets full attention; nothing is dropped or simplified to make a
   part smaller. Each part is finished and usable on its own, a part comes
   only after the parts it builds on, and a part that still turns out too
   big is split again, never trimmed.

One milestone per "next milestone". Website milestones (W) come between the
engine ones.

### Mobile

25. (**Done**) **Phones join online games**: the Android and iPhone apps join platform
    and local games from the launcher, with a server list on the phone;
    online play tested between an emulated phone and a computer.
26. (**Done**) **Phones stay connected**: going to the background and back, network
    changes, reconnecting, pausing and resuming; chat with the phone's
    keyboard.
27. **Touch controls: built in**: a virtual joystick, bigger and clearer
    buttons, vibration, game controllers on phones.
28. **Touch controls: your layout**: players move and resize the controls
    (kept per game); creators place their own on-screen buttons in Studio.
29. **Every screen shape**: notches and safe areas, tall and wide phones,
    tablets, portrait or landscape chosen per game.
30. **Screens that scale**: the HUD and menus scale to the screen; Studio
    previews games on phone and tablet screens.
31. **Fast on cheap phones**: frame pacing, lower frame rates when nothing
    moves, battery, memory and download-size budgets, a performance test on
    an emulated low-end phone in CI.
32. **(W) The website on phones**: every page works on a phone screen, with
    signing in and typing.
33. **The launcher on phones**: the launcher on small screens; an Android
    test app the founder installs on his own phone.

### Measuring

34. **Test games 1**: a smooth high-resolution platformer and a top-down
    shooter with rotating sprites, as far as the engine allows today; what
    they cannot do yet is written down for the milestones below.
35. **Test games 2**: a physics puzzle and an isometric game, the same way.
    All four become permanent checks, also on phones.

### Drawing

36. **GPU renderer: the core**: sprites, tilemaps, text, particles and
    lighting drawn through SDL3's GPU interface on computers; pixel games
    look exactly the same (compared picture by picture in CI).
37. **GPU renderer: phones and browsers**: the GPU renderer on Android and
    iPhone; the current renderer kept as the fallback for old phones and
    browsers, chosen by itself; picture comparisons on emulated phones.
38. **High-resolution mode**: a smooth high-resolution mode beside the
    pixel-perfect one; smooth scaling, filtering and mipmaps; sharp on
    high-DPI screens.
39. **Smooth movement**: positions between pixels, smooth rotation and
    scaling, multiplayer smoothing at that precision.
40. **Cameras 2.0**: zoom, rotation, several cameras, shake, follow settings.
41. **Layers and parallax**: drawing layers, parallax backgrounds, draw-order
    control, with Studio tools.
42. **(W) Communities: posts 2.0**: replies, pictures, links that open,
    reactions, mentions.
43. **Shaders**: a small shader language that works on every GPU, materials
    per sprite, blend modes, editing shaders in Studio.
44. **Screen effects**: glow, colour grading, blur, distortion, retro screen,
    several at once, previewed in Studio.
45. **Lighting: soft light and shadows**: soft lights, shadow-casting
    objects, shadows.
46. **Lighting: normal maps and colour**: lighting that follows the shape of
    a drawing, coloured light at high resolution.
47. **Fonts**: normal font files (TTF/OTF) at any size; every writing system
    (letters joined and ordered correctly, right-to-left, Chinese, Japanese,
    Korean).
48. **Rich text and text effects**: colours, bold and icons inside text;
    wave, shake and typing-out effects.
49. **(W) Groups**: groups for players and creators, with members, roles and
    a page.

### Physics

50. **Real physics: bodies and shapes**: a proven physics library (most
    likely Box2D) with circles, polygons, capsules and slopes; rigid bodies
    that stack, roll and bounce; friction and bounciness.
51. **Physics queries and scripts**: triggers, raycasts, shape casts and
    contact events for every shape, in the script API; the existing
    controllers keep working.
52. **Physics in Studio**: editing collision shapes, a physics debug view,
    physics materials.
53. **Joints**: hinges, springs, sliders, welds, motors.
54. **Ropes, chains and ragdolls**: ragdoll characters (People Playground,
    Stick Fight).
55. **Physics characters**: platformer and top-down controllers on slopes,
    one-way platforms and moving platforms.
56. **Physics in multiplayer**: rigid bodies sent to players and predicted.
57. **(W) Messages: instant**: messages arrive at once, with safe limits for
    who may message whom.

### Animation and assets

58. **Sprite sheets**: importing and slicing sheets, packing atlases.
59. **Animation timeline**: a timeline in Studio, events on frames,
    animation states and smooth transitions.
60. **Skeletal animation: the runtime**: bones and cutout animation in
    games, importing skeletons.
61. **Skeletal animation: the editor**: making and animating skeletons in
    Studio.
62. **Skeletal animation: meshes and blending**: bending meshes, blending
    between animations, limbs that reach for targets (Darkest Dungeon,
    Castle Crashers, Hollow Knight style).
63. **Big art**: loading art when it is needed, very large hand-drawn
    animations (Cuphead), memory budgets for phones.
64. **Video**: video for cutscenes and intros on every platform.
65. **Importing art files**: Aseprite files and layered images.
66. **Importing levels and sounds**: tilesets and levels from Tiled and
    LDtk, more sound formats.
67. **(W) Messages: group chats**.

### Game systems

68. **Client scripts 2.0**: client scripts create and destroy their own
    items, play sounds and make local effects (the gap left in ADR 0048).
69. **Game UI: layouts**: rows, columns, grids and anchors; scaling from
    phones to monitors; themes.
70. **Game UI: controls**: scrolling lists, text input, sliders, toggles,
    drop-down lists.
71. **Game UI: the editor**: building game UI in Studio.
72. **Game UI: drag and drop**: dragging, tooltips, inventory grids (Papers,
    Please).
73. **Game UI: cards and hands**: a card-game kit (Balatro, Slay the Spire).
74. **Game UI: navigation and motion**: menus that work with touch, mouse,
    keyboard and controllers; animated UI.
75. **(W) Search**: searching people, games and groups by any part of the
    name.
76. **Dialogue**: dialogue trees, choices, story variables, portraits,
    typed-out text (Undertale, Omori, To the Moon).
77. **The dialogue editor**: writing dialogue in Studio.
78. **Cutscenes**: timelines that move cameras and characters, play dialogue
    and music, and can be skipped.
79. **The cutscene editor**: making timelines in Studio.
80. **RPG toolkit: items and stats**: stats, items, equipment, inventories,
    shops.
81. **RPG toolkit: battles**: turn-based battles.
82. **RPG toolkit: quests**.
83. **Saves 2.0**: save slots, autosave, large saves, save files that survive
    game updates.
84. **Cloud saves**: saves kept on the platform for every device.
85. **(W) Discovery**: genres and tags, better charts and recommendations,
    play time counted.
86. **Path-finding on grids**: paths over tiles, shown in Studio.
87. **Navigation and crowds**: navigation areas for free movement, flow
    fields for crowds (Age of Empires II, Bloons TD 6).
88. **AI: decisions**: state machines and behaviour trees, with a visual
    editor (RimWorld colonists, enemies).
89. **AI: movement and senses**: steering, seeing and hearing.
90. **(W) Game pages**: screenshots, video, update notes, creator pages.

### Scale

91. **Drawing in batches**: thousands of sprites drawn quickly.
92. **Many simple objects**: a fast path for bullets, enemies and pickups;
    a Vampire Survivors-sized test.
93. **Built-in systems: action**: spawners, projectiles, timers the engine
    runs and scripts set up.
94. **Built-in systems: simulation**: grid simulations, growth, day cycles
    (RimWorld, Oxygen Not Included, Stardew Valley).
95. **Faster scripts**: faster calls between scripts and the engine, script
    time budgets.
96. **Profiler**: frame time, memory, scripts, network and drawing graphs in
    Studio.
97. **Profiling on phones**: the profiler for a game running on a phone.
98. **(W) Profiles 2.0**: richer profiles.
99. **Huge worlds: chunks**: tilemaps in chunks loaded around the player, no
    world size limit.
100. **Huge worlds: online and saved**: chunks sent to players and saved.
101. **Diggable and buildable worlds**: digging and placing tiles while
     playing, with collision following, sent cheaply (Terraria, Starbound).
102. **Light in tile worlds**: light spreading through tiles as the world
     changes.
103. **2.5D: depth**: sorting by depth, height levels (Don't Starve).
104. **2.5D: isometric tilemaps**: painted in Studio.
105. **2.5D: floors**: several floors (Project Zomboid).
106. **Fake 3D: stacked and upright sprites**: stacked sprites, upright
     sprites in a tilted world (Cult of the Lamb looks).
107. **Fake 3D: perspective floors and height light**.
108. **(W) Achievements and badges**: games award badges; profiles and game
     pages show them.

### Multiplayer and input

109. **Several players on one device**: controllers, joining with a button.
110. **Split screen** (Castle Crashers, Cuphead, BattleBlock Theater).
111. **Couch co-op online**: players sharing a screen joining online games
     together.
112. **Lockstep multiplayer**: every computer runs the same simulation, for
     hundreds of units.
113. **Strategy kit**: selecting units, giving orders, fog of war (Age of
     Empires II).
114. **Only what is near**: each player is sent only what is near them.
115. **Bigger servers**: more players per server, less data for phones.
116. **(W) Moderation: the dashboard**: queues, history of actions, appeals.

### Audio

117. **Audio mixer**: groups, effects (echo, filters).
118. **Sound in the world**: sounds that come from where things are,
     lowering music under speech.
119. **Layered music**: music that changes with the game.
120. **Rhythm timing**: a beat clock, sound timed to the frame, latency
     calibration (Geometry Dash).
121. **(W) Moderation: languages and pictures**: word lists in more
     languages, checking pictures.

### Creators' tools

122. **Level editors in games**: a kit for games to let players build and
     save levels.
123. **Sharing player-made levels** on the platform (Geometry Dash,
     BattleBlock Theater).
124. **Visual scripting: every system**: every new system usable from
     visual scripts.
125. **Visual scripting: debugging**: stepping through and watching visual
     scripts.
126. **(W) Creators' rights**: terms that say creators own their games' IP,
     how others may use what is shared, reporting stolen work.
127. **Studio: speed**: big projects open and run fast.
128. **Studio: editing**: undo everywhere, editing many things at once,
     search everywhere, shortcuts.
129. **Studio: tutorials**: a guided first game inside Studio.
130. **Templates: action**: HD platformer, roguelike shooter, beat 'em up.
131. **Templates: story and strategy**: RPG with dialogue, card game, tower
     defence.
132. **Templates: sim and sandbox**: colony sim, farming sim, survival
     sandbox.
133. **Templates: rhythm and party**: rhythm game, party game.
134. **(W) Creator analytics**: plays, play time, players who come back,
     store income, per game.
135. **(W) Asset library**: creators share art, sounds and module scripts on
     the website, with credit and licences.
136. **The asset library in Studio**: finding and adding shared assets from
     Studio.

### Stability and reach

137. **Crash reports and recovery**: crash reports (the player chooses to
     send), recovery after a Studio crash.
138. **Safe saving and fuzzing**: safe saving everywhere, fuzz tests for
     files and network messages.
139. **Translations: apps**: the apps, Studio and website in more languages,
     starting with Swedish.
140. **Translations: games**: string tables so games can be translated.
141. **Accessibility**: remappable controls, text size, colour-blind modes,
     subtitles, less motion.

### The check

A small playable slice in the style of each family of games on the
founder's list, made only with Studio and scripts, playable on phones and
computers. What still cannot be made becomes the next list.

142. **The list check: action** (platformers, shooters, beat 'em ups).
143. **The list check: story, cards and strategy**.
144. **The list check: sims, sandboxes and big worlds**.

---

## Recommended adjustments

1. **Launch is on hold** (founder, 2026-12-05) until the list above is done.
   When it comes: a small VPS with `deploy/compose.yaml`, a mail service,
   uptime checks, backups off the machine, a few real people, and someone
   watching the reports from the first day.
2. **Keep the browser and mobile builds in CI**: they catch regressions on
   every change; download size (compression, `-Oz`) is the next browser
   item.
3. **Keep the simulation deterministic** (fixed ticks, input frames, no
   wall-clock reads in gameplay). It is already tested and makes replays,
   automated playtests and server reconciliation much easier.
