# Architecture Decision Records

| ADR | Title | Status |
|---|---|---|
| [0001](0001-language-build-and-naming.md) | C++20, CMake, and brand-neutral naming | Accepted |
| [0002](0002-dependency-management.md) | Dependency management | Accepted |
| [0003](0003-platform-layer-and-rendering.md) | SDL3 platform layer and the renderer abstraction | Accepted |
| [0004](0004-physics.md) | Own kinematic collision first, Box2D later | Accepted |
| [0005](0005-scene-model.md) | Scene model: own ECS with GUID identity | Accepted |
| [0006](0006-project-format.md) | Project format: versioned JSON with GUID references | Accepted |
| [0007](0007-deterministic-simulation.md) | Fixed-tick simulation driven by input frames, separate from presentation | Accepted |
| [0008](0008-scripting-luau.md) | Luau for creator scripting | Accepted, implemented |
| [0009](0009-luau-integration.md) | Vendor a minimal Luau subset | Accepted |
| [0010](0010-script-execution-model.md) | Script execution model: behaviours, order, failure policy, limits | Accepted |
| [0011](0011-script-realms.md) | Script realms and server authority | Accepted |
| [0012](0012-browser-runtime.md) | Browser runtime: feasibility and timing | Accepted |
| [0013](0013-studio-ui-dear-imgui.md) | Dear ImGui for Studio's UI, behind an editor model | Accepted |
| [0014](0014-component-descriptors.md) | Component descriptors as the single source of truth | Accepted |
| [0015](0015-studio-architecture.md) | Studio architecture: a UI-free editor model with snapshot undo | Accepted |
| [0016](0016-scene-hierarchy.md) | Scene hierarchy: parent links in the scene, computed world transforms | Accepted |
| [0017](0017-game-types-and-starter-library.md) | Game types and a starter library copied into projects | Accepted |
| [0018](0018-multiplayer-networking.md) | Multiplayer: authoritative server, input-only clients, delta snapshots | Accepted |
| [0019](0019-prefabs.md) | Prefabs: copies tracked by derived ids, updated by three-way merge | Accepted |
| [0020](0020-visual-scripting.md) | Visual scripting compiles graphs to Luau | Accepted |
| [0021](0021-platform-service.md) | The platform is a C++ service in this repository, on HTTP and SQLite | Accepted |
| [0022](0022-connect-tokens-and-game-sessions.md) | Signed connect tokens and platform-managed game sessions | Accepted |
| [0023](0023-saved-player-data.md) | Saved player data is loaded before joining and accessed synchronously | Accepted |
| [0024](0024-websockets-for-browsers.md) | Browsers join game servers over WebSockets | Accepted |
| [0025](0025-tls-with-mbed-tls.md) | HTTPS and secure WebSockets with Mbed TLS | Accepted |
| [0026](0026-mobile-apps.md) | Android and iOS apps from the same player | Accepted |
| [0027](0027-friends-presence-and-blocking.md) | Friends, presence and blocking in the platform | Accepted |
| [0028](0028-leaderboards.md) | Leaderboards declared by games, kept by the platform | Accepted |
| [0029](0029-launcher-in-the-player.md) | The launcher lives in px-player, drawn with Dear ImGui | Accepted |
| [0030](0030-encrypted-game-traffic.md) | Game traffic is encrypted end to end, with the server's key in the ticket | Accepted |
| [0031](0031-game-server-isolation.md) | Game servers and upload checks lock themselves down | Accepted |
| [0032](0032-accounts-and-email.md) | Accounts get email through the platform's own SMTP client | Accepted |
| [0033](0033-deployment-and-operations.md) | One container image; the platform does its own TLS, backups and metrics | Accepted |
| [0034](0034-audio.md) | Our own mixer on SDL's audio device; the platform stores sounds as QOA | Accepted |
| [0035](0035-bitmap-fonts.md) | Text uses bitmap fonts baked in Studio; players never read TrueType | Accepted |
| [0036](0036-ready-to-run-downloads.md) | A ready-to-run Windows download, built by CI, and a tutorial inside Studio | Accepted |
| [0037](0037-website-communities-and-moderation.md) | The website: communities, likes, a word list and a website on your own computer | Accepted |
| [0038](0038-avatars-and-pixels.md) | Avatars drawn in code, looks as text, and Pixels as a ledger of test money | Accepted |
| [0039](0039-website-home-and-charts.md) | Website 2.0: a home page, recommendations from likes and plays, charts and community settings | Accepted |
| [0040](0040-website-sidebar-messages-and-pixels-plus.md) | Website 3.0: a sidebar, search in four places, messages between friends, and Pixels+ in test mode | Accepted |
| [0041](0041-paid-games-and-in-game-purchases.md) | Paid games and things sold in games, for Pixels, with the engine asking | Accepted |
| [0042](0042-engine-power.md) | Engine power: effects drawn per screen, physics on the kinematic world, UI as input | Accepted |
| [0043](0043-studio-2.md) | Studio 2.0: templates as data built from the Toolbox, UI-only start page, toolbar and explanations | Accepted |
| [0044](0044-sharp-studio.md) | A sharp Studio: hard pixels for pixel art, real interface fonts compiled in | Accepted |
| [0045](0045-studio-look-and-guides.md) | Studio's look: themes with a palette, icons by kind, guides read inside Studio | Accepted |
| [0046](0046-own-code-editor.md) | Studio's own code editor: the text and Luau knowledge in engine/editor, a thin view in Studio | Accepted |
| [0047](0047-game-structure.md) | The game tree: services as fixed entities in each scene, module scripts found by name | Accepted |
| [0048](0048-client-scripts.md) | Client scripts run in their own VM over the player's own items; messages cross the line; players download no server code | Accepted |
| [0049](0049-chat.md) | Chat is checked and cleaned where the game is decided; the creator chooses free text, phrases or nothing | Accepted |
| [0050](0050-phones-join-online-games.md) | Phones find games on the network by asking, get the game from the server, and pick platform servers from a list | Accepted |
| [0051](0051-staying-connected.md) | A lost player's place is kept for a minute; their program reconnects by itself | Accepted |
| [0052](0052-touch-controls-analog-vibration.md) | Touch controls sized in millimetres, analog movement in every input frame, vibration from scripts | Accepted |
| [0053](0053-touch-layouts.md) | Touch layouts: the creator's in project.json, each player's per game on top | Accepted |
| [0054](0054-screen-shapes.md) | The game drawn inside the safe area; Expand grows its screen; each game chooses how phones are held | Accepted |
| [0055](0055-screens-that-scale.md) | The player's text sized in points; creators scale screen items on phones; Studio previews devices | Accepted |
| [0056](0056-fast-on-cheap-phones.md) | Frames like the last one are not drawn again; pacing, a battery saver and budgets for cheap phones | Accepted |
| [0057](0057-website-on-phones.md) | The website on phones: touch sizes only for touch, safe areas, keyboard hints and a phone audit in CI | Accepted |
| [0058](0058-launcher-on-phones.md) | The launcher on phones: finger sizes, tabs at the bottom, keyboards for each field and a layout check through Dear ImGui's test hooks | Accepted |
| [0059](0059-test-games.md) | Test games: generated like the examples, played to the end in ctest and on phones | Accepted |
| [0060](0060-test-games-2.md) | Test games 2: a physics puzzle and an isometric island, made by scripts on today's engine | Accepted |
| [0061](0061-gpu-renderer.md) | The GPU renderer: IRenderer2D on SDL's GPU interface, the SDL renderer still presenting, checked picture by picture against the classic renderer | Accepted |
| [0062](0062-gpu-renderer-on-phones.md) | The GPU renderer on phones, chosen by itself; the classic renderer for browsers, older phones and a GPU that stopped the app; picture checks on emulated phones | Accepted |
| [0063](0063-high-resolution-mode.md) | High-resolution mode: the Smooth look, picture detail, mipmaps made on the processor for both renderers, borders around smooth tiles, movement by screen pixels | Accepted |
| [0064](0064-smooth-movement.md) | Smooth movement: a movement setting beside the look, pictures drawn between ticks (turns the short way round), pixel-art sampling in both renderers (a pixel-art shader), the own character online between its predicted ticks | Accepted |
| [0065](0065-cameras.md) | Cameras 2.0: zoom, turning, several cameras in areas of the screen (a clip in both renderers), shake from the game's time, follow settings and bounds as Camera fields saved only when changed, the world's zoom on phones and tablets, cameras replicated (protocol 12) | Accepted |
| [0066](0066-layers.md) | Layers and parallax: Layer items in a Layers service name layer numbers and give them parallax, drifting, repeating, a tint, hiding and sorting by height; each layer drawn through its own view of every camera; Studio's Layers window, parallax preview and draw-order commands; layers replicated (protocol 13) | Accepted |
| [0067](0067-posts-2.md) | Posts 2.0: replies one level deep with a page per post, pictures checked and written again in the sandboxed checker (upright, at most 1600 pixels, hidden data gone) and stored by hash, links found in the page that ask before leaving the site, six reactions, mentions of real accounts, notifications with a mention setting, an example community | Accepted |
| [0068](0068-shaders.md) | Shaders: a small Luau-like language compiled to at most 256 steps for a tiny machine (no endless loops, no NaN, reads only its own frame), run by one GPU shader of our own on every graphics interface and by the same machine on the processor for the classic renderer and browsers; each frame and param set baked into a picture; sprite shader, params and blend modes (normal, add, multiply), replicated (protocol 14); Studio's shader editor with a live preview, Inspector params and seven Toolbox shaders | Accepted |
| [0069](0069-screen-effects.md) | Screen effects: a Screen Effects service whose items (Glow, ColorGrade, Blur, Distortion, RetroScreen, ScreenShader) run in order on the captured picture, under or over the screen items; one plan of passes worked out the same on the graphics chip and on the processor (limited sizes there); a player setting to turn them off; scripts and replication (protocol 15); a Studio preview, twelve Toolbox looks | Accepted |
| [0070](0070-soft-light-and-shadows.md) | Soft light and shadows: light shapes (spotlights, the sun, hard edges, bands, a size for soft shadows), ShadowCaster (box, circle, a picture's outline, a tilemap's tiles), shadows as triangles worked out on the processor and drawn the same way by both renderers in a cell per light, layers the darkness does not cover (`Layer.lit`), protocol 16, Studio gizmos and Toolbox items | Accepted |
| [0071](0071-normal-maps-and-colour.md) | Lighting: normal maps (Sprite and Tilemap `normalMap`, a normal picture drawn again in the maps' colours and each light's cell multiplied by one shading program, on the graphics chip or the processor), light heights, coloured shadows, light detail, protocol 17, Studio's Normal Map window | Accepted |
| [0072](0072-outline-fonts.md) | Outline fonts: the letters' shapes in the engine's own strict format (`*.pxfont`, made by Studio from TTF/OTF), drawn by the engine at any size and at the screen's pixels, kerning, pixel-art outline fonts, `Text.size`, the engine's own words in the game's font (`settings.display.uiFont`), protocol 18; Milestone 47 split into 47a/47b/47c | Accepted |
| [0073](0073-joined-letters-and-right-to-left.md) | Joined letters and right to left: Unicode's bidi order, Arabic joining, the font's GSUB/GPOS/GDEF rules compiled into the outline font (format 2) and applied like HarfBuzz, checked against it; `Text.direction`, protocol 19; the rest of Milestone 47 split into 47c (Indic, South-East Asian) and 47d (CJK) | Accepted |
| [0074](0074-indic-and-south-east-asian-scripts.md) | Indic and South-East Asian scripts: HarfBuzz 8.3's Indic, Khmer, Myanmar, Thai/Lao and Universal Shaping Engine shapers ported onto the engine's shaper (syllables, reordering, per-syllable features, HarfBuzz's quirks), Unicode's Indic and USE categories, checked against HarfBuzz on 15 scripts with Noto Sans; Studio's writing systems for outline fonts | Accepted |
| [0075](0075-chinese-japanese-korean.md) | Chinese, Japanese and Korean: `.pxfont` version 3 (packed outlines unpacked as needed), kerning classes cut down to the kept letters, atlases that let go of letters, CJK character sets, fallback fonts, Unicode line breaking (UAX #14), Studio's text boxes with the computer's fonts | Accepted |
| [0076](0076-rich-text.md) | Rich text: tags in a Text's words when `richText` is on (protocol 20), never failing; one paragraph shaped whole with a style per letter; bold and slanted letters made by the engine (new outlines for smooth fonts, pixel-art bold and slant for the rest); lines and pictures in the layout; Studio's buttons; `RichText.escape/plain`; Milestone 48 split into 48a (rich text) and 48b (text effects) | Accepted |
| [0077](0077-text-effects.md) | Text effects: `[wave]`, `[shake]`, `[speed=N]`, `[pause=N]` tags; the text laid out whole, letters moved or hidden where they are drawn (exact: sine and hash of game time, whole texels for pixel art); typing out as a replicated start time (`Text.typingSpeed`, protocol 21); `skipTyping/restartTyping/isTyping`; the typing sound made on each device | Accepted |
| [0078](0078-groups.md) | Groups: ranked roles (owner 255, others 1 to 254) with five permissions (shout, accept, members, edit, log), people manage only those below them; a deleted role's members move down; the shout on members' home pages; join requests, bans, a log; main groups on people's pages; database version 11; Milestone 49 split into 49a (the website) and 49b (games owned by groups, Studio, scripts) | Accepted |
| [0079](0079-group-games.md) | Games of groups: owned by the group's owner (`games.group_id`, database 12; earnings, limits and moderation unchanged, no group funds), a sixth permission `games` (32) checked by `managesGame`, moving games in and out by the one who gets the earnings, "by GROUP" on the website, launcher and Studio; players' groups given to game servers with saved data for `Groups.of/isIn/rankIn/roleIn`; `testGroups` in project.json for playing without a platform | Accepted |
| [0080](0080-rigid-bodies-with-box2d.md) | Rigid bodies with Box2D 3.2, vendored behind `px::physics::RigidWorld` (told the whole world before each step, the same result everywhere); circle, capsule and polygon colliders that turn with their entity; characters stay kinematic on our own mover, now for every shape, and push, weigh on and ride bodies; edges, seams and holes of tile levels; scene format 6 keeps old games' boxes upright, protocol 22; Fit to Picture in Studio | Accepted |

New ADRs: copy [0000-template.md](0000-template.md).
