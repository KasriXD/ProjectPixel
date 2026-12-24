# Project Pixel

> **Project Pixel** is a working title. In code, files and executables the
> project uses the neutral prefix `px`; the user-facing name is a single CMake
> variable (`PX_PRODUCT_NAME`). See [ADR 0001](docs/adr/0001-language-build-and-naming.md).

A 2D user-generated game platform: an engine, a creator studio and an online
platform where anyone can make, publish and play 2D games. The long-term
vision is in [PROJECT_VISION.md](PROJECT_VISION.md).

![Studio editing a game made from the Dark Dungeon template: the tabbed toolbar, the Toolbox, Explorer, Properties and Output](docs/images/studio.png)

## New here? Start here

**[docs/start-here.md](docs/start-here.md)** says, in plain steps, how to get
the programs, play a game, make your first game and play together.

- **Windows, no building:** download the zip from the
  [Releases page](https://github.com/KasriXD/ProjectPixel/releases/latest),
  extract it, double-click `px-player` to play or `px-studio` to make games
  (Studio's start page has a five-minute tutorial and ready games to start from).
- **Windows, from this repository:** double-click `Build.cmd`, then
  `Studio.cmd`, `Play.cmd` or `Website.cmd` ([what to install first](docs/start-here.md#7-build-it-yourself)).
- **Your own website** with the games, communities and moderation:
  double-click `Start website` in the download ([guide](docs/website.md)).
- **Linux and macOS:** [Building](#building) below.

## Current status (version 0.50.0)

Milestones 0 (engineering foundation), 1 (engine prototype), 2 (Luau
scripting), 3 (Studio foundation), 4 (multiplayer prototype), 5 (visual
scripting and expanded engine: prefabs, animation clips, tilesets), 6
(the platform's core loop: accounts, publishing, catalog, game servers,
saved player data, moderation) and 7 (cross-platform clients: browsers
playing with desktop players, HTTPS, gamepads, touch controls, player
settings, Android and iOS apps built in CI), 8 (launcher and social: a
launcher in the desktop, phone and browser apps, game pictures, profiles,
friends with presence, joining and inviting friends, blocking, shared
leaderboards) and 9 (internet readiness: encrypted game traffic, sandboxed
game servers with CPU and memory limits, email confirmation and password
resets, account deletion, backups, health and metrics, a container image
and a deployment guide), 10 (game audio and text: sound effects and
music from scripts and sound sources, heard from where they happen and
sent to each player in multiplayer; text in the world and on the screen
with bitmap fonts made in Studio) and 11 (easy start: a ready-to-run
Windows download, a plain start guide, a tutorial inside Studio, the player
opening on the games on this computer) and 12 (the website: game pages
with likes, people's pages, communities with moderators, reports and a
Moderation page, a word list, and a website on your own computer in one
double-click) and 13 (2D avatars dressed from a Catalog, shown in games,
and Pixels, a test currency with a daily reward) and 14 (Website 2.0: a
home page with friends, Continue and Recommended, Charts, richer people's
pages and community settings) and 15 (Website 3.0: a sidebar, search in
four places, messages between friends, Pixels+, Pixel packs and an
Inventory) and 16 (the store: paid games, passes and things sold inside
games for Pixels, 70% to the creator, a Creations page) and 17 (engine
power: tweens, physics bodies and paths, particles, lighting, game UI,
faster big worlds) and 18 (Studio 2.0: a start page with templates and
project pictures, a tabbed toolbar, explanations of everything under the
mouse and a Help panel) and 19 (a polish pass: sharp text and pixel art in
Studio, a profile button, closable panels, a right-click menu and WASD in
the Scene view, the website's top bar with an account menu) and 20 (look and
feel: colour themes, icons for each kind of thing, the guides inside Studio)
and 21 (script editor 2.0: colours, suggestions from the API while typing,
errors at their line, find and replace, the API beside the code) and 22 (game
structure: a tree of services, World, Atmosphere, Shared, Server Scripts,
Server Vault, Audio, Teams and Chat; module scripts and `require`; old
projects, the examples and the templates converted) and 23 (client scripts:
the player's screen, setup and loading screen with scripts that run on each
player's computer, messages to and from the server, teams, and a players'
download without the server's scripts) and 24 (text chat in games: the word
list hides words, links and phone numbers; mute, report with the server's
record, blocks; the creator chooses anything, quick phrases only or no chat)
and 25 (phones join online games: games on the Wi-Fi found by the launcher
and got from their server, a server list for platform games, played with a
computer from an emulated Android phone and a simulated iPhone in CI) and 26
(phones stay connected: a lost player's place kept for a minute, the
player's program reconnecting by itself, away players, chat with the
phone's keyboard) and 27 (touch controls: a floating joystick, buttons sized in
millimetres, analog movement, vibration from scripts, gamepads on phones) and 28 (touch
layouts: creators place the controls in Studio, players move and resize them per game), 29 (every
screen shape: safe areas, wide and tall phones, tablets, portrait or landscape per game) and 30 (screens
that scale: the player's text and menus sized for each screen, screen items larger on phones, phone and
tablet previews in Studio) and 31 (fast on cheap phones: frames like the last one are not drawn again,
smooth frame pacing, a battery saver, memory and download budgets, a performance test on a small emulated
phone) and 32 (the website on phones: every page fits a phone screen, large tap targets, clear of the notch,
the right keyboard keys for signing in and typing, checked on four phones in CI) and 33 (the launcher on
phones: finger-sized buttons, tabs at the bottom, clear of the notch, the right keyboard for each field,
every page checked on eight phone and tablet screens in CI) and 34 (test games: a smooth 1280 x 720 platformer
and a top-down shooter with turning sprites, played to the end in the tests and on emulated phones, with what
they cannot do yet written down for later milestones) and 35 (test games 2: a physics puzzle with crates,
pressure plates and a heavy block, and an isometric island with height and depth, both played to the end
alone, together and on emulated phones) and 36 (the GPU renderer: everything drawn through Vulkan, Direct3D 12
or Metal with our own shaders on computers, pixel for pixel the same as before, compared picture by picture
in CI) and 37 (the GPU renderer on Android and iPhone, chosen by itself, with the classic renderer for
browsers, older phones and a GPU that stopped the app; picture checks on emulated phones and a renderer
comparison in Studio) and 38 (high-resolution mode: a Smooth look beside the pixel-perfect one, pictures with
more detail for sharp phone and 4K screens, smaller copies (mipmaps) so large pictures shrink cleanly, clean
smooth tile edges and movement by screen pixels), 39 (smooth movement: things move, turn and grow between
pixels and between the game's ticks, pixel art stays sharp while it does, and your own character online is
drawn as smoothly), 40 (cameras 2.0: zoom, turning, several cameras such as minimaps and split screens,
shake, follow settings with look-ahead, a dead zone, smoothing and bounds, and the world shown closer on
phones), 41 (layers and parallax: named drawing layers that move slower than the world, drift, repeat,
are tinted, hidden or sorted by height, and draw order controls in Studio), 42 (posts 2.0: replies,
pictures checked and cleaned by the platform, links that open (asking before leaving the site),
reactions, mentions and notifications), 43 (shaders: a small shader language that changes how sprites
look, with params per sprite, blend modes and a shader editor with a live preview in Studio, the same picture on
every graphics chip, the classic renderer and the browser), 44 (screen effects: glow, colour grading, blur,
distortion and old-screen looks over the whole picture, several at once, changed from scripts, previewed in
Studio, and a player setting to turn them off), 45 (soft light and shadows: spotlights, a sun, light in
bands, shadow casters with soft-edged shadows, and layers the darkness does not cover), 46 (normal maps:
light that follows the shape of a drawing, Studio's Normal Map window, coloured shadows and finer light),
47a (fonts at any size: font files imported as outline fonts the engine draws sharp at any size, kerning, the
engine's own words in the game's font), 47b (joined letters and right-to-left: Arabic and Hebrew in reading
order, Arabic letters joined, marks, ligatures and kerning by the font's own rules), 47c (Indian and
South-East Asian scripts: Devanagari, Bengali, Tamil, Thai, Khmer, Myanmar and more, their letters combined and
moved as HarfBuzz does), 47d (Chinese, Japanese and Korean: big fonts kept small and drawn as needed,
fallback fonts for letters a font lacks, lines broken where each language allows), 48a (rich text: words in
colours, bold, slanted, underlined and struck through, and the game's pictures inside texts, written as tags or
with Studio's buttons), 48b (text effects: letters that wave or shake, and texts that type out letter by letter
with pauses, speeds and a typing sound), 49a (groups on the website: players and creators start groups with
members, roles that say what each may do, join requests, bans, a shout, a log of what happened and a page of their
own), 49b (groups for creators and in games: games owned by a group and published from Studio by its makers,
"by GROUP" on game pages, earnings to the group's owner, and scripts that read a player's group and role) and 50
(real physics: bodies that roll, tip over, stack and lean on each other, worked out by Box2D, with round, capsule
and polygon shapes that turn, friction and bounciness, and characters that walk on them, ride them and weigh on
them) are complete. See
[ROADMAP.md](ROADMAP.md) for detail.

| Area | Status |
|---|---|
| CMake/C++20 build, pinned dependencies, warnings-as-errors | Implemented, verified on Linux (GCC 13, Clang 18) |
| Window, main loop, keyboard input (SDL3) | Implemented, verified on Linux (X11 + OpenGL) and Windows (Direct3D, under Wine); windowless smoke test passes in CI on Linux, Windows and macOS |
| Gamepads and touch screens: every game playable with a pad (buttons stand for the usual keys) and with on-screen controls made from its actions; a menu with VSync, frame limit, scaling, FPS and touch settings | Implemented; touch controls and the menu used on Linux (mouse as a finger), layouts unit tested. **No real gamepad or touch screen tried yet** ([guide](docs/input-devices.md)) |
| Fast on cheap phones: frames like the last one are not drawn again, smooth frame pacing, a battery saver (30 frames a second), `px-player --performance`, budgets for downloads and picture memory (Studio's Project Settings, `px-headless --budgets`, CI) | Implemented; tried on Linux and in CI on an emulated low-end Android phone. **No real cheap phone tried yet** ([guide](docs/performance.md)) |
| The website on phones: every page and dialog fits a phone screen, buttons and links at least 44 points, 16-point fields (no zoom on iPhone), clear of the notch and home bar, the right keyboard keys (Next, Go, Search, Send), the field kept above the keyboard | Implemented; every page checked in CI in Chromium pretending to be four phones (iPhone 14 Pro upright and sideways, iPhone SE, Android, a 320-point phone). **No real phone tried yet** ([guide](docs/website.md#on-a-phone)) |
| 2D rendering: sprites, tilemaps, layers, camera, pixel-perfect scaling, debug text | Implemented, verified by screenshots |
| The GPU renderer: everything drawn through Vulkan, Direct3D 12 or Metal with our own shaders on computers, Android 10 and later and iPhones (the classic renderer in browsers, on older phones, where it cannot start or once stopped the app), chosen by itself or in the player's menu and Studio's View menu; Studio's Test > Compare shows a game with both | Implemented; every example and test game compared picture by picture with the classic renderer in CI on Linux, Windows, macOS and the emulated Android phone, the launcher and Studio's smoke test on it; the simulated iPhone cannot run it (its graphics are below what SDL's GPU interface needs) and falls back by itself. **Not yet tried on a real phone or graphics chip** ([guide](docs/gpu-renderer.md)) |
| Smooth movement: positions, turns and sizes between pixels and between ticks (as smooth as the screen's refresh), pixel-art sprites kept sharp between screen pixels (the pixel-art shader in the GPU renderer, SDL's pixel-art mode in the classic one), turns the short way round, the own character online drawn between its predicted ticks; Project Settings > Movement, `--movement` | Implemented; the shooter test game uses it, the platformer is compared with it picture by picture in both renderers and on emulated phones. **Not yet tried on a real phone or a 120 Hz screen** ([guide](docs/smooth-movement.md)) |
| Cameras 2.0: zoom and turning, several cameras in areas of the screen (minimaps, radars, split screens) with a background and a border, shake (`Camera.shake`, a player setting for less or none), follow settings (offset, dead zone, smoothing, look-ahead), bounds of their own, the world shown closer on phones and tablets (`worldZoom`), cameras replicated online; `Camera.main`, `Camera.getAll` | Implemented; three test games use them, a turned camera with a minimap is compared picture by picture in both renderers and on emulated phones. **Not yet tried on a real phone** ([guide](docs/cameras.md)) |
| Layers and parallax: named drawing layers in a Layers service with parallax (far hills, a sky), drifting, endless repeating, a tint, hiding and sorting by height; draw order controls (bring to front, send to back, move to a layer); the Layers window, the eye and lock per layer and a parallax preview in Studio; `Layers.get`, `Layers.getAll`; layers replicated online | Implemented; the HD platformer's sun, hills and clouds use them, a layers scene is compared picture by picture in both renderers and on emulated phones. **Not yet tried on a real phone** ([guide](docs/layers.md)) |
| Shaders: a small shader language (like the scripts' Luau) that changes how a sprite looks: outlines, flashes, shimmers, colour swaps, dissolving; params set per sprite and from scripts; blend modes (normal, add, multiply); the same picture on every graphics chip, the classic renderer and the browser; a shader editor with a live preview in Studio and seven ready-made shaders in the Toolbox; replicated online | Implemented; the top-down example's key and gems, the shooter's drones and the HD platformer's gems use shaders, and a shaders scene is compared picture by picture in both renderers and on emulated phones. **Not yet tried on a real phone or graphics chip** ([guide](docs/shaders.md)) |
| Screen effects: glow, colour grading (with look-up pictures), blur, distortion (waves, ripples, heat, a lens), an old screen (scan lines, curved glass, grain, few colours) and creators' own shaders over the whole picture, several at once and in order, over or under the screen items; changed and tweened from scripts; twelve ready-made looks in Studio's Toolbox, previewed while editing; a player setting to turn them off; the same picture on the graphics chip and on the processor | Implemented; the top-down example (a warm grade, a ripple when a gem is collected), the HD platformer (glow), the shooter (an arcade monitor) and the isometric game (a dusk grade) use them, and an effects scene is compared picture by picture in both renderers and on emulated phones. **Not yet tried on a real phone or graphics chip** ([guide](docs/screen-effects.md)) |
| Soft light and shadows: spotlights, a sun, hard-edged lights and light in bands for pixel art, shadow casters (boxes, circles, the outline of a picture, a tilemap's tiles) with soft-edged shadows, layers the darkness does not cover (a bright sky, lit windows); changed from scripts and replicated; Studio shows lights' reach and casters' outlines, Toolbox Spotlight, Sunlight and Shadow Block; the same picture in both renderers | Implemented; the top-down example (an evening sun) and the isometric game (trees and rocks in the lantern light) use it, and a shadows scene is compared picture by picture in both renderers and on emulated phones. **Not yet tried on a real phone or graphics chip** ([guide](docs/lighting.md)) |
| Normal maps and colour: light that follows the shape of a drawing (normal maps on sprites and tiles, guessed by Studio's Normal Map window or drawn), light heights, coloured shadows through glass, light drawn finer than the game's pixels; replicated; the same picture in both renderers (the graphics chip or the processor) | Implemented; the top-down example (rocks and trees) and the isometric game (rocks and crystals) use it, and a normal maps scene is compared picture by picture in both renderers and on emulated phones. **Not yet tried on a real phone or graphics chip** ([guide](docs/lighting.md#normal-maps)) |
| High-resolution mode: a Smooth look beside the pixel-perfect one, pictures and fonts with more detail (sharp on phones and large screens), smaller copies of smooth pictures (mipmaps) for clean shrinking, clean edges between smooth tiles, movement by screen pixels; Studio's Look setting and a picture's Smooth and Detail | Implemented; the HD test game uses it, compared picture by picture with both renderers, also on a small phone's screen. **Not yet tried on a real phone or high-DPI monitor** ([guide](docs/high-resolution.md)) |
| Test games: an HD platformer (smooth art at 1280 x 720, a smooth font), a top-down shooter (sprites turning to any angle, waves, multiplayer), a physics puzzle (crates to push and stack, pressure plates, a heavy block kicked by a piston, a ball that rolls and bounces) and an isometric island (diamond cells, a plateau with stairs, walking behind trees, hopping), generated like the examples | Implemented; played to the end in the tests, in a simulated network and on the emulated Android phone and simulated iPhone in CI. **Not yet played by a person** ([guide](docs/test-games.md)) |
| Sound: effects and music from scripts (`Sound.play`, `entity:playSound`, `Sound.playMusic`, ...) and sound sources, heard from where they happen, mixed by the engine (32 voices, music and effects volumes), sent to each player in multiplayer; WAV, Ogg Vorbis and QOA, stored as QOA by the platform; volume settings in the player; listening in Studio | Implemented; the examples' playthroughs are mixed and checked in CI, the real player plays through SDL's disk driver, unit tests cover decoders (fuzzed), mixer, scripts and network. **Not yet heard by a person on a speaker** ([guide](docs/audio.md)) |
| Text: a Text component in the world or on the screen (the HUD, only to its player in multiplayer), UTF-8 with wrapping, alignment, shadows and boxes; a built-in pixel font (Latin, Greek, Cyrillic) and fonts made in Studio from TrueType/OpenType files; outline fonts at any size with the font's rules (Arabic and Hebrew right to left, Indian and South-East Asian scripts, Chinese, Japanese and Korean), fallback fonts, lines broken by Unicode's rules; rich text (colours, bold, slanted, lines and pictures inside texts), letters that wave or shake, typing out with a sound | Implemented; verified by screenshots of both examples and the fonts and rich text test scenes, shaping checked against HarfBuzz, line breaking against Unicode's tests. **Not tried on a real phone** ([guide](docs/text.md)) |
| Entity/component scene model with stable ids, parent/child hierarchy | Implemented, unit tested |
| Studio (desktop editor): projects, Explorer, Scene view, Properties, Assets, Output, a code editor for scripts (colours, suggestions, errors at the line, find and replace, the API beside it), undo, play/stop | Implemented; a game was built in it from an empty project and runs in `px-player`. Used on Linux (X11) and on a Windows 11 PC (Direct3D 11); builds and passes its smoke test in CI on Windows and macOS. **Not yet used on a real Mac** ([guide](docs/studio.md)) |
| Text chat in games: a chat box (Enter) and quick phrases (Tab), words on the word list and contact details hidden with #, limits, mute and report (with what the player said, as the server heard it), blocks kept apart; the creator's setting (anything, quick phrases only, off); `Chat.send`, `Chat.sendTo`, `Chat.onMessage` | Implemented; unit tested, players over the loopback network, real game servers started by the platform, two player windows typing with real keys, Studio driven with the mouse and keyboard ([guide](docs/chat.md)) |
| Client scripts: Player Screen, Player Setup and Loads First run on each player's computer, see the level but change only that player's items, and talk to the server with limited messages; teams with team starts; the platform's players' download without server scripts | Implemented; unit tested, a server and players over the loopback network, the platform tests, Studio driven with the mouse and keyboard ([guide](docs/client-scripts.md), [teams](docs/teams.md)) |
| Game structure: every level a tree of services (World, Atmosphere, Layers, Loads First, Shared, Server Scripts, Server Vault, Player Screen, Player Setup, Audio, Teams, Chat); scripts that run the game in Server Scripts; module scripts shared with `require("Name")`; objects kept out of the level and copied in with `World.spawn` | Implemented; unit tested, the examples and templates converted and played to the end, Studio driven with the mouse and keyboard ([guide](docs/game-structure.md)) |
| Game types: platformer and top-down, chosen when a project is created | Implemented; each has a controller, default input, an example and Toolbox items |
| Toolbox: a starter library of art, behaviours and ready-made objects (28) usable in any project | Implemented; every object is inserted, saved and played in tests; a top-down game was built from an empty project with it in Studio |
| Kinematic collision: solid tiles/boxes, one-way platforms, slopes, triggers | Implemented, unit tested |
| Prefabs: saved entity trees, copies in scenes that keep their own changes when the prefab is updated, `World.spawn` from scripts | Implemented; unit tested, used in Studio on Linux, spawned entities replicate in multiplayer tests ([guide](docs/prefabs.md)) |
| Animation clips (assets) and an `Animator` that follows the character's movement; animation editor in Studio | Implemented; unit tested, used in Studio on Linux ([guide](docs/animation.md)) |
| Tilesets with per-tile collision (solid, none, one-way, slopes) and tags; tile rectangle and bucket fill; tileset editor | Implemented; unit tested, used in Studio on Linux ([guide](docs/tilesets.md)) |
| Visual scripting: node graphs compiled to Luau, graph editor in Studio | Implemented; every node type compiles in tests, used in Studio on Linux ([guide](docs/visual-scripting.md)) |
| Platformer movement (coyote time, jump buffer, variable jump), top-down movement (8 directions) | Implemented, unit tested |
| Versioned project/scene file format with validation | Implemented, unit tested |
| Headless simulation (no graphics) | Implemented; used by the dedicated server and automated tests |
| Multiplayer: dedicated server (`px-server`), joining with `px-player --connect` or hosting with `--host`, UDP transport (ENet), delta snapshots, interpolation, prediction of the own character | Prototype; server and player windows played on one Linux computer over real UDP; three-player level completed through a simulated lossy network in CI on Linux, Windows and macOS. **Not yet played across a real network** ([guide](docs/multiplayer.md)) |
| Studio *Test Multiplayer*: a local server and 1-4 player windows | Implemented, used on Linux |
| Getting started: a Windows download that runs without installing anything, a [plain start guide](docs/start-here.md), a tutorial inside Studio, `Build.cmd`/`Studio.cmd`/`Play.cmd` | Implemented; CI builds the download with `Build.cmd` and runs it from an unzipped copy (player, launcher, playthrough, Studio's whole tutorial). **Not yet tried by someone new** |
| Platform (`px-platform`): accounts, publishing from Studio with versions and upload checks, catalog, game servers started on demand with signed join tickets, saved player data (`Data.get/set`), reports and moderation | The whole loop (publish, browse, join, play, save) runs in tests with real game server processes in CI on Linux, Windows and macOS, and was used from Studio and the player on Linux. HTTPS (Mbed TLS) with certificate checks in every client ([guide](docs/platform.md)) |
| Ready for the internet: encrypted game traffic (UDP and WebSockets), game servers and upload checks sandboxed (seccomp, Landlock) with CPU and memory limits, email confirmation, password resets, deleting accounts and downloading their data, online backups and restore, `/healthz` and Prometheus `/metrics`, certificates renewed without a restart, a container image, Compose file and systemd unit | Implemented; CI builds the image and plays a level through it (HTTPS, a bot over the published UDP port, backup restored into a new volume, a renewed certificate), checks a packet capture for plaintext, and drives the account pages with mail through a real SMTP server with STARTTLS. **Not yet run on a public server with a real domain** ([deployment](docs/deployment.md), [accounts](docs/accounts.md)) |
| Playing in a browser: the platform's `/play` page, the WebAssembly player joining the same game servers as desktop players over WebSockets (`wss://` with HTTPS) | Verified in CI: headless Chromium plays the top-down route on a platform game server while a desktop bot is there over UDP, over HTTP and HTTPS. **Not yet played by a person in a browser** ([details](docs/platform.md#browsers)) |
| Luau scripting: sandbox, CPU/memory limits, lifecycle, gameplay API, several behaviours per entity | Implemented; verified on Linux, Windows (MSVC CI, MinGW + Wine), macOS (CI), WebAssembly (CI) |
| Example games, loaded from project files | A platformer and a top-down game, both playable, with sound effects, music and the score on screen; coins, keys, hazards, win conditions and moving platforms are Luau scripts; automated runs complete both levels |
| Hot reload of scripts and scenes (F5 in px-player) | Implemented, verified manually with simulated key presses |
| Windows | Builds and passes all tests in CI (Visual Studio 2022) and on a Windows 11 PC (Build Tools 2026), where the example level was played to the end in Studio; MinGW-w64 build runs under Wine 9 |
| macOS | Builds and passes all tests in CI (Apple Clang, arm64). **Not yet played in a real window** |
| Memory safety | Unit tests, headless playthrough, player and Studio smoke tests run clean under AddressSanitizer + UBSan with leak detection |
| Browser (WebAssembly) | Engine and tests pass under Node.js in CI; the browser build (WebGL 2) completes the scripted level and plays platform games in headless Chromium in CI. Not yet played by a person ([details](docs/platform-support.md#browser)) |
| Android and iOS apps (px-player with the launcher and a bundled game, touch controls) | Built in CI: an APK (arm64-v8a, x86_64), started on an emulated Android phone, and an iOS app, run on a simulated iPhone (UIKit, Metal); both open the launcher and play the bundled game from it, and play online with a computer: a game on the network (got from its server) and a platform game's server picked from its list. **Not tested on real phones** ([details](docs/platform-support.md#mobile)) |
| Staying connected: a player whose connection is lost keeps their place for a minute (character, score, data) and their program reconnects by itself; going to the background shows them as away (`PlayerAway`/`PlayerBack`); chat with the phone's keyboard | Implemented; network tests, a real-UDP ctest, and in CI the Android emulator (keyboard chat, 15 s in the background, 12 s without a network) and the iOS simulator (behind another app) ([guide](docs/multiplayer.md#staying-connected)) |
| Games on your network: the launcher lists games hosted on the same Wi-Fi (`px-server`, `--host`, Studio's test with *Phones Join*) and joins them; players without the game get it from the server (no server scripts), checked by its hash | Implemented; unit tests over simulated and real UDP, the launcher joining a `px-server` game in Linux CI, the phone apps in CI ([guide](docs/multiplayer.md#games-on-your-network)) |
| Launcher: log in, browse games with pictures, a game's page with its servers and leaderboards, friends, profile, play, pick a server and join friends; in px-player (Dear ImGui) and on the browser page | Implemented; tested against a real platform in CI (every page, playing, joining a friend, inviting from a game, saved login; the browser page at computer and phone sizes with the real WebAssembly player); used with mouse and keyboard on Linux ([guide](docs/launcher.md)) |
| The launcher on phones: buttons at least 44 points, tabs at the bottom on an upright phone, inside the safe area, flick scrolling, the phone keyboard suited to each field, upright or sideways | Implemented; every page checked for small buttons, cut-off words and the notch on eight phone and tablet screens (`--check-layout`), on the emulated Android phone and the simulated iPhone in CI; tried with a mouse as a finger under Xvfb. **Not tried on a real phone** ([guide](docs/launcher.md#on-a-phone)) |
| Friends and profiles: portraits, about text, requests, presence (online, playing what), joining friends, invitations, blocking (never on one server), reports about accounts | Implemented in the platform; tested with real game servers ([guide](docs/social.md)) |
| Leaderboards: declared in `project.json`, submitted by server scripts (`Leaderboard.submit`), each player's best kept by the platform for everyone | Implemented; scores travel from game servers to the platform and back in tests; the examples' best times appear in the launcher ([guide](docs/leaderboards.md)) |
| The website: anyone looks at the games, game pages with likes, people's pages, communities (posts, owners, moderators, bans), reports and a Moderation page, a word list; `Start website` in the download runs it on your computer with the examples and makes the first account its administrator | Implemented; tested against a real platform (C++), driven in headless Chromium at computer and phone sizes, started from the unzipped Windows download in CI with a bot playing through a game server. **Not yet used by several people** ([guide](docs/website.md)) |
| Avatars and Pixels: everyone has a 24 x 32 avatar (10 skins, 95 items drawn in code) dressed in an Avatar editor from a Catalog; Pixels (test money: a daily reward and administrators' gifts) buy items; games show each player as their own avatar (the Avatar component, Avatar Hero in the Toolbox), alone, in the browser and in multiplayer | Implemented; unit and network tests, tested against a real platform (C++, including purchases at the same moment), driven in headless Chromium. **Buying Pixels with money and paying creators: not yet (at the launch)** ([guide](docs/avatars.md)) |
| Website 2.0: a home page (hello, friends playing and online first, Continue, Recommended with reasons), Charts (trending, playing now, most played, most liked, new), people's pages with a banner, status, favourites, likes and friends (with privacy choices), community settings (join requests, news-only, rules, banner, its game, a pinned post) | Implemented; tested against a real platform (C++), driven in headless Chromium at computer and phone sizes ([guide](docs/website.md#home-and-charts)) |
| Posts 2.0: replies under posts (a page per post to share), up to 4 pictures a post (checked in a sandbox, made at most 1600 pixels, turned upright, hidden data such as the place removed), links that open (another website asks first), six reactions, @mentions with suggestions, notifications with a choice of who may mention you, an example community | Implemented; tested against a real platform (C++), driven in headless Chromium at computer and phone sizes and on four emulated phones. **Not yet tried on a real phone or by several people** ([guide](docs/website.md#replies-pictures-and-reactions)) |
| Website 3.0: a sidebar (a drawer on phones), one search box for games, people, the catalog and communities, messages between friends (blocks, word list, reports), Pixels+ (three plans, monthly Pixels, a bigger daily reward, a badge), Pixel packs, an Inventory; packs and Pixels+ free in test mode | Implemented; tested against a real platform (C++), driven in headless Chromium at computer and phone sizes ([guide](docs/website.md#messages)) |
| The store: paid games (a price set on the website, Buy instead of Play), passes and consumables declared in Project Settings and sold in games with `Store.prompt` (the engine asks, never the game) and on the game's page, 70% to the creator, a Creations page with sales and earnings | Implemented; tested in C++ (the script API, the question over the network, the platform's API, a purchase through a real game server charging the buyer and paying the creator) and in the website's browser test at computer and phone sizes ([guide](docs/store.md)) |
| Physics: rigid bodies that fall, slide, roll, tip over, stack and bounce (Box2D behind our own interface), with box, circle, capsule and polygon shapes that turn with their things, friction, rolling friction, bounciness, mass and drag; characters of every shape walk up slopes, stand on bodies, ride them, push them and weigh on them; triggers by the true shapes; "Fit to Picture" and ready-made crates, balls, barrels, boulders, planks and logs in Studio | Implemented; unit tests for the shapes, the bodies and the characters, the physics puzzle and the shooter use it, the same to the last digit with three compilers. **Not yet tried on a real phone**; in multiplayer bodies are not predicted on the player's device yet ([guide](docs/physics.md)) |
| Engine power: scripts read and change any component (`entity:get/set`), tweens with easing, raycasts and area queries, paths around walls (A*), particles, darkness and lights, panels, bars and buttons (buttons press input actions), faster big worlds | Implemented; unit tests for each, a 1024 x 256 tile world with about 2,900 things under 16 ms per tick in a debug build, a px-player screenshot with lights, particles and UI ([physics](docs/physics.md), [effects](docs/effects.md), [game UI](docs/game-ui.md)) |
| Real payments (buying Pixels, cashing out), persistent worlds | Planned |

## Building

### Prerequisites

- CMake 3.25+ and a C++20 compiler: GCC 13+, Clang 16+, or Visual Studio /
  Build Tools 2022 (17.8+) or 2026 (Apple Clang from Xcode 15.3+, macOS 13.3+)
- Ninja on Linux and macOS (Windows uses Visual Studio's own build system)
- Internet access on the first configure (SDL3 and nlohmann/json are
  downloaded and verified by SHA-256; see [docs/dependencies.md](docs/dependencies.md))
- Python 3 with Pillow, only to regenerate the example art and the starter
  library (`tools/`)

**Linux** also needs SDL3's system development headers. On Ubuntu/Debian:

```sh
sudo apt install build-essential cmake ninja-build pkg-config \
  libx11-dev libxext-dev libxcursor-dev libxi-dev libxrandr-dev libxfixes-dev \
  libxss-dev libxtst-dev libxkbcommon-dev libwayland-dev wayland-protocols \
  libegl1-mesa-dev libgl1-mesa-dev libgles2-mesa-dev libdrm-dev libgbm-dev \
  libasound2-dev libpulse-dev libdbus-1-dev libudev-dev
```

### Build and test on Windows

1. Install **Build Tools for Visual Studio** (2022 or 2026) from
   https://visualstudio.microsoft.com/visual-cpp-build-tools/ and tick the
   **"Desktop development with C++"** workload. (A full Visual Studio with
   that workload works too.)
2. Install **CMake** from https://cmake.org/download/ (Windows x64 Installer)
   and choose *"Add CMake to the system PATH"*. Restart any open terminals and
   editors afterwards, including VS Code and GitHub Desktop if you start VS
   Code from it; check with `cmake --version`.
3. In PowerShell, in the repository folder:

```powershell
cmake --preset windows                    # configure into build\windows (newest Visual Studio found)
cmake --build --preset windows-debug      # first build also compiles SDL3 (a few minutes)
ctest --preset windows-debug              # 8 tests, about 30 seconds
.\build\windows\apps\studio\Debug\px-studio.exe
```

The other programs are in `build\windows\apps\player\Debug\` and
`build\windows\apps\headless\Debug\`. In VS Code, the **CMake Tools**
extension offers the same presets (pick *Windows: newest installed Visual
Studio...*).

### Build and test on Linux and macOS

```sh
cmake --preset dev            # configure (Debug, Ninja) into build/dev
cmake --build --preset dev    # first build also compiles SDL3 (~1-3 minutes)
ctest --preset dev            # unit tests, headless playthroughs, player smoke test
```

`ctest` also runs Studio once with SDL's dummy video driver
(`studio_smoke_headless_display`, about 15 seconds).

Other presets: `release`, `asan` (AddressSanitizer + UBSan), `headless` (no
SDL or graphics at all), and `vs2022` on Windows to force Visual Studio 2022.

Windows executables can also be cross-compiled from Linux with MinGW-w64:

```sh
sudo apt install g++-mingw-w64-x86-64-posix
cmake -S . -B build/mingw -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/mingw-w64-x86_64.cmake
cmake --build build/mingw
```

The resulting `px-player.exe`, `px-server.exe` and `px-studio.exe` need no extra DLLs. Copy
`examples/`, `library/` and `templates/` next to them: `px-player.exe` then
starts the example with no arguments, and Studio uses the templates (and the
examples they copy) for new projects and the library for its Toolbox.

### Make a game in Studio

```sh
./build/dev/apps/studio/px-studio                      # start page: templates, recent projects
./build/dev/apps/studio/px-studio path/to/project      # open a project directly
```

Pick a template on the start page (an empty platformer or top-down level, an
obby, a coin rush, a dark dungeon, a physics playground or one of the two
examples, [templates](docs/templates.md)), name it and click **Create**.
Click or drag ready-made things from the **Toolbox** (heroes, ground, coins,
keys, enemies, exits and more) or the toolbar's **Insert** tab, paint tiles,
attach Luau behaviours, press F5 to play and Ctrl+S to save. Hold the mouse
over anything to see what it does (F1: the Help panel). The
[Studio guide](docs/studio.md) has a five-minute Toolbox tutorial, a
tutorial with your own art and script, and every panel, shortcut and
limitation.

### Run

```sh
./build/dev/apps/player/px-player                      # the launcher: a platform's games, or the examples on this computer
./build/dev/apps/player/px-player examples/platformer  # plays the platformer example
./build/dev/apps/player/px-player examples/topdown     # the top-down example
./build/dev/apps/player/px-player path/to/project      # any project folder
./build/dev/apps/headless/px-headless examples/platformer --ticks 600
```

Controls: arrows or A/D to move, Space/Z/W/Up to jump (top-down: arrows or
WASD to walk), R restart, F5 reload
scripts and scenes from disk, F1 debug overlay (colliders, FPS, player
position, script memory), F2 screenshot, Esc the menu (settings, quit).
Gamepads work as soon as they are connected; `--touch` shows the touch
controls with the mouse as a finger ([input devices](docs/input-devices.md)).

Useful options: `--frames N --screenshot out.png` runs a fixed number of
deterministic frames and saves the last one; `--input-script FILE` plays
recorded input (see [docs/input-scripts.md](docs/input-scripts.md)). Run with
`--help` for the full list.

### Play together

```sh
./build/dev/apps/server/px-server examples/topdown                     # a server (Ctrl+C stops it)
./build/dev/apps/player/px-player examples/topdown --connect localhost # join it (once per player)
./build/dev/apps/player/px-player examples/platformer --host            # or: play and host in one window
```

Players on other computers use `--connect <address of the server>`; the
server listens on UDP port 7777. In Studio, *Play > Test Multiplayer*
starts a server and player windows for you. The
[multiplayer guide](docs/multiplayer.md) explains how games behave online,
the scripting API for players, and how it works inside.

### Publish and play on a platform

```sh
./build/dev/services/platform/px-platform     # a platform on this computer (http://127.0.0.1:8730)
```

In Studio: *Platform > Publish, Play and Log In...*, create an account,
publish the open project, then *Play* it from the Play tab (it runs on a
game server the platform starts). Players use the launcher: start
`px-player` without a game, log in, and see the games with their pictures,
leaderboards and your friends ([launcher guide](docs/launcher.md)). Or from
the command line:

```sh
./build/dev/apps/headless/px-headless examples/platformer --platform http://127.0.0.1:8730 \
    --user Ada --password 'choose-one' --register --publish --title "Coin Run"
./build/dev/apps/player/px-player --platform http://127.0.0.1:8730 --play 1 --user Ada --password 'choose-one'
```

To play in a browser too, build the WebAssembly player (`cmake --preset
wasm`, see [platform-support.md](docs/platform-support.md#browser)) and start
the platform with `--web-player build/wasm/apps/player`, then open
http://127.0.0.1:8730/play. HTTPS: `--https-port` with a certificate
(`--dev-certificate` makes one for testing). The [platform guide](docs/platform.md)
covers browsers, HTTPS, saved player data, moderation, the HTTP API and what
is not secure yet. Android and iOS builds: [platform-support.md](docs/platform-support.md#mobile).

### Try scripting

The example's coins, moving platform and win condition are Luau scripts in
`examples/platformer/scripts/`. With `px-player` running:

1. Open `examples/platformer/scripts/coin.luau` and change
   `Game.addScore(self.value)` to `Game.addScore(self.value * 10)`, or change
   `period = 4` in `moving_platform.luau` to `period = 2`.
2. Press **F5**. The project reloads from disk; no recompiling.
3. Introduce a mistake (e.g. misspell `self.value`) and press F5 again: the
   error, with file and line, appears on screen while the game keeps running.

Headless checks: `px-headless examples/platformer --input-script
examples/platformer/tests/full_run.input --log-events --expect-level-complete`
(add `--audio-out run.wav` to hear what a player would hear).
Guide: [docs/scripting.md](docs/scripting.md); every API function:
[docs/scripting-api.md](docs/scripting-api.md).

## Repository layout

```
engine/            engine modules (static libraries), one folder per module
  core/            logging, errors, math, ids, sandboxed file access, timing, key names
  crypto/          secure random numbers, hashing, password hashing, signatures
  assets/          asset ids, asset registry, image decoding and PNG writing
  scene/           entities, components, scenes
  physics/         shapes, character movement (slopes, one-way platforms), rigid bodies (Box2D)
  project/         project, scene, prefab, animation, tileset and font file formats
  scripting/       Luau sandbox, resource limits, gameplay API, Script lifecycle, visual scripts
  runtime/         headless fixed-tick game simulation and gameplay systems
  audio/           sound files, the mixer, a running game's sounds and music
  fontbake/        TrueType/OpenType to bitmap fonts (Studio and tools only)
  render/          renderer interface, camera, text and fonts, scene-to-draw-call extraction
  platform_sdl/    SDL3 window, input, sound and renderer backend
  net/             multiplayer: transports (UDP, loopback), protocol, snapshots, game server and client
  online/          the platform from the engine's side: package checks, HTTP client
  editor/          editor model without UI: projects, scene documents, undo, play mode
apps/player/       px-player, the desktop client
apps/headless/     px-headless, graphics-free runner, multiplayer bots and network tests
apps/server/       px-server, the dedicated multiplayer server
apps/studio/       px-studio, the desktop editor (Dear ImGui)
services/platform/ px-platform, the platform service (accounts, publishing, game servers)
examples/          example game projects (content only, no code): platformer, topdown
library/           starter library behind Studio's Toolbox (generated by tools/)
tests/             automated tests
tools/             developer tools (example, sound and library generators, the download, dependency updates)
Build.cmd, Studio.cmd, Play.cmd   Windows: build, then start Studio or the player, with a double-click
Website.cmd                       Windows: the website on this computer (docs/website.md)
docs/              detailed documentation and architecture decision records
third_party/       vendored libraries (stb, qoa, doctest, Luau subset, Dear ImGui, ENet, ...) and the font
```

## Documentation

- [docs/start-here.md](docs/start-here.md): **start here**: download, play, make a first game, play together, in plain steps
- [ARCHITECTURE.md](ARCHITECTURE.md): modules, boundaries and data flow
- [ROADMAP.md](ROADMAP.md): milestones, progress, next steps
- [CONTRIBUTING.md](CONTRIBUTING.md): coding standards and workflow
- [docs/studio.md](docs/studio.md): Studio guide and tutorial
- [docs/multiplayer.md](docs/multiplayer.md): playing together, multiplayer scripting, how the networking works
- [docs/platform.md](docs/platform.md): the platform: running it, publishing, playing, game servers, saved data, moderation, API
- [docs/deployment.md](docs/deployment.md): running a platform on the internet: the container image, Compose, systemd, certificates, backups, monitoring
- [docs/accounts.md](docs/accounts.md): email addresses, password resets and changes, deleting an account, downloading its data; email for operators
- [docs/launcher.md](docs/launcher.md): the launcher in px-player and on the browser page; game pictures
- [docs/avatars.md](docs/avatars.md): avatars, the Catalog and Pixels, for players, creators and website owners
- [docs/website.md](docs/website.md): the website: game pages, likes, people's pages, communities, moderation, the word list, `Start website`, on a phone
- [docs/social.md](docs/social.md): profiles, friends, presence, joining and inviting, blocking, reports
- [docs/leaderboards.md](docs/leaderboards.md): declaring leaderboards, the script API, where scores are kept
- [docs/store.md](docs/store.md): paid games, passes and things sold in games, the creator's share, Creations
- [docs/physics.md](docs/physics.md): physics bodies, shapes, characters and bodies, raycasts, overlaps, impulses and paths
- [docs/effects.md](docs/effects.md): particles, darkness and lights
- [docs/game-ui.md](docs/game-ui.md): panels, bars and buttons
- [docs/project-format.md](docs/project-format.md): `project.json` and scene files
- [docs/library-format.md](docs/library-format.md): the starter library behind the Toolbox
- [docs/components.md](docs/components.md): generated reference of every component and field
- [docs/engine.md](docs/engine.md): coordinates, scene model, simulation loop, rendering
- [docs/platform-support.md](docs/platform-support.md): desktop, mobile and browser: what is verified, how to build, what is planned
- [docs/input-devices.md](docs/input-devices.md): keyboard, gamepads, touch controls and the player's settings
- [docs/test-games.md](docs/test-games.md): the test games (an HD platformer, a rotating shooter, a physics puzzle and an isometric island), how they are checked and what they cannot do yet
- [docs/performance.md](docs/performance.md): fast on cheap phones: smooth frames, nothing drawn twice, the battery saver, memory and download budgets, the phone test
- [docs/scripting.md](docs/scripting.md): Luau scripting guide: lifecycle, sandbox, limits, realms, versioning
- [docs/scripting-api.md](docs/scripting-api.md): generated API reference
- [docs/visual-scripting.md](docs/visual-scripting.md): visual scripts (node graphs) and the graph editor
- [docs/prefabs.md](docs/prefabs.md), [docs/animation.md](docs/animation.md), [docs/tilesets.md](docs/tilesets.md): prefabs, animation clips, tilesets
- [docs/audio.md](docs/audio.md): sounds and music: importing, scripts, sound sources, how they are heard, multiplayer, testing without a speaker
- [docs/text.md](docs/text.md): the Text component, the HUD, the built-in font and making fonts
- [docs/security.md](docs/security.md): threat model and current protections
- [docs/adr/](docs/adr/): architecture decision records
