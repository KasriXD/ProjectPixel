# Studio guide

Studio (`px-studio`) is the desktop editor. You create a project, build
scenes by placing and configuring entities, write Luau behaviours, and play
the game inside the editor. Everything Studio saves is the normal project
format ([project-format.md](project-format.md)), so `px-player` and
`px-headless` run it unchanged.

![Studio with the Dark Dungeon template open: the toolbar on top, the Toolbox on the left, Explorer and Properties on the right, Output under the scene](images/studio.png)

Status: **Studio 2.0 (Milestone 18)**: start page, templates, tabbed toolbar,
explanations. Verified on Linux (X11, OpenGL and
software renderer) and on a Windows 11 PC (Direct3D 11, built with Visual
Studio Build Tools 2026). Builds and passes its smoke test in CI on Windows
(MSVC) and macOS; not yet used on a real Mac. See [Limitations](#limitations).

## Starting Studio

New to Studio? Click **Start the Tutorial** on the start page (or
**Help > Tutorial: Your First Level** at any time): it makes a project and
a small window says what to do next (a hero, ground, coins, a way to win,
play until *LEVEL COMPLETE*, save) and ticks each step off when the scene
shows it or you have done it. *Skip This Step* and *Back* move through it;
closing it stops it. The plain guide for everything around Studio is
[start-here.md](start-here.md) (**Help > Start Here** opens it inside Studio).

From the download, double-click `px-studio`; from the repository on
Windows, `Studio.cmd`. From a terminal:

```sh
./build/dev/apps/studio/px-studio                    # the start page
./build/dev/apps/studio/px-studio path/to/project    # open a project directly
```

| Option | Effect |
|---|---|
| `--reset-layout` | Forget the saved panel layout |
| `--verbose` | Debug messages in the Output panel |
| `--smoke-test` | Scripted run used by the automated tests (see [Testing Studio](#testing-studio)) |
| `--screenshot FILE` | With `--smoke-test`: save the final frame as a PNG |
| `--picture FILE` | With `--smoke-test`: save the picture *Publish* would send of the open scene |
| `--script-screenshot FILE` | With `--smoke-test`: at the end, open a script, type `Game.add` in a handler and save the frame (the suggestions showing) |
| `--explorer-screenshot FILE` | With `--smoke-test`: at the end, save the frame with the game tree in the Explorer (World closed, Server Scripts selected) |
| `--smoke-test --projects-folder DIR` | Scripted run from the start page through the whole tutorial, making and saving *My First Game* in DIR, then a project from the *Dark Dungeon* template (`--welcome-screenshot FILE` saves the start page) |
| `--new-project DIR --template ID [--name NAME]` | Make a project from a template and exit, without a window ([templates.md](templates.md)) |

### The start page

When no project is open Studio shows its start page, with a sidebar:

- **Home**: the tutorial, the first templates, your recent projects and the
  first guides.
- **Templates**: every template ([templates.md](templates.md)), with
  *Platformers* and *Top-down* filters. Click one: a small dialog shows what
  it has and asks for a **name** (also the name of the project's folder)
  and the **folder to make it in**. Studio remembers the folder you used
  last; the first default is `Documents/Project Pixel Games` (created when
  needed). **Create** makes the project and opens it. *Empty Platformer* and
  *Empty Top-down* are the blank starts; *Sunny Hills* and *Garden Quest*
  are the two examples.
- **My Projects**: the projects you opened lately, each with a picture.
  The picture is the project's `thumbnail.png` when it has one (the picture
  its game page uses), otherwise what its camera showed when you last saved
  or closed it, which Studio keeps in its settings folder. Right-click a
  project to show it in its folder or remove it from the list. A project that
  is no longer there says *Not found*. You can also open any project folder
  here (or with **Open Project...** at the bottom of the sidebar).
- **Learn**: the tutorial and the guides.

The kind of game a template makes (*Platformer*: side view with gravity;
*Top-down*: seen from above) is shown on its card. It picks the player, the
input actions and which Toolbox items are shown, and is stored in the
project as `settings.gameType`. A project must go into a new or empty folder;
the dialog says so when a folder with that name already has files in it.
**File > New Project** closes the open project and shows the Templates page.

Settings (recent projects, the new-project folder, grid, snapping, UI scale,
layout, the toolbar and the Help panel) and the panel layout are stored per user: `~/.local/share/px/studio/` on Linux,
`%APPDATA%\px\studio\` on Windows, `~/Library/Application Support/px/studio/`
on macOS.

## The window

### The toolbar

Under the menu bar, a toolbar with tabs holds the commands as labelled
buttons in groups:

| Tab | Groups |
|---|---|
| **Home** | *Edit* (Undo, Redo, Duplicate, Delete, Frame), *Tools* (Select, Move View, and the tile tools Paint, Erase, Rectangle, Fill), *Test* (Play or Stop, Pause, Step), *Project* (Save, Settings), *Learn* (Tutorial, Help) |
| **Insert** | *Objects* (Player, Sprite, Tilemap, Block, Trigger, Camera, Text, Sound, Empty, Group), *Effects* (Light, Particles, Physics, Darkness), *Game UI* (Panel, Bar, Button), *Toolbox* (opens it, or only one of its categories), *Assets* (Import) |
| **Test** | *Play* (Play or Stop, Pause, Step), *Multiplayer* (a server and 1 to 4 player windows, Stop Test), *While playing* (Game Camera, Clear Output), *Messages* (Output) |
| **View** | *Panels* (bring Explorer, Properties, Toolbox, Assets or Output forward; show or hide Help), *Scene view* (Grid, Snap, Colliders, Lighting, Frame), *Layout* (Standard, Classic, Reset, Explain Properties, Compact Toolbar) |
| **Publish** | *Platform* (Publish, Log In), *Project* (Settings, Folder, Save), *Learn* (the publishing guide) |

Buttons that switch something on (Grid, Snap, Help...) are blue while it is
on; buttons that cannot be used now are grey. Insert's *Light*, *Particles*,
*Physics* and the *Game UI* buttons add that component to the selected
entity, or make a new entity with it when nothing is selected (or the
selected one already has it). (*Physics* also gives a thing without a shape
a box as large as its picture: [physics.md](physics.md#physics-bodies).) *Hide* (at the end of the tabs) leaves only
the tabs, for more room; clicking a tab shows the toolbar again. The menus
have the same commands.

### Explanations

Hold the mouse over any button, tab, panel field or component: after a
moment a tooltip says what it is and does, with its shortcut. The same
explanation appears in the **help line** at the bottom of the window as soon
as the mouse is over it.

A round **?** explains things on a click, in a small card where you clicked:
on each Toolbox item (in the corner of its picture, when the mouse is over
it) and on each component's title in Properties.

For more, the **Help** panel (F1, *View > Help Panel*; closed unless you open
it) explains at length whatever the mouse was over last, and lists what the
selected entity is made of, each component with a sentence on what it does.
With nothing selected it shows the first steps.

*View > Explain Every Property* (or the toolbar's *Explain Properties*) shows
each property's explanation under its name in Properties, and each
component's under its title: handy while learning, off by default.

### Renderer

*View > Renderer* chooses how Studio draws scenes and games: **Automatic**
(the GPU renderer where this computer runs it, else the classic one),
**GPU** or **Classic**. Both draw exactly the same pictures; the change
applies the next time Studio starts, and the menu says which renderer is
drawing now. See [gpu-renderer.md](gpu-renderer.md).

**Test > Compare** (the Renderers group; also *Play > Compare Renderers...*) checks that your game looks the
same with both renderers: players on computers and newer phones get the GPU
renderer, players in browsers and on older phones the classic one. It plays
the start of your game with each on a phone's screen and shows both
pictures and any pixels that differ, in red. See
[gpu-renderer.md#in-studio](gpu-renderer.md#in-studio).

### Themes

*View > Theme* chooses Studio's colours: **Pixel** (the default: deep blue
and purple with gold headings and coloured sections), **Dark** (the grey of
earlier versions) or **Light**. Studio remembers the choice. In every theme
the Toolbox's sections and the components in Properties have a colour each
(Characters blue, Ground green, Items gold, Hazards red, ...; Rendering,
Physics, Gameplay, ...), and the Explorer and Assets show an icon for what
each thing is: a hero, a camera, a light, darkness, a tile map, a sound, a
button, a group (a folder), a script, a prefab, a scene and so on.

### Guides

The guides open inside Studio: **Help** (the menu), **Learn** on the start
page, the Help panel's buttons and the **More in the component reference**
button on a component's **?** card. In a project they open in the **Guide**
panel, a tab beside the Scene view; on the start page, in Learn. Links to
other guides open there too (**Back** and **Forward** return), **Guides**
lists them all, **Contents** jumps to a part of the guide, and **Open in
browser** shows the same guide as a web page. Links to websites open in the
browser.

### Panels

The standard layout puts the **Scene** view in the middle, **Explorer** above
**Properties** on the right, the **Toolbox** and **Assets** on the left (drag
things from there into the scene) and **Output** under the Scene view,
between the two side columns:
the arrangement many creators already know from other game-making tools.
*View > Layout > Classic* switches to Explorer on the left (above the Toolbox
and Assets) and Properties on the right, with Output under the Scene view.

Every panel except the Scene view closes with the x on its tab. Open it again
from *View* (Explorer, Properties, Toolbox, Assets, Output, Help Panel) or
the toolbar's *View* tab, where each is a switch. Studio remembers which are
open.

| Panel | What it does |
|---|---|
| **Explorer** | The game tree of the open scene ([game structure](game-structure.md)): the **services** World (the level's entities), Atmosphere, Layers, Screen Effects, Loads First, Shared, Server Scripts, Server Vault, Player Screen, Player Setup, Audio, Teams and Chat, each with its icon, and what each holds. Drag an entity onto another to make it a child (hold Shift to place it before that entity instead), onto a service to move it there (World: into the level), or onto the empty area below to put it in the World. Right-click an entity for create, rename (F2), duplicate, group, copy, paste as child, delete; right-click a service for what it can hold (*Script...* and *Module Script...* in Server Scripts, objects, folders and module scripts in Shared and Server Vault, *Client Script...* and Text, Panel, Bar and Button in Player Screen and Loads First, *Client Script...* in Player Setup, *Team* in Teams, *Layer* in Layers, the six effects in Screen Effects; [client scripts](client-scripts.md)). Double-click a script or module script to open it. Services cannot be deleted, renamed or moved. The search box filters by name. Entities with problems are shown in red. |
| **Scene** | The viewport. Select, move, paint tiles; shows the [shapes](physics.md#shapes) things collide with (green: solid, yellow: triggers, blue: solid tiles), every camera's view (turned, zoomed and in its area of the screen; a selected camera's dead zone and bounds too: [cameras](cameras.md#in-studio)) and the grid. Right-click a thing for the same menu as in the Explorer; right-click empty space to create something there or paste. While playing it shows the running game. |
| **Properties** | The selected entity's name, components and scripts. Every field of every component can be edited; hover a field's name for its description. Numbers are kept within their allowed range. For a service, its settings: the kill plane (World), the background and darkness (Atmosphere), the music (Audio), the teams and a *New Team* button (Teams), what players may say in the chat and the quick phrases (Chat, [chat](chat.md)), and buttons for new scripts (Server Scripts, Shared, Server Vault, and client scripts in Player Screen, Player Setup and Loads First). A Player's *Team* is picked from the scene's teams. Scripts on the player's own items are checked as client scripts, and the API panel's help says where each function works. A module script shows the `require` line scripts use. A Sprite's **Shader** shows a row for each of the shader's params (a slider, a colour) and its **Blend** mode ([shaders](shaders.md)). A collider has a **Fit to Picture** button, and a Polygon Collider a row for each of its corners ([physics](physics.md#fitting-a-shape-to-its-picture)). |
| **Toolbox** | Ready-made things for every project, even an empty one: heroes (the **Avatar Hero** shows each player as their own avatar, [avatars.md](avatars.md)), ground and walls, coins, gems, keys and locked blocks, spikes, enemies (the **Hunting Beetle** finds its way to the player), springs, moving platforms, ramps and hills, **Physics** (crates, balls, barrels, boulders, planks and logs that fall, roll and tumble, [physics.md](physics.md)), checkpoints, exits, signs, **Effects** (Torch, Darkness, Spotlight, Sunlight, Shadow Block, Sparkles, [effects.md](effects.md), [lighting.md](lighting.md)), **UI** (Health Bar, Button, [game-ui.md](game-ui.md)), scenery, plus images, tilesets and behaviours. Click an item to put it in the middle of the view, or drag it to a spot in the Scene view; drop a behaviour on an entity. The files it needs are copied into the project the first time. Only items for the project's kind of game are shown unless *All game types* is ticked; the search box filters by name. |
| **Assets** | Images, sounds, fonts, scripts and scenes of the project. Import files, create scripts and scenes (*+ New*), rename, find uses, delete; double-click a sound to listen. Drag an asset onto a field, an entity or the Scene view. Right-click a picture for **Smooth** (filtered, with smaller copies) or pixel art, and its **Detail** (picture pixels per game pixel: 1x to 8x); hover it to see both ([high-resolution games](high-resolution.md)). |
| **Output** | Log messages, script output and errors. Double-click an error with a file and line to open the script there. Repeated messages are folded. While the game plays, chat lines show here, and the *Say in chat* box says something in the game's chat (for testing chat commands, [chat](chat.md)). |
| **Script** | The code editor for `.luau` files: colours, suggestions while typing, errors at their line, find and replace, and the API beside it ([below](#the-script-editor)). |
| **Shader** | The shader editor for `.shader` files: the code with suggestions and mistakes at their line, a live preview of a picture as it is and with the shader (try params and the time there), and the language's words beside it. Unsaved changes show in the Scene at once; while there is a mistake, sprites keep the last version that worked (double-click a shader in Assets, **Edit Shader** in Properties, or *+ New > Shader...*; [shaders](shaders.md#in-studio)). |
| **Project Settings** | Name, start scene, virtual resolution, the **Look** (pixel art or smooth high resolution, with a button that makes every picture match: [high-resolution games](high-resolution.md#choosing-the-look)), **Movement** (by whole game pixels, or smooth: between pixels and ticks, pixel art kept sharp; it follows the look until chosen: [smooth movement](smooth-movement.md)), how phones are held (sideways, upright, either way) and other screen shapes (borders, or show more of the world: [input-devices.md](input-devices.md#screen-shapes)), the **World zoom on phones and tablets** (the world shown closer on small screens: [cameras](cameras.md#phones)), background colour, input actions and keys, the **Store**: what the game sells for Pixels ([store.md](store.md)), **Budgets for cheap phones**: a check of how much players download and how much memory the pictures take ([performance.md](performance.md#budgets)), and the **Groups When Testing**: the groups, roles and ranks every player is in when you play in Studio ([scripting.md](scripting.md#groups)) (File > Project Settings). In **Play**, purchases are tests: a window asks, nothing is charged. |
| **Touch Controls** | Where the joystick and the buttons go on phones and tablets, which buttons there are, their labels and sizes in millimetres: drag them in a preview of the game's screen (File > Touch Controls, or *Touch* in the ribbon's Project group; [input-devices.md](input-devices.md#your-layout)). |

**Layers** (*View > Layers*, or the View tab) lists every drawing layer in
use, front first: hide a layer or lock it so clicks do not pick what is on
it while you edit, name it, select everything on it, or add a new one.
**Parallax** (the Scene view's toolbar, *View > Parallax Preview* or the
View tab) shows each layer moved by its parallax as you move the view, as
the game will look from there; clicks and drags still pick what you see
([layers](layers.md#in-studio)).

**Effects** (the Scene view's toolbar, *View > Screen Effects* or the View
tab) shows the scene's screen effects while you edit: the glow, colours,
blur, waves or old screen the game will show. The Toolbox's **Screen
Effects (the whole picture)** section has twelve ready-made looks (click
one, or drag it onto the scene); an effect's *Order* menu in the Explorer
runs it earlier or later ([screen effects](screen-effects.md#in-studio)).

**Lights** (next to the grid options, or *View > Lighting*) shows or hides the
darkness of a Lighting component while you edit; particles play in the Scene
view so you see what you tune. A selected light shows its reach (a
spotlight its cone, the sun an arrow the way its light falls) and a
selected shadow caster its outline; *Insert > Shadows* gives something a
ShadowCaster ([lighting](lighting.md#in-studio)). While playing, the mouse clicks the game's
buttons in the game view ([game-ui.md](game-ui.md)).

Studio's text is Inter (and JetBrains Mono in scripts, code and Output), drawn at
its exact size; pixel art (the Scene view, the Toolbox, icons) is drawn with
hard pixels, enlarged by whole numbers where it can be.

Panels can be dragged by their tab, docked anywhere and tabbed together.
*View > Layout > Reset Layout* puts every panel back; *View > UI Scale*
changes the size of everything (after a restart).

## Tutorial: a top-down game from the Toolbox

About five minutes, without importing or writing anything. (This sequence
was carried out in Studio to verify the Toolbox, and the game it makes was
played to the end.)

1. **New project.** On the start page, under *Templates*, click **Empty
   Top-down**, give it a name and click *Create*. You get a field of grass
   (a **Meadow**) with a hedge around it (a **Wall Ring**) and a **Top-down
   Hero** in the middle, which the camera follows. (These are Toolbox
   objects too: under *Ground* and *Characters*.)
2. **Walls.** Select the hedge in the Explorer and paint stone walls into it
   with the Paint tool (Home > Paint), picking the tile in Properties.
3. **Try it.** Press F5 and walk around with the arrow keys or WASD; F5
   again stops.
4. **Things to find.** Drag a **Gem** and a **Key** to two corners of the
   field, a **Lock Block** somewhere in between and a **Beetle** (it walks up
   and down and sends the hero back to the start) near the middle.
5. **The exit.** Under *Goals*, drag **Exit Stairs** to a corner.
6. **Save** with Ctrl+S, then **Play** with F5. Click the Scene view and
   walk with the arrow keys or WASD: the key opens the lock block, gems add
   to the score, the stairs complete the level. F5 again stops.

Everything placed is ordinary entities, components and scripts: select one
and change it in Properties (the beetle's *offset* and *period*, the
stairs' *message*), paint more walls with the Paint tool, or open a
behaviour in the Script panel to see how it works. The same steps make a
platformer: start from *Empty Platformer*, then use *Coin*, *Spikes*,
*Spring* and *Goal Flag*. The other templates ([templates.md](templates.md))
are finished levels built the same way.

## Tutorial: your own art and behaviour

Your own images and a script written from scratch, in about ten minutes.
(Carried out to verify Milestone 3; the resulting project then ran unchanged
in `px-player` and `px-headless`.)

1. **New project.** Choose *Platformer* and *An empty scene*.
2. **Import art.** In *Assets*, click *Import...* (or type a file path into the
   *or type a file path* field and press Enter, or drop files onto the window). For a
   quick start, import `tiles.png`, `player.png` and `coin.png` from
   `examples/platformer/assets`.
3. **Ground.** In Explorer, *+ Create > Tilemap*. It appears centred in the view with the
   imported tileset. Choose the Paint tool (3), pick a tile in the
   palette in Properties and drag along the bottom of the map; paint a short
   platform higher up. *Solid* is on, so the tiles block movement.
4. **Player.** *+ Create > Player*. It comes with a sprite, collider and
   platformer controller, and the camera starts following it.
5. **A coin.** Drag `coin.png` from Assets into the Scene view. The coin image
   is a strip of four frames: in Properties set *Source* to `0 0 16 16` and
   *Size* to `16 16`. *Add Component > BoxCollider* and tick *Trigger*.
6. **Its behaviour.** *Add Script*, type `Coin`, *Create*. The script opens;
   replace the template with:

   ```lua
   local Coin = {
       properties = { value = 5 },
   }

   function Coin:TriggerEnter(other)
       if not other:hasComponent("Player") then
           return
       end
       Game.addScore(self.value)
       Game.setObjective("Score: " .. Game.getScore())
       self.entity:destroy()
   end

   return Coin
   ```

   The line under the editor says *Compiles. Properties: value. Handles:
   TriggerEnter*, and Properties shows `value` for this coin.
7. **More coins.** Click the coin in the Scene view, press Ctrl+D and drag the
   copy somewhere else. Repeat.
8. **Save** with Ctrl+S, then **Play** with F5. Click the Scene view and use
   the arrow keys and Space. F5 again stops; everything is back as it was.
9. Run it outside Studio: `px-player "path/to/My Game"`.

## Building a level

1. **Create entities** from the Toolbox (ready-made, see above), with
   *+ Create* in Explorer or the Create menu, or by dragging an image from
   Assets into the Scene view (creates a sprite there). Presets: Empty, Group,
   Sprite, Tilemap, Solid Block, Trigger, Player, Camera. New entities appear
   in the centre of the view, on the grid, with a fitting image from the
   project if there is one. *Player* is the Toolbox hero for the project's
   kind of game; *Tilemap* in a project without a tileset uses the Toolbox's.
2. **Select** by clicking in the Scene view or in Explorer. Ctrl+click
   toggles, Shift+click adds, dragging on empty space selects with a box.
   Clicking the same spot again cycles through overlapping entities.
3. **Move** by dragging a selected entity, or with the arrow keys (1 unit;
   Shift+arrow moves one grid cell). With *Snap* on, drags move in whole grid
   steps; hold Alt to move freely. Escape cancels a drag. Exact values go in
   Properties (*Transform*).
4. **Organise** with Group entities: select some and press Ctrl+G (or
   *Group* in the right-click menu, the Edit menu or the Home tab) to put them
   into a new group, or drag entities onto a group in Explorer. Children keep
   their place on screen when they are re-parented and move with their parent
   afterwards. *Ungroup* (Ctrl+Shift+G) takes them out again and removes the
   group. To draw something in front of or behind its neighbours, right-click
   it and use *Order* (Bring to Front, Bring Forward, Send Backward, Send to
   Back) or *Move to Layer* ([layers](layers.md#draw-order)).
5. **Paint tiles**: select a Tilemap, pick a tile in its palette in Properties,
   choose the Paint tool (3) and drag in the Scene view. Right-drag or the
   Erase tool (4) erases; Rectangle (5) fills a rectangle, Fill (6) bucket-fills;
   Alt+click picks the tile under the mouse. Resize the map in Properties
   (tiles are kept at the top left). Turn on *Solid* to make painted tiles
   block movement, and *Edit Tile Properties* to make tiles one-way
   platforms, slopes or not blocking ([tilesets.md](tilesets.md)).
6. **Components**: *Add Component* in Properties, grouped by category.
   Adding *PlatformerController* or *TopDownController* also adds the
   components it needs.
   A component that another one needs cannot be removed until that one is.
7. **Animate**: *Assets > + New > Animation...* makes a clip from a sprite
   sheet and opens the animation editor (click cells to add frames, watch
   the preview). Give a character an *Animator* with idle, run, jump and
   fall clips, or drop a clip onto an entity. See [animation.md](animation.md).
8. **Reuse with prefabs**: right-click an entity in Explorer, *Save As
   Prefab...*; drag the prefab from Assets into the Scene view to place
   copies (shown in purple in Explorer). Change a copy and press *Apply To
   Prefab* in Properties to update every copy in every scene; each keeps its
   own changes. See [prefabs.md](prefabs.md).
9. **Sound**: import `.wav`, `.ogg` or `.qoa` files; drop a sound in the
   Scene view for a sound source (an entity with *AudioSource*: a loop that
   plays where it is), or play sounds from scripts (`Sound.play("Coin")`).
   Sounds play while you test the game. See [audio.md](audio.md).
10. **Text**: *Create > Text* makes an entity with a *Text* component, in
    the built-in pixel font; tick *screen* to make it part of the HUD (the
    Scene view shows it inside the game camera's frame). Import a `.ttf` or
    `.otf` file to make a font at a size of your choice, then drop it on a
    Text. Scripts change what it says with `entity.text`. See
    [text.md](text.md).

### Viewport controls

| Input | Action |
|---|---|
| Mouse wheel | Zoom around the mouse |
| W, A, S, D (Shift: faster) | Move the view |
| Middle drag, right drag, Space + left drag, Move View tool (2) | Pan |
| Right click (without dragging) | The menu of what is under the mouse |
| F | Frame the selection (or the whole scene) |
| 1 / 2 / 3 / 4 / 5 / 6 | Select / Move View / Paint / Erase / Rectangle / Fill tool |
| Arrows, Shift+arrows | Nudge the selection |

The toolbar above the view has the tools, grid and snapping options, grid
size, collider display and zoom.

## Scripts

- *+ New > Script...* in Assets (or *Add Script > Create* in Properties)
  creates a script from a template with `Start`/`Tick`/trigger handlers and a
  `properties` table.
- Attach scripts by dragging them from Assets onto an entity (in the Scene
  view or in Explorer) or onto the *Add Script* button in Properties, or pick
  one from *Add Script*, which also lists the Toolbox's behaviours (patrol,
  hazard, spring, key, checkpoint and more) under *From the Toolbox*. An
  entity can have up to 16 behaviours; they run in the order listed.
- Each attached script shows the properties it declares, with their types and
  defaults. Values you change are saved with the entity; *Reset* returns a
  property to the script's default.
- Edit scripts in Studio's [script editor](#the-script-editor) (double-click
  a script asset) or in your own editor. Studio checks a script as you type
  and notices when a file changes on disk. Compile errors show in Properties,
  Output and the script editor.

Scripting itself is described in [scripting.md](scripting.md) and
[scripting-api.md](scripting-api.md).

## The script editor

![The script editor: suggestions while typing, the API beside the code](images/script-editor.png)

Double-click a script in Assets (or an error with a line in Output) and it
opens in a tab beside the Scene view. What you type is used by **Play** right
away; **Save** (or Ctrl+S) writes the file.

- **Colours**: keywords, names from the API (`Game`, `World`, `self`, ...),
  text in quotes, numbers, comments, functions and fields each have their own
  colour, from the theme (View > Theme).
- **Suggestions** while typing: the API after `Game.`, `World.`, `Input.`
  and the other groups; an entity's properties after `.` and its methods
  after `:`; your script's own properties after `self.`; event handlers
  after `function Coin:`; component names inside `get("`, `set("` and
  `hasComponent("`, and their fields as the second argument; keywords and
  the names in your script anywhere else. Each shows what it is and does.
  Up and Down choose, **Enter** or **Tab** puts it in (with the brackets
  and the cursor between them), **Esc** closes the list; **Ctrl+Space**
  opens it.
- **Errors at their line**: a script is checked as you type; a line with an
  error gets a red dot and a wavy underline, and its message shows when the
  mouse is over it and under the code (*Go to line*). An error while
  playing marks its line in orange until you change the script.
- **Help on the mouse**: hold the mouse over an API name (`addScore`,
  `spawn`, `destroy`, ...) to see what it takes and does.
- **Typing helps**: Enter keeps the indentation and adds a level after a line
  that opens a block (`then`, `do`, `function`, `{`, ...); typing `end`,
  `else` or `}` moves the line back; brackets and quotes close themselves
  (and wrap a selection); Backspace removes a whole level of indentation and
  an empty pair of brackets; the bracket at the cursor and its pair are
  outlined.
- **Find and replace** (Ctrl+F, Ctrl+H): matches are marked in the code,
  with their count; *Aa* matches capitals, *Word* whole names only; Enter or
  F3 goes to the next one, Shift+Enter or Shift+F3 to the one before;
  *Replace All* is one step to undo.
- **The API panel** (the *API* button) lists everything a script can use,
  by group (handlers first), and every component with its fields. Search
  it, click one to read about it, and double-click (or *Insert*) to put it
  in the script: `Game.addScore()` where the cursor is, `self.entity:destroy()`
  for an entity's methods, and a whole handler (`function Coin:Tick(dt)` ...
  `end`) before the script's `return`, or the cursor to it if the script
  already has one.

| Keys | Does |
|---|---|
| Ctrl+Z, Ctrl+Y (or Ctrl+Shift+Z) | Undo, redo (typing a word is one step) |
| Ctrl+X, Ctrl+C, Ctrl+V | Cut, copy, paste (without a selection: the whole line) |
| Ctrl+A | Select everything |
| Ctrl+Left, Ctrl+Right; Ctrl+Backspace, Ctrl+Delete | By words |
| Home, End; Ctrl+Home, Ctrl+End | The line's first character (again: its start), its end; the script's start, end |
| Tab, Shift+Tab (or Ctrl+], Ctrl+[) | Indent, outdent the selected lines |
| Ctrl+/ | Comment or uncomment the lines (`-- `) |
| Ctrl+Shift+K, Ctrl+Shift+D | Delete, duplicate the lines |
| Shift+Alt+F | Fix the indentation of the whole script |
| Ctrl+Space | Suggestions |
| Ctrl+F, Ctrl+H, F3, Shift+F3, Esc | Find, replace, next, previous, close |
| Double-click, triple-click, click a line number | Select a word, a line |

**Visual scripts**: *+ New > Visual Script...* in Assets makes a behaviour of
connected nodes and opens it in the graph editor (right-click the canvas to
add nodes, drag between pins to connect them; *Show Luau* shows the code it
runs as). Visual scripts attach, take properties and run like scripts. See
[visual-scripting.md](visual-scripting.md).

## Playing

| Button | Key | Effect |
|---|---|---|
| Play | F5 | Runs the open scene as it is now, unsaved scene and script changes included |
| Pause | F6 | Freezes the game; Properties shows its live state |
| Step | F7 | Advances one tick (1/60 s) while paused |
| Stop | F5 | Returns to editing |

The game runs on a **copy** of the scene, with the same simulation as
`px-player`. Changes made while playing (moving things, editing fields in
Properties) affect only the running game and are discarded on Stop; the
orange *PLAYING* label in the toolbar and the Scene view shows that you are
playing. Click the Scene
view to give the game keyboard input. *Game camera* switches between what
the player sees and a free editor camera. Script errors appear in Output
and stop only the failing behaviour, as in `px-player`. A game with
[smooth movement](smooth-movement.md) is drawn between its ticks, and with
*Game camera* at the panel's own pixels (up to 4 a game pixel), so it moves
in Studio as it will for players.

### Phone and tablet previews

![The top-down example previewed on an iPhone 14 Pro while testing: the Dynamic Island on the left, more of the world (367 x 180), the score at 150% and the touch joystick](images/studio-phone-preview.png)

While the game runs with *Game camera* on, the list next to it shows the
game on another screen: **iPhone 14 Pro**, **iPhone SE** (a small phone),
an **Android phone** (20:9), a **small Android phone** (320 points across), an **iPad**, an **Android tablet**, a
**computer** (1920 x 1080) or a **small laptop** (1366 x 768). The preview
draws the device with its shape, rounded corners and notch or camera
hole, and the game as that device shows it: inside the safe area, at the
scale it would get, seeing more of the world if the game *shows more* on
other shapes, the player's text at its real size there
([input-devices.md](input-devices.md#text-size)), your screen items at their
phone or tablet size ([game-ui.md](game-ui.md#phones-and-tablets)), the world at
its zoom for that kind of screen ([cameras](cameras.md#phones)), and on
phones and tablets the touch controls where players get them. Games held
*either way* have a **Turn upright** button. The line under the device says
what it shows ("the game 367 x 180 at 6.00x; text 6 pixels a letter pixel;
screen items 150%"). *Game window* goes back to the game at its own size.
The game keeps running: you can play it in the preview, and its buttons
work under the mouse.

### Testing multiplayer

*Play > Test Multiplayer > Server + N Players* (1 to 4) saves the project
and starts, on this computer, a server (`px-server`) and N game windows
(`px-player`) that join it, tiled along the bottom of the screen. Click a
window to play as that player (they are named P1, P2, ...). The server's
and the windows' messages, including script errors (scripts run on the
server), appear in *Output* prefixed with `[server]`, `[P1]`, ... The
toolbar shows the running test; *Stop Multiplayer* (or closing the project
or Studio) closes everything. The test plays the project's start scene as
saved, not unsaved edits. See [multiplayer.md](multiplayer.md) for what
changes when a game is played by several people.

Saved player data (`Data.set`) lasts between plays until the project is
closed, so you can test that your game remembers things.

![F4 in window P1: the other window shows P1 (AWAY), and the top-down example says so in the chat](images/away-test.png)

In a player window, **F4** makes that player go away and come back, as if
their phone had gone to the background (scripts hear `PlayerAway` and
`PlayerBack`; the others see `(AWAY)`), and **F6** drops its connection: it
reconnects by itself and is back in its place
([multiplayer.md](multiplayer.md#staying-connected)).

Turn on *Touch* (the Test tab, or *Play > Test Multiplayer > Touch Controls
in Player Windows*) to see the game as on a phone: the windows show the
touch controls (the joystick and the round buttons) and the mouse acts as a
finger ([input-devices.md](input-devices.md#touch-controls)).

### Testing on a phone

![Studio's test with Phones Join on: a launcher joined it as "Phone" next to the test window P1](images/phones-join-test.png)

Turn on *Phones Join* (the Test tab, or *Play > Test Multiplayer > Phones
on This Network Can Join*), then start a test. The test server then shows
up in the Pixel Player app on phones and other computers on the same Wi-Fi,
under *On your network* in the launcher ([launcher.md](launcher.md#on-your-network)).
Tapping it gets the game from the server (only what players see: no server
scripts) and joins the test, next to the windows on this computer. Off (the
default), the test server stays private to this computer: unpublished
games are not shown to or given to anyone else on the network. The
setting is kept and takes effect when a test starts.

## Publishing

*Platform > Publish, Play and Log In...* opens the **Platform** panel
([platform.md](platform.md)):

- **Log in** to a website (*Start website* on this computer is
  `http://127.0.0.1:8730`, [website.md](website.md)) or create an account.
  Studio remembers the login, and so does the player.
- **Publish**: title, description (from *Project Settings > Description*)
  and visibility, then *Create Game and Publish*. Studio saves the project,
  packs it and uploads it; the platform checks the whole game first and says
  what is wrong if it refuses it. Afterwards *Publish New Version* uploads
  the current state. The link to the published game is kept in the
  project's `.px/publish.json`. The game's picture on the website is
  `thumbnail.png` in the project folder when there is one, else what the
  game's camera shows in the open scene
  ([launcher.md](launcher.md#game-pictures)). *Open on the Website* shows
  the game's page in your web browser.
- **My Games**: your games (and your groups' games, marked *by GROUP*)
  with their versions, plays and players right now; *Edit* changes title,
  description, visibility and players per server and shows a player's
  saved data. The owner of a game can give it to a group there (*Group*).

### Publishing for a group

**Publish as** (above *Create Game and Publish*) chooses who the new game
belongs to: **you**, or one of your [groups](website.md#games-of-a-group)
whose role lets you make its games. A group's game is listed *by* the
group, everyone in the group with that permission can publish new versions
of it and edit it, and what it earns goes to the group's owner. Studio
shows only the groups where you may make games; on the website the owner
gives roles that permission (**Roles** tab).
- **Play**: the published games (search, most played, playing now, recent).
  *Play* opens the game in a player window on one of the platform's
  servers; *Report* tells the moderators about a problem.
- **Moderation** (administrators): reports with *Dismiss*, *Hide Game* and
  *Ban Owner*, hiding games and banning accounts by hand, and the audit log.

Requests run in the background; the panel shows what it is doing and any
error at its top.

## Saving

- **Ctrl+S** (File > Save All) saves the scene, all changed scripts and the
  project settings. An asterisk in the window title (and in a script's tab)
  marks unsaved changes.
- Studio refuses to save a scene that would not load (for example a sprite
  without an image); such entities are red in Explorer, and
  Properties lists the problems.
- Closing the project, opening another scene or quitting with unsaved
  changes asks whether to save.
- Files are written in a canonical form (stable order, two-space JSON), so
  saving an unchanged scene produces no difference in version control.
  `px-headless --resave PROJECT` rewrites a hand-edited project the same way.

## Undo

Ctrl+Z / Ctrl+Y (or Ctrl+Shift+Z). Every operation is one step: a whole drag,
a typed value, a paint stroke, a paste. The Edit menu shows what will be
undone. Undo history is per scene, is kept until the scene is closed, and is
bounded in memory (oldest steps are dropped). Script text has its own undo
in the Script panel. Asset operations (import, rename, delete) and project
settings are not undoable; deleting an asset asks first and lists where it
is used.

## Copy, paste and duplicate

Ctrl+C copies the selected entities, with their children, as text (a
`px.entities` JSON document) to the system clipboard; Ctrl+V pastes them into
the open scene. Pasting into another project works when it has the same
assets (for example two projects made from the same template); otherwise
Studio names the missing asset and pastes nothing. Ctrl+D duplicates in place.
References between copied entities (a camera following a copied player) point
to the copies; references to entities outside the copy are kept when they
exist in the target scene.

## Keyboard shortcuts

| Keys | Action |
|---|---|
| Ctrl+S | Save all |
| Ctrl+O | Open project |
| Ctrl+Z, Ctrl+Y / Ctrl+Shift+Z | Undo, redo |
| Ctrl+C, Ctrl+V, Ctrl+D, Delete | Copy, paste, duplicate, delete (when Explorer or the Scene view has focus) |
| Ctrl+A | Select all top-level entities (moving them moves everything) |
| F2 | Rename (Explorer) |
| F5, F6, F7 | Play/Stop, Pause, Step |
| F1 | Show or hide the Help panel |
| Ctrl+G, Ctrl+Shift+G | Group the selection, ungroup |
| Ctrl+], Ctrl+[ | Bring forward, send backward (draw order); with Shift: to the front, to the back |
| 1 to 6 | Select, Move View, Paint, Erase, Rectangle, Fill (Scene view) |
| W, A, S, D | Move the Scene view (Shift: faster) |

## Testing Studio

`ctest` runs `studio_smoke_headless_display`: Studio opens the example
project with SDL's dummy video driver and software renderer, then, through
the same code paths as the UI, selects the player, opens a script and the
project settings, creates every entity preset, inserts the Toolbox objects
whose files the project already has, duplicates, copies and pastes,
switches to the paint tool, undoes everything (the scene must be exactly as
saved), plays for two seconds holding *right* (the player must collect a
coin without script errors) and stops (the scene must be unchanged). It
writes nothing to the project. `--screenshot` saves the final frame.

The run also goes through every toolbar tab, inserts a Light, Particles,
Darkness and a Panel the way the Insert tab does, draws Properties with
*Explain Every Property* on, closes and reopens the Toolbox, groups and
ungroups the selection, draws everything in the Light and Dark themes, and
opens the Studio guide in the Guide panel at a section and follows a link to
the component reference. In the script editor it types `local t = Ga` (the
suggestions must offer `Game`), then `me.addSc` and takes the first
suggestion (it must be `addScore`, written as `Game.addScore()`), finds it
with the find bar, and undoes everything (the script must be as it was). It
checks the game tree: every service is there, deleting one is refused, the
example's rules are in Server Scripts, a module script can be made in Shared,
and Server Scripts refuses a tile map.

`tests/test_markdown.cpp` checks the guide reader's Markdown: styles, links,
lists, tables, code and pictures, and that every guide reads with a title and
that every link to a section of another guide finds that section.

`studio_tutorial_headless_display` starts at the start page, clicks
*Start the Tutorial* (through the same function as the button), then puts a
hero, ground, three coins and Collect-All Rules in the scene the way the
Toolbox does, plays holding *right* until the level is complete, and saves;
the tutorial must be at the right step after each one. Then it closes the
project, opens the Templates page, chooses *Dark Dungeon* (the card's click),
creates it (the dialog's button), and plays it for a second without script
errors.

The editor model (`engine/editor`) has its own unit tests
(`tests/test_editor.cpp`): project creation, assets, saving and reloading,
undo/redo, hierarchy operations, copy/paste, picking and play mode, and the
starter library: every Toolbox object is inserted into empty projects of
both kinds, saved, reloaded and played without script errors.

## Limitations

These are known and planned, not bugs:

- The Toolbox has the built-in starter library only; creators cannot add
  their own items to it yet. Two kinds of game so far (platformer and
  top-down); more are planned and need only a controller, art and a library
  entry each.
- **One entity at a time in Properties**; with several selected it shows the
  last one clicked (moving, duplicating and deleting work on all).
- The Scene view moves entities; rotation and scale are typed or dragged in
  Properties (no rotate/scale handles yet).
- Undo keeps whole-scene snapshots: fine for scenes of thousands of entities,
  but memory-bound for very large ones (the oldest steps are dropped).
- The script editor shows one script per tab: no split view, no
  find across all scripts, no renaming a name everywhere, and suggestions do
  not know the types of your own variables (`local e = World.find(...)` then
  `e.` suggests an entity's properties for any name).
- Colliders turn with their entity but do not grow with its scale, and
  tilemaps do neither (as in the runtime). The corners of a Polygon Collider
  are typed in Properties; dragging them in the Scene view is Milestone 52.
- No multi-scene editing, no scene transitions from scripts yet.
- Studio has been used by its developers and the founder only, and not yet
  on a real Mac.
- Studio is not available in the browser build.
- The multiplayer test runs on this computer only, on UDP port 7777; if
  another server already uses the port, the test reports it in Output.

Design and rationale: [ADR 0013](adr/0013-studio-ui-dear-imgui.md) (UI
toolkit), [ADR 0015](adr/0015-studio-architecture.md) (editor architecture
and undo).
