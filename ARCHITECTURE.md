# Architecture

This describes the system **as it exists now** (v0.50.0). Planned parts are
marked as such. Decisions and their alternatives are recorded in
[docs/adr/](docs/adr/).

## Big picture

```
  ┌───────────────────────────────────────────┐   HTTP   Studio, px-player,
  │ services/platform (px-platform)            │◀──────── px-headless, game servers
  │ accounts, games, packages, fleet, SQLite   │──starts──▶ px-headless --check-package
  └───────────────────────────────────────────┘──starts──▶ px-server (platform mode)

  ┌──────────────────────────┐
  │ apps/studio (px-studio)  │  Dear ImGui panels (UI only)
  └────┬─────────────────────┘
       │ uses everything px-player uses, plus
  ┌────▼─────────────────────┐
  │ editor: projects, scene  │  no UI: undo, selection, picking,
  │ documents, play mode     │  assets, clipboard (unit tested)
  └──────────────────────────┘

            ┌───────────────────────────┐        ┌─────────────────────────┐
            │  apps/player (px-player)  │        │ apps/server (px-server) │
            │  desktop, browser, mobile │        │ apps/headless           │
            └──┬──────────┬─────────┬───┘        └──────┬──────────────────┘
               │          │         │                   │
     ┌─────────▼───┐ ┌────▼──────┐  │   ┌───────────────▼───────────────┐
     │platform_sdl │ │  render   │  ├──▶│ net: GameServer, GameClient,  │  ENet (UDP),
     │ SDL3 window,│ │ interface,│  │   │ protocol, snapshots, loopback │  WebSockets
     │ input, GPU  │─▶ camera,   │  │   └───────────────┬───────────────┘
     │ backend     │ │ scene draw│  │                   │
     └─────────────┘ └────┬──────┘  │                   │
                          │   ┌─────▼───────────────────▼─────┐
                          │   │ runtime: GameSession          │  no graphics,
                          │   │ fixed ticks, input actions,   │  no window,
                          │   │ built-in systems, IScriptHost │  no device
                          │   └──┬─────────┬──────────┬───────┘
                          │      │         │          │
                          │      │  ┌──────▼───────┐  │
                          │      │  │ scripting    │  │   Luau VM (vendored),
                          │      │  │ sandbox,     │  │   sandbox, limits,
                          │      │  │ API, Script  │  │   gameplay API
                          │      │  │ lifecycle    │  │
                          │      │  └──────┬───────┘  │
                    ┌─────▼──────▼──┐◀─────┘  ┌───────▼───┐   ┌─────────────────┐
                    │ scene (ECS)   │────────▶│ physics   │   │ project formats │
                    └──────┬────────┘         └─────┬─────┘   │ (JSON, versions)│
                           │                        │         └────────┬────────┘
                    ┌──────▼────────────────────────▼──────────────────▼───┐
                    │ assets (ids, registry, images)  ─▶  core             │
                    └──────────────────────────────────────────────────────┘
```

Arrows point from a module to the modules it depends on. Each module is a
static library `px_<name>` (alias `px::<name>`) under `engine/<name>/`, with
public headers in `include/px/<name>/`. CMake target dependencies enforce the
boundaries: for example, `runtime` cannot include SDL headers because it does
not link SDL.

## Modules

