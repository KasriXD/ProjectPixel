# Roadmap

Status key: **Done** (implemented and verified), **Partial**, **Planned**.
"Verified" always names where it was verified.

## Current focus

Milestones 0-50 are done. Milestone 29 (every screen shape) draws every
game **inside the screen's safe area** (away from notches, rounded corners
and home bars), lets a game **show more of the world** on screens shaped
unlike it (`"fit": "expand"`: a 320 x 180 game is 400 x 180 on a 20:9
phone, 320 x 240 on a tablet; the top-down example does it) and lets each
game choose **how phones are held** (sideways, upright, either way; the
phone turns when the game starts). `px-player --window-size --safe-area`
shows a phone's shape on a computer. Milestone 30 (screens that scale)
sizes the player's text and menus for each screen (letters at least 16
points, crisp, never smaller than before; a Text size setting), lets
creators show their screen items larger on phones and tablets, and
previews games on phones, tablets and computers in Studio
(`px-player --device` does the same on a computer). Milestone 31 (fast
on cheap phones) stops drawing frames that are the same as the last one
(behind the menu the player draws about 1 frame a second), keeps movement
even with frame pacing, adds a battery saver (30 frames a second, on by
itself at 20% battery), measures frame times and memory
(`px-player --performance`), checks budgets for downloads and picture
memory (Studio, `px-headless --budgets`, CI) and tests the app on a small,
slow emulated phone in CI. Milestone 32 (the website on phones) makes
every page and dialog of the website fit a phone: buttons and links at least
44 points on touch screens, 16-point fields (no zoom on iPhone), clear of
the notch and home bar, the right keyboard keys for signing in and typing;
CI checks every page on four phones. Milestone 33 (the launcher on phones)
sizes the launcher for fingers (buttons at least 44 points), puts its tabs
at the bottom on an upright phone, keeps it inside the safe area, scrolls
with a flick, opens the right phone keyboard for each field, and checks
every page on eight phone and tablet screens (`--check-layout`) in CI.
Milestone 34 (test games 1) adds two permanent test games, an HD
platformer (smooth art at 1280 x 720, a smooth font) and a top-down
shooter (sprites turning to any angle, waves of drones, multiplayer), played
to the end in the tests and on the emulated phones; what they cannot do yet
is written under the milestones that will add it ("From the test games").
Milestone 35 (test games 2) adds a physics puzzle (crates to push and
stack, pressure plates, a heavy block kicked into a pit, a bouncing ball)
and an isometric island (a plateau with stairs, walking behind trees,
hopping; its scripts sort what is drawn in front); all four test games are
played to the end alone, together and on the emulated phones by every
change from now on. Milestone 36 (GPU renderer: the core) draws everything
on computers through Vulkan, Direct3D 12 or Metal with Project Pixel's own
shaders (the classic renderer where a computer cannot), pixel for pixel the
same as before: every example and test game is compared picture by picture
in CI; players choose in the menu, Studio in View > Renderer. Milestone
37 (GPU renderer: phones and browsers) brings it to Android phones
(Vulkan) and iPhones (Metal), chosen by itself, with the classic renderer
kept for browsers, older phones and any phone where the GPU renderer
cannot start or once stopped the app; the pictures are compared on the
emulated Android phone in CI, and Studio's Test > Compare shows creators
both renderers side by side on a phone's screen. Milestone 38
(high-resolution mode) adds a Smooth look beside the pixel-perfect one:
pictures with more detail (2x: sharp on phones and 4K screens), smaller
copies of smooth pictures (mipmaps) so a large game shrinks cleanly onto a
small phone, clean edges between smooth tiles, and movement by the screen's
pixels; the HD test game uses all of it. Milestone 39 (smooth movement)
adds a Movement setting beside the look: things move, turn and grow by the
screen's pixels and between the game's ticks (even on 120 Hz screens),
turns blend the short way round, pixel art stays sharp while it turns or
grows (a pixel-art shader in the GPU renderer, SDL's pixel-art mode in the
classic one), and your own character online is drawn between its predicted
ticks; the shooter test game uses it. Milestone 40 (cameras 2.0) lets
cameras zoom, turn and shake, follow with an offset, a dead zone, smoothing
and look-ahead, stay inside bounds of their own, and draws several cameras
at once in parts of the screen (minimaps, radars, split screens, with a
background and a border); games can show the world closer on phones and
tablets, players can turn shaking down or off, and cameras' settings
replicate online. The HD platformer looks ahead and is 1.5x closer on
phones, the shooter has a radar and shakes, the isometric island's camera
stays over the island. Milestone 41 (layers and parallax) gives drawing
layers names and settings: far layers move slower than the world
(parallax), drift by themselves, repeat for ever sideways, can be tinted,
hidden or sorted by height (top-down games), and Studio has a Layers
window, a parallax preview and draw-order commands (bring to front, send
to back, move to a layer). The HD platformer's sun, hills and clouds use
them. Milestone 42 (posts 2.0) lets people reply under posts (each post has
a page to share), add up to four pictures (checked by the platform, made
at most 1600 pixels, turned upright, with the place and camera removed),
write links that open (another website asks first), react with six
reactions and mention people with @ (suggested while typing), who get a
notification; a new website starts with an example community that shows
it all. Milestone 43 (shaders) adds a small shader language that changes
how a sprite looks (outlines, flashes, shimmers, colour swaps,
dissolving), with settings per sprite and from scripts, blend modes (add
for glows, multiply for shadows) and a shader editor with a live preview
in Studio; the same picture on every graphics chip, the classic renderer
and the browser. Milestone 44 (screen effects) changes the whole picture:
glow, colour grading (with look-up pictures), blur, distortion (waves,
ripples, heat, a lens), an old screen, and creators' own shaders, several
at once in order, changed from scripts, with twelve ready-made looks in
Studio's Toolbox and a preview while editing; players can turn them off.
Milestone 45 (soft light and shadows) gives lights a shape (spotlights, a
sun, hard edges, light in bands for pixel art), lets things cast
soft-edged shadows (boxes, circles, the outline of a picture, a tilemap's
walls) and keeps chosen layers bright in the dark (a sky, lit windows);
the same picture in both renderers. Milestone 46 (normal maps and colour)
lights each side of a drawing that faces a light (normal maps, made in
Studio from the picture), colours shadows through coloured glass and
makes the light finer than the game's pixels. Milestone 47a (fonts at any
size) imports normal font files as outline fonts that the engine draws
itself, sharp at any size on every screen, with kerning, and draws the
engine's own words (objective, hints, touch buttons) in the game's font.
Milestone 47b (joined letters and right-to-left) shows Arabic and Hebrew
correctly: right to left with numbers and other words in their own order,
Arabic letters joined, vowel marks on their letters, ligatures and kerning
by the font's own rules, the same as the shaper browsers use.
Milestone 47c (Indic and South-East Asian scripts) shows Hindi and the
other languages of India, Sinhala, Thai, Lao, Khmer, Burmese and Balinese
correctly: letters combined and moved where they are drawn, as HarfBuzz
does.
Milestone 47d (Chinese, Japanese and Korean) shows Chinese, Japanese and
Korean from fonts with tens of thousands of letters (kept small: only the
letters a game uses, drawn as needed), lets a text borrow letters its font
lacks from fallback fonts, and breaks lines where each language allows.
Milestone 48a (rich text) lets a text's words change look in the middle:
colours, bold, slanted, underlined and struck-through words and pictures
of the game inside the text, written as tags (`[b]`, `[color=gold]`,
`[icon=coin]`) or with Studio's buttons, in every font and writing system.
Milestone 48b (text effects) makes letters wave or shake and texts type out
letter by letter, waiting at `[pause]`, slower or faster at `[speed=N]`,
with a typing sound, in step for every player online.
Milestone 49a (groups) lets players and makers form teams on the website:
members with roles in ranked order (an owner, admins, members, and roles of
the owner's own, each allowed to shout, accept people, manage members,
change the page or read the log), a shout on every member's home page, join
requests, bans, a log of what happened, and a main group on people's pages.
Milestone 49b (groups for creators and in games) lets a group own games:
its makers (a role with the new "games" permission) publish them from
Studio, they are shown "by" the group, their earnings go to the group's
owner, and scripts read a player's groups and roles (`Groups.rankIn`), with
test groups for playing in Studio.
Milestone 50 (real physics) makes things that are pulled, pushed and hit
move like real ones: balls roll, planks tip, crates stack and lean on each
other, seen from the side and from above, worked out by a proven physics
library (Box2D). Things can be round, capsules or any outline, turn with
their picture, and have friction and bounciness; characters walk up slopes
of any shape, stand on bodies, ride them, push them and weigh on them.
Next: Milestone 51 (physics queries and scripts).

## Blockers and open items

