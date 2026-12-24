# Project format

Current versions: project manifest **2**, scene **3**, prefab **1**,
animation **1** ([animation.md](animation.md#file-format)), tileset **1**
([tilesets.md](tilesets.md#file-format)), graph **1**
([visual-scripting.md](visual-scripting.md#files)).
Starter library manifests and `px.entities` objects are described in
[library-format.md](library-format.md).

A game project is a folder:

```
my-game/
  project.json            manifest (required, this exact name)
  scenes/*.scene.json     scenes
  prefabs/*.prefab.json   prefabs (docs/prefabs.md)
  animations/*.anim.json  animation clips (docs/animation.md)
  tilesets/*.tileset.json what the tiles of a tileset image are (docs/tilesets.md)
  scripts/*.luau          Luau scripts (docs/scripting.md)
  graphs/*.graph.json     visual scripts (docs/visual-scripting.md)
  shaders/*.shader        shaders: how sprites' pictures look (docs/shaders.md)
  assets/...              textures and other assets
  .px/publish.json        Studio: which platform game this project is published as (not part of the game)
```

Only `project.json` and the files its assets name are part of the game:
publishing packs exactly those into a game package
([platform.md](platform.md#game-packages)).

Every file is UTF-8 JSON. Loading is **strict**: unknown fields, wrong types
and out-of-range values are errors that name the file and the JSON path, with
a spelling suggestion when a field or component name is close to a known one.

All paths inside a project are relative, use `/`, and may not contain `..`,
`:` or a leading `/`. Symbolic links that resolve outside the project folder
are refused.

## Identifiers

Assets, scenes, entities and projects are identified by GUIDs
(`"xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx"`). Files refer to each other only by
GUID; file paths appear in exactly one place, the manifest's asset list. Moving
or renaming a file therefore means editing one `path` entry.

A `thumbnail.png` in the project folder (not listed as an asset, not part of
the game) is the game's picture on a website: Studio and
`px-headless --publish` send it, and `--examples` uses it
([website.md](website.md#your-games-on-the-website)).

## project.json

```json
{
  "format": "px.project",
  "formatVersion": 2,
  "id": "af5d3a02-6054-58d1-a81c-23a97281ae0f",
  "name": "Example Platformer",
  "engineVersion": "0.3.0",
  "startScene": "e0464a98-2756-52ff-8acd-37c81877ff1a",
  "settings": {
    "gameType": "platformer",
    "tickRate": 60,
    "display": { "virtualResolution": [320, 180], "scaling": "integer", "windowScale": 3 },
    "scripting": { "apiVersion": 1 }
  },
  "input": {
    "actions": {
      "move_left": ["Left", "A"],
      "move_right": ["Right", "D"],
      "jump": ["Space", "Z", "Up", "W"]
    }
  },
  "assets": [
    { "id": "782c3432-...", "type": "texture", "name": "Tiles", "path": "assets/tiles.png", "filter": "nearest" },
    { "id": "e0464a98-...", "type": "scene", "name": "Level 1", "path": "scenes/level1.scene.json" },
    { "id": "4be1b3f2-...", "type": "script", "name": "Coin", "path": "scripts/coin.luau" }
  ]
}
```

| Field | Required | Meaning |
|---|---|---|
| `format`, `formatVersion` | yes | `"px.project"`, `2` |
| `id` | yes | project GUID |
| `name` | yes | display name, not empty |
| `description` | no | a few sentences about the game, at most 1000 bytes: the description of a new game on a website ([website.md](website.md#your-games-on-the-website)). Saved only when not empty; engines before 0.12.0 refuse a project with it |
| `engineVersion` | no | engine version that last saved the file (informational) |
| `startScene` | yes | GUID of a `scene` asset |
| `settings.gameType` | no (`"platformer"`) | the kind of game: `"platformer"` (side view with gravity) or `"topdown"` (seen from above). Studio uses it to choose the player preset, default input actions and which Toolbox items to show; the runtime does not depend on it (movement comes from the player's controller component) |
| `settings.tickRate` | no (60) | fixed simulation steps per second, 1-240 |
| `settings.display.virtualResolution` | no ([320, 180]) | logical screen size in pixels |
| `settings.display.scaling` | no (`"integer"`) | `"integer"` (whole-number scale, crisp pixels) or `"letterbox"` |
| `settings.display.windowScale` | no (3) | initial desktop window size multiplier, 1-16 |
| `settings.scripting.apiVersion` | no (1) | scripting API version the project was written for; newer than the engine's is refused |
| `settings.chat.mode` | no (`"free"`) | what players may say in the chat: `"free"`, `"phrases"` (only the quick phrases) or `"off"` ([chat.md](chat.md)); written only when not the default |
| `settings.chat.phrases` | no (the default ones) | the quick phrases: up to 24 texts of 1 to 40 bytes |
| `settings.display.orientation` | no (`"auto"`) | how phones and tablets are held: `"landscape"`, `"portrait"`, `"any"` (turns with the phone) or `"auto"` (landscape when the resolution is wider than tall); written only when not `"auto"` ([input-devices.md](input-devices.md#screen-shapes)) |
| `settings.display.screenScale` | no | how much larger the game's screen items are drawn on phones and tablets: `{"phones": 1.5, "tablets": 1.25}`, each 1 to 3 (1: as designed, the default); written only when not 1 ([game-ui.md](game-ui.md#phones-and-tablets)) |
| `settings.display.worldZoom` | no | how much closer every camera shows the world on phones and tablets: `{"phones": 1.5, "tablets": 1.2}`, each 0.5 to 4 (1: as on a computer, the default); written only when not 1 ([cameras](cameras.md#phones)) |
| `settings.display.fit` | no (`"bars"`) | screens shaped unlike the game: `"bars"` (its exact size, black borders) or `"expand"` (its screen grows on the longer side, up to twice as long); written only when `"expand"` |
| `settings.display.look` | no (`"pixel"`) | the game's look: `"pixel"` (pixel art, scaled by whole numbers) or `"smooth"` (high-resolution art); Studio's imports and new fonts follow it, and so does `movement` unless it is given; written only when `"smooth"` ([high-resolution.md](high-resolution.md)) |
| `settings.display.movement` | no (as the look: `"pixel"` for the Pixel look, `"smooth"` for the Smooth look) | how things move on the screen: `"pixel"` (by whole game pixels) or `"smooth"` (by the screen's pixels and between ticks, pixel-art sprites drawn with pixel-art sampling); only drawing changes, never the game; written only when it differs from what the look gives ([smooth-movement.md](smooth-movement.md)) |
| `settings.display.uiFont` | no (the small pixel font) | a font asset for the engine's own words on the game's screen: the objective line, the control hints, "LEVEL COMPLETE!", the touch buttons' labels ([text.md](text.md#the-engines-own-words)); written only when set; engines before 0.47.0 refuse it |
| `settings.display.fallbackFonts` | no (none) | a list of at most 8 outline font assets (`*.pxfont`, no font twice) that stand in for letters a text's own font lacks, tried in order ([text.md](text.md#fallback-fonts)); written only when not empty; engines before 0.47.3 refuse it |
| `settings.touchControls.show` | no (`true`) | `false`: no built-in touch controls on phones (the game draws its own; the pause button stays) ([input-devices.md](input-devices.md#your-layout)) |
| `settings.touchControls.stick` | no (automatic) | the joystick's (or direction pad's) resting place: `"at": [x, y]`, its centre as a share of the screen (0 to 1), and `"size"`, its width in millimetres (14 to 40) |
| `settings.touchControls.buttons` | no (one for each of the first four actions that are not `move_`) | up to 8 buttons: `"action"` (one of the project's actions, once each), and optionally `"label"` (up to 8 letters), `"at"` and `"size"` (6 to 30 mm). The whole `touchControls` object is written only when not the default |
| `input.actions` | no | action name → list of default keys. At most 32 actions; names use `a-z`, `0-9`, `_`. Order defines action ids. |
| `products` | no | up to 50 things the game sells `{id, name, description?, price, kind?: "pass"\|"consumable"}` ([store.md](store.md)); ids as leaderboards', names up to 40 characters, descriptions up to 200, prices 1-1000000 Pixels |
| `testGroups` | no | up to 10 groups `{id, name, role?: "Member", rank?: 1}` that players are in when the game runs in Studio or without a platform ([scripting.md](scripting.md#groups)); ids are whole numbers from 1 (no two the same), names up to 40 characters, roles up to 30, ranks 1-255; written only when there are some |
| `leaderboards` | no | up to 8 boards `{id, title, order?: "highest"\|"lowest", format?: "number"\|"time"}` that scripts submit scores to ([leaderboards.md](leaderboards.md)); ids use `a-z`, `0-9`, `_` (1-32), titles up to 40 characters |
| `assets` | no | asset list, see below; at most 10 000 entries |

Key names: `A`-`Z`, `0`-`9`, `Space`, `Enter`, `Escape`, `Backspace`, `Tab`,
`Left`, `Right`, `Up`, `Down`, `LeftShift`, `RightShift`, `LeftCtrl`,
`RightCtrl`, `LeftAlt`, `RightAlt`, `F1`-`F12` (case-insensitive). Keys are
physical positions, so `W`/`A`/`S`/`D` stay in place on non-QWERTY layouts.

Standard actions used by built-in components: `move_left`, `move_right` and
`jump` (`PlatformerController`); `move_left`, `move_right`, `move_up` and
`move_down` (`TopDownController`). New projects get the set for their game
type, each on the arrow keys and WASD (plus Space and Z for jumping).

### Assets

| Field | Required | Meaning |
|---|---|---|
| `id` | yes | asset GUID, unique |
| `type` | yes | `"texture"`, `"scene"`, `"script"`, `"graph"`, `"prefab"`, `"animation"`, `"tileset"`, `"sound"`, `"font"` or `"shader"` |
| `path` | yes | file path inside the project |
| `name` | no | label for tools (defaults to the path) |
| `filter` | no (`"nearest"`) | textures only: `"nearest"` for pixel art, `"linear"` for smooth art (smooth pictures also get smaller copies, mipmaps, made when they load) |
| `detail` | no (1) | textures only: picture pixels per game pixel, 1 to 8 (2: a picture twice as wide as it appears, sharp on screens with more pixels); tilemaps take `tileSize` times `detail` picture pixels a tile; written only when not 1 ([high-resolution.md](high-resolution.md#detail)) |

Textures may be PNG, JPEG, BMP or TGA, at most 8192x8192 pixels.
Scripts are Luau source files (UTF-8, at most 1 MiB). All scripts are
compiled when the project loads; a syntax error stops loading and names the
file and line. Graphs (visual scripts) are compiled to Luau first; a graph
with problems stops loading and names the node. Sounds are WAV, Ogg Vorbis
or QOA files ([audio.md](audio.md#sounds-in-a-project)); fonts are outline
fonts (`*.pxfont`, below) or bitmap font files (`*.font.json`,
[text.md](text.md#the-font-file)) naming a texture asset with their letters. Shaders are text files in the shader
language ([shaders.md](shaders.md), at most 64 KiB), compiled when first
drawn: a shader with a mistake does not stop the game (its sprites are drawn
without it, and the log names the shader and line), but publishing refuses
it. Engines before 0.43.0 refuse projects with shader assets.

### Outline fonts

An outline font (`*.pxfont`, [text.md](text.md#outline-fonts)) is binary,
little-endian. Version 2 (0.47.1) keeps the letters by number, which
characters they show, and the font's rules for joining letters, ligatures,
marks and kerning, compiled from the font's OpenType tables
([text.md](text.md#right-to-left-and-joined-letters)). Version 3 (0.47.3)
packs each letter's outline into fewer bytes, so a font with tens of
thousands of letters stays small and opens quickly
([text.md](text.md#chinese-japanese-and-korean)):

| Bytes | What |
|---|---|
| 4 | `PXOF` |
| 2 | version: 3 (engines from 0.47.3 also read versions 1 and 2, below) |
| 2 | units per em (16 to 16384) |
| 2 + 2 + 2 | ascent, descent, line gap (font units, not negative; ascent + descent above 0) |
| 1 | 1 smooth, 0 pixel art |
| 1 | pixel art's threshold (1 to 255) |
| 2 | the size texts use when they ask for none (1 to 512 game pixels) |
| 4 + 4 + 4 | the number of letters (at most 65 535), of characters, the source text's length (at most 4096) |
| n | the source text (UTF-8: what it was made from, its licence) |
| each letter | advance (2, signed), box xMin, yMin, xMax, yMax (2 each, signed), kind (1: 0 unknown, 1 base, 2 ligature, 3 mark, 4 none of these, as OpenType's GDEF classes), mark class (1), the number of outline steps (2, at most 4096), then the packed steps (below) |
| each character | codepoint (4), its letter's number (2) |
| 4, then each set | sets of letters the rules name: the number of ranges (2), each first and last letter (2 + 2), in order, not overlapping |
| 2, then each rule | the rules that change letters (GSUB): kind (1: 1 single, 2 multiple, 4 ligature, 6 in a context, 8 backwards), flags (2, OpenType's lookup flags), a set of marks (2; 65535 none), the number of parts (2, at most 1024), then each part (below) |
| 2, then each rule | the rules that move letters (GPOS), the same way: kind 11 one letter, 12 pairs (kerning), 13 joined at points (cursive), 14 mark on a letter, 15 mark on a ligature, 16 mark on a mark, 18 in a context |
| 2, then each script | the scripts of the letter rules: tag (4, such as `arab`), the number of features (2), each: tag (4, such as `init`), the number of rules (2), the rules' numbers (2 each) |
| 2, then each script | the same for the moving rules (`kern`, `mark`, ...) |

**Packed steps.** First each step's kind in 2 bits (0 move, 1 line, 2
quadratic curve; 3 is refused), four to a byte, the first step in the
lowest bits; unused bits of the last byte must be 0. Then the points, each
x then y as the difference from the point before (the first from the
letter's box corner xMin, yMin), a curve's control point first and then its
end (the end as the difference from the control point). Each difference is
a "zigzag" number (0, -1, 1, -2, 2 ... as 0, 1, 2, 3, 4 ...) in 1 to 3
bytes, 7 bits a byte, the lowest bits first, the top bit of a byte saying
another byte follows; a number written in more bytes than it needs, or in
more than 3, is refused. The first step must be a move. The engine checks
every step when it reads the file and keeps the packed bytes; a letter's
outline is unpacked when the letter is first drawn.

A part of a rule, by kind: single and backwards rules hold (letter,
replacement) pairs (2 + 2, sorted; a backwards rule first holds its context
rule); a multiple rule (letter, count (1), letters); a ligature rule
(ligature, count (1), its parts), sorted by the first part; a context rule
its rules, each the sets before, of and after the matched letters (a count
(1), then set numbers (2 each), three times) and the inner rules to apply
(count (1), each position and rule number, 2 + 2); one-letter moves (letter,
x, y, advance; 2 each); pairs (first, second, then x, y, advance for each, 2
each; sorted), then flags (1: 1 there are classes, 2 the second letter has
values of its own) and, with classes, a set of first letters, the numbers of
first and second classes (2 + 2), the class ranges of each (count (4), then
first, last, class, 2 each) and a value for each pair of classes; joined
letters (letter, then entry and exit points); marks and the letters they go
on (the number of mark classes (2, 1 to 64), marks: letter, class, point;
then letters: letter, parts (2, 1 for anything but a ligature), a point for
each class of each part). A point is 1 (0: missing, 1: there) and, when
there, x and y (2 each). Counts of letters and rules are 4 bytes.

Everything is checked when it is read: numbers of letters, sets and rules
must exist, lists are in order and nothing is twice, every outline point
(control points too) is inside its letter's box, nothing comes after the
last script, at most 32 MiB. A font that breaks any of this is refused with
the place and the reason.

**Version 1** (0.47.0) has, after the source text, each letter as codepoint
(4) then the outline as above without kind and mark class, in codepoint
order, then kerning pairs (left and right codepoints, 4 each, then the font
units added between them, 2), and no rules: the engine turns its pairs into
one kerning rule. Engines before 0.47.0 do not know `.pxfont` fonts;
0.47.0 refuses version 2 files ("update Project Pixel").

**Version 2** (0.47.1 and 0.47.2) is version 3 with each step written out:
kind (1: 0 move, 1 line, 2 quadratic curve), x, y (2 each), and for a curve
its control point cx, cy. Studio and `px-headless --import-font` write
version 3; engines before 0.47.3 refuse it ("update Project Pixel").

## Scene files

```json
{
  "format": "px.scene",
  "formatVersion": 6,
  "name": "Level 1",
  "settings": { "backgroundColor": "#9bd4f0", "killPlaneY": 264, "music": "054111fa-...", "musicVolume": 0.6 },
  "entities": [
    {
      "id": "78e3a2b6-c252-54d7-a6b1-3f2e391edac0",
      "name": "Player",
      "components": {
        "Transform": { "position": [56, 168] },
        "Sprite": { "texture": "2e723cc5-...", "size": [16, 16], "layer": 10 },
        "BoxCollider": { "size": [10, 14], "offset": [0, 1], "upright": true },
        "KinematicBody": {},
        "PlatformerController": { "maxSpeed": 110, "jumpSpeed": 300 },
        "Player": {}
      }
    },
    {
      "id": "0a7d41a6-...",
      "name": "Coin 1",
      "parent": "c3b42f97-...",
      "components": {
        "Transform": { "position": [104, 120] },
        "Tags": ["coin"],
        "Scripts": [ { "script": "4be1b3f2-...", "properties": { "value": 1 } } ]
      }
    },
    { "id": "50585345-5256-4943-4500-000000000001", "name": "World", "components": { "Service": { "kind": "world" } } },
    { "id": "50585345-5256-4943-4500-000000000003", "name": "Shared", "components": { "Service": { "kind": "shared" } } },
    {
      "id": "6b1c...",
      "name": "Utils",
      "parent": "50585345-5256-4943-4500-000000000003",
      "components": { "ModuleScript": { "script": "e20e..." } }
    }
  ]
}
```

(The other services, Atmosphere, Layers, Screen Effects, Loads First, Server Scripts, Server Vault,
Player Screen, Player Setup, Audio, Teams and Chat, are written the same
way; the example is shortened.)

| Field | Required | Meaning |
|---|---|---|
| `name` | no | scene display name |
| `settings.backgroundColor` | no | clear colour, `"#rrggbb"` or `"#rrggbbaa"` |
| `settings.killPlaneY` | no | players whose Y exceeds this are respawned at their spawn point (platformers; top-down scenes have none). Studio shows it on the World service |
| `settings.music` | no | id of a sound asset that plays as music from the start (the Audio service) |
| `settings.musicVolume` | no | its volume, 0 to 1 (default 1; written with `music`) |
| `entities` | yes | at most 100 000 entities, see below |

**Services** ([game-structure.md](game-structure.md)). Every scene has thirteen
top-level entities with a `Service` component, written after the other
top-level entities, in this order and with these fixed ids: World (`…-000000000001`),
Atmosphere (2), Layers (12), Screen Effects (13), Loads First (9), Shared (3), Server Scripts (4), Server Vault
(5), Player Screen (10), Player Setup (11), Audio (6), Teams (7) and Chat
(8), each `50585345-5256-4943-4500-0000000000NN` (the number in hexadecimal:
9 is `09`, 10 is `0a`, 11 is `0b`, 12 is `0c`, 13 is `0d`). Their `kind`s are `world`, `atmosphere`,
`layers`, `screenEffects`, `loadsFirst`, `shared`, `serverScripts`, `serverVault`, `playerScreen`,
`playerSetup`, `audio`, `teams` and `chat`. The loader adds missing ones and
puts them in order, and refuses a scene that breaks the tree's rules:

- each service once, at the top level, named as above, without components
  (but Atmosphere may have the `Lighting` that darkens the level);
- the World entity has no children: the World's entities are the scene's
  other top-level entities;
- Atmosphere, Audio and Chat have no children;
- what is in Server Scripts and Player Setup has only `Scripts` or
  `ModuleScript` components (or none: folders);
- what is in Player Screen and Loads First has only `Transform`, `Text`,
  `Panel`, `Bar`, `Button`, `Tags`, `Scripts` or `ModuleScript` components
  ([client-scripts.md](client-scripts.md));
- Teams holds only teams: children with a `Team` component and nothing else,
  each with a name of its own; a `Team` anywhere else is refused
  ([teams.md](teams.md));
- Layers holds only layers: children with a `Layer` component and nothing
  else, with no children of their own; a `Layer` anywhere else is refused.
  Its fields other than `number` are written only when changed (`lit`,
  on by default, only when off: a layer the darkness does not cover,
  [lighting.md](lighting.md#layers-the-darkness-does-not-cover)); if two
  have the same `number`, the first counts ([layers.md](layers.md)):

  ```json
  {
    "id": "…", "name": "Far Hills",
    "parent": "50585345-5256-4943-4500-00000000000c",
    "components": { "Layer": { "number": -30, "parallax": [0.3, 1], "anchor": [640, 360], "repeat": [1024, 0] } }
  }
  ```
- Screen Effects holds only effects: children with exactly one of `Glow`,
  `ColorGrade`, `Blur`, `Distortion`, `RetroScreen` or `ScreenShader` and
  nothing else, with no children of their own; those components anywhere
  else are refused. They run in this order, each on what the one before
  made; all their fields are written ([screen-effects.md](screen-effects.md)):

  ```json
  {
    "id": "…", "name": "Night",
    "parent": "50585345-5256-4943-4500-00000000000d",
    "components": { "ColorGrade": { "brightness": -0.15, "contrast": 1, "saturation": 0.6, "hue": 0,
                                    "warmth": -0.5, "tint": "#b0c0ff", "amount": 1,
                                    "coversScreen": false, "enabled": true } }
  }
  ```
- a `ModuleScript` entity has no other component and a name, unique among the
  scene's module scripts (`require` finds them by name).

Copied entities and prefabs never contain services.

Each entity has:

| Field | Required | Meaning |
|---|---|---|
| `id` | yes | GUID, unique in the scene |
| `name` | no | display name; need not be unique |
| `parent` | no | id of the parent entity. Its `Transform` is relative to the parent's. Hierarchies may be at most 64 levels deep and may not loop. Destroying an entity destroys its children. |
| `components` | no | object mapping component names to their data |

Studio writes entities in hierarchy order (each parent before its children,
depth first), which is also the draw order within a layer and the order in
which scripts run. The loader accepts any order and restores it.

Units: world units, where 1 unit is 1 pixel at zoom 1. Y points **down**.
Angles are degrees, clockwise. Vectors are `[x, y]`; rectangles are
`[x, y, width, height]` with `(x, y)` the top-left corner.

### Components

Every component, field, default and allowed range is listed in the generated
**[component reference](components.md)**, produced from the same descriptor
table that the loader, the writer and Studio's Properties panel use. In short:

| Component | Purpose |
|---|---|
| `Transform` | position, rotation, scale relative to the parent |
| `Sprite`, `SpriteAnimation` | draw an image; play frames on it. A Sprite's `shader` (a shader asset id), `shaderParams` (up to 16 `"name=value"` texts: `"amount=0.5"`, `"edge=#ffcc00"`, `"offset=1,0.5"`) and `blend` (`"normal"`, `"add"` or `"multiply"`) are written only when not the default ([shaders.md](shaders.md)); so is its `normalMap` (a texture id, since 0.46.0: [lighting.md](lighting.md#normal-maps)) |
| `Animator` | play animation clips on the Sprite: idle/run/jump/fall follow a controller ([animation.md](animation.md)) |
| `Tilemap` | grid of tiles from a tileset; `rows` are strings of space-separated tile numbers or `.` for empty; `normalMap` (a texture laid out as the tileset, since 0.46.0) is written only when set ([lighting.md](lighting.md#normal-maps)) |
| `BoxCollider`, `CircleCollider`, `CapsuleCollider`, `PolygonCollider` | the shape things collide with, solid or a trigger ([physics.md](physics.md#shapes)). A PolygonCollider's `points` are its corners, 3 to 64 `[x, y]` around the entity's position; its sides may not cross. An entity may have one of each |
| `PhysicsBody` | falls, rolls, tips over and is pushed: gravity, bounce, friction, mass and so on ([physics.md](physics.md#physics-bodies)) |
| `KinematicBody` | moved by velocity, stopped by solids |
| `PlatformerController` | running and jumping; requires `Transform`, `KinematicBody` and a collider (any of the four) |
| `TopDownController` | walking in eight directions without gravity, seen from above; requires the same |
| `Player` | the player character; respawns at its spawn point (its start position unless a script moves it) |
| `Camera` | the view; can follow an entity |
| `Light`, `ShadowCaster` | a light (round, a spotlight with `cone` and `angle`, or the `"sun"`; `softness`, `steps`, `size`, `shadows`, `shadowLength`) and something that stops light (`shape` `"box"`, `"circle"`, `"picture"` or `"tiles"`). A Light's fields since 0.45.0 (and `height`, `elevation` since 0.46.0) are written only when not the default, so older lights stay as they were; the ShadowCaster's are always written but its `color` (since 0.46.0, written only when not black). Lighting's `detail` (1 to 4, since 0.46.0) is written only when not 1 ([lighting.md](lighting.md)) |
| `Text` | words in a font ([text.md](text.md)); its `size` (0.47.0), `direction` (0.47.1) `richText` (0.48.0: tags such as `[b]` and `[icon=coin]` in the words, [text.md](text.md#rich-text)), `typingSpeed` and `typingSound` (0.48.1: letters appear one after another, [text.md](text.md#typing-out)) are written only when not the default, so older texts stay as they were |
| `Tags` | an array of labels, e.g. `["coin"]` |
| `Scripts` | an array of behaviours, each `{ "script": <script or graph asset id>, "properties": {...} }` |
| `PrefabInstance` | marks the root of a copy of a prefab: `{ "prefab": <prefab asset id> }` ([prefabs.md](prefabs.md)) |

Script properties override defaults declared in the script's `properties`
table and must have the same type: number, `true`/`false`, string, or vector
`[x, y]`. Undeclared names and wrong types are load errors. Up to 16 scripts
per entity; each runs as its own instance (see [scripting.md](scripting.md)).

Physics and rendering use world positions (the composed transform of the
entity and its ancestors). Colliders turn with their entity unless `upright`
is true; scale does not change their size (a negative one mirrors them).
Tilemaps neither turn nor scale. Solid colliders without a `KinematicBody` may
be moved by scripts (moving platforms); what stands on them is carried along.

### Copied entities

Studio copies entities to the clipboard as a `px.entities` document: the same
entity objects as a scene, plus `"sceneFormatVersion"`. Pasting gives every
entity a new id and rewires references between the pasted entities. Copies
of prefabs stay copies: their ids are re-keyed, not random (see below).

## Prefab files

A prefab is a tree of entities saved on its own, placed in scenes and
spawned by scripts ([prefabs.md](prefabs.md)):

```json
{
  "format": "px.prefab",
  "formatVersion": 1,
  "sceneFormatVersion": 3,
  "entities": [
    { "id": "7fc0ad0c-...", "name": "Coin", "components": { "Transform": { "position": [0, 0] }, "...": {} } },
    { "id": "1b2e9f00-...", "name": "Glow", "parent": "7fc0ad0c-...", "components": { "...": {} } }
  ]
}
```

`entities` are written exactly like a scene's (and migrated from older
`sceneFormatVersion`s the same way). There is exactly one root entity, the
first; every other entity has a `parent` inside the prefab, and references
may only point inside it. At most 10 000 entities.

In a scene, a copy's root has a `PrefabInstance` component naming the
prefab. Its other entities have the prefab's entity ids XOR the copy's key,
where the key is the copy's root id XOR the prefab's root id. That is how
Studio finds which prefab entity each entity of a copy came from, with
nothing else stored in the scene.

## Format history

| Scene format | Engine | Change | Migration |
|---|---|---|---|
| 1 | 0.1 | Initial format | |
| 2 | 0.2 | Added `Script` and `Tags`. Removed `Collectible`: collecting is now scripted | `Collectible { kind }` becomes a `kind` tag; `value` is dropped. A warning tells the creator to add a script (see the example's `coin.luau`) |
| 3 | 0.3 | Entity `parent` (hierarchy). `Script` replaced by `Scripts`, a list, so an entity can have several behaviours | `"Script": {...}` becomes `"Scripts": [{...}]`; behaviour is unchanged |
| 4 | 0.22 | Services (`Service` component), module scripts (`ModuleScript`), `settings.music` and `settings.musicVolume` | The services are added after the other entities, which stay in the World; nothing else changes |
| 5 | 0.23 | Services Loads First, Player Screen and Player Setup; teams (`Team` component, `Player.team`) | The new services are added; nothing else changes |
| 6 | 0.50 | Colliders turn with their entity (`BoxCollider.upright`: not); `CircleCollider`, `CapsuleCollider`, `PolygonCollider`; bodies that roll and tip over (`PhysicsBody.turns`, `rollingFriction`) ([physics.md](physics.md)) | Every `BoxCollider` gets `"upright": true` and every `PhysicsBody` `"turns": false`: they stay as level as they were. Prefabs and copied entities too |

| Prefab format | Engine | Change | Migration |
|---|---|---|---|
| 1 | 0.5 | Initial format; `prefab` assets and the `PrefabInstance` component were added compatibly | |

| Animation format | Engine | Change | Migration |
|---|---|---|---|
| 1 | 0.5 | Initial format; `animation` assets and the `Animator` component were added compatibly | |

| Tileset format | Engine | Change | Migration |
|---|---|---|---|
| 1 | 0.5 | Initial format; `tileset` assets and `BoxCollider.oneWay` were added compatibly | |

| Graph format | Engine | Change | Migration |
|---|---|---|---|
| 1 | 0.5 | Initial format; `graph` assets were added compatibly | |

| Font format | Engine | Change | Migration |
|---|---|---|---|
| 1 | 0.10 | Initial format; `sound` and `font` assets and the `Text` and `AudioSource` components were added compatibly (older engines refuse projects that use them) | |
| outline 1 | 0.47 | Outline fonts (`*.pxfont`), `Text.size` and `settings.display.uiFont`, added compatibly | |
| outline 2 | 0.47.1 | The font's rules (joined letters, ligatures, marks, kerning) and letters by number; `Text.direction`, added compatibly | Version 1 files are read as they are; Studio's Import Font makes version 2 |
| outline 3 | 0.47.3 | Packed outlines (big fonts: Chinese, Japanese, Korean) and `settings.display.fallbackFonts`, added compatibly | Versions 1 and 2 are read as they are; Studio's Import Font makes version 3 |
| outline 3 | 0.48.0 | `Text.richText` (rich text: [text.md](text.md#rich-text)), added compatibly; the font files are unchanged | Texts without it are read as before; engines before 0.48.0 refuse a text that has it |
| outline 3 | 0.48.1 | `Text.typingSpeed` and `Text.typingSound` (typing out: [text.md](text.md#typing-out)) and the tags `[wave]`, `[shake]`, `[speed=N]`, `[pause=N]`, added compatibly | Texts without them are read as before; engines before 0.48.1 refuse a text that has them and show the new tags as written |

| Project format | Engine | Change | Migration |
|---|---|---|---|
| 1 | 0.1 | Initial format; `script` assets and `settings.scripting` were added compatibly in 0.2 | |
| 2 | 0.3 | Added `settings.gameType` | Projects of format 1 become `"platformer"` (every earlier project was one) |
| 2 | 0.8 | `leaderboards` added compatibly (optional; older engines refuse projects that use it as an unknown field) | |
| 2 | 0.16 | `products` added compatibly (the same way) |
| 2 | 0.49.1 | `testGroups` added compatibly (the same way) | | |

## Versioning

Each file type has its own `formatVersion`. The engine reads every version up
to its own and refuses newer ones with a message asking to update the engine.

When a format changes incompatibly:

1. Increment the version constant (`kSceneFormatVersion` or `kProjectFormatVersion`).
2. Add a migration function to the migration list in the format's source file.
   It upgrades the JSON from the previous version and runs before parsing, so
   the parser only ever sees the current version.
3. Add a test that loads a file in the old version.
4. Document the change here.

The engine always writes the current version. Writers emit every authored
field (not only non-default ones), so a later change of a default value never
changes the meaning of existing files.