| Module | Responsibility | Depends on |
|---|---|---|
| `core` | Logging with sinks, `Result`/`Error`, math (`Vec2`, `Rect`), `Color`, `Guid`, sandboxed file access (`IFileSystem`), `FixedStepClock`, frame pacing, limiting and statistics (`FramePacer`, `FrameLimiter`, `FrameStats`), the process's memory (`processMemory`), platform-independent `Key` names, the process sandbox (`Sandbox`: seccomp and Landlock on Linux, ADR 0031) | std only |
| `assets` | `AssetId` (GUID), `AssetRegistry` (with each picture's filtering and detail), image decoding with size limits, PNG writing, mipmaps (`Mipmaps`: smaller copies of smooth pictures and which one to draw, [ADR 0063](docs/adr/0063-high-resolution-mode.md)) | core, stb_image, stb_image_write |
| `shading` | The shader language ([docs/shaders.md](docs/shaders.md), [ADR 0068](docs/adr/0068-shaders.md)): the compiler (text to at most 256 steps for a tiny machine, problems with their line), the machine on the processor (`bake`: a sprite's frame worked out pixel by pixel, the same arithmetic as the GPU renderer's `material.frag.glsl`), params and their settings, the language's words for Studio | core |
| `avatar` | 2D avatars ([docs/avatars.md](docs/avatars.md), [ADR 0038](docs/adr/0038-avatars-and-pixels.md)): the item catalog and art atlas compiled in (made by `tools/make_avatar_items.py`), looks as text (`parseLook`, `normalizeLook`), putting a look's sheet together with its outline, poses and frames | core, assets, nlohmann/json (private) |
| `scene` | Generational entity handles, sparse-set component storage (`Registry`), built-in components, `Scene` (identity, lookup, parent/child hierarchy, world transforms), component descriptors (`ComponentInfo`: fields, ranges, requirements, validation), colliders as shapes (`Colliders.hpp`: which shapes an entity has and where, the body they belong to), drawing layers (`Layers.hpp`: the Layers service's looks, a layer's view by its parallax, repeat copies, [docs/layers.md](docs/layers.md)) | core, assets, physics, shading |
| `physics` | Shapes ([docs/physics.md](docs/physics.md), [ADR 0080](docs/adr/0080-rigid-bodies-with-box2d.md)): `Shapes.hpp` (`Convex`: up to 8 corners and a rounding; distances, sweeps, rays, cutting polygons into convex pieces). `CollisionWorld`, for characters: solid grids and convex shapes (solid, one-way, slopes) filed in spatial buckets, movement of any shape per axis with sliding along slopes, contact flags and ground snapping (`Mover.cpp`), raycasts; `findPath` (A* on a grid over the world). `RigidWorld`, for physics bodies: Box2D behind our own interface, told everything before each step | core, Box2D (private) |
| `project` | Project manifest and scene file formats: parsing, validation, migration, canonical serialization (generic over component descriptors); `px.entities` clipboard documents; prefabs (instantiating, copying, three-way update of copies), animation clips, tilesets and bitmap fonts (`px.font`); game packages (`*.pxpkg`); the starter library manifest (`px.library`); budgets for cheap phones (`checkBudgets`: download, texture memory, texture size, [docs/performance.md](docs/performance.md)) | core, assets, scene, nlohmann/json (private) |
| `scripting` | `ScriptLibrary` (compiles Luau and visual scripts at load), `ScriptVm` (sandbox, memory and CPU limits), `ScriptSystem` (Script instances, lifecycle, events), gameplay API bindings and their machine-readable reference, visual scripts (`Graph`: node catalog generated from the API reference, compiler to Luau) | core, assets, scene, text (private), Luau (private), nlohmann/json (private) |
| `runtime` | `GameSession` (one running game; implements `IScriptHost`), `loadGame`/`startSession`, `TickBlend` (smooth movement: a picture drawn between two ticks, [docs/smooth-movement.md](docs/smooth-movement.md)), input actions and frames (with analog movement), key bindings, touch controls (`TouchControls`: joystick, buttons in millimetres, the creator's and the player's layouts), input scripts, built-in systems (platformer and top-down control, movement, triggers, respawning, animation, avatar poses and players' looks), `ScenePhysics` (the scene and the two physics worlds, tick by tick: bodies move, carry characters, are pushed and weighed down by them; `SceneSolids`: a scene's solids, also for prediction on a player's device), spawning prefabs, saved player data (`PlayerData`), leaderboards (`ILeaderboardStore`, memory store), the store (`IStore`, `MemoryStore` for test purchases; purchase questions and `Purchased`), players joining and leaving (multiplayer sessions), shared movement and camera functions (`Movement.hpp`), texts typing out (`TextTyping.hpp`: when they start, their sounds on each device) | core, scene, physics, project, scripting, avatar, text |
| `audio` | Sound files (WAV, Ogg Vorbis, QOA: probing with limits, decoding, streaming, QOA and WAV writing), the `Mixer` (32 voices, buses, pan, pitch, fades, limiter; no device), `GameAudio` (a running game's sounds, AudioSource components and music) and `SoundLibrary` ([docs/audio.md](docs/audio.md), [ADR 0034](docs/adr/0034-audio.md)) | core, assets, scene, runtime, stb_vorbis (private), qoa.h (private) |
| `text` | Writing systems ([docs/text.md](docs/text.md#right-to-left-and-joined-letters), [ADR 0073](docs/adr/0073-joined-letters-and-right-to-left.md), [ADR 0074](docs/adr/0074-indic-and-south-east-asian-scripts.md)): Unicode 15.1 character data with Indic and USE categories (generated), the bidirectional algorithm (`Bidi.hpp`), the shaper (`Shaper.hpp`: an outline font's compiled GSUB/GPOS/GDEF rules applied as HarfBuzz does, Arabic joining, marks, a cache of shaped paragraphs; HarfBuzz's Indic, Khmer, Myanmar, Thai/Lao and Universal Shaping Engine shapers in `ShaperIndic.cpp`, `ShaperKhmer.cpp`, `ShaperUse.cpp`, syllables in `Syllables.cpp`), line breaking (`LineBreak.hpp`) rich text's tags (`RichText.hpp`, [ADR 0076](docs/adr/0076-rich-text.md)) and typing out (`Typing.hpp`, [ADR 0077](docs/adr/0077-text-effects.md)) | core, project |
| `fontbake` | TrueType/OpenType fonts to bitmap fonts and outline fonts (Studio, `px-headless --bake-font` and `--import-font` only, [ADR 0035](docs/adr/0035-bitmap-fonts.md), [ADR 0072](docs/adr/0072-outline-fonts.md); the font's layout rules read by `Layout.cpp`) | core, assets, project, text, stb_truetype (private) |
| `render` | `IRenderer2D` interface, `Camera2D` (snapping to game or screen pixels; pixel art kept sharp between screen pixels with smooth movement), `TextureCache` (with smooth tilesets laid out with borders: `TileSheet`), `FontCache` (bitmap fonts, and outline fonts drawn by the engine's own rasteriser into growing atlases per size: `OutlineText`) and text layout (shaped paragraphs and lines in reading order for outline fonts and right-to-left text; the built-in font compiled in), scene-to-draw-call extraction (with avatars: `AvatarTextures`, one texture per look), collision debug overlay, particles (`ParticleSystem`, drawn per screen), lighting (a light map through `IRenderer2D::beginLights`; shadows as triangles worked out in `Shadows.cpp` and drawn in a cell per light, layers the darkness does not cover through `keepLights`/`beginLitLayers`, [docs/lighting.md](docs/lighting.md)), panels, bars and buttons ([docs/effects.md](docs/effects.md), [docs/game-ui.md](docs/game-ui.md)), presentation and the player's text size (`computePresentation`, `computeUiScale`, `ScaledRenderer`), device screens for previews (`deviceScreens`), `FrameRecorder` (frames like the last one shown are not drawn again, [ADR 0056](docs/adr/0056-fast-on-cheap-phones.md)), shaded sprites and blend modes (`TextureCache::material`: a shader's picture per frame and params, baked by the renderer, [docs/shaders.md](docs/shaders.md)), screen effects (`ScreenEffects.hpp`: an effect chain planned as passes over pictures, `IRenderer2D::beginEffects`/`endEffects`, the same passes on the processor in `EffectsMachine.cpp`, [docs/screen-effects.md](docs/screen-effects.md)) | core, assets, shading, scene, project, avatar, text |
| `platform_sdl` | SDL3 window, keyboard, gamepads (analog stick, rumble) and touch (fingers with ids in virtual pixels, the screen's density), vibration (Android vibrator, iPhone Core Haptics in `IosHaptics.mm`), the game drawn inside the screen's safe area (Expand, orientation per game), vsync and scaling changes, `SdlRenderer2D` (the classic renderer: implements `IRenderer2D`, render targets), `GpuRenderer2D` (the GPU renderer on SDL_gpu: Vulkan, Direct3D 12, Metal, our own shaders from `shaders/` (screen effects: `effects.frag.glsl`), chosen by itself on computers and phones, the classic renderer for browsers, Android before 10 and a GPU that once stopped the app (`gpu-start.txt`); ADRs 0061, 0062), both `WindowRenderer`s, screenshots, `SdlAudio` (plays a `Mixer` on the audio device) | core, render, audio, SDL3 |
| `net` | Multiplayer: connect tokens (`ConnectToken`), `INetEndpoint` transports (UDP via ENet, WebSockets via cpp-httplib or the browser, combined UDP + WebSocket listening, in-process loopback with simulated latency and loss), the encrypting layer every connection goes through (`Secure`: X25519 handshake, XChaCha20-Poly1305, the server's identity key; ADR 0030), the wire protocol, snapshot replication (`WorldState`, per-field deltas, `SceneReplica`), `GameServer` (authoritative session, players, input buffers, snapshots, giving its game to players who do not have it, keeping a lost player's place for a minute) and `GameClient` (interpolation, prediction, sounds held back until the view reaches them, reconnecting to the kept place), games on the network (`Lan`: the search and the answers on the game port; `GameShare`: the players' download and `GameDownload`, ADR 0050) | core, scene, project, runtime, ENet (private, optional), cpp-httplib (private, optional) |
| `crypto` | Secure random numbers from the OS, BLAKE2b (plain and keyed), Argon2id passwords, EdDSA signatures, X25519 key exchange, XChaCha20-Poly1305, hex/base64url | core, Monocypher (private) |
| `online` | The platform from the engine's side: package checks (load everything, re-encode images as PNG and sounds as QOA, check fonts, simulate), the platform's wire types and JSON, `PlatformClient` (HTTP and HTTPS: accounts, games, friends, leaderboards, pictures), `PlatformPlayerStore`, `PlatformLeaderboardStore`, `PlatformStore` (purchases on game servers), game pictures (`Thumbnail`), package cache, saved login. Desktop and phones | core, crypto, project, runtime, net, nlohmann/json, cpp-httplib (private), stb_image_write (private) |
| `editor` | The editor model without UI: `EditorProject` (create/open by game type, assets, scenes, scripts, graphs, prefabs, animations, tilesets, sounds, fonts made from TrueType), `SceneDocument` (operations, selection, tile painting and fills, snapshot undo), prefab workflow (create, place, apply, revert), picking, `PlayMode`, `LogBuffer`, `Library` (loads and validates the starter library; inserts its objects and files into a project) | core, assets, shading, scene, project, scripting, runtime, audio, fontbake, text |

Applications compose modules:

- **px-player** = project + runtime + audio + render + platform_sdl. Uses SDL3's main
  callbacks (`SDL_AppInit/Iterate/Event/Quit`) instead of owning a blocking
  loop, which is what browser and iOS builds require. The same target is the
  browser player (WebAssembly, `apps/player/web`), the Android app
  (`libmain.so`, `platforms/android`) and the iOS app (an app bundle)
  ([ADR 0026](docs/adr/0026-mobile-apps.md)). Started without a game on
  computers and phones it opens the **launcher** (+ online + Dear ImGui):
  log in, browse games, friends and leaderboards, play; the launcher and
  the game share one window, handed between `Launcher` and `PlayerApp` in
  `main.cpp` ([ADR 0029](docs/adr/0029-launcher-in-the-player.md),
  [docs/launcher.md](docs/launcher.md)). On phones the launcher sizes
  itself in points (44-point buttons, tabs at the bottom when upright,
  inside the safe area); `--check-layout` reads every item of a frame
  through Dear ImGui's test-engine hooks (`third_party/imgui_hooks`) and
  reports small buttons, cut-off words and the notch
  ([ADR 0058](docs/adr/0058-launcher-on-phones.md)).
- **px-headless** = project + runtime + net + audio (+ fontbake). Runs
  games with no graphics (automated playthroughs, mixing their sound with
  `--audio-out`), joins servers as a scripted bot (`--connect`), runs a
  server with several clients in one process over a simulated network
  (`--net-test`) and bakes fonts (`--bake-font`).
- **px-server** = project + runtime + net (+ online): the dedicated
  multiplayer server; with `--platform` it is started by the platform,
  checks tickets and saves players' data. Its traffic is encrypted
  (`net/Secure.cpp`, ADR 0030) and, started by the platform, it locks
  itself into a sandbox before running the game (ADR 0031). No graphics,
  no window.
- **px-platform** = `services/platform` (+ online, net, crypto, SQLite,
  cpp-httplib, Mbed TLS): the platform service ([docs/platform.md](docs/platform.md),
  [ADR 0021](docs/adr/0021-platform-service.md)), over HTTP and HTTPS. It
  also serves the website (`/play`, built into it from
  `services/platform/web`: games, people's pages, communities, moderation, made for phones too: [ADR 0057](docs/adr/0057-website-on-phones.md);
  [docs/website.md](docs/website.md)) and the WebAssembly player.
  Communities, posts and reports about them (`Communities.cpp`), groups
  with members, roles, requests, bans, a shout and a log (`Groups.cpp`,
  [ADR 0078](docs/adr/0078-groups.md)) and the
  word list (`TextFilter.cpp`, [ADR 0037](docs/adr/0037-website-communities-and-moderation.md))
  and Pixels, the catalog and avatars (`Economy.cpp`, a ledger;
  [ADR 0038](docs/adr/0038-avatars-and-pixels.md)), the home page's rows,
  recommendations and charts (`Discover.cpp`;
  [ADR 0039](docs/adr/0039-website-home-and-charts.md)), messages between
  friends (`Messages.cpp`) and Pixels+ and Pixel packs (`Economy.cpp`;
  [ADR 0040](docs/adr/0040-website-sidebar-messages-and-pixels-plus.md)),
  paid games, passes, purchases from game servers and Creations
  (`Sales.cpp` with `sell()` in `Economy.cpp`;
  [ADR 0041](docs/adr/0041-paid-games-and-in-game-purchases.md)),
  join friends, presence and invitations (`Social.cpp`,
  [ADR 0027](docs/adr/0027-friends-presence-and-blocking.md)) and
  leaderboards (`Leaderboards.cpp`, [ADR 0028](docs/adr/0028-leaderboards.md))
  share the service's context (`ServiceContext.hpp`), as do accounts and
  email (`Accounts.cpp`, `Mail.cpp`: an SMTP client on Mbed TLS,
  [ADR 0032](docs/adr/0032-accounts-and-email.md)) and operations
  (`Operations.cpp`: `/healthz`, `/metrics`, online backups and restoring,
  trusted proxies, certificate renewal; [ADR 0033](docs/adr/0033-deployment-and-operations.md)).
  It runs untrusted content only in child processes (px-headless for upload
  checks, px-server for games), which it starts with a clean environment
  and limits, and which sandbox themselves. The `Dockerfile` builds an image
  with the three programs ([docs/deployment.md](docs/deployment.md)).
- **px-studio** = editor + audio + render + platform_sdl + Dear ImGui. Panels draw
  and call `px_editor`; they hold only UI state, so the UI toolkit can be
  replaced without touching editing logic ([ADR 0013](docs/adr/0013-studio-ui-dear-imgui.md),
  [ADR 0015](docs/adr/0015-studio-architecture.md)). Desktop only; games never
  use ImGui (px-player links it only for the launcher). The start page, the
  tabbed toolbar and the Help panel are UI only too: templates are data read
  and built by `editor/Templates`, the icons are a picture compiled in, and
  explanations come from the tooltips and component descriptors
  ([ADR 0043](docs/adr/0043-studio-2.md)). Pixel art in the UI is drawn with
  hard pixels and the interface fonts are compiled in ([ADR 0044](docs/adr/0044-sharp-studio.md)).
  Colours come from a theme, and the guides are read inside Studio
  (`editor::markdown`, no UI, unit tested; [ADR 0045](docs/adr/0045-studio-look-and-guides.md)).
  The script editor's text, editing rules, Luau colours and suggestions are
  `editor::code` (no UI, unit tested); Studio's `CodeEditorView` draws them
  ([ADR 0046](docs/adr/0046-own-code-editor.md)).

**Game tree.** Every scene has twelve service entities (World, Atmosphere,
Layers, Loads First, Shared, Server Scripts, Server Vault, Player Screen, Player
Setup, Audio, Teams, Chat; `scene/Services.hpp`). The World's entities are
the scene's ordinary top-level ones; when a game starts,
`runtime::takeStorage` takes what Shared and Server Vault hold out of the
world (servers and clients alike), and snapshots leave out Server Scripts.
Module scripts are entities with a `ModuleScript` component;
`require(name)` finds them by name ([ADR 0047](docs/adr/0047-game-structure.md)).

**Client scripts.** Loads First, Player Setup and Player Screen hold each
player's own items. A `ScriptSystem` with the client realm runs their
scripts (`runtime::ClientScripts`): in a single-player `GameSession` over
its scene after each tick, in a `GameClient` over its view. Which entities
each realm sees and changes is decided in one place
(`ScriptSystem::canSee` / `canChange`); the server's session drops the
client items and replication neither sends them nor numbers them. The two
sides exchange `RemoteMessage`s (protocol `ToServer` / `ToPlayer`), limited
in size and rate. `project::playerPackage` makes the players' download
without server code; the platform keeps it beside the full package
([ADR 0048](docs/adr/0048-client-scripts.md)).

**Chat.** `GameSession::say` is the chat's authority: it applies the
project's chat settings, the rate limit and `cleanChat` (the engine's
`TextFilter`, shared with the platform, plus hidden contact details), gives
the line to the scripts and queues it for everyone. `GameServer` relays
lines (`ChatSay` / `ChatLine`), skipping pairs where one blocked the other
(blocks come in the join ticket), and forwards reports with the reported
player's recent lines through `runtime::IChatReports`
([ADR 0049](docs/adr/0049-chat.md)).

**Generated content.** `examples/` (what beginners start from, listed by
the launcher), `library/` (Studio's Toolbox), `templates/` and `testgames/`
(the test games, [docs/test-games.md](docs/test-games.md),
[ADR 0059](docs/adr/0059-test-games.md)) are written by scripts in `tools/`
and saved through `px-headless --resave`. The test games are played to the
end in ctest and on the phone checks, so every engine change is tried on a
smooth high-resolution game, sprites turning to any angle, physics bodies
(crates, balls, plates, impulses) and an isometric map whose depth and heights its
scripts work out ([ADR 0060](docs/adr/0060-test-games-2.md)).

## Key boundaries

**Engine vs platform services.** Games never talk to a network service:
scripts have no network access, and a game runs from a project folder or a
package. The programs do: `online::PlatformClient` is the only way they
reach the platform (log in, publish, join, saved data), and the platform
reaches games only by starting px-server and px-headless processes.

**Scripting vs runtime.** `scripting` does not depend on `runtime`. Every
script action that changes game state goes through `IScriptHost`, which
`GameSession` implements. That seam is where a dedicated server will
validate and replicate changes, and why scripts cannot reach anything the
host does not offer. Scripts are content: they are compiled from the
project when it loads and never linked into the engine.

**Authority (realms).** Script VMs run in the *authority* realm (local
session now, server later) or the *client* realm. Authority-only API
members do not exist in client VMs (ADR 0011).

**Simulation vs presentation.** `runtime` owns game state and advances only
in fixed ticks from `InputFrame`s. Rendering reads the scene after ticks and
never changes it. This is what lets the same simulation run on a server.

**Client vs server.** Clients send only `InputFrame`s; the server runs the
one authoritative `GameSession` (all scripts) and sends delta snapshots of
the replicated components. Clients draw other entities interpolated and
predict their own character with the same movement functions the server
uses ([multiplayer.md](docs/multiplayer.md), [ADR 0018](docs/adr/0018-multiplayer-networking.md)).
The protocol only needs reliable and unreliable messages, so servers serve
UDP (desktop, mobile) and WebSockets (browsers) at once, to the same game
([ADR 0024](docs/adr/0024-websockets-for-browsers.md)).

**Content vs code.** Games are data: a project folder with a manifest,
scenes and assets. Assets are referenced by GUID, never by path; paths appear
only in the asset registry and are validated to stay inside the project. The
starter library behind Studio's Toolbox is content too (`library/`, generated
by `tools/`): inserting an item copies its files into the project with the
library's GUIDs, so a project never depends on the library at run time and
repeated inserts reuse the same assets ([library-format.md](docs/library-format.md)).
Templates (`templates/`) are content as well: a level template names library
objects and draws tile maps as text, so it is built from the library into a
new project and stays in step with it ([templates.md](docs/templates.md)).

**Editor vs engine.** `editor` may use any engine module but no UI or SDL;
engine modules never depend on `editor`. Studio plays games with the same
`GameSession` as `px-player`, on a copy of the edited scene.

**Backends behind interfaces.** SDL types never leave `platform_sdl`.
`render` talks to `IRenderer2D`; `runtime` talks to `CollisionWorld`; project
loading talks to `IFileSystem`.

## Data flow of one frame (px-player)

1. SDL delivers events → `SdlPlatform::processEvent` updates key states.
2. `SDL_AppIterate` → `FixedStepClock` decides how many ticks to run.
3. Per tick: key states → `KeyBindings` → `InputFrame` (held + pressed bits)
   → `GameSession::tick`, which runs, in order: script `Start`/`Tick`,
   moving solids, platformer control, kinematic movement, trigger events to
   scripts, kill plane, animation, cameras. Destroys and script events are
   flushed after each script phase (docs/scripting.md#execution-order).
   The tick's sounds (`GameSession::sounds`) go to `GameAudio::play`.
4. Sound: `GameAudio::update` follows the scene (entity sounds, AudioSource
   components, music, the camera as listener); SDL's audio thread asks the
   `Mixer` for samples on its own.
5. Render: `cameraForScene` → `renderScene` (grouped by layer, each layer through its own view: parallax, repeats, tint, sorting by height; culled, pixel-
   snapped draw calls, texts with `FontCache`) → HUD (objective and messages set by scripts, script
   errors) → `SdlRenderer2D` → SDL scales the virtual resolution to the window.

Online (`--connect`/`--host`), step 3 becomes: `GameClient::receive` (new
snapshots, reconciliation), then per tick `GameClient::tick` (send the input
frame, predict the own character), then `GameClient::updateView` (interpolate
the other entities into the view scene, place the own character, camera);
the view scene is rendered the same way. With `--host` a `GameServer` ticks
in the same loop.

Loading: `runtime::loadGame` reads `project.json`, the start scene and every
script (compiling them, so syntax errors surface before play), producing an
immutable `LoadedGame`. `startSession` creates a `GameSession` from it;
restart (R) starts a new session, reload (F5) loads a new `LoadedGame`.

## Error handling and logging

- Module boundaries return `Result<T>` / `Status`; no exceptions cross them.
  (nlohmann/json throws internally; `project` converts to `Result`.)
- Error messages are written for creators and name the file and the JSON path,
  e.g. `level1.scene.json: entities[3] ('Player').components.PlatformerController:
  unknown field 'jumpspeed' (did you mean 'jumpSpeed'?)`.
- A missing or corrupt texture is logged once and drawn as a magenta/black
  checkerboard; a game never crashes because of one bad asset.
- `px::log` writes to stderr and to registered sinks (Studio's Output panel is a
  `LogBuffer` sink).

## What is deliberately simple for now

| Simplification | Why acceptable now | When it changes |
|---|---|---|
| The platform is one process with SQLite; game servers run as sandboxed child processes on the same computer (in its container) | A community on one server; backups are online and restorable; the whole loop runs and is tested anywhere | PostgreSQL, several service instances and separate game server hosts (ADR 0021, 0033) |
| `SDL_Renderer` backend, no custom shaders | Runs everywhere SDL runs, including WebGL and mobile | Lighting/shader milestone: GPU backend behind `IRenderer2D` (ADR 0003) |
| Two physics worlds: our own for characters, Box2D for bodies, told about each other every tick ([ADR 0080](docs/adr/0080-rigid-bodies-with-box2d.md)); no joints; on players' devices bodies are shown, not predicted | Characters keep feeling as they did, to the last digit; both are deterministic and testable | Joints (Milestones 53, 54), prediction of bodies (Milestone 56) |
| World transforms computed on demand (no cache) | Shallow hierarchies, small scenes | Cache with dirty flags when profiling shows deep hierarchies matter |
| Studio undo stores whole-scene snapshots | Correct by construction; ~1.7 ms and 3.7 MB per step at 10,000 entities | Diff-based snapshots for large worlds (ADR 0015) |
| `SpriteAnimation` (frames inline in the scene) kept next to `Animator` (clip assets) | Older content and simple loops keep working | Merge into `Animator` with a migration when the scene format next changes |
| Debug text via SDL's 8x8 font | HUD only | Real text rendering (font assets) before Studio UI work in games |
| Keyboard only | Desktop prototype | Gamepad and touch in Milestone 7 (gamepad may come earlier) |
| Built-in component types only; scripts reach components through a fixed API | Keeps the API reviewable and versioned | Descriptors exist (ADR 0014); exposing them to scripts is an API decision for later |
| No `require`; visual scripts have no functions or sub-graphs | Behaviours are small; several can sit on one entity and talk through `Events` | `require` of script assets by id, then graph functions |
| Prefab copies are stored in full in scenes and updated from Studio | Scenes load without prefab files; copies keep their own changes (ADR 0019) | Nested prefab editing and per-copy override views when creators need them |
| One script VM per session, limits per callback | Single-player | Per-tick total budgets and isolated server processes (Milestones 4/6) |