| Item | Impact | Resolution |
|---|---|---|
| Not yet run on real macOS hardware (CI passes) | Rendering/input on Macs unconfirmed | A Mac check when one is available. Windows: played on a Windows 11 PC (2026-10-23) |
| The GPU renderer checked only on software and CI graphics (Linux's software Vulkan, the macOS and Windows CI runners, the Android emulator's SwiftShader); never run on an iPhone (the iOS simulator's graphics are too old for it) | Whether real graphics chips, phones and iPhones draw exactly the same pictures, and how fast | Founder: play the Windows download (the menu says RENDERER: AUTO (GPU)) and the CI-built Android app on a phone; an iPhone waits for the test app (launch) |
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

## Milestone 27: Touch controls: built in (**Done**)

A virtual joystick, bigger and clearer buttons, vibration, game controllers
on phones ([ADR 0052](docs/adr/0052-touch-controls-analog-vibration.md);
guide: [input devices](docs/input-devices.md#touch-controls)).

- [x] Analog movement in every input frame (`InputFrame::moveX/moveY`,
      protocol 11, kept within a circle by the server); the side-view
      controller runs at the push's share of its speed, top-down moves at
      any angle; `Input.moveVector(player?)` for scripts
- [x] A floating joystick (default; it starts where the thumb lands and
      follows it past its edge), fixed, or the D-pad; a dead zone and full
      speed before the edge; the `move_` actions past half way, in eight
      sectors; never taken by a finger on a game's own button
- [x] Buttons in millimetres from the screen's density (12 mm, the first
      15 mm, the joystick 24 mm), within a share of the screen; round, drawn
      smooth, labels shrunk to fit, lit and smaller when pressed; small,
      medium and large
- [x] Vibration: `Input.vibrate(strength, seconds?, player?)` from server
      scripts (the Vibrate message, one per player per tick) and client
      scripts; Android's vibrator (SDL), iPhones' Core Haptics
      (`IosHaptics.mm`), gamepad rumble; a tap on touch buttons; a
      **Vibration** setting
- [x] Gamepads on phones: the left stick analog (dead zone), touch controls
      step aside while a pad is used, "Controller connected" notices
- [x] Settings: Joystick, Button size, Vibration; the menu scrolls when it
      does not fit; the start hint fits the device (keyboard, gamepad, touch)
- [x] Studio: *Touch* in the Test tab shows the touch controls in the
      multiplayer test windows; the examples vibrate on coins and hazards
- [x] Tests: the joystick (floating, fixed), sizes, analog clamping,
      encoding and speed, vibrations over the network, and real SDL with a
      virtual gamepad (stick, buttons, rumble, coming and going) and fingers
      (`sdl_platform_devices`); CI: the Android emulator pushes the joystick,
      taps jump and reads Android's vibrator log

Verified: on Linux (all tests, also under ASan+UBSan; the Windows build
with MinGW). Under Xvfb with real input (`px-player --touch`, the mouse as
a finger): the floating joystick appeared where the press landed, its knob
followed, the base followed past the edge and the player walked right and
collected a coin; in the top-down example a diagonal push moved the hero
("Touch joystick pushed (0.87, -0.50)"); the menu scrolled to Joystick,
Button size and Vibration, Fixed and Large took effect and were remembered;
the D-pad with small buttons showed, and a press on JUMP lit it and jumped.
CI run 47564328999 (which made the release v0.27.0) passed 13 of 14 jobs;
the iPhone app built with Core Haptics. The Android emulator's check failed
and found a real problem: its phone (640 x 320 at 160 dpi) shows the
320 x 180 game at its size with wide borders, and a thumb landing on the
border left of the game did not start the joystick. 0.27.1: the joystick's
zone reaches past the game's edges (a thumb on the border starts it, drawn
just inside the game; under Xvfb with a window wider than the game, a press
on the border walked the player), and the player logs where its controls
are on the screen so the check touches them there. CI run 47567910622
(which made the release v0.27.1) passed all 14 jobs: on the emulated phone
the joystick was pushed to (0.93, 0.00), the player walked and the coin's
vibration and the jump button's tap ran Android's vibrator for the app
(`dumpsys vibrator_manager`). Not yet tried on a real phone; the iPhone's
vibration cannot be felt in the simulator (it has no motor).

## Milestone 28: Touch controls: your layout (**Done**)

Players move and resize the controls (kept per game); creators place their
own on-screen buttons in Studio ([ADR 0053](docs/adr/0053-touch-layouts.md);
guide: [input devices](docs/input-devices.md#your-layout)).

- [x] One layout shape, `project::TouchSettings`: show or not, the
      joystick's place (a share of the screen) and width (mm), up to 8
      buttons with action, label, place and width; anything unset is
      automatic. `runtime::TouchControls` resolves player > creator >
      automatic and keeps every control on the screen
- [x] The creator's layout in project.json (`settings.touchControls`,
      written only when changed, checked on load)
- [x] Studio: File > Touch Controls (and *Touch* in the ribbon): a preview
      laid out by the player's own code, as on a phone or tablet, with the
      floating, fixed or D-pad joystick; drag to place, width in mm or
      automatic, "Place automatically", choose the buttons and labels,
      "Show touch controls" off for games with their own buttons (the pause
      button stays); Project Settings no longer overwrites it
- [x] The player: "Move touch controls..." in the menu: drag a control,
      pinch it or SMALLER/BIGGER, its size in mm, RESET (the game's layout),
      DONE or back (kept); paused alone, standing still online; kept in
      `touch-layouts/<game id>.json`
- [x] A joystick moved to the right half starts under the right thumb
- [x] The platformer example makes its jump button 17 mm
- [x] Tests: layouts (creator, player, automatic, on the screen, the
      right-hand joystick, finding controls, hidden controls), project.json
      and the player's file; Studio's smoke test drags the jump button in
      Touch Controls; the Android emulator moves the jump button in the menu,
      and after a new start it is there

Verified: on Linux (all tests, also under ASan+UBSan; the Windows build
with MinGW). Under Xvfb with real input: in the player (`--touch`, the mouse
as a finger) the menu's "Move touch controls..." opened the editor, JUMP
was dragged to the middle and made bigger twice, the joystick dragged up,
DONE kept `touch-layouts/<id>.json` and a new start showed them there. In
Studio, File > Touch Controls showed the preview; dragging JUMP to the
middle, a 15 mm width and the label "UP" were saved in project.json, and
the player showed "UP" there. CI run 47583293916 (which made the release
v0.28.0) passed all 14 jobs; on the emulated Android phone the menu's
"Move touch controls..." (chosen with the D-pad keys) took a swipe that
moved the jump button from 441,211 to 313,131 on the screen, back kept it,
and after a new start it was there. The two-finger pinch was not driven
with real input (Xvfb and `adb shell input` have one pointer).

## Milestone 29: Every screen shape (**Done**)

Notches and safe areas, tall and wide phones, tablets, portrait or
landscape chosen per game ([ADR 0054](docs/adr/0054-screen-shapes.md);
guide: [input devices](docs/input-devices.md#screen-shapes)).

- [x] The game drawn inside the window's safe area, as large as fits
      (whole-number scales or any), centred, black around it:
      `render::computePresentation`, applied by `SdlPlatform` with SDL's
      render scale and viewport, again when the window turns, resizes or
      changes screens; touches and the mouse still arrive in game pixels
- [x] `settings.display.fit: "expand"`: the game's screen grows on the
      longer side (up to twice); cameras (`setViewSize` on the session and
      the network client), the HUD, menus and touch controls follow it; the
      top-down example uses it
- [x] `settings.display.orientation` (auto by the resolution's shape,
      landscape, portrait, any): Android through
      `Activity.setRequestedOrientation`, iOS through SDL's hint and
      `requestGeometryUpdate`; Info.plist allows every way; the launcher is
      held sideways
- [x] Touch controls sized by the screen's short side (the same controls
      upright); shorter hints on narrow screens
- [x] Studio: Project Settings > Phones held, Other screen shapes
- [x] `px-player --window-size WxH --safe-area L,T,R,B` (a phone's shape on
      a computer)
- [x] Tests: presentation (notches, integer and fit, smaller windows,
      Expand on 20:9, 4:3 and upright, the twice-as-long limit),
      project.json, upright touch layouts, real SDL with a notched phone
      shape (touches at the game's corner are at 0,0; Expand gives 375 x
      180; the launcher draws without scale); the Android emulator and the
      iOS simulator join an upright game from the network and must turn

Verified: on Linux (all tests, also under ASan+UBSan; the Windows build
with MinGW). Under Xvfb: the platformer in an iPhone's shape (844 x 390,
notch insets 47 left and right, 21 at the bottom) was drawn at 2x inside
the safe area with its touch controls; the top-down example (Expand)
showed 375 x 180 there, and 320 x 360 in a square window; an upright copy
(180 x 320, portrait) in a tall phone's shape filled its height (180 x
349); the launcher drew normally after a game. CI run 47593102375 (which
made the release v0.29.0) passed 12 of 14 jobs: on the emulated Android
phone the upright game turned the phone (320 x 640, the status bar's 24
pixels kept clear) and was 180 x 616; macOS and iOS did not build, because
Apple's standard library has no `from_chars` for floating-point numbers
(the new `--safe-area` option). 0.29.1 reads those numbers with `strtof`,
logs how the phone is held, and the Android check makes sure the launcher
turns sideways again after the upright game. CI run 47595056844 (which
made v0.29.1) built everywhere; the simulated iPhone turned upright for the
upright game (1206 x 2622, the safe area 186 pixels from the top, the game
180 x 389 at 6x). The Android emulator check failed for a reason older
than this milestone: the network search listed the server at 10.0.2.3
(the emulator's own address for it, which answers but cannot be joined)
instead of 10.0.2.2. 0.29.2: a server reached at two addresses keeps the
address it was found at first, 10.0.2.2 wins on Android, and Android asks
10.0.2.2 every round. CI run 47597663390 (which made the release
v0.29.2) passed all 14 jobs: the emulated Android phone joined at 10.0.2.2,
turned upright for the upright game (180 x 616 inside its 320 x 640 screen
below the status bar) and was sideways again in the launcher; the
simulated iPhone turned upright (180 x 389 at 6x). Not yet tried on a real
phone with a notch.

## Milestone 30: Screens that scale (**Done**)

The player's HUD and menus size themselves for each screen, creators make
their screen items larger on phones and tablets, and Studio previews games
on phone, tablet and computer screens ([ADR 0055](docs/adr/0055-screens-that-scale.md);
guides: [text size](docs/input-devices.md#text-size),
[phones and tablets](docs/game-ui.md#phones-and-tablets),
[previews](docs/studio.md#phone-and-tablet-previews)).

- [x] The player's own text and menus (objective, hints, menu, invites,
      chat, store, notices, connection box, debug lines, FPS, name tags)
      laid out in UI pixels: `render::computeUiScale` (letters at least 16
      points, whole screen pixels per letter pixel, never smaller than the
      game's pixels, never so large the menu stops fitting),
      `render::ScaledRenderer`, `IRenderer2D::drawDebugTextScaled` (SDL:
      the debug font drawn once into a texture); touches and clicks mapped
      to UI pixels; touch button labels and the layout editor's words at the
      same size; taller menu rows with touch controls
- [x] A **Text size** setting (normal, large, largest), saved with the
      player's settings
- [x] `settings.display.screenScale` (`phones`, `tablets`, 1 to 3): the
      game's screen items larger on phones and tablets (a phone: the
      shorter side under 100 mm), crisp at whole-number scales; Studio:
      Project Settings > Screen items on phones / on tablets; the top-down
      example shows its score at 150% on phones
- [x] Device screens as data (`render::deviceScreens`: iPhone 14 Pro,
      iPhone SE, a 20:9 Android phone, iPad, an Android tablet, a 1080p
      computer, a small laptop) with safe areas, corners and cutouts
- [x] Studio: while testing, the list next to *Game camera* previews the
      game on any of them (frame, notch, safe area, Expand, scale, the
      player's text size, screen-item size, touch controls), turning games
      held either way; the game keeps running and its buttons work
- [x] `px-player --device NAME`: a device's shape in points, safe area,
      density and kind on a computer (`WindowSettings::pointsPerInch`,
      `handheld`)
- [x] The player logs "Player text at N screen pixels a letter pixel ...;
      a phone screen"; the Android emulator and iOS simulator checks
      require it
- [x] Tests: the UI scale (pixel games unchanged, 720p games, phones,
      larger text and its limit), screen kinds, screen-item rounding,
      devices held both ways, project.json round trip and errors, the
      scaled renderer, real SDL drawing the font three times larger in
      whole pixels, `--device` settings; Studio's smoke test previews the
      iPhone and the iPad while playing

Verified: on Linux (all 13 tests, also under ASan+UBSan; the Windows build
with MinGW). Under Xvfb: a 1280 x 720 copy of the platformer drew its menu
at 2 screen pixels a letter pixel (crisp, 640 x 360 UI pixels) instead of
8-pixel letters; with `--device iphone-14-pro --touch` (852 x 393 points,
the Dynamic Island's 59 points kept clear) the menu had taller rows, taps
landed on the right rows (VSYNC turned off), Text size Large and Largest
made the letters 3 pixels (the menu then scrolled four rows), chat and the
touch layout editor were drawn at the same size; the 320 x 180 platformer
looked exactly as before (factor 1); the top-down example on the iPhone
showed 367 x 180 of its world with its score at 150% (moved to the top
centre, clear of the pause button). Studio previewed the running top-down
example on the iPhone 14 Pro (6x, island, joystick) and the iPhone SE
(333 x 180 at 4x). CI run 47605987713 (which made the release v0.30.0) passed all 14
jobs: the emulated Android phone (640 x 320 at 160 dpi) counted as a phone
and kept the platformer's text at its own 1x (the menu would not fit
larger there); the simulated iPhone, in the upright game, drew the
player's text at 6 screen pixels a letter pixel and the screen items of
an upright copy of the top-down example at 1.50x. Not yet tried on a real phone.

## Milestone 31: Fast on cheap phones (**Done**)

The player stops drawing frames that did not change, keeps movement even,
saves the battery, and every game and app is held to budgets for cheap
phones, tested on a small, slow emulated phone in CI
([ADR 0056](docs/adr/0056-fast-on-cheap-phones.md); guide:
[performance.md](docs/performance.md)).

- [x] Frames like the last one are not drawn again: the player draws
      through `render::FrameRecorder` (draw calls recorded, compared with
      the last frame shown, replayed only when different); drawn anyway
      once a second, after the window is uncovered, resized or turned, when
      the app comes back, for screenshots, and always in the browser
- [x] A skipped frame waits for the next screen refresh
      (`FrameLimiter`, fixed deadlines), and the loop slows to 30 frames a
      second after 2 s without a change; the launcher slows to 20 frames a
      second 2 s after the last touch
- [x] Frame pacing: `FramePacer` rounds frame times to whole refreshes of
      the screen (its rate from SDL) and hands the difference back, so the
      game moves the same each frame; `FixedStepClock` tolerates rounding
- [x] **Battery saver** setting (auto, on, off; auto: on the battery with
      20% or less, checked every 20 s): at most 30 frames a second
- [x] `px-player --performance`: a line every 5 s (frames a second, drawn
      and skipped, frame work average, 95% and worst, memory now and at
      most from the system, the pictures' memory, battery saver);
      `--battery-level N` for tests; the FPS counter shows frames drawn
- [x] Budgets (`project::checkBudgets`): the players' download at most
      50 MiB, pictures in memory at most 96 MiB, no picture side over 4096;
      `px-headless --budgets` (ctest on both examples) and Studio's
      Project Settings > *Budgets for cheap phones* (with the largest
      files); CI holds the Android app to 30 MiB and the browser player to
      6 MiB
- [x] A CI job "Android app (low-end phone)": Android 11, 2 cores, 2 GB
      (`tools/android/perf_check.sh`): frame work, memory, frames drawn
      behind the menu, the battery saver at 15%
- [x] Tests: pacing of uneven 60 Hz and 120 Hz frames, the limiter, frame
      statistics, the process's memory, the recorder (same, changed,
      forgotten, lights), the examples within budgets; Studio's smoke test
      checks the budgets

Verified: on Linux (all 15 tests, also under ASan+UBSan; the Windows build
with MinGW). Under Xvfb (real keys, mouse and the mouse as a finger, with
`--performance`): the platformer drew every frame while the player ran and
about 1 frame a second behind the menu (the loop slowed to 32 a second);
the menu showed *Battery saver: Auto*; with `--battery-level 15` the
top-down example ran at 30 frames a second, drawn and moving at normal
speed; a dragged joystick was drawn where the finger was; an instant tap
on the jump button after the game sat still pressed it (and vibrated).
`px-headless --budgets`: the top-down example's download is 200 KiB, its
pictures 47 KiB in memory; Studio's Project Settings showed the same check.
CI, first on the work branch (run 47612226341, all 15 jobs): the APK is
23299 KiB of its 30 MiB budget, the browser player 4451 KiB of 6 MiB; on
the emulated low-end phone (Android 11, 2 cores, 2 GB, 640 x 320) the
platformer ran at 58 frames a second, all drawn, with 0.34 ms of frame work
for 95% of frames (3.2 ms at worst), 27 MiB of memory by Android's count
(122 MiB resident); behind the menu 1 frame a second was drawn; unplugged
at 15% battery the saver turned on and held it to 30. The first branch
runs found two problems, fixed before the release: the Android app and the
launcher did not pass `--performance` on to the game, and a very quick tap
pressed the jump button without the tap of vibration. CI run 47613852946 on main (which made the release v0.31.0) passed all 15
jobs; its low-end phone ran the platformer at 60 frames drawn a second with
0.41 ms of frame work for 95% of frames, 129 MiB of memory at most, 1 frame
a second behind the menu and 30 with the battery saver.
Not yet tried on a real phone.

## Milestone 32: The website on phones (**Done**)

Every page and dialog of the website works on a phone screen, with signing
in and typing, checked on four phones in CI
([ADR 0057](docs/adr/0057-website-on-phones.md); guide:
[website.md, On a phone](docs/website.md#on-a-phone)).

- [x] A phone audit of every page (`tools/browser/phone_test.sh` and
      `phone_test.js`): a website with friends, messages, a community, a
      report and purchases; every page as a visitor and as the
      administrator, the sidebar, the account menu, search suggestions, an
      item dialog and a report dialog; on an iPhone 14 Pro (upright and
      sideways, the Dynamic Island and home bar emulated), an iPhone SE, an
      Android phone (upright and sideways) and a 320-point phone. It checks
      that nothing is wider than the screen, tap targets are at least 44
      points, fields have 16-point text and other text at least 12, dialogs
      fit, nothing is under the notch or the home bar (after scrolling, by
      what is seen there), and that the field stays in view with the
      keyboard up. It makes an account and logs in by typing.
- [x] Touch sizes on touch screens only (`@media (pointer: coarse)`):
      buttons, links that stand alone, menus, tabs, swatches and checkboxes
      at least 44 x 44; fields with 16-point text. Computers with a mouse
      look as before.
- [x] Safe areas: the top bar, the page and the sidebar keep clear of the
      notch, the rounded corners and the home bar.
- [x] Rows that do not fit (avatar slots, search tabs, item kinds, chart
      kinds) scroll sideways.
- [x] Typing: `enterkeyhint` (Next, Go, Search, Send, Done), no capital
      letter or autocorrect in names and emails, number keys for amounts;
      Enter in the name moves to the password; a focused field is scrolled
      back into view when the keyboard comes up.
- [x] The account menu stays on the screen when the top bar wraps.
- [x] CI: the step "The website on phones" in the Browser cross-play job.
- [x] Guide (On a phone, with a screenshot), ADR 0057. No Studio part: the
      website is not made in Studio; the examples appear on it with
      `--examples`.

Verified: the first audit found 3267 problems (mostly 24-36 pixel buttons
and 14-pixel fields, the page under the Dynamic Island, the account menu
past the left edge on 360- and 375-point phones); after the changes all 186
pages and views on the 4 phones pass (Chromium 158 with touch, the safe
areas emulated). The iPhone 14 Pro screenshots were looked at: nothing
under the Dynamic Island, the menus inside the screen. The website tests
(computer and phone) and the accounts tests (files and SMTP) still pass;
15/15 tests, ASan+UBSan 15/15, the MinGW Windows build compiles.
The first branch run passed but its Playwright (1.49) could not emulate the
notch, so those checks were skipped there; the phone step now installs
Playwright 1.63 and checks them. CI run 47621077316 on main (which made the
release v0.32.0) passed all 15 jobs, with all 186 phone pages and views
passing, notch and home bar included.
Not yet tried on a real phone.

## Milestone 33: The launcher on phones (**Done**)

The launcher (log in, games, friends, your page) works on phone and tablet
screens, upright and sideways, with fingers and the phone's keyboard
([ADR 0058](docs/adr/0058-launcher-on-phones.md); guide:
[launcher.md, On a phone](docs/launcher.md#on-a-phone)).

- [x] Sizes in points: on phones and tablets (and with `--touch`) buttons,
      fields, tabs, checkboxes and menu items are at least 44 points tall;
      computers with a mouse look as before.
- [x] An upright phone: the tabs Games / Friends / You at the bottom (a
      number in a dot for friend requests), the sort as three buttons,
      buttons that do not fit side by side go on the next line, shorter
      words where needed ("Stay logged in", "Or type its address").
- [x] Safe areas: the launcher and its popups keep clear of the notch, the
      Dynamic Island, rounded corners and the home bar; a person's menu
      opens beside its button.
- [x] Fingers: drag to scroll, a flick keeps scrolling and slows down.
- [x] The keyboard: names and emails without capital letters or
      autocorrect, an email keyboard for emails, a password keyboard for
      passwords; Enter in the name moves to the password.
- [x] The launcher turns with the phone (a game still picks its own way).
- [x] A phone's screen on a computer: `--device`, `--held upright|sideways`,
      `--window-size`, `--safe-area` (the game started from it keeps them).
- [x] A layout check (`--check-layout`): every item of a page is read
      through Dear ImGui's test-engine hooks (our own `third_party/imgui_hooks`)
      and buttons smaller than 44 points, words that do not fit, things cut
      off at the side and things under the notch are reported. New `--open`
      pages for it: `person:`, `report:`, `delete`, `forgot`.
- [x] CI: the launcher check runs every page on an iPhone 14 Pro (upright,
      sideways), an iPhone SE, an Android phone (upright, sideways), a small
      Android phone (320 points across, new in `render::deviceScreens`) and
      an iPad (upright, sideways), 80 runs; the emulated Android phone and the
      simulated iPhone check the launcher's pages with `--check-layout`;
      two new ctests check the login page on phones.
- [x] Guide (On a phone, with a screenshot; trying the CI-built Android app
      on your own phone), ADR 0058. No Studio part: the launcher is not made
      in Studio. The iPhone test app (TestFlight) needs a paid Apple
      account and waits until launch.

Verified: the first layout check found buttons 24-30 points tall, the
tabs and "Friends (1)" cut off, the "Stay logged in for 30 days" checkbox
and "Keep my account" past the edge and the person's menu under the Dynamic
Island; after the changes all 80 page runs on the 8 screens pass. Real
input under Xvfb as an iPhone 14 Pro with the mouse as a finger: dragging
and flicking scrolled the pages, typing a name and Enter moved to the
password and Enter logged in, the bottom tabs and the friend request dot
showed, tapping Friends and Accept made a friend. Screenshots looked at on
the iPhone 14 Pro (upright, sideways), iPhone SE, Android phone and iPad;
the computer layout is unchanged. 17/17 tests, ASan+UBSan 17/17, the MinGW
Windows build compiles, the launcher check (computer and phones) passes.
The first CI runs found what the computer could not: the emulated Android
phone is 320 points across (narrower than any screen checked), where the
sort buttons, the Friends tab and a network game's details did not fit
(now normal text size under 360 points, buttons rounded up to a full 44
points, details on more lines, and a small Android phone in the check);
and the simulated iPhone did not turn upright for an upright game once the
launcher was allowed to turn while the app opened (it now allows that once
it is drawing). Branch run 47658083778 then passed all 15 jobs, with every
launcher page on the 320 x 640 point emulated phone and the 874 x 402 point
simulated iPhone passing the layout check. CI run 47660488243 on main
(which made the release v0.33.0) passed all 15 jobs.
Not yet tried on a real phone.

## Milestone 34: Test games 1 (**Done**)

Two test games that show what the engine can do beyond pixel art and check
that it keeps doing it ([ADR 0059](docs/adr/0059-test-games.md); guide:
[test-games.md](docs/test-games.md)).

- [x] **HD Platformer** (`testgames/hd-platformer`): smooth art at 1280 x
      720 (letterboxed, linear filtering, drawn at 4x and shrunk), a hero
      with idle, run, jump and fall animations, slopes, one-way planks, 11
      gems, spikes, a spinning saw, a checkpoint, a moving platform, a
      spring and a finish line, words in a smooth font baked from Inter.
- [x] **Rotating Shooter** (`testgames/shooter`): a tank whose body turns
      the way it drives and whose turret turns to aim, bullets at any angle,
      drones that turn to chase, spinning blades, three waves (15 drones),
      particles, a health bar only its player sees; two or more players.
- [x] Generated like the examples (`tools/generate_test_games.py`,
      `tools/testgames/`: art, scripts, recorded routes), deterministic;
      both landscape, `"fit": "expand"`, the HUD clear of the engine's
      corners on phones. In the Windows download as `test games/`.
- [x] Permanent checks: 7 new ctests (both played to the end with sound
      and no script errors, both within the budgets for cheap phones, the
      shooter by two players over a lossy simulated network, both in the
      real player on the smallest phone screen); the emulated Android phone
      and the simulated iPhone join both from a computer, hold them sideways
      and play them (`online_check.sh`).
- [x] What they cannot do yet, written under the milestones that will add
      it ("From the test games (M34)"): 38 (tile lines with smooth
      filtering, no mipmaps; done in M38), 39 (camera snaps to pixels), 40 (no zoom per
      screen), 41 (no parallax), 47 (the engine's words are always the pixel
      font), 50 (colliders do not turn), 55 (moving platforms and springs
      not predicted in multiplayer), 58 (atlas padding), 69 (HUD corners),
      92 (every bullet is a scripted entity), 93 (no aiming input: the
      turret aims itself), 117 (no limit on one sound playing many times).
- [x] Guide with a screenshot, ADR 0059. Studio opens and plays both (File
      > Open); no new Studio window: the games use what Studio already
      edits.

Verified: both games were played to the end headlessly (the platformer's
route rides the moving platform and takes the spring to the finish; the
shooter's clears all 15 drones, also with two players over a lossy
simulated network) and by hand under Xvfb with the keyboard and, as an
iPhone 14 Pro, with the mouse as a finger (the fire button shoots, the
joystick drives and turns the tank). Screenshots looked at on a computer,
the iPhone 14 Pro and the 320-point Android phone: they showed the game's
score under the engine's Chat button on phones (moved to the top centre)
and the thin tile lines (written down for 38). Studio opens and plays both.
24/24 tests, ASan+UBSan 24/24, the MinGW Windows build compiles. The first
CI runs failed in the older upright-game step on both phones: the emulated
Android phone joined its own 10.0.2.3 again (now always kept as 10.0.2.2)
and the simulated iPhone showed upright while its window kept the sideways
size (it now logs the window size and lays the window out again; in the
passing run the turn worked without that, so it is not yet proven); once
the simulator also started the app without a word (the step now starts it
again). Branch run 47958782710 then passed all 15 jobs, with the emulated
Android phone (640 x 320) and the simulated iPhone (2622 x 1206) each
joining both test games, holding them sideways and playing them. CI run
47963846932 on main (which made the release v0.34.0) passed all 15 jobs.
Not yet played by a person or on a real phone.

## Milestone 35: Test games 2 (**Done**)

Two more test games, made the same way as Milestone 34's, as far as the
engine allows today ([ADR 0060](docs/adr/0060-test-games-2.md); guide:
[test-games.md](docs/test-games.md)). With them, all four test games are
permanent checks, also on phones.

- [x] **Physics Puzzle** (`testgames/physics-puzzle`, "Crate Lab", 960 x
      540, 48-pixel tiles): push a crate into a slot onto a pressure plate
      to open a gate; a button drops crates from a chute (at most three) to
      stack against a ledge one jump too high; a switch's piston kicks a
      steel block four times as heavy as a crate into an acid pit, where it
      becomes the stepping stone (a checkpoint before it); push a bouncing
      ball into a wide slot onto the last plate; the exit. New scripts:
      pressure plate (weighs only physics bodies, waits 0.3 s before going
      off), gate, dispenser, blaster, lab rules (the step shown on the
      screen).
- [x] **Isometric Island** (`testgames/isometric`, "Isle of Lights", 960 x
      540): 18 x 14 diamond cells (128 x 64), grass, flowers, sand, a path,
      a bridge to a small island, a plateau two steps up with stone stairs,
      trees and a rock to walk behind, six crystals (one on the plateau)
      and a portal that opens when all are found. Depth and heights by
      script: the `Iso` module (map, projection, draw order; written by the
      generator) and the Iso Walker (map movement from the stick, one step
      up at a time, a hop with the shadow left on the ground, facing
      pictures).
- [x] Permanent checks: 10 new ctests (both played to the end with sound
      and no script errors, both within the budgets, both by two players
      over a lossy simulated network, both in the real player on the
      smallest phone screen); all four test games in the Android and iPhone
      online checks (`online_check.sh`).
- [x] What they cannot do yet, written under the milestones that will add
      it ("From the test games (M35)"): 40 (camera bounds only from
      tilemaps), 50 (no circles or rolling; stacked bodies not carried), 52
      (no physics debug view), 53 (gates and pistons are scripts, not
      joints), 55 (bodies do not push characters), 56 (bodies not predicted
      online), 86 (paths only on square grids), 103 (depth, heights and the
      isometric character done by scripts, not predicted online), 104 (the
      island is ~140 separate sprites, not a tilemap painted in Studio).
- [x] Guide (how the island works, a new picture of all four), ADR 0060.
      Studio opens and plays both (File > Open); no new Studio window: the
      games use what Studio already edits.

Verified: both games were played to the end headlessly (the puzzle's
route drops the crate onto plate A, stacks three crates, climbs, kicks the
block into the pit, jumps over it and pushes the ball onto plate B; the
island's collects all six crystals, climbing the stairs for one and hopping
on the bridge, and walks into the portal), also by two players over a lossy
simulated network (the puzzle corrected 45 times, the island's character
not predicted). By hand under Xvfb: the puzzle with the keyboard (crate into
the slot, gate open, two crates from the button, up the stack and onto the
ledge, the switch kicked the block into the pit) and the island as an
iPhone 14 Pro with the mouse as a finger (the joystick walks along the
map). Screenshots looked at on a computer, the iPhone 14 Pro and the
320-point Android phone; they showed a gap between the ground's diamonds
(the cells now grow by a pixel), a plateau top that looked like the ground
(now lighter, with a rim) and the ball rolling over its one-cell slot (now
two cells wide). Studio opens and plays both. 32/32 tests, ASan+UBSan
32/32, the MinGW Windows build compiles. Branch run 47973521871 passed all
15 jobs, with the emulated Android phone (640 x 320) and the simulated
iPhone (2622 x 1206) each joining all four test games, holding them
sideways and playing them. CI run 47977104286 on main (which made the
release v0.35.0) passed all 15 jobs. Not yet played by a person or on a
real phone.

## Milestone 36: GPU renderer: the core (**Done**)

Everything a game draws (sprites, tilemaps, text, particles, lights, the
HUD, the menu and the touch controls) can now be drawn through SDL3's GPU
interface with Project Pixel's own shaders: Vulkan, Direct3D 12 or Metal
([ADR 0061](docs/adr/0061-gpu-renderer.md); guide:
[gpu-renderer.md](docs/gpu-renderer.md)). Pixel games look exactly the
same, checked picture by picture in CI. Phones and browsers follow in
Milestone 37.

- [x] **`GpuRenderer2D`**, a second `IRenderer2D` on SDL_gpu: quads batched
      by picture, blend mode and clip, one render pass per target, the four
      blend modes, render targets, reading pictures back, textures for Dear
      ImGui, SDL's debug font, scaled text, lighting (light map, soft
      light). It does SDL's arithmetic, so the pictures match the classic
      renderer's pixel for pixel. A small base class, `WindowRenderer`, is
      what the player, the launcher and Studio use for either renderer.
- [x] **The SDL renderer still shows the window** (`SDL_CreateGPURenderer`
      on the same device): presentation inside the safe area, input, the
      launcher's Dear ImGui and screenshots work as before.
- [x] **Shaders** written once in GLSL (`engine/platform_sdl/shaders/`),
      turned into SPIR-V and MSL by `tools/build_shaders.py` and checked in
      (a unit test fails when they are stale); HLSL compiled by the Windows
      SDK's `fxc` in Visual Studio builds for Direct3D 12.
- [x] **Chosen by itself** on computers (the classic renderer when a
      computer cannot run it, with the reason in the log); the player's
      menu (RENDERER: AUTO / GPU / CLASSIC, next start), Studio's View >
      Renderer, `--renderer gpu|classic|auto` for both, passed on by the
      launcher. Phones and browsers keep the classic renderer for now.
- [x] **Picture checks** (`gpu_pictures_*`, 6 new ctests): both examples
      and the four test games at the start, along their routes and on an
      iPhone 14 Pro's screen, GPU renderer against SDL's classic renderer on
      the same interface, with the new `px-headless --compare-pictures`;
      required in Linux CI (Mesa's software Vulkan installed), skipped where
      no GPU interface runs. Also `launcher_gpu_renderer` and
      `studio_gpu_renderer`.
- [x] The isometric test game got **dusk lighting** (ambient light, a light
      on the character, glowing crystals, a portal that lights up), so the
      checks cover lights (rule 4).
- [x] Fixed on the way: the launcher's screenshot with the GPU renderer
      showed the last game frame (it now reads what Dear ImGui drew).
- [x] Guide, ADR 0061, Studio's View > Renderer, docs (Studio, effects,
      test games, dependencies, contributing).

Verified: locally on Mesa's software Vulkan (lavapipe), every example and
test game drawn by the GPU renderer matched SDL's Vulkan renderer pixel for
pixel at the start, along the route and at frames up to 1700, including
rotation, smooth filtering and lights; only the isometric island on an
iPhone 14 Pro's screen differs, by 1 colour step in 2 pixels (SDL's own
Vulkan, OpenGL and GPU renderers differ from each other there by 8 to 15
such pixels). By hand under Xvfb in a real X11 window: the island with the
mouse as a finger (the joystick walks, the dusk lights), the menu's
RENDERER row changed with the keys (AUTO (GPU), GPU, CLASSIC; saved, and the
next start used the classic renderer), the window resized from 960 x 540 to
1200 x 700 (the game stays centred at 3x), the launcher starting a game and
going back to it, and Studio on the GPU renderer (scene view, View >
Renderer; choosing Classic was saved for the next start). Screenshots
looked at; they showed the launcher's screenshot holding the last game
frame and the Renderer menu's tooltip covering its choices (both fixed).
40/40 tests, ASan+UBSan 40/40, the MinGW Windows build compiles. Branch run
47998996033 passed all 15 jobs, and the picture checks compared 18
pictures on each computer: Linux (software Vulkan) 17 identical and the
island on the phone 2 pixels 1 step apart, macOS (Metal on the CI runner)
all 18 identical, Windows (Direct3D 12 on the CI runner, shaders built by
fxc) all 18 identical; the launcher and Studio ran on the GPU renderer on
all three. The first branch run failed on macOS (the launcher and Studio
GPU tests used SDL's offscreen video driver, which needs EGL there; they now
use real windows on Windows and macOS) and once on the website's phone
check ("#login did not open", unrelated; it passed in the next run). CI run
48003383726 on main (which made the release v0.36.0) passed all 15 jobs.
Not yet tried on a real graphics chip or by a person.

## Milestone 37: GPU renderer: phones and browsers (**Done**)

The GPU renderer now draws on Android phones (Vulkan) and iPhones and iPads
(Metal) too, chosen by itself; the classic renderer stays the fallback for
browsers, older phones and phones where the GPU renderer cannot start or
once stopped the app
([ADR 0062](docs/adr/0062-gpu-renderer-on-phones.md); guide:
[gpu-renderer.md](docs/gpu-renderer.md#on-phones)). The pictures are
compared on the emulated Android phone in CI.

- [x] **Automatic means GPU on phones**, with the classic renderer chosen
      by itself in **browsers** (SDL's GPU interface has no WebGL or WebGPU
      backend; the browser player's menu has no RENDERER row), on
      **Android 9 and older** (older Vulkan drivers are often unreliable),
      where the GPU renderer **cannot start**, and where it **once stopped
      the app**: a start file (`gpu-start.txt`) written before the GPU
      renderer starts and removed after 30 frames on the screen; found at
      the next start of the same version, the classic renderer is used
      (also when GPU was chosen, so nobody is locked out of the menu). An
      update or changing the setting tries again. The log says which
      renderer draws and why.
- [x] **The menu's RENDERER row on phones** (next start), with
      "GPU (CAN'T RUN)" when GPU is chosen and cannot run.
- [x] **Phone fixes for the GPU renderer**: it asks the graphics chip for
      no 3D features (as SDL's own GPU renderer does), and nothing is drawn
      while the app is in the background (the player and the launcher).
- [x] **Picture checks on the emulated Android phone**
      (`tools/android/picture_check.sh`, in the Android emulator job): both
      examples and the four test games played along their routes to frame
      300 on the phone with the GPU renderer (Vulkan), with SDL's classic
      Vulkan renderer and with the classic renderer older phones get
      (OpenGL ES), compared on the computer: the GPU renderer must match
      SDL's Vulkan renderer within 2 colour steps in 0.5% of the pixels
      (SDL's own two renderers differ by a step there), and the pixel games
      must match OpenGL ES exactly (smooth art there is reported: two
      graphics interfaces filter it differently). The emulator checks require that
      the phone chose the GPU renderer by itself, and the low-end phone job
      measures its budgets with it. For this the player has `--render-driver`, and the
      Android app takes `--renderer`, `--render-driver` and, in test runs,
      game, route and screenshot files from its own folder.
- [x] **iPhone**: `tools/ios/picture_check.sh` in the iOS job. The iOS
      simulator's graphics (Apple GPU family 2) are below what SDL's GPU
      interface needs (family 3, every iPhone since the 6s), so there the
      check makes sure the app chose the classic renderer by itself, said
      why, and played every game to the end; Metal itself is compared
      picture by picture on the macOS runner (Milestone 36).
- [x] **Studio: Test > Compare** (and Play > Compare Renderers...): plays
      the start of the open game with both renderers on a chosen screen
      (iPhone 14 Pro first), shows both pictures and where they differ, so
      creators see that players in browsers and on older phones get the
      same game. In Studio's smoke test.
- [x] Guide (which renderer each platform uses, phones, Studio, with a
      screenshot), ADR 0062, Studio guide, unit tests for the automatic
      choice and the start file.

Verified: locally, 40/40 tests (the GPU picture checks on Linux's
software Vulkan), ASan+UBSan 40/40, the MinGW Windows build compiles, and
unit tests for the automatic choice (browsers, Android versions) and the
start file. By hand under Xvfb: the player on an iPhone 14 Pro's screen
shape chose the GPU renderer by itself and its menu showed RENDERER: AUTO
(GPU); a start file left behind (a pretend crash) made the next start use
the classic renderer and say why (the menu showed AUTO (CLASSIC)),
changing the RENDERER setting removed the file, and the next start used
the GPU renderer again and removed its own start file once it ran;
Studio's Test > Compare on the platformer showed "The same, every
pixel" with both pictures (screenshot in the guide). In CI: branch run
48042868088 showed the emulated Android phone choosing the GPU renderer
by itself (SwiftShader's Vulkan) and passing every emulator and network
check with it (background, airplane mode, turning upright, the test
games), and found three problems: the picture check compared against
SDL's classic Vulkan renderer, whose read-back on a sideways phone is
turned (83% of pixels "differed"; OpenGL ES became the reference), the
iOS simulator cannot run SDL's GPU interface (now checked as the
fallback), and the slow-phone job hung when the app was stopped while on
the screen (the checks now stop it from the background, with a time limit
on every phone command). Branch run 48049502877: all passed but the
Android picture check, where both pixel examples were identical on the
phone (GPU renderer against OpenGL ES) and the HD platformer differed by
one colour step in 169 of 189,440 pixels; the slow phone measured the GPU
renderer (frame work 0.33 ms for 95% of frames, 131 MiB, 30 frames a
second with the battery saver, 1 frame a second drawn behind the menu);
the iOS simulator chose the classic renderer by itself, saying why, and
played both examples and the four test games to the end. Branch run
48054199048 compared all six: the smooth test games differed from OpenGL
ES in 0.6% to 1% of the pixels, some by up to 151 steps (shrunk art
filtered by two interfaces). Locally SDL's own Vulkan and OpenGL ES
renderers differ too, while the GPU renderer equals SDL's Vulkan renderer
exactly; so the check now holds the phone upright and compares against
SDL's Vulkan renderer on the phone. Branch run 48057674344 (upright):
pixel games identical to OpenGL ES, SDL's Vulkan renderer 1 step off in 46
pixels (the touch controls' soft edges on SwiftShader), the smooth games
within 2 steps in at most 34 pixels of SDL's Vulkan renderer and 51 to
2,782 pixels from OpenGL ES; the allowance against SDL's Vulkan renderer
on the phone is now 2 steps in 0.5% of the pixels. Branch run 48061388857
passed all 15 jobs: on the phone the GPU renderer was 1 step from SDL's
Vulkan renderer in 46 pixels and identical to OpenGL ES in both pixel
games, within 2 steps in at most 34 pixels of SDL's Vulkan renderer in the
smooth games (the physics puzzle identical); the slow phone on the GPU
renderer took 0.70 ms of frame work for 95% of frames and 143 MiB; the iOS
simulator's fallback check passed. CI run 48067887483 on main (which made
the release v0.37.0) passed all 15 jobs: 13 at once; the Android emulator
job (it could not download Google's Android 14 system image, twice) and
macOS (no Mac runner came within 15 minutes, twice) passed when re-run.
Not yet tried on a real phone or iPhone.

## Milestone 38: High-resolution mode (**Done**)

A smooth, high-resolution look beside the pixel-perfect one: pictures with
more detail, smaller copies (mipmaps) for clean shrinking, clean edges
between smooth tiles and movement by screen pixels
([ADR 0063](docs/adr/0063-high-resolution-mode.md); guide:
[high-resolution.md](docs/high-resolution.md)). Pixel games are unchanged.

- [x] **The look**: `settings.display.look` (`"pixel"`, the default, or
      `"smooth"`); Studio's Project Settings > Display > Look (also sets
      the scaling), a count of pictures that do not match and **Make all
      pictures smooth / pixel art**; pictures imported later follow the
      look. The player logs "Look: smooth (...)" or "Look: pixel (...)".
- [x] **Detail** per picture (`detail`, 1 to 8 picture pixels a game
      pixel): new sprites sized in game pixels, tilemap cells, Studio's
      tile palette and tileset editor follow it; fonts too
      (`px-headless --bake-font ... --detail N`, the Detail choice in
      Studio's font window, 2x by itself in a smooth game). Studio: the
      picture's menu in Assets (**Smooth**, **Detail**) and its tooltip.
- [x] **Mipmaps** for smooth pictures, made on the processor (each copy
      half the size, averaged by opacity, up to 7 copies) and chosen the
      same way by both renderers (the copy nearest the size on the screen,
      never smaller); SDL's classic renderer has no mipmaps of its own, so
      the copies are textures of their own in both. Budgets count them (a
      third more memory).
- [x] **Clean tile edges**: smooth tilesets are laid out again when loaded,
      each tile with an 8-pixel border of its own edge pixels; pixel-art
      tilesets draw exactly as before.
- [x] **Smooth movement on the screen**: in the Smooth look the camera,
      sprites, tiles, world text and buttons snap to whole screen pixels
      (simulation unchanged).
- [x] **The example**: the HD platformer test game now uses the Smooth
      look, 2x pictures and a 2x font (its slopes and planks drawn inside
      their own tile cells).
- [x] Tests: `tests/test_high_resolution.cpp` (copies, choice of copy, tile
      sheets, detail, the project format, fonts at 2x, camera snapping), an
      editor test, an SDL test (a picture drawn at an eighth of its size
      comes from its copy: smooth greys instead of black and white
      stripes), Studio's smoke test (a 2x picture makes a half-size
      sprite); `gpu_pictures_*` play the smooth games on a small phone too
      (both renderers exact); the Android and iOS picture checks read the
      Look line.
- [x] Guide with a screenshot, ADR 0063; docs for Studio, tilesets, text,
      the project format, performance, the GPU renderer and the test games.

Verified: all 40 ctest tests pass, also under ASan+UBSan; the Windows
build (MinGW) compiles (the picture checks: every picture
exact, the small-phone shots of the smooth games included, except the
iPhone 14 Pro shots of the HD platformer, 1 step in 6 pixels, and the
isometric game, 1 step in 2 pixels, within the allowance). Real input
under Xvfb: the HD platformer on the small phone's screen (640 x 320, the
game at 0.44x, GPU renderer, "Look: smooth ... 0.44 a game pixel") ran
and jumped with the touch joystick and button, gems collected, tiles
without lines; Studio (a copy of the HD platformer): the picture menu's
Detail 1x saved `project.json` without the tile's detail, the Look combo
switched to Pixel art with its Scaling, counted 13 smooth pictures and
**Make all pictures pixel art** made them pixel art. Branch run
48102682629: 13 of 15 jobs passed at once; on the emulated Android phone
(the HD game shrunk to 0.25x, where the smaller copies are used) the GPU
renderer was within 1 step in 34 pixels of SDL's Vulkan renderer, and
SDL's Vulkan and OpenGL ES renderers now differ by 1 step in 76 pixels
(before the copies: thousands of pixels, up to 151 steps); every game
logged the right Look. Linux GCC failed once in the launcher check (the
game from px-server on the network downloaded but did not play; it played
in three local runs) and iOS got no runner; Linux GCC passed when re-run,
iOS got no runner again. CI run 48117830003 on main (which made the
release v0.38.0) passed all 15 jobs at once, the simulated iPhone's
picture check included (every game played to the end with the fallback
and the right Look). Not yet tried on a real phone or a high-DPI monitor.

## Milestone 39: Smooth movement (**Done**)

Things move, turn and grow between pixels and between the game's ticks,
pixel art stays sharp while they do, and the own character online is drawn
as smoothly ([ADR 0064](docs/adr/0064-smooth-movement.md); guide:
[smooth-movement.md](docs/smooth-movement.md)). Only drawing changes; pixel
games move exactly as before unless their creator chooses it.

- [x] **The setting**: `settings.display.movement` (`"pixel"` or
      `"smooth"`; unset, it follows the look, so every game moves as
      before); Studio's Project Settings > Display > **Movement**; the
      player's `--movement pixel|smooth` (passed on by the launcher, taken
      by the Android app) and its log line "Movement: smooth (...)" /
      "Movement: pixel (...)".
- [x] **Between ticks**: `runtime::TickBlend` draws every Transform and
      camera the part of the way from the last tick to now that time has
      gone (`FixedStepClock::alpha`), and puts them back after drawing; new
      things where they are, jumps over 64 units at once, a paused game
      frozen, test runs (`--frames`) exactly on the tick.
- [x] **Smooth rotation and scaling**: `lerpAngle` (the short way round)
      and `blendTransforms` (a scale that flips sign switches halfway), used
      between ticks and by multiplayer's snapshot blending (which turned
      the long way round before).
- [x] **Pixel art between pixels**: pixel-art sprites and avatars drawn
      with pixel-art sampling with smooth movement: SDL's
      `SDL_SCALEMODE_PIXELART` in the classic renderer, a new
      `pixelart.frag.glsl` shader (SDL's arithmetic, the picture size as a
      uniform) and four pipelines in the GPU renderer (SPIR-V, MSL, HLSL for
      Direct3D's fxc); tiles stay nearest.
- [x] **Multiplayer at that precision**: the own predicted character is
      drawn between its last two predicted ticks; a server correction moves
      both, so it never jumps (`GameClient::updateView(now, tickProgress)`);
      no protocol change.
- [x] **Studio**: the Movement setting; play mode draws between ticks and
      the game view at the panel's own pixels (up to 4x) with pixel-art
      sampling, phone previews too (`ScaledRenderer` now passes lights on);
      the smoke test plays the example with smooth movement.
- [x] **The example**: the rotating shooter test game moves smoothly; a new
      pixel-art scene for the picture checks, `tests/data/turning-pixels`
      (made by `tools/generate_test_games.py`: sprites turned, grown 1.37x,
      sliding by 13/60 of a pixel a tick).
- [x] Tests: `tests/test_smooth_movement.cpp` (turns, blends, TickBlend,
      the project format, pixel-art flags through the scene renderer and
      the frame recorder, the own character between ticks online), the
      replica's turn and flip (`test_net.cpp`), the shader source check;
      `gpu_pictures_turning-pixels` (41 ctest tests now); the Android and
      iOS picture checks play the turning pixels with `--movement smooth`
      and read the Movement line.
- [x] Guide with a screenshot, ADR 0064; docs for the high-resolution look,
      Studio, multiplayer, the GPU renderer, the project format and the
      test games.

Verified: all 41 ctest tests pass on Linux (GCC), also under ASan+UBSan;
the Windows build (MinGW) compiles. `gpu_pictures_turning-pixels` shows the
GPU renderer's pixel-art shader drawing exactly the pixels of SDL's classic
Vulkan renderer (lavapipe) at the start, after the route, on an iPhone 14 Pro
(2.07x, an in-between scale) and on the small Android phone; the shooter
with smooth movement is exact too. Real input under Xvfb: the shooter with
`--touch` (log "Movement: smooth (... 1.00 a game pixel ...)"): the tank
drove and turned with the joystick, drones spun; the turning pixels at
662 x 372 (2.07x): turned and grown arrows stay sharp squares with soft
edges, where pixel movement makes uneven 2- and 3-pixel columns (the guide's
screenshot); the picture held still behind the pause menu (0 pixels
changed). Studio: Project Settings shows Movement; playing the turning
pixels in a large panel drew the game view at 2x with pixel-art sampling,
and in the iPhone 14 Pro preview; the smoke test plays the example with
smooth movement half way between ticks (0.50). CI: the branch run
48142625426 failed only on macOS (the picture checks' window was larger
than the runner's screen, and Metal rounds pixel-art sampling one colour
step differently in a few pixels), fixed in 3575b3f (a 960 x 540 window on
Macs, one step in at most 30 pixels allowed for Metal); main run
48155156262: all 15 jobs green, the Windows download after one re-run (its
website check raced the examples' pictures, fixed in Milestone 40), which
released v0.39.0.

## Milestone 40: Cameras 2.0 (**Done**)

Cameras zoom, turn, shake and follow in several ways, stay inside bounds of
their own, and several can be drawn at once in parts of the screen
([ADR 0065](docs/adr/0065-cameras.md); guide: [cameras.md](docs/cameras.md)).
Every new setting is a Camera field saved only when changed, so existing
games and files stay exactly as they were.

- [x] **Camera fields**: `rotation`, `offset`, `deadZone`, `smoothing`,
      `lookAhead`, `bounds`, `enabled`, `order`, `area`, `background`,
      `border`, `borderWidth` (the runtime place, look-ahead and shake are
      not saved); a new field flag writes them only when they differ from
      the default (`kFieldWrittenIfChanged`, `ComponentInfo::defaults`);
      checks on load (an area must fit on the screen, bounds not negative).
- [x] **Following** (`runtime::updateCameras` with a `CameraStep`): offset,
      a dead zone box, smoothing (the same at any tick rate), look-ahead
      that turns round in about half a second, the clamp to the camera's
      own bounds or the tilemaps' by its area, zoom and turn.
- [x] **Several cameras**: every enabled camera drawn by `order` in its
      `area` (whole game pixels), with a background and a border; the main
      camera is the first enabled one (sounds, HUD, touch aiming).
      `IRenderer2D::setClip` in both renderers (the GPU renderer copies
      SDL's clip arithmetic), the frame recorder and the scaled renderer;
      lights per camera; the screen drawn once over all views.
- [x] **Turning**: `Camera2D::rotation` (around the view's middle); sprites,
      avatars, tiles (each around its own middle, so they still meet) and
      particles turn; texts and world panels stay upright at turned places;
      the collision overlay draws turned.
- [x] **Shake**: `Camera.shake(strength, seconds, camera)`, worked out from
      the game's time (the same everywhere), fading out with a small turn;
      a weaker shake during a stronger one is ignored; the player's menu
      **SCREEN SHAKE: ON / LESS / OFF** (`screenShake=` in settings.txt).
- [x] **Phones**: `settings.display.worldZoom {phones, tablets}` (0.5 to 4)
      multiplies every camera's zoom there; the log line "Cameras: the
      world at 1.50x its zoom on a phone screen".
- [x] **Scripts**: `Camera.main()`, `Camera.getAll()`, `Camera.shake()`;
      every setting through `entity:set("Camera", ...)`.
- [x] **Online**: camera settings and shakes replicate (protocol 12); each
      device places its cameras, following its own character.
- [x] **Between ticks**: a camera's zoom and turn blend too with smooth
      movement (the short way round).
- [x] **Studio**: every camera's view in the Scene view (turned, zoomed,
      in its area, labelled, "(off)"), the selected camera's dead zone and
      bounds; Project Settings > World zoom on phones and tablets; the
      game view draws every camera and previews phones with their world
      zoom; the smoke test adds a minimap camera, shakes and previews a
      phone at 1.5x while playing.
- [x] **The test games and an example**: the HD platformer looks ahead
      (160), has a dead zone and smoothing and is 1.5x closer on phones
      (1.2x on tablets); the shooter has a radar (a second camera with a
      border) and shakes when drones explode; the isometric island's camera
      has bounds around the island; a new picture-check scene,
      `tests/data/camera-views` (a turned, 1.5x, shaking camera following
      with look-ahead, a minimap with a border, lights).
- [x] Tests: `tests/test_cameras.cpp` (follow, dead zone, smoothing,
      look-ahead, bounds by area/zoom/turn, shake, order and areas, clips
      and borders drawn, turned maths, saving only changes, `worldZoom`,
      the script API, replication, blending between ticks);
      `gpu_pictures_camera-views` (42 ctest tests now); the Android and
      iOS picture checks play the camera scene and read the Cameras line
      (1.50x for the HD platformer on a phone).
- [x] Guide with a screenshot, ADR 0065; docs for the project format,
      Studio, multiplayer, scripting, player settings and the test games.
      Also: the macOS picture checks use a window that fits the CI screen
      and allow Metal's one-step pixel-art rounding (found in M39's CI);
      the Windows download's website check waits for the examples'
      pictures (it raced once).

Verified: all 42 tests (`ctest`), ASan+UBSan (all 42; it found a Studio
bug first: the camera overlay compared two copies of the selection, fixed)
and the Windows build with MinGW. `gpu_pictures_camera-views` is exact
against SDL's Vulkan renderer (lavapipe) at the start, after the route and
on an iPhone 14 Pro's screen; every earlier picture stays exact. Real input
under Xvfb: the shooter's radar (a second camera with a border) followed
the tank and the menu's SCREEN SHAKE row went ON -> LESS (saved as
`screenShake=less`); the HD platformer as an iPhone 14 Pro logged
"Cameras: the world at 1.50x its zoom on a phone screen" and showed the
world closer with the view ahead of the runner; the camera scene turned,
zoomed and shook with its minimap in the corner. Studio: the Scene view
showed both camera views ("camera view 2 (96x54 of the screen)"), the
selected camera's dead zone and bounds; playing drew both views in the game
view. CI: the first branch run 48160377272 found the selection bug too
(ASan; Windows' debug checks stopped the Studio tests) and two picture
allowances: on a Mac the shooter's radar made Metal's one-step pixel-art
rounding show in 48 of 273048 pixels, and in the camera scene 1 pixel was
a tie (21 steps); on the Android emulator SDL's own Vulkan renderer picked
the other side of a tie in 1 pixel (where ours and OpenGL ES agreed). Now
Metal may round one step in up to 150 pixels for games with smooth
movement, and the camera scene may have up to 8 tie pixels off Vulkan and
on the phones; Direct3D 12 drew every picture exactly. Branch run
48166504266: all 15 jobs green. Main run 48173865009: all 15 jobs green,
the browser job after one re-run (the website's phone check flaked again:
"iPhone 14 Pro upright: #login did not open"; it passed on the re-run and
on the branch); v0.40.0 released.

## Milestone 41: Layers and parallax (**Done**)

Drawing layers get names and settings of their own: parallax, drifting,
repeating, a tint, hiding and sorting by height, with draw-order tools in
Studio ([ADR 0066](docs/adr/0066-layers.md); guide:
[layers.md](docs/layers.md)). A layer without settings is drawn exactly
as before, and old scene files load and save unchanged.

- [x] **Layer items in a Layers service** (the twelfth service, after
      Atmosphere): an item's name is the layer's name; its `Layer`
      component has `number`, `parallax`, `anchor`, `zoomRate`, `scroll`,
      `repeat`, `visible`, `tint` and `sortByY`, written only when
      changed; checked on load (layers only in Layers, nothing else on
      them, no children).
- [x] **Drawing**: each layer through its own view of every camera
      (parallax from the anchor, drifting by the drawing time, the zoom by
      its rate; turning, areas, shake and the world zoom on phones
      included; blended between ticks with the camera); repeat copies that
      cover the view (at most 256); a tint that multiplies colours (exact
      for white); hidden layers skipped with their lights; sorting by
      height with tilemaps split into rows; lights follow their layer.
      Both renderers draw the same calls.
- [x] **Scripts and multiplayer**: `Layers.get(name or number)`,
      `Layers.getAll()`; layers changed with `entity:set` and tweens;
      client scripts may change layers for their own device; Layer items
      replicate (protocol 13); drifting is each device's own.
- [x] **Studio**: the Layers window (View > Layers, the View tab): every
      layer in use, front first, with an eye and a lock per layer, its
      name (or "Name it"), how many things are on it (click to select
      them), its parallax, New Layer, Show and unlock all; a parallax
      preview in the Scene view (toolbar, View menu, View tab; saved),
      where clicks, drags, box selection and tile painting follow what is
      seen; the Explorer's Order menu (Bring to Front / Forward / Send
      Backward / to Back, Ctrl+(Shift+)] and [) and Move to Layer (layers
      in use by name, One Layer Up / Down); the Inspector's `layer` field
      shows names with a list of named layers; Layer in the Layers
      service's create menu; the smoke test puts the player on a far
      layer, picks it through the preview, checks a locked layer is not
      picked and sends it to the back.
- [x] **The test games and an example**: the HD platformer's sun (Sky,
      parallax 0.05), hills (Far Hills, 0.3 sideways, repeating every
      1024; the hills picture now tiles) and clouds (drifting 14 a second,
      repeating) are on layers; its drift script is gone. A new
      picture-check scene, `tests/data/layers` (a pixel game: tinted
      repeating mountains with a lamp light, drifting clouds, a fence
      sorted by height, a bush in front, a hidden layer).
- [x] Tests: `tests/test_layers.cpp` (the service and looks, saving only
      changes and load checks, the view maths, repeat copies, drawing
      with parallax, zoom rate, copies, tint and hiding, sorting by height,
      lights, turned and several cameras, protocol 13 replication, server
      scripts with the guide's examples), the client realm test, the
      network sample scene; `gpu_pictures_layers` (43 ctest tests now);
      the Android and iOS picture checks play the layers scene.
- [x] Guide with a screenshot, ADR 0066; docs for the project format,
      game structure, Studio, scripting, client scripts, multiplayer,
      cameras, the GPU picture checks and the test games.

Verified: all 43 tests (`ctest`), ASan+UBSan (all 43) and the Windows
build with MinGW. `gpu_pictures_layers` is exact against SDL's Vulkan
renderer (lavapipe) at the start, after the route and on an iPhone 14
Pro's screen; every earlier picture, the HD platformer's with its new
layers included, stays within its allowance. Real input under Xvfb: the
layers scene drifted its clouds and moved its tinted mountains slower than
the ground; the HD platformer, run with the arrow keys, scrolled the
ground a long way while the hills moved a third as far and the sun hardly
at all. Studio (a copy of the HD platformer): View > Layers listed every
layer in use (Clouds -20 with parallax 0.50, 0.80; "Name it" for unnamed
numbers); with Parallax preview on, panning the Scene view 920 units moved
the gems fully, the hills a little and the sun not visibly; the eye hid
the clouds; the Explorer's Move to Layer listed "-40 Sky" and "-30 Far
Hills", Order > Bring to Front moved the Level and Ctrl+Z put it back.
CI: the first branch run 48194468289 passed 14 of 15 jobs; the Android
emulator's picture check found the layers scene (a pixel game) one colour
step off OpenGL ES in 67 pixels, where colours are multiplied (the tinted
mountains, the light's edge); SDL's own Vulkan renderer differs from
OpenGL ES in the same 67 pixels, and ours matched SDL's Vulkan renderer
(2 pixels, 1 step). Scenes with tints and lights are now judged against
OpenGL ES by at most one colour step. Branch run 48198804610: all 15 jobs
green. Main run 48203340878: all 15 jobs green; v0.41.0 released.

## Milestone 42: (W) Communities: posts 2.0 (**Done**)

Posts get replies, pictures, links that open, reactions and mentions with
notifications ([ADR 0067](docs/adr/0067-posts-2.md); guide:
[website.md](docs/website.md#replies-pictures-and-reactions)). Old posts
and communities stay as they were; the database moves to version 10 by
itself.

- [x] **Replies** (one level): under any post, also by members of a
      news-only community; a reply to a reply names its author; the wall
      shows the newest three and "See all N replies"; each post has a page
      (`#post=<community>/<post>`) with every reply, paged, and opening a
      reply's notification highlights it there. Removing a post removes
      its replies, reactions, notifications and pin.
- [x] **Pictures**: up to 4 a post (or a picture alone), PNG or JPEG up to
      8 MiB, checked as they are added by `px-headless --check-picture` in
      the sandbox (real PNG/JPEG, 4 to 6144 pixels a side, turned upright
      from the photo's orientation, at most 1600 pixels: whole factors
      keep pixel art sharp, written again as JPEG for photos or PNG, so
      the place, camera and date go); stored by hash in
      `<data>/pictures`, in backups, restores and the reference check;
      shown only to those who may see the post; waiting ones removed after
      a day (20 at most); a bigger view (pixel art by whole steps, < and >
      through several); a reported post keeps its pictures for the
      moderators until the report is dealt with.
- [x] **Links that open**: web addresses, `@names` and in-site `#game=`,
      `#community=`... links in posts become links; another website asks
      first ("Leave Project Pixel?", with the whole address) and opens in
      a new tab without passing anything along; 5 links a post at most.
- [x] **Reactions**: six (👍 ❤️ 😂 😮 😢 🎉), tap again to take one back,
      Who reacted.
- [x] **Mentions and notifications**: `@name` suggested while typing
      (friends first); real accounts become links and get a notification
      (10 a post at most); replies to your post notify you; Notifications
      in the menu with a count; none across blocks or from hidden
      communities; Settings: who can mention you (everyone, friends,
      nobody). Account export and deletion include posts' pictures and
      reactions.
- [x] **The example**: a new website (`--examples`, `Start website`)
      starts the "Project Pixel Examples" community with a pinned post
      with a picture and a link to the first example game, and a reply.
- [x] **On phones**: everything 44 points to tap; the phone menu, now one
      item longer, keeps clear of the notch when it scrolls.
- [x] Tests: `tests/test_posts.cpp` (pictures: pixel art exact, shrinking,
      see-through kept, photos to JPEG, every orientation in both byte
      orders, hidden data gone, refusals, a broken Exif block; posts:
      uploads, limits, replies, the post page, reactions, mentions,
      notifications, blocks, the mention setting, reports, removal and
      account deletion), the example community in `test_website.cpp`, post
      pictures in the backup test; the browser test posts a picture with a
      mention and a link, opens a notification, reacts and replies; the
      phone check opens a post's page, the notifications, a picture, the
      reactions, who reacted, a reply with the keyboard up and the leaving
      dialog on four phones.
- [x] Guide with a screenshot, ADR 0067; the HTTP API, backups and
      account data in the docs.

Verified: all 43 tests (`ctest`), ASan+UBSan (all 43; it caught a test
that looped over a temporary's answer, fixed) and the Windows build with
MinGW. In headless Chromium at computer and phone sizes: a picture was
added and checked, `@Ki` suggested Kind, the post showed the picture
(1440 wide, made smaller), the mention as a link and the web address with
a mark; the address asked "Leave Project Pixel?" first; Kind's reply lit
the Notifications badge, opening it showed the reply highlighted on the
post's page; Love and a reply were added there (the website test, desktop
and phone). Screenshots looked at: the wall with replies and reactions,
a post's page with a pixel-art reply, the notifications, the example
community, and on an iPhone 14 Pro the picture view, the reactions, who
reacted, the leaving dialog. The phone check found two real problems,
both fixed: the phone menu (one item longer) scrolled under the Dynamic
Island, and a post's Reply button vanished after reacting. The phone
check then passed on all four phones (234 pages and views). CI: branch
run 48220139758 and main run 48223649540: all 15 jobs green; v0.42.0
released.

## Milestone 43: Shaders (**Done**)

A small shader language that works the same on every graphics chip, the
classic renderer and the browser, shaders and blend modes per sprite, and
shader editing in Studio ([ADR 0068](docs/adr/0068-shaders.md); guide:
[shaders.md](docs/shaders.md)). Projects without shaders stay byte for
byte the same and draw the same pictures.

- [x] **The language** (`engine/shading`): like the scripts' Luau (`local`,
      `if`, `for` with fixed numbers, numbers, vectors and colours, `.rgb`
      parts), given values (`color`, `uv`, `pixel`, `size`, `texel`,
      `time`, `pi`), 34 functions (`sample`, `mix`, `smoothstep`,
      `luminance`, `random`, `noise`...), `param` (per sprite, with a
      range for a slider) and `margin` (room for outlines and glows).
      Mistakes are told with their line in plain words.
- [x] **Safe on players' phones**: compiled to at most 256 steps for a tiny
      machine, no endless loops (64 rounds at most, unrolled), no NaN or
      infinity on any chip (values kept in range, dividing by 0 gives 0),
      `sample()` reads only the sprite's own frame; 16 params, 64 KiB.
      Publishing refuses a broken shader; players' engines draw a sprite
      with a broken one without it and log why.
- [x] **Every GPU**: one shader of our own (`material.frag.glsl`) runs any
      program on Vulkan, Direct3D 12 and Metal, with the same arithmetic as
      the processor's machine, so no compiler is needed on the device.
      **The classic renderer and browsers** run the same machine on the
      processor and show the same picture. Log line "Shaders: worked out
      on the graphics chip" / "... on the processor".
- [x] **Materials per sprite**: Sprite `shader`, `shaderParams`
      (`"name=value"`) and `blend`, written only when set; each frame and
      param set worked out once and kept (64 MiB, the oldest let go),
      shaders with `time` again as time moves (on the processor within 8
      million steps a frame); smooth pictures get their smaller copies on
      the GPU too; margins grow the sprite around its pivot.
- [x] **Blend modes**: normal, add (glows, fire) and multiply (shadows,
      tinted glass), with or without a shader, in both renderers.
- [x] **Scripts and multiplayer**: `entity:setShaderParam`,
      `getShaderParam`, `set("Sprite", "shader" / "blend", ...)`; client
      scripts may change their own sprites'; protocol 14 replicates them.
- [x] **Studio**: + New > Shader..., the **shader editor** (code with the
      language's words and suggestions, mistakes on their line, a live
      before/after preview of any picture with params and time to try, a
      searchable word list; unsaved changes shown in the scene at once,
      and the last version that worked kept on screen during a mistake),
      Inspector rows for each param (sliders, colours, back to the
      shader's value) and Blend, shaders dropped onto sprites, an Assets
      filter, seven ready-made shaders in the Toolbox (Outline, Flash,
      Shimmer, Grey, Colour Swap, Dissolve, Scan Lines). Smoke test: a
      shader edited in memory, its preview's pixels read, a mistake that
      keeps the last version.
- [x] **Example and test games**: the top-down example's key has an
      outline and its gems shimmer; the shooter's drones flash when hit;
      the HD platformer's gems shimmer; `tests/data/materials` (every
      library shader, scripts changing params, a turning outline, blend
      modes) is a picture check (`gpu_pictures_materials`, ctest now
      **44**) and the 10th scene of both phone picture checks. The test
      games also got the library's newer coin and hazard scripts (a buzz
      on pick-up and on a hit).
- [x] Tests: `test_shaders.cpp` (language, limits, safe arithmetic,
      mistakes, the machine's step names against the GPU shader),
      `test_materials.cpp` (baking, time, margins, multiply, broken
      shaders, the frame recorder, the processor budget, previews), the
      editor, library and code editor tests, scripting and network cases.
- [x] Guide with a screenshot, ADR 0068, the project format, the component
      and scripting references, Studio's guide.

Verified: all 44 tests (`ctest`), ASan+UBSan (all 44) and the Windows
build with MinGW. Under Xvfb with real input: in Studio, the key's
Inspector showed the Outline shader, its edge colour and Blend; Edit
Shader opened the editor with the key before and after; a typing mistake
was marked on its line while the scene kept the outline; Ctrl+Z put the
text back; the Toolbox's Grey shader clicked onto the selected key turned
it grey with an `amount` slider. In the player, the top-down example's
gems shimmered (four screenshots, the band moving) on the GPU renderer,
and the materials scene looked the same with the classic renderer
("worked out on the processor") as with the GPU renderer. CI found three
things, all fixed: MSVC refused the shader machine's Metal text (one
string literal over 16380 bytes; now written in pieces) and missed the
mipmap shader's Direct3D header; and on the Android emulator the
materials scene differed between all three renderers (SDL's own Vulkan
and OpenGL ES too) in two sprites drawn at 2.5 times their picture and
an outline turned to 225 degrees, where screen pixels fell on the edges
between picture pixels (found with a new "Where" line in the picture
comparison): the scene now draws everything at twice its picture and
turns by quarter turns, and is then the same in every pixel on the
emulated phone with the GPU renderer (shaders worked out on its
SwiftShader graphics), SDL's Vulkan and OpenGL ES. CI: branch run
48263093883: all 15 jobs green; main run 48267585898: all 15 jobs green
after re-running two (the container image's package download failed, and
on macOS the older `net_reconnect_localhost` test flaked: the server
noticed the bot's silence too late; both passed when re-run).

## Milestone 44: Screen effects (**Done**)

Effects on the whole picture of the game, several at once, the same on the
graphics chip and on the processor, previewed in Studio
([ADR 0069](docs/adr/0069-screen-effects.md); guide:
[screen-effects.md](docs/screen-effects.md)). Scenes gain an empty Screen
Effects service; games without effects draw the same pictures as before.

- [x] **The Screen Effects service** (the 13th): each item holds one
      effect, run in the Explorer's order, each on what the one before
      made (up to 16); `enabled`; `coversScreen` (over the score and other
      screen items too, or under them, the default but for the old
      screen). Sizes in game pixels.
- [x] **Six effects**: **Glow** (threshold, strength, radius, tint),
      **ColorGrade** (brightness, contrast, saturation, hue, warmth, tint,
      a **look-up picture** N*N x N, amount), **Blur** (radius),
      **Distortion** (wave, ripple, heat, lens; amount, size, speed,
      centre), **RetroScreen** (scan lines, curved glass, dark corners,
      colour fringes, a grille, grain, flicker, fewer colours) and
      **Screen Shader** (a creator's shader from Milestone 43, reading the
      screen).
- [x] **Both renderers, the same picture**: one plan of passes over
      pictures; the GPU renderer runs them with one shader of our own
      (`effects.frag.glsl`), the classic renderer and browsers with the
      same arithmetic on the processor (`EffectsMachine.cpp`, at most half
      a million pixels on phones and in browsers, 4 million on computers;
      pixel games worked out at whole multiples so they stay sharp; Screen
      Shaders within 24 million steps a frame). Log line "Screen effects:
      worked out on the graphics chip" / "... on the processor, on at most
      N pixels". The frame recorder draws a still frame once, a moving
      effect every frame. The shader machine is now faster on the
      processor (built optimised, large pictures on several cores), and
      the material shader reads bytes exactly as the processor does.
- [x] **Players**: menu row SCREEN EFFECTS ON/OFF (`screenEffects=`).
- [x] **Scripts and multiplayer**: `ScreenEffects.get(name)`,
      `ScreenEffects.getAll()`, `set` and `Tween` on their fields; client
      scripts may change them for their own player; protocol 15
      replicates them.
- [x] **Studio**: the scene view shows the effects while editing
      (toolbar **Effects**, View > Screen Effects, the ribbon; sizes follow
      the zoom); Explorer Create menu and the service's Inspector (the
      effects in order, Add Effect); **twelve ready-made looks** in the
      Toolbox (Glow, Sunset, Night, Black and White, Faded Memory, Under
      Water, Heat Haze, Shock Wave, Out of Focus, Old TV, Arcade Monitor,
      Handheld; click or drag, one undo step each); an effect's **Order**
      menu (Run First, Earlier, Later, Last; Ctrl+[ and ]). Smoke test: a
      Glow and Old TV added, the scene view drawing 2 effects (both
      renderers).
- [x] **Example and test games**: the top-down example has a warm
      "Garden Light" grade and a "Gem Ripple" shock wave its new
      `gem_ripple.luau` sets off when a gem is collected; the HD
      platformer glows (sun, clouds, gems), the shooter has an arcade
      monitor, the isometric game a dusk grade; `tests/data/effects` (six
      at once: a glow, a look-up picture, a ripple, a screen shader, a
      blur a script turns on and off, an old screen) is a picture check
      (`gpu_pictures_effects`, ctest now **45**) and the 11th scene of
      both phone picture checks.
- [x] Tests: `test_screen_effects.cpp` (the service and its order,
      nesting, the plan, every pass on the processor, look-up pictures,
      the frame recorder, saving, scripts, Studio's looks and Order, the
      guide's sepia shader), the services test; the GPU shader's pass
      numbers are checked against the plan's.
- [x] Guide with a screenshot, ADR 0069, the project format, game
      structure, Studio's guide, player settings, the component and
      scripting references.

Verified: all 45 tests (`ctest`), ASan+UBSan (all 45; the effects
picture check is skipped there for want of a GPU) and the Windows build
with MinGW. Under Xvfb with real input: the player's SCREEN EFFECTS
ON/OFF menu row switched the effects and was kept in settings.txt; in
Studio, the Toolbox's Screen Effects section (now unfolded while
searching, a fix found here) added looks, and the Explorer's Order menu
moved "Old TV" to run first; the effects scene showed all six effects with
the classic renderer as with the GPU renderer, and Studio's smoke test saw
both effects in both renderers. CI found three things, all fixed: the
effects picture check timed out on lavapipe (a big table inside the
shader was copied for every pixel: now a uniform block, and the checks
work effects out for the kept frame only), and on the macOS runner Metal's
fast maths put up to 150 pixels one colour step apart (now allowed there
only: `METAL_STEPS`). Work-branch runs 48311428885 and 48352931681 found
those; run 48357943459 passed all 15 jobs, and the main run 48569276369
passed all 15 jobs and released v0.44.0.

## Milestone 45: Lighting: soft light and shadows (**Done**)

Lights with a shape, things that cast soft shadows, and layers the
darkness does not cover, the same picture in both renderers
([ADR 0070](docs/adr/0070-soft-light-and-shadows.md); guide:
[lighting.md](docs/lighting.md)). Old lights are drawn exactly as before.

- [x] **Light shapes** (new Light fields, saved only when changed):
      `kind` point or **sun** (over the whole view, one way), **cone** and
      **angle** (spotlights, turned and mirrored with their entity),
      `coneSoftness`, **softness** (a hard circle to the old fade),
      **steps** (light in bands for pixel art), **size** (soft shadow
      edges), `shadows`, **shadowLength**.
- [x] **ShadowCaster** (a new component): a **box** (turned with its
      entity), a **circle**, the outline of the sprite's **picture**
      (worked out once per picture and frame) or a tilemap's solid
      **tiles** (neighbours joined, slopes sloped, one-way tiles let light
      through); size, offset, opacity, height, selfShadow, enabled.
- [x] **Shadows as triangles** worked out on the processor
      (`engine/render` `Shadows.cpp`): the dark part behind each caster
      and soft edges from a penumbra picture where only part of a big
      light reaches; spotlight cones the same way.
- [x] **Both renderers draw them the same way**: triangles
      (`drawTriangles`: SDL_RenderGeometry in the classic renderer, quads
      through our own pipelines in the GPU renderer), each light with
      shadows in a **cell** of its own picture, then added into the light
      map; the frame recorder, scaled and tinted renderers pass it all on.
      Log lines "Shadows: drawn ..." and "Layers the darkness does not
      cover: drawn ...".
- [x] **Layers the darkness does not cover** (the M41 note): a Layer's
      **lit** setting; off, the layer keeps its own colours in the dark.
      The light map is kept, laid over the lit layers before the first
      unlit one, and lit layers after it are drawn into a see-through
      picture, lit, and laid over.
- [x] **Scripts and multiplayer**: the new fields with `set`, `Tween`,
      `addComponent("ShadowCaster")`, `Layers.get(...)`; protocol 16
      replicates them.
- [x] **Studio**: Inspector fields; the Scene view shows the selected
      light's reach, spotlight cone, size and the sun's direction, and a
      selected caster's outline; **Insert > Shadows** on the ribbon; the
      Layers window's **Lit** column; Toolbox **Spotlight**, **Sunlight**
      and **Shadow Block**. Smoke test: Insert > Shadows makes a caster
      with an outline.
- [x] **Example and test games**: the top-down example is set in the
      evening (a low sun; walls, the hedge, trees and rocks cast soft
      shadows); the isometric game's trees and rocks cast shadows in the
      lantern and the crystals' glow; `tests/data/shadows` (a bright sky
      over a dark yard, lit windows between lit layers, a lantern carried
      round, a turning spotlight, banded light, a low sun, a wall of tiles,
      a box, a barrel and a picture's outline) is a picture check
      (`gpu_pictures_shadows`, ctest now **46**) and the 12th scene of
      both phone picture checks (which also read the new log lines).
- [x] Tests: `test_shadows.cpp` (hard and soft shadows, the sun, cones,
      a shape's own darkness, light pictures, outlines of tiles and
      pictures, casters' shapes, cells and their order, unlit layers'
      order, the frame recorder, saving, scripts, replication), the
      network fuzz scene.
- [x] Guide with a screenshot, ADR 0070, the project format, layers,
      effects, Studio's and multiplayer guides, the component reference.

Verified: all 46 tests (`ctest`), ASan+UBSan (all 46) and the Windows
build with MinGW. Under Xvfb with real input: the player on the top-down
example (GPU renderer) showed the soft shadows of the walls, the hedge,
the trees and the rock in the low sun while the hero walked with the arrow
keys, and logged "Shadows: drawn"; the classic renderer drew the same
picture. In Studio (on a copy of the example) the lights and shadows
showed in the Scene view, and Insert > Shadows made a "Shadow Caster"
with its Properties and its outline in the view. CI found two things: on
the Android emulator SDL's OpenGL ES renderer drew the shadows scene up to
two colour steps from SDL's own Vulkan renderer and ours (which were the
same, every pixel), because each light is rounded before the lights are
added: the shadows scene may now be two steps from OpenGL ES (the Vulkan
comparison stays exact); and the launcher check's "the network game did
not play" happened a second time (it passed in the next run; in
0.46.0 it turned out to be the check counting ticks too strictly). Work-branch run 48576167949
found those; run 48582587664 passed all 15 jobs (iOS and Windows download
were re-run: GitHub answered a download with "504"), and the main run
48594870073 (Linux GCC re-run: the launcher check) passed all 15 jobs and released v0.45.0.

## Milestone 46: Lighting: normal maps and colour (**Done**)

Light that follows the shape of a drawing, coloured shadows and finer
light, the same picture in both renderers
([ADR 0071](docs/adr/0071-normal-maps-and-colour.md); guide:
[lighting.md](docs/lighting.md#normal-maps)). Scenes without them are
drawn exactly as before.

- [x] **Normal maps**: `Sprite.normalMap` and `Tilemap.normalMap` (a
      picture laid out as the sprite's or tileset's, the usual colours,
      green up), saved only when set. Lights light the side of a drawing
      that faces them: point lights from `height` above the scene, the
      sun from `elevation` degrees (new Light fields).
- [x] **The normal picture**: the lit layers drawn again in their
      normal maps' colours (black where there is none: lit evenly);
      turned and mirrored sprites, and tiles under a turned camera, get
      their normal colours turned on the processor (kept like
      materials), the same bytes for both renderers.
- [x] **Shading in both renderers**: each light in a cell multiplied by
      one built-in program in the shading language (M43): on the
      graphics chip in the GPU renderer, on the processor (the normal
      picture read back once a frame) in the classic one; a per-scene
      budget the same for both. Log lines "Normal maps: shaded on the
      graphics chip" / "... on the processor"; the frame recorder, scaled
      and tinted renderers pass it all on.
- [x] **Coloured shadows**: `ShadowCaster.color` (black: as before),
      multiplied into the light's cell with soft edges.
- [x] **Light detail**: `Lighting.detail` 1 to 4, light pixels a game
      pixel, never finer than the screen (the player and Studio's game
      view tell it) or 4096 a side.
- [x] **Scripts and multiplayer**: the fields with `set` and `Tween`;
      protocol 17 replicates them.
- [x] **Studio**: the **Normal Map** window (Assets > Make Normal
      Map..., and under Sprite and Tilemap in the Inspector): strength,
      rounded edges, bumps, dark parts stand out, smoothing, tiles; a
      preview lit by a light that follows the mouse; Make saves it next
      to the picture and gives it to the sprite or tilemap (one undo
      step). `px-headless --make-normal-map` does the same. Smoke test:
      the window guesses a map for a sprite's picture.
- [x] **Example and test games**: the top-down example's rocks and trees
      have normal maps (made like Studio makes them); the isometric game's
      rocks and crystals too, with light detail 2; `tests/data/normals`
      (bumpy tiles, rocks turned, mirrored and plain, a wandering lantern,
      a low torch in bands, a low sun, blue and red glass, detail 2) is a
      picture check (`gpu_pictures_normals`, ctest now **47**) and the
      13th scene of both phone picture checks (which also read the new
      log lines).
- [x] Tests: `test_normal_maps.cpp` (guessed maps, colours, turned
      colours, the shading program, the order of the normal picture and
      shading, black and turned sprites, light detail, the frame recorder,
      coloured shadows, saving, replication), the network fuzz scene.
- [x] Guide, ADR 0071, the project format, the component reference.

Verified: all 47 tests (`ctest`), ASan+UBSan (all 47) and the Windows
build with MinGW. Under Xvfb with real input: Studio's Normal Map window
(on a copy of the top-down example) showed its lit preview with the light
following the mouse (the preview was blurry at first: small pictures are
now drawn pixel for pixel), and Make Again saved the map and gave it to
the rock; the player on the normals scene lit the bricks, tiles and rocks
from the lantern's side, the rock without a map stayed flat and the blue
glass cast blue; the top-down hero walked with real keys. CI found three
things, all fixed: on the Android emulator (a software graphics chip) the
normals scene and then the isometric game were too slow and ran out of
time, so normal shading now works only in the 16-pixel squares where
normal-mapped things are, the processor's shader machine does each step
for 64 pixels of a row at once (3 times faster, same pictures), and the
GPU shader runs the normal shading by its own path (the normals scene 63 s
to 9 s on lavapipe), and the emulator's check shades the normals scene on
its last frame only; the top-down example (now lit with normal maps) was
2 steps from OpenGL ES in 14 pixels, so it is judged like the other lit
scenes; and the launcher check's "the network game did not play" was the
game playing 243 ticks where the check wanted exactly 240 (a slow runner
catches up), so it now accepts 240 or more. Work-branch runs 48601543243,
48613586672 and 48621004916 found those; run 48629322878 passed all 15
jobs (the Android emulator job was re-run: the emulated phone turned while
the app started and Android closed it), and the main run 48639349516 (iOS re-run: cancelled while waiting for a computer) passed
all 15 jobs and released v0.46.0.

## Milestone 47a: Fonts at any size (**Done**)

The first part of Milestone 47 (fonts): normal font files become outline
fonts that the engine draws itself, at any size, sharp on every screen
([ADR 0072](docs/adr/0072-outline-fonts.md); guide:
[text.md](docs/text.md#outline-fonts)). Bitmap fonts and the pixel font
are unchanged.

- [x] **Outline fonts** (`*.pxfont`, a font asset): the letters' shapes,
      advances and kerning in the engine's own small format, made from a
      TTF/OTF on the creator's computer (cubic curves split into
      quadratic ones; kerning from the font's GPOS pair positioning or
      kern table, for Latin, Greek and Cyrillic). A strict decoder reads it
      on players' devices (no player parses a TTF/OTF); publishing refuses
      a broken one.
- [x] **The engine draws the letters**: its own rasteriser (exact area
      coverage, the same pixels on every device), letters drawn when first
      needed into a growing picture per font, size and detail; smooth fonts
      at the screen's pixels (sharp on a phone at 3x), pixel-art outline
      fonts by a threshold with whole-pixel advances. Unused sizes are let
      go. Log "Outline fonts: letters drawn by the engine, ..." (both phone
      picture checks read it).
- [x] **`Text.size`** (game pixels; 0 = the font's own), set from
      scripts and tweened; protocol 18 replicates it.
- [x] **The engine's own words** (M34 note): `settings.display.uiFont`
      draws the objective line, control hints, "LEVEL COMPLETE!", the
      player count and the touch buttons' labels in the game's font.
- [x] **Studio**: Import Font offers Outline font (size, pixel art,
      kerning) or Bitmap font; Project Settings "Font of the engine's
      words"; `.pxfont` files import; the asset tooltip. Smoke test:
      imports Inter as an outline font and opens the window.
      `px-headless --import-font FONT --output X.pxfont` does the same.
- [x] **Test games and checks**: the HD platformer uses Inter as an
      outline font (its texts and the engine's words);
      `tests/data/fonts` (Inter at many sizes, a growing text, kerning,
      Swedish and Russian letters, a pixel-art outline font, screen text,
      the objective) is a picture check (`gpu_pictures_fonts`, ctest now
      **48**) and the 14th scene of both phone picture checks.
- [x] Tests: `test_outline_fonts.cpp` (the format and its decoder against
      cut and damaged files, the rasteriser, the atlas, the import against
      stb_truetype's own drawing, the font cache's sizes and letting go).
- [x] Guide, ADR 0072, the project format, the component reference.

Verified: all 48 tests (`ctest`), ASan+UBSan (all 48) and the Windows
build with MinGW. Under Xvfb with real input, in Studio on a copy of the
platformer: importing Inter's TTF showed the Import Font window (Outline
font; pixel art ticked for a pixel game), Make Font made "Inter SemiBold"
(683 letters, 63200 kerning pairs); giving it to the hint text at size 24
drew sharp pixel-art Inter with kerning in the Scene view and in Play;
Project Settings "Font of the engine's words" with Apply and Save wrote
`uiFont`. The player (with a finger) then drew the objective and the hint
in Inter; the JUMP button's label was unreadable at first (a pixel-art
font at 5 game pixels), so touch labels with a pixel-art font are now drawn
at the screen's pixels, and it read well; tapping JUMP jumped; the pause
menu kept the engine's pixel font. Work-branch run 48639826875 passed all
15 jobs (macOS and iOS were re-run: GitHub cancelled them while they
waited for a computer, before any step), and the main run 48650841190 (macOS re-run: the
same) passed all 15 jobs and released v0.47.0.

## Milestone 47b: Joined letters and right-to-left (**Done**)

Arabic and Hebrew texts read right to left, with numbers and other words in
their own order; Arabic letters join; marks sit on their letters; the
font's ligatures and kerning work in every script. The font's own rules
are compiled into the outline font by Studio and applied by the engine,
the way HarfBuzz applies them. Decisions in
[ADR 0073](docs/adr/0073-joined-letters-and-right-to-left.md); the guide is
[docs/text.md](docs/text.md#right-to-left-and-joined-letters). Milestone 47
is now in four parts: 47c Indic and South-East Asian scripts, 47d Chinese,
Japanese and Korean.

- [x] `engine/text`: Unicode 15.1 character data (generated from ICU's
      `ppucd.txt`), the bidirectional algorithm (all of Unicode's 91 707 +
      770 241 test cases pass; samples in the unit tests), normalization,
      scripts, mirroring, Arabic joining.
- [x] The shaper: clusters, marks, mirroring, Arabic joining stages,
      GSUB and GPOS of every kind with lookup flags, mark filtering,
      joiners, ligature components, mark attachment and fallbacks, as
      HarfBuzz 8.3 does; limits for hostile fonts; a cache of shaped
      paragraphs.
- [x] Outline font format 2: letters by number, character map, GDEF kinds,
      compiled rules per script and feature; strict decoder; version 1
      still read; `fontbake` reads GSUB/GPOS/GDEF (warnings for what it
      cannot read).
- [x] Layout: paragraphs shaped, lines broken between clusters, each line
      in reading order; bitmap fonts get reading order and mirrored
      brackets; left-to-right bitmap texts unchanged.
- [x] `Text.direction` (auto/ltr/rtl), protocol 19.
- [x] Studio: Import Font character sets (with counts, ticked by what the
      font has), the font's rules switch, the asset tooltip's rules and
      scripts, smoke test; `px-headless --characters all --no-shaping
      --no-kerning --shape TEXT --direction`.
- [x] Tests: `tests/test_shaping.cpp` (1 198 texts shaped by HarfBuzz in
      `tests/data/shaping`, made by `tools/text/make_shaping_cases.py`;
      joining, lam-alef, marks, paragraphs, scripts, damaged and circular
      fonts, long random texts, layout of bitmap and outline fonts in both
      directions, format 2 and version 1 files cut at every length);
      `tests/test_text.cpp` (Unicode data, bidi); `test_outline_fonts.cpp`
      updated.
- [x] Fonts picture check scene: Noto Sans Arabic and Hebrew (vendored,
      OFL), a wrapped Arabic sentence, a number inside Arabic; the top-down
      example has a pixel-art Arabic welcome sign.
- [x] Docs: text.md "Right-to-left and joined letters", project-format.md
      (format 2), multiplayer.md (protocol 19), dependencies.md (Noto,
      Unicode data), ADR 0073.

Verified: all 48 tests (`ctest`), ASan+UBSan (all 48) and the Windows
build with MinGW. Shaping was compared with HarfBuzz 8.3 on random texts:
Noto Sans Arabic (hinted and unhinted), Noto Naskh Arabic and Noto Sans
Hebrew 2000 of 2000 the same each, DejaVu Sans 3000 of 3000; Inter differs
only where it has no letter for a mark (shown hidden here, a dotted box
there). Under Xvfb the fonts scene showed joined Arabic with its marks,
pointed Hebrew, the wrapped Arabic sentence aligned right and the number
in its place inside Arabic (also at 40 pixels); the top-down example's
pixel-art Arabic sign read well. In Studio on a copy of the fonts scene,
the Scene view drew both scripts, the Explorer's search found the Arabic
texts and the Properties showed Direction (auto). Studio's own text boxes
show Arabic and Hebrew letters as "?" (its interface font is Latin only).
Work-branch run 49312809874 passed all 15 jobs after a fix to the sandbox
test (it bound a fixed port that another test can hold; Linux GCC failed
on it in run 49310006313) and an iOS re-run (the iPhone turned upright
while the launcher still had the sideways safe area, so the account page
was too narrow; then GitHub cancelled two re-runs before any step); the
main run 49335440986 (iOS re-run: cancelled before any step) passed all
15 jobs and released v0.47.1.

## Milestone 47c: Indic and South-East Asian scripts (**Done**)

Hindi and the other languages of India, Sinhala, Thai, Lao, Khmer, Burmese,
Balinese and the other scripts of the Universal Shaping Engine: letters
combine into clusters and are drawn where they belong (a vowel sign before
its consonant, the reph above, consonants under others), as HarfBuzz 8.3
does. Decisions in
[ADR 0074](docs/adr/0074-indic-and-south-east-asian-scripts.md); the guide is
[docs/text.md](docs/text.md#indic-and-south-east-asian-scripts).

- [x] Unicode data: Indic syllabic and positional categories (UCD 15.1) and
      Microsoft's USE additions (`ms-use` from HarfBuzz 8.3, pinned) in
      `tools/generate_unicode_tables.py`, turned into HarfBuzz's Indic,
      Khmer, Myanmar and USE categories; vowel constraints.
- [x] Syllables: HarfBuzz's four Ragel grammars kept as text and turned
      into state machines (`engine/text/src/Syllables.cpp`); broken
      syllables get a dotted circle.
- [x] The planner: GSUB pauses with callbacks, per-syllable features,
      manual joiners, "would substitute", three ways of zeroing marks;
      HarfBuzz's fast path for big contextual rule sets copied (it changes
      results with a ZWJ).
- [x] The shapers: Indic (all its scripts' configs, old and new
      specifications, initial and final reordering), Khmer, Myanmar,
      Thai/Lao (SARA AM, the private-use fallback for old fonts) and the
      Universal Shaping Engine (including its Arabic-joining scripts).
- [x] Importer: these scripts' features kept; a feature named twice counts
      its first record; a `dflt` language when a script has no default.
- [x] Fonts: Noto Sans Devanagari, Bengali, Gurmukhi, Gujarati, Oriya,
      Tamil, Telugu, Kannada, Malayalam, Sinhala, Thai, Lao, Khmer,
      Myanmar and Balinese vendored (unhinted, OFL, hashes in
      `third_party/fonts/noto/README.md`).
- [x] Studio: the Import Font window offers each writing system (outline
      fonts only; sets a font lacks fold away), smoke test checks them.
- [x] Tests: `tests/test_shaping.cpp`: 15 x 400 texts shaped by HarfBuzz
      (`tools/text/make_shaping_cases.py`), categories and syllables,
      letters that move (कि, र्क, the dotted circle, ក្រ, ကြ, ဉ‍န, กำ,
      ශ්‍රී), the Thai private-use fallback, fonts imported with only
      their writing system shaping the same.
- [x] Fonts picture check scene: Devanagari, Thai, Khmer and Sinhala lines;
      the top-down example's welcome sign has a pixel-art Hindi line.
- [x] Docs: text.md "Indic and South-East Asian scripts", ADR 0074,
      dependencies.md.

Verified: all 48 tests (`ctest`), ASan+UBSan (all 48) and the Windows
build with MinGW. Shaping was compared with HarfBuzz 8.3 on 20 000 random
texts in each of Devanagari, Bengali, Gurmukhi, Gujarati, Oriya, Tamil,
Telugu, Kannada, Malayalam, Sinhala, Khmer, Myanmar, Balinese, Javanese,
Thai and Lao (Noto Sans fonts): no difference in letters, places or
clusters; Arabic (Noto Sans and Naskh) and Hebrew stayed the same as
HarfBuzz. Under Xvfb the fonts scene showed Devanagari with its reph and
joined consonants, Thai tone marks over vowels, a Khmer subscript and
Sinhala's joined shri; the top-down example's Hindi and Arabic signs read
well while the hero walked with the arrow keys; in Studio (a copy of the
example) the Scene view drew the Hindi sign, the Import Font window ticked
Devanagari for Noto Sans Devanagari and Thai for Noto Sans Thai, folded
the writing systems the font lacks at the end, greyed Thai out for a
bitmap font, and made the Thai outline font (123 letters, 19 rules).
Work-branch run 49424919138 passed all 15 jobs (the iOS job was cancelled
by GitHub before any step and passed on its re-run); the main run
49434932068 passed all 15 jobs and released v0.47.2.

## Milestone 47d: Chinese, Japanese and Korean (**Done**)

Chinese, Japanese and Korean from fonts with tens of thousands of letters,
fallback fonts for letters a text's font lacks, and lines broken where
each language allows: the last part of Milestone 47. Decisions in
[ADR 0075](docs/adr/0075-chinese-japanese-korean.md); the guide is
[docs/text.md](docs/text.md#chinese-japanese-and-korean).

- [x] `.pxfont` version 3: outlines packed (2-bit step kinds, points as
      zigzag differences in 1-3 bytes), checked strictly when read and
      unpacked one letter at a time when first drawn; versions 1 and 2
      still read. Noto Sans SC as a whole: 10.5 MB instead of 17.9 MB.
- [x] Importer: kerning class matrices cut down to the classes of the kept
      letters (a sign's 8 Chinese letters: 161 KB before, 2.3 KB now);
      Chinese, Japanese and Korean character sets from the national
      standards (GB 2312, Big5, JIS X 0208, KS X 1001, all Hangul, all
      ideographs, kana, punctuation; `tools/text/make_cjk_sets.py`).
- [x] Atlases let go of letters: a full 4096 x 4096 picture starts again
      (once a scene) with the letters in use; old textures freed two
      scenes later.
- [x] Fallback fonts: `settings.display.fallbackFonts` (at most 8 outline
      fonts); the shaper picks a font for each letter and shapes each
      font's part; layout on the text's baseline; also for the built-in
      and bitmap fonts, the engine's words and the chat; log "Fallback
      fonts: ..." (both phone picture checks read it).
- [x] Unicode line breaking (UAX #14, Unicode 15.1, all 10 274 of its
      tests) in `engine/text`, used by every text layout.
- [x] Studio: Project Settings "Fonts for other writing systems"; Import
      Font offers the CJK sets (the whole ones never ticked by themselves)
      and "Characters the game's texts and scripts use"; Studio's own text
      boxes draw letters its fonts lack from the computer's fonts (the
      old "?" known issue); smoke test checks the sets.
- [x] Fonts: Noto Sans SC and KR (OFL) vendored.
- [x] Fonts picture check scene: a line in Inter with Chinese, Japanese
      and Korean from fallback fonts and a wrapped Chinese sentence; the
      top-down example's welcome sign says 欢迎 ようこそ 환영 in pixel-art
      Noto Sans SC with Korean from a fallback font.
- [x] Tests: v3 round trip and damaged packed outlines, the v2 example font
      re-saved as v3 with the same letters, atlas restarts, fallback fonts
      (outline, built-in, wrapping), the project setting, CJK imports and
      kerning cut down, line breaking (Unicode's tests and CJK cases).
- [x] Docs: text.md "Chinese, Japanese and Korean", "Fallback fonts",
      "Where lines break"; project-format.md; ADR 0075.

Verified: all 48 tests (`ctest`), ASan+UBSan (all 48) and the Windows
build with MinGW passed here; the full Unicode LineBreakTest (10 274 cases)
passes. Real input under Xvfb: Studio drew the top-down sign "欢迎 ようこそ
환영" with Korean from the fallback font, its Properties text box showed the
same words from the computer's fonts, and Project Settings added and
reordered fallback fonts; the player showed the sign and logged "Fallback
fonts: ... from 1 other font" while the hero walked. The fonts scene's CJK
line and wrapped Chinese box were looked at in screenshots. Typing CJK in
the chat was not tried. CI: branch run 49821620618 (14 jobs passed; iOS
cancelled twice by GitHub with no runner, no steps) and main run
49831364442: all 15 jobs green (macOS and iOS re-run after GitHub cancelled
them before any step); release v0.47.3 made.

## Milestone 48a: Rich text (**Done**)

Words in colours, bold, slanted, underlined and struck through, and the
game's pictures inside texts: the first part of Milestone 48 (the second,
48b, adds wave, shake and typing out). Decisions in
[ADR 0076](docs/adr/0076-rich-text.md); the guide is
[docs/text.md](docs/text.md#rich-text).

- [x] `Text.richText` (written only when on; protocol 20): tags `[b]`,
      `[i]`, `[u]`, `[s]`, `[color=NAME|#rgb|#rrggbb|#rrggbbaa]`,
      `[icon=NAME size= tile= rect=]`, `[[`; read by `engine/text`
      (`parseRichText`), never failing (what is not a tag is shown).
- [x] Layout: the paragraph shaped whole, a style per letter (an Arabic
      word coloured in its middle stays joined); bold and slanted letters
      of smooth outline fonts drawn by the engine from thickened and
      leaned outlines, in the same pictures as the font's letters; pixel
      art bold and slant for bitmap, built-in and pixel-art fonts; lines
      under and through words; pictures (a picture, part of one, a
      tileset's tile; a checkerboard and a warning for a missing one)
      sitting in the line; own colours keep the text's transparency;
      shadows cover all of it.
- [x] Log "Rich text: words in colours, bold, ..." (both phone picture
      checks read it).
- [x] Scripts: `RichText.escape(text)` (a player's words shown as typed)
      and `RichText.plain(text)` (the words without tags).
- [x] Studio: under a Text with Rich Text on, B, I, U, S, Colour and
      Picture buttons put tags around the selected words or at the
      cursor; a warning for pictures the game lacks; "Read the Tags" for
      plain texts with tags (`engine/editor` `RichTextEditing.hpp`); smoke
      test step.
- [x] Example: the top-down garden's sign shows a gem picture, "5 gems"
      in bold colour, the key picture, an underlined "opens" and the lock
      block picture.
- [x] Picture checks: `tests/data/rich-text` (`gpu_pictures_rich-text`,
      ctest now 49): every tag in Inter, Press Start 2P (pixel art) and
      the built-in font, pictures, a wrapped box, a coloured part of an
      Arabic word, a screen text: the GPU and classic renderers draw it
      the same, every pixel; 15th scene of both phone picture checks.
- [x] Tests: the tag reader, layouts (styles, bold and slanted letters of
      outline fonts, lines, pictures, taller lines), drawing (colours and
      transparency), the script helpers, Studio's tag editing, protocol 20.
- [x] Docs: text.md "Rich text", project-format.md, the scripting
      reference, ADR 0076.
- [x] Also fixed: the launcher's layout check on phones judged a page
      while the phone was still turning (the iOS check failed twice on an
      upright page with the sideways safe area); a test frame now counts
      only once the screen has kept its shape for a second.

Verified: all 49 tests pass (the new `gpu_pictures_rich-text`: start,
route, phone and small shots the same in both renderers, every pixel, on
lavapipe), also under ASan+UBSan (49/49); the Windows build (MinGW)
compiles. Real input under Xvfb: in Studio, a selected word turned bold
with the B button and back with Undo; the Picture popup put a tileset's
tile 2 into the line, the Colour popup put colour tags in, Ctrl+Z took
both back; the button row now flows onto a second line in a narrow panel
(its "(?)" was cut off). The player drew the top-down sign (gem, bold
cyan "5 gems", key, underlined "opens", lock) and logged the rich-text
line. The launcher's phone check (80 pages) passes; a launcher resized
mid-check under Xvfb waited a second and judged the new shape. CI: the
first branch run 49983777333 was 14/15 (iOS: the launcher's account page
judged while turning, fixed above); branch run 49988462974 and main run
49992682001 (release v0.48.0) were 15/15. The iOS run had no turn this
time, so the waiting was not exercised there.

## Milestone 48b: Text effects (**Done**)

Letters that wave or shake, and texts that type out letter by letter with
pauses, speeds and a typing sound: the second part of Milestone 48, on
48a's tags. Decisions in [ADR 0077](docs/adr/0077-text-effects.md); the
guide is [docs/text.md](docs/text.md#text-effects) and
[docs/text.md](docs/text.md#typing-out).

- [x] Tags (with Rich Text on): `[wave]`, `[shake]` (an optional height,
      `[wave=6]`, and `speed=`), `[speed=N]` (typing N times as fast) and
      `[pause]` / `[pause=N]` (wait before the next letter); wrong ones are
      shown as written.
- [x] The text is laid out whole first; letters, lines and pictures are
      moved or hidden where they are drawn (each placed letter knows its
      place in reading order and its effect), so a typing text never
      jumps to the next line and right-to-left texts type from the right.
      Waves are a sine of the effects clock and the letter's place, shakes
      a hash of the letter and the time step: exact and the same in both
      renderers and on every device; pixel art moves by whole texels.
- [x] Typing out: `Text.typingSpeed` (letters a second; written only when
      set) and a replicated start time (`typingStart`, protocol 21): a new
      or spawned text starts at the end of its tick, new words restart it;
      the timeline counts spaces, pauses and speeds; a late-joining player
      sees the same letters.
- [x] The typing sound (`Text.typingSound`) made on each device from what
      it shows (never sent): at most 20 a second per text, none for
      spaces, none when skipped.
- [x] Moving texts are drawn every frame (the frame recorder sees them
      change); log "Text effects: letters that wave, shake or type out,
      ..." (both phone picture checks read it in the rich-text and
      top-down scenes).
- [x] Scripts: `entity:skipTyping()`, `entity:restartTyping()`,
      `entity:isTyping()` (client scripts may skip their own texts).
- [x] Studio: Wave, Shake, Pause and Slow buttons under a rich Text;
      "Preview Typing" / "Type Again" and "Show Whole" play typing in the
      Scene view without starting the game; Typing Speed and Typing Sound
      in the Inspector; smoke test step.
- [x] Example: the top-down garden's sign types out with a typing sound
      (`sounds/typing.wav`, made by `tools/examples/make_sounds.py`), waits
      after the first line, slows down for "..." and waves "5 gems".
- [x] Picture checks: the rich-text scene got waving and shaking lines in
      the built-in font and Inter, and a typing box; the GPU and classic
      renderers draw them the same, every pixel, mid-wave and mid-typing.
- [x] Tests: the tag reader, the typing timeline, layouts (reading order,
      effects, lines cut per word), offsets, drawing, typing in a game
      (start, restart on new words, skip, scripts, sounds), protocol 21.
- [x] Docs: text.md "Text effects" and "Typing out", project-format.md,
      scripting.md and the scripting reference, ADR 0077.

Verified: all 49 tests pass (the `gpu_pictures_rich-text` scene now with
waving, shaking and typing lines: the same in both renderers, every pixel,
on lavapipe), also under ASan+UBSan (49/49); the Windows build (MinGW)
compiles. Real input under Xvfb: the player typed the top-down sign out
(frame 40: the gem and a waving "5 gems" only; frame 200: the whole
sign) and logged the typing and text-effects lines. In Studio, the Garden
Sign's Inspector showed Typing Sound "Typing" and the new buttons;
"Preview Typing" typed the sign out in the Scene view (the gem and "5" at
0.35 s, all of it at 3 s); Shake with no words selected put
`[shake][/shake]` at the cursor, Undo took it away and Redo put it back;
with the lock picture's tag selected by the keyboard, Wave wrapped it in
`[wave]...[/wave]` and the picture moved. The typing sound was played only
through the dummy audio driver (not heard). CI: branch run 50018504810 and
main run 50024684187 (release v0.48.1) were 15/15.

## Milestone 49a: (W) Groups: members, roles and a page (**Done**)

Players and makers form groups on the website: a clan, a studio, a club
([ADR 0078](docs/adr/0078-groups.md); guide:
[website.md](docs/website.md#groups)). Milestone 49 is split in two (rule
6): 49a is the groups themselves; 49b gives them games, Studio and scripts.
The database moves to version 11 by itself.

- [x] **Groups**: start one (a name of 3 to 40 characters, unique; what it
      is; an emblem; who can join), own up to 5 and be in up to 100; the
      Groups page lists yours (with your role) and all groups (biggest or
      newest, searchable); search at the top has a Groups place.
- [x] **Ranked roles**: Owner (255), Admin (200) and Member (1) to start;
      the owner renames them, adds up to 20 (a rank from 1 to 254) and
      chooses what each may do: post the shout, accept people, manage
      members (roles, remove, ban), change the page, read the log. People
      manage only those whose rank is below theirs; new members get the
      lowest role; deleting a role moves its members down; handing the
      group over keeps the old owner just below.
- [x] **The page**: banner, emblem, description, owner, members, your role,
      Join / Ask to join / Leave / Make it my main group / Edit / Report;
      tabs About, Members (by role, a role filter, find by name, 100 a
      page, a menu per member), Requests (with a count), Roles and Log.
- [x] **The shout**: one line from the group, on its page and on members'
      home pages ("From your groups", the newest 3 of 30 days), links work.
- [x] **Requests, bans and the log**: open, approval or closed; bans keep
      people out until unbanned; the log keeps the newest 2000 entries,
      read as sentences ("Owner gave Kind the role Captain").
- [x] **People's pages**: a main group under the name with the role, a
      Groups list and count; Settings: the main group and whether to show
      all groups.
- [x] **Notifications** when a group lets you in, gives you a role or makes
      you its owner; **reports** about groups on the Moderation page (Hide
      the group, Show again); deleted accounts leave their groups, and a
      group they owned goes to the highest-ranked member.
- [x] **The example**: a new website starts the group "Project Pixel
      Makers" with a shout and a Tester role, the examples account's main
      group.
- [x] **On phones**: everything 44 points to tap, checked on four phones;
      a group's buttons get a row of their own; in lists, a name keeps
      its width and the tags or buttons move below it; a **…** menu near the
      bottom of the screen opens upwards (or the page moves a little) and
      the search's places list (now five) scrolls, so nothing is under the
      home bar, also with the phone held sideways.
- [x] Tests: `tests/test_groups.cpp` (starting, joining, requests, roles and
      ranks, bans, the shout, handing over, limits, main groups, who sees
      someone's groups, search, the log's pages, reports, hiding, deleted
      accounts), the example group in `test_website.cpp`; the browser test
      starts a group, accepts a request, adds a Captain role and gives it,
      reads the shout and the log, sets a main group, searches groups and
      reports one; the phone check opens the groups pages, every tab, a
      member's menu, the editor and types a shout and a new group with the
      keyboard up on four phones.
- [x] Guide with a screenshot, ADR 0078; the HTTP API and account data in
      the docs.

Verified: all 49 tests pass (the unit tests with the four new groups
cases and the example group), also under ASan+UBSan (49/49); the Windows
build (MinGW) compiles. In the browser test (desktop and phone sizes) the
Owner started "Speed Runners", Kind asked to join and was let in from the
Requests tab, a Captain role (rank 100, shout and accept) was added and
given through Kind's menu, Kind's shout with a game link showed on the
group and on the Owner's home page, the Log tab read five sentences, Kind
made it the main group (chip, list and "1 group" on Kind's page), the
Groups page and the search's Groups place found the groups, and a report
was dismissed on the Moderation page; the screenshots were looked at. The
phone check first found a member's menu and the fifth search place under
the iPhone 14 Pro's home bar (fixed: a menu opens upwards or the page
moves, the search list scrolls; held sideways the upward menu first went
under the header, fixed by moving the page) and a cramped group header
(its buttons now get a row of their own); then 306 pages and views on four
phones passed. CI's phone check (a newer Chromium) found group names
squeezed to 43 pixels on the 320-point phone in branch run 50058258440
(fixed in 0.49.0 before the release: a name keeps 9rem, tags and buttons
move below). Not tried on a real phone. CI: branch run 50063571333 and
main run 50071885146 (release v0.49.0) were 15/15.

## Milestone 49b: (W) Groups for creators and in games (**Done**)

A group owns games that its makers publish from Studio, and scripts know a
player's groups ([ADR 0079](docs/adr/0079-group-games.md); guides:
[website.md](docs/website.md#games-of-a-group),
[scripting.md](docs/scripting.md#groups),
[studio.md](docs/studio.md#publishing-for-a-group)). The second part of
Milestone 49 (ADR 0078). The database moves to version 12 by itself.

- [x] **Games of a group** (`games.group_id`): owned by the group's owner,
      so what they earn goes to the group's owner (no group funds); handing
      a group over or a deleted owner's group passing on hands its games
      over; deleting a group leaves them with its owner; a group can have
      as many games as a person.
- [x] **The "games" permission** (the sixth, 32): a role with it creates
      the group's games and publishes, edits, prices and manages them;
      Admin roles get it (also old ones, when the database is upgraded).
- [x] **Moving games**: a game's owner gives it to a group they may make
      games for; only the group's owner takes it out; the log says so.
- [x] **"by GROUP"**: game cards, game pages (a link to the group) and
      charts on the website, the launcher's cards and game page, Studio's
      My Games; the group page's **Games** tab; Edit shows who gets the
      earnings and (for the owner) a Group choice.
- [x] **Studio**: Publish window **Publish as** (you or a group where you
      may make games), My Games lists your groups' games, Edit > Group;
      Project Settings **Groups When Testing** (`testGroups` in
      project.json: up to 10 groups with a role and a rank).
- [x] **Scripts**: `Groups.of`, `Groups.isIn`, `Groups.rankIn`,
      `Groups.roleIn` (authority only). Online, the game server gets each
      player's groups from the platform with their saved data (a player
      who hides their groups shows only the main group and the game's
      group); playing alone, in Studio or on a server without a platform,
      the test groups.
- [x] **The launcher**: "Your groups" on the You page (main group, role,
      members, where you make games), "by GROUP" on games.
- [x] **The example**: the top-down example belongs to the example group
      "Project Pixel Makers" on a new website; its **Makers Welcome**
      script greets the group's members by their role ("Welcome, Tester
      of Project Pixel Makers!") and Testers hear a line more.
- [x] Tests: `tests/test_groups.cpp` (games of a group: the permission,
      making, publishing, editing, listing, moving in and out, handing
      over, inheriting, deleting the group; an online game with a real
      game server greeting a Tester and not a stranger),
      `test_multiplayer.cpp` (Groups in scripts, alone and with players),
      `test_project.cpp` (test groups read, checked and written back), the
      example group's game in `test_website.cpp`; the browser test opens
      the example group's Games tab and the game "by Project Pixel
      Makers"; the phone check opens the Games tab on four phones; the
      launcher check gives a game to a group and checks every launcher
      page on phones.

- [x] Test runs (`--frames`) time the chat by frames (60 a second), so a
      picture with a chat line does not depend on the computer's speed (the
      example's welcome made ASan's top-down picture check differ).

Verified: all 49 tests pass, also under ASan+UBSan (the top-down picture
check first differed there: the welcome had faded in one picture only;
fixed by the chat's frame clock, then 49/49); the Windows build (MinGW)
compiles. With a real game server, the platform gave a Tester's groups to
the top-down example, whose script greeted them ("Welcome, Tester of
Garden Club!" and the Testers' line) and said nothing to a player in no
group. The browser test opened the example group's Games tab, the game
"by Project Pixel Makers" (the link to the group) and its Edit form ("the
owner gets" the earnings); it first found administrators counted as every
game's maker, so paid games looked bought (fixed: administrators still
buy). The phone check passed 312 pages and views on four phones (with the
Games tab). The launcher check gave Coin Run to ana's group: the game page
says "by Hill Runners" and the You page lists "Hill Runners (your main
group), Owner, 2 members, you make its games"; every launcher page passed
on the phone shapes. In Studio under Xvfb, Project Settings showed the
Groups When Testing table and Play printed both welcome lines in Output;
px-player showed them in the chat. Against a local platform, Studio's
Publish window (real clicks under Xvfb) published the top-down copy as
"Garden Club (Owner)" and the platform listed it among that group's games.
Not tried: the Edit window's Group choice with real clicks, a real phone.
CI: branch run 50148226726 passed all 15 jobs; main run 50154266431 passed
all 15 (macOS was cancelled before it started, with no runner, and passed
when re-run) and released v0.49.1.

## Milestone 50: Real physics: bodies and shapes (**Done**)

Things that fall, slide, roll, tip over, stack and bounce like real ones,
worked out by Box2D 3.2, and colliders of every shape for everything
([ADR 0080](docs/adr/0080-rigid-bodies-with-box2d.md); guide:
[physics.md](docs/physics.md)). Older games keep the bodies they had (the
scene format moves to version 6 by itself).

- [x] **A proven library**: Box2D 3.2.0 (MIT, C), vendored unchanged and
      pinned (`tools/update_box2d.py`), behind `physics::RigidWorld`; built
      so that every compiler, processor and browser gets the same numbers.
- [x] **Shapes**: Circle, Capsule and Polygon Colliders (3 to 64 corners,
      also bent inwards) beside the Box Collider; all turn with their thing
      (or stay **Upright**); several shapes, also on children, make one
      body. Triggers, `Physics.raycast` and `Physics.overlap` go by the true
      shapes.
- [x] **Bodies**: `PhysicsBody` things turn, roll, tip over, stack and lean
      on each other; friction, **rolling friction**, bounce, drag, mass, a
      highest speed and a **Turns** switch; made of tiles or shapes, the
      ground has no seams to trip over; crates fall into holes of their own
      width; what lies still is exactly still (pixel art stays sharp).
- [x] **Characters** of every shape walk up slopes to 50 degrees, stand on
      bodies and go along (also when they turn), push them, weigh on them
      (seesaws) and bump them from below. A box among boxes and tiles moves
      digit for digit as before.
- [x] **Scripts**: `entity.velocity` and `entity.onGround` of bodies,
      `entity.spin`, `entity:applyImpulse(impulse, at)` (a push beside the
      middle spins).
- [x] **Multiplayer**: the new shapes and fields are sent (protocol 22);
      a player's device predicts its character among every shape.
- [x] **Studio**: *Fit to Picture* (a size, or the picture's outline for a
      polygon) and a list of corners in Properties, outlines of every shape
      in the Scene view, picking and selection boxes that follow turned
      things, the *Physics* button, a **Physics** category in the Toolbox
      (Pushable Crate and Block, Loose Crate, Ball, Barrel, Boulder, Plank,
      Log), a Ramp and a Hill. Two things of the same name in the Toolbox are
      no longer taken for one (Studio's smoke test now looks for that in
      every window).
- [x] **Examples**: the template *Crate Climb* (a boulder into towers of
      crates, a ball over a hill); the platformer example's ball and crates;
      the test games: the shooter's tank collider turns, barrels and crates
      that bullets push, the puzzle's ball rolls and its crates tumble, the
      HD platformer's saw is round.
- [x] **Speed**: a level of 10,000 blocks costs what it did (1.5 ms a tick),
      a heap of 200 crates 0.12 ms, the unit tests' big world 0.5 ms (0.4
      before).
- [x] **Mistakes that only Windows sees** now say where: its debug builds
      print the message and the functions that led there instead of opening a
      box that nobody clicks away in CI, and Studio's smoke test ends itself
      when it hangs (`px/core/Crash.hpp`).
- [x] **Studio no longer ends itself**: a robot that pressed, dragged and
      typed at random in Studio found older mistakes, fixed now: *Edit Tile
      Properties* read a tileset that was gone; *Delete* and *Duplicate* in
      Properties with several things selected, and pasting a text that starts
      like a huge number (`2e723`), ended Studio (its smoke test presses
      these buttons now). The same mistake waited in game servers: half a
      letter in a chat report or in a player's saved data would have ended
      the server for everyone.
- [x] **What Studio lets you make, it can save**: a level that would not
      load again is not saved, and older versions let one be made by a radius
      or a mass of 0, a glow's threshold or a particle's lifetime pulled all
      the way to its limit, a new animation (it had no frames; now it starts
      with the sprite's picture), a component added to a layer, a team or an
      effect or taken from it, and a group made among them. Now a field keeps
      to its limits, and a button that cannot do it says why; a test tries
      every component on everything in the game tree.
- [x] Tests: `test_shapes.cpp`, `test_mover.cpp`, `test_rigid_world.cpp` (with
      a fingerprint of 80 tumbling things that every CI platform must
      match), `test_colliders.cpp`, `test_scene_physics.cpp`,
      `test_collider_fit.cpp`, and new cases for the scene format, the
      network, scripts, Studio's editing and picking.

Verified: all 49 tests pass, also under ASan+UBSan (584 unit tests among
them); the Windows build (MinGW) compiles. The eighty tumbling things of the
fingerprint test end in the same places to the last digit with GCC, Clang
and MSVC, on x86 and ARM and in WebAssembly. Played with real keys
under Xvfb: Crate Climb (crates pushed and climbed, over the bridge, the
boulder into the towers), also in a phone's shape with a finger, and the
four test games' routes. In Studio, with real clicks: a boulder from the
Toolbox put into a level, played (it falls, rolls and lies still) and
stopped; a radius typed as 0 became the smallest there is and the level was
saved. Over a simulated network the shooter and the puzzle were finished
with 16 of 16 seeds (about 83 and 42 corrections: pushed bodies are not
predicted yet, Milestone 56). Speed (Release, a tick): the unit tests' big
world 0.48 ms (0.41 before), a heap of 200 crates 0.12 ms, 10,000 blocks
1.5 ms; on CI's low-end phone a frame's work is 0.3 to 0.5 ms on average
(95% within 1.2 ms) and the app takes 134 to 145 MiB. Lists that move with
every thing added and the random robot (about 30,000 presses, clicks and
drags in the six games) found no memory error in the end. CI found three
mistakes that only show elsewhere (a list MSVC cannot copy, an asset entry
the smoke test kept, a member Clang calls unused). Not tried: a real phone.
CI: branch runs 51694795784 and 51701222136 passed all 15 jobs; main run
51710283721 passed all 15 and released v0.50.0 (the iPhone job of the second
branch run and both Apple jobs of the main run were cancelled before they
started, with no runner, and passed when re-run).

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
27. (**Done**) **Touch controls: built in**: a virtual joystick, bigger and clearer
    buttons, vibration, game controllers on phones.
28. (**Done**) **Touch controls: your layout**: players move and resize the controls
    (kept per game); creators place their own on-screen buttons in Studio.
29. (**Done**) **Every screen shape**: notches and safe areas, tall and wide phones,
    tablets, portrait or landscape chosen per game.
30. (**Done**) **Screens that scale**: the HUD and menus scale to the screen; Studio
    previews games on phone and tablet screens.
31. (**Done**) **Fast on cheap phones**: frame pacing, lower frame rates when nothing
    moves, battery, memory and download-size budgets, a performance test on
    an emulated low-end phone in CI.
32. (**Done**) **(W) The website on phones**: every page works on a phone screen, with
    signing in and typing.
33. (**Done**) **The launcher on phones**: the launcher on small screens; an Android
    test app the founder installs on his own phone. (The founder has an
    iPhone; a test app on it needs a paid Apple account, which waits until
    launch: nothing that costs money before launch, decided 2026-12-06.)

### Measuring

34. (**Done**) **Test games 1**: a smooth high-resolution platformer and a top-down
    shooter with rotating sprites, as far as the engine allows today; what
    they cannot do yet is written down for the milestones below.
35. (**Done**) **Test games 2**: a physics puzzle and an isometric game, the same way.
    All four become permanent checks, also on phones.

### Drawing

36. (**Done**) **GPU renderer: the core**: sprites, tilemaps, text, particles and
    lighting drawn through SDL3's GPU interface on computers; pixel games
    look exactly the same (compared picture by picture in CI).
37. (**Done**) **GPU renderer: phones and browsers**: the GPU renderer on Android and
    iPhone; the current renderer kept as the fallback for old phones and
    browsers, chosen by itself; picture comparisons on emulated phones.
38. (**Done**) **High-resolution mode**: a smooth high-resolution mode beside the
    pixel-perfect one; smooth scaling, filtering and mipmaps; sharp on
    high-DPI screens.
    *From the test games (M34):* smooth (linear) tiles pick up a thin line
    from the next tile in the picture; a 1280 x 720 game shrunk to a small
    phone (0.25x) has no mipmaps to shrink it cleanly. (Both done in M38.)
39. (**Done**) **Smooth movement**: positions between pixels, smooth rotation and
    scaling, multiplayer smoothing at that precision.
    *From the test games (M34):* the camera always snaps to whole game
    pixels, so the HD platformer still moves in steps. (M38: in the Smooth
    look the camera and everything drawn snap to whole screen pixels
    instead; M39: drawing between ticks, rotation and scaling, pixel art
    between pixels and multiplayer smoothing done.)
40. (**Done**) **Cameras 2.0**: zoom, rotation, several cameras, shake, follow settings.
    *From the test games (M34):* no zoom per screen size (the HD platformer
    shows its whole 1280 x 720 view even on the smallest phone); no
    look-ahead in the follow.
    *From the test games (M35):* the camera can only stay inside tilemaps:
    the isometric island has none, so its camera shows the sea past the
    edges. (All three done in M40: `worldZoom` per kind of screen,
    `lookAhead`, a camera's own `bounds`.)
41. (**Done**) **Layers and parallax**: drawing layers, parallax backgrounds, draw-order
    control, with Studio tools.
    *From the test games (M34):* the HD platformer's hills, sun and clouds
    are plain sprites in the world: no parallax.
42. (**Done**) **(W) Communities: posts 2.0**: replies, pictures, links that open,
    reactions, mentions.
43. (**Done**) **Shaders**: a small shader language that works on every GPU, materials
    per sprite, blend modes, editing shaders in Studio.
44. (**Done**) **Screen effects**: glow, colour grading, blur, distortion, retro screen,
    several at once, previewed in Studio.
45. (**Done**) **Lighting: soft light and shadows**: soft lights, shadow-casting
    objects, shadows.
    *From M41:* layers the darkness does not cover (a sky or a lit window
    that stays bright when the Atmosphere's Lighting darkens the level):
    today the darkness covers every layer.
46. (**Done**) **Lighting: normal maps and colour**: lighting that follows the shape of
    a drawing, coloured light at high resolution.
47. (**Done**) **Fonts**: normal font files (TTF/OTF) at any size; every writing system
    (letters joined and ordered correctly, right-to-left, Chinese, Japanese,
    Korean).
    *From the test games (M34):* the engine's own words on the screen (the
    objective line, the control hints) are always the small pixel font, next
    to a game's smooth font, and tiny in a 1280 x 720 game on a computer.
    Split in four parts (rule 6; [ADR 0072](docs/adr/0072-outline-fonts.md),
    [ADR 0073](docs/adr/0073-joined-letters-and-right-to-left.md)):
    - 47a. (**Done**) **Fonts at any size**: outline fonts made from TTF/OTF,
      drawn by the engine at any size and sharp on every screen, kerning,
      pixel-art outline fonts, a text's size, the engine's own words in the
      game's font (the M34 note).
    - 47b. (**Done**) **Joined letters and right-to-left**: letters in the order a
      reader expects when right-to-left and left-to-right words mix
      (Arabic, Hebrew), Arabic letters joined, ligatures and marks placed
      by the font's own rules (split again: the writing systems of India
      became 47c, ADR 0073).
    - 47c. (**Done**) **Indic and South-East Asian scripts**: Devanagari, Bengali,
      Tamil and the other writing systems of India, Thai, Lao, Khmer,
      Myanmar and the scripts of the Universal Shaping Engine: syllables,
      letters reordered and their special forms, on 47b's engine.
    - 47d. (**Done**) **Chinese, Japanese and Korean**: fonts with tens of thousands
      of letters drawn as needed, fallback fonts for letters a font lacks,
      lines broken where those languages allow.
48. (**Done**) **Rich text and text effects**: colours, bold and icons inside text;
    wave, shake and typing-out effects. Split in two parts (rule 6;
    [ADR 0076](docs/adr/0076-rich-text.md)):
    - 48a. (**Done**) **Rich text**: colours, bold, slanted, underlined and
      struck-through words and pictures inside texts, written as tags or
      with Studio's buttons.
    - 48b. (**Done**) **Text effects**: wave, shake and typing out (letter by letter,
      with pauses, speeds and a typing sound), on 48a's tags.
49. (**Done**) **(W) Groups**: groups for players and creators, with members, roles and
    a page. Split in two parts (rule 6; [ADR 0078](docs/adr/0078-groups.md)):
    - 49a. (**Done**) **Groups: members, roles and a page**: on the platform
      and the website: ranked roles with what each may do, the shout, join
      requests, bans, the log, main groups on people's pages, search,
      notifications and reports.
    - 49b. (**Done**) **Groups for creators and in games**: games owned by a group,
      published from Studio by members whose role allows it (a "games"
      permission), "by GROUP" on game pages, earnings to the group's owner;
      scripts that read a player's group and role in online games (with a
      test setting in Studio); the launcher shows groups.

### Physics

50. (**Done**) **Real physics: bodies and shapes**: a proven physics library
    (Box2D) with circles, polygons, capsules and slopes; rigid bodies that
    stack, roll and bounce; friction and bounciness.
    *From the test games (M34):* colliders are boxes that never turn: the
    shooter's tank turns but its collider does not.
    *From the test games (M35):* the physics puzzle's ball is a box that
    bounces but never rolls or turns; a body standing on a moving body is
    not carried along. (All done in M50.)
51. **Physics queries and scripts**: triggers, raycasts, shape casts and
    contact events for every shape, in the script API; the existing
    controllers keep working.
    *From Milestone 50:* rays, overlaps and triggers already go by the true
    shapes; there are no shape casts and no contact events (what hit what,
    where and how hard), and in client scripts `Physics.raycast` and
    `Physics.findPath` find nothing.
52. **Physics in Studio**: editing collision shapes, a physics debug view,
    physics materials.
    *From the test games (M35):* no way to see the boxes the physics uses
    while playing.
    *From Milestone 50:* a polygon's corners are typed in Properties, not
    dragged in the Scene view; the level (tiles, solid things) has no
    friction or bounciness of its own (ice, trampolines): only bodies do.
53. **Joints**: hinges, springs, sliders, welds, motors.
    *From the test games (M35):* the puzzle's gates and piston are moved by
    scripts (tweens), not sliders or motors.
54. **Ropes, chains and ragdolls**: ragdoll characters (People Playground,
    Stick Fight).
55. **Physics characters**: platformer and top-down controllers on slopes,
    one-way platforms and moving platforms.
    *From the test games (M34):* in multiplayer, riding a moving platform or
    a spring is not predicted on the player's device: the HD platformer's
    route is corrected about 70 times (the game still plays).
    *From the test games (M35):* physics bodies do not push characters (the
    puzzle's sliding steel block would stop at a player).
    *From Milestone 50:* characters do not climb steps: a loose plank on the
    ground is pushed, not walked onto.
56. **Physics in multiplayer**: rigid bodies sent to players and predicted.
    *From the test games (M35):* standing on and pushing the puzzle's crates
    is corrected on the player's device about 45 times over its route.
    *From Milestone 50:* still so (about 40 times; about 80 in the shooter,
    whose tank now drives around crates and barrels); on players' devices a
    body's `velocity` reads 0.
57. **(W) Messages: instant**: messages arrive at once, with safe limits for
    who may message whom.

### Animation and assets

58. **Sprite sheets**: importing and slicing sheets, packing atlases.
    *From the test games (M34):* the test games' sheets are drawn and packed
    by a Python script; packing should add padding around tiles (see 38).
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
    *From the test games (M34):* a game's HUD has to stay out of the corners
    the engine uses by hand (objective line and Chat top left, pause top
    right): the test games put theirs in the top centre.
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
    *From the test games (M35):* `Physics.findPath` knows square grids,
    not the isometric island's diamonds and heights.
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
    *From the test games (M34):* every bullet and drone in the shooter is a
    full entity with its own script.
93. **Built-in systems: action**: spawners, projectiles, timers the engine
    runs and scripts set up.
    *From the test games (M34):* also **aiming**: scripts cannot read the
    mouse pointer, a gamepad's right stick or a second thumb, so the
    shooter's turret aims itself at the nearest drone.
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
     *From the test games (M35):* the isometric island's scripts sort what
     is drawn in front (Sprite layers from map x + y) and work out heights;
     there is no isometric character controller, so its scripted character
     is not predicted online (it moves when the server's snapshot arrives).
104. **2.5D: isometric tilemaps**: painted in Studio.
     *From the test games (M35):* the island is ~140 separate sprite
     entities written by the generator; nobody can paint it in Studio.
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
     *From the test games (M34):* no limit on one sound playing many times
     at once (the shooter starts about 180 shots in 30 s).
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
     *From M50:* a robot in Studio that presses, drags and types at random
     (each window the same chance, only what a person could reach) found
     eight mistakes in an hour: build it in as a permanent check.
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
