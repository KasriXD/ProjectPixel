# Templates

A template is a ready game to start from. Studio's start page shows them
under **Templates** (and the first row on **Home**): click one, give the new
project a name and a folder, and click **Create**. The new project opens
straight away; press **Play** (F5) to try it, then change anything you like.
Nothing you do changes the template itself.

![The start page: the tutorial, the templates and the guides](images/start-welcome.png)

## The templates

| Template | Kind | What it has |
|---|---|---|
| **Empty Platformer** | Platformer | A hero on a long strip of ground and nothing else: build your own level with the Toolbox. |
| **Empty Top-down** | Top-down | A hero in a field with a hedge around it: build your world with the Toolbox. |
| **Obby** | Platformer | A jumping course: gaps, spikes, a spring, a moving platform and checkpoints, with a flag at the end. Falling brings you back to the last checkpoint. |
| **Coin Rush** | Platformer | Collect every coin to win: platforms to jump through, a spring, slimes to dodge. |
| **Dark Dungeon** | Top-down | Explore by torchlight: find the key, open the treasure room and reach the stairs. Hunting beetles chase you around the walls. |
| **Crate Climb** | Platformer | Physics to play with: push a crate to the wall and climb it, roll a boulder down into towers of crates, kick a ball over a hill, then reach the flag. |
| **Sunny Hills** | Platformer | The platformer example: a finished level with art, animations, sounds and scripts to look into. |
| **Garden Quest** | Top-down | The top-down example: a garden with keys, gates, beetles and an exit, with all its scripts. |

Every template is played to its end or for a while by the automated tests,
so each one starts as a working game (see [Testing](#testing)).

## Making a project from a template without Studio's window

```sh
px-studio --new-project "C:/Games/My Dungeon" --template dungeon --name "My Dungeon"
```

makes the project and exits (no window opens). `--template` takes the
template's file name without `.template.json`; with a wrong name the error
lists the ones there are. `--name` is optional (the template's suggested name
is used).

## How templates are made

Templates live in the `templates` folder next to Studio (in the repository:
`templates/`). Each is a `<id>.template.json` file and a `<id>.png` picture
(16:9; 320 x 180 is plenty) for its card. There are two kinds:

- **Copy templates** copy a whole project folder: `"copy": "../examples/platformer"`
  (a path relative to the template file). Sunny Hills and Garden Quest are
  the two examples, copied this way.
- **Level templates** are built from the Toolbox's objects into a new, empty
  project of their kind, the same way as clicking them in the Toolbox: the
  files each object needs are copied into the project. A level template
  stays in step with the Toolbox, because it names objects instead of
  carrying their files.

A level template draws its tile maps as text. Each character of `rows` is one
tile; the `legend` says what each character is: a number is a tile of the
map's tileset, an object (`{"object": "Coin"}`) is a Toolbox object placed at
the middle of that tile, with `"tile"` for the tile under it. A space is
empty.

```json
{
  "format": "px.template",
  "formatVersion": 1,
  "name": "Tiny Level",
  "order": 90,
  "gameType": "platformer",
  "projectName": "My Tiny Level",
  "description": "Two platforms and a flag.",
  "features": ["Short", "Coins"],
  "background": "#86c8f2",
  "maps": [
    {
      "object": "Ground",
      "name": "Level",
      "at": [0, 0],
      "rows": [
        "           o   F",
        "  P  o   [====]",
        "[====]   ######"
      ],
      "legend": {
        "=": 0, "[": 4, "]": 5, "#": 1,
        "P": {"object": "Platformer Hero"},
        "o": {"object": "Coin"},
        "F": {"object": "Goal Flag"}
      }
    }
  ],
  "objects": [
    {"object": "Collect-All Rules", "at": [0, 0]}
  ]
}
```

| Key | What it is |
|---|---|
| `name`, `description`, `features` | What the card and the Create dialog show (`features`: a few words each) |
| `order` | Place in the gallery (smaller first; then by name) |
| `gameType` | `platformer` or `topdown` |
| `projectName` | The name Studio suggests for the new project |
| `background` | The scene's background colour |
| `copy` | A project folder to copy (then `maps` and `objects` are not used) |
| `maps` | Tile maps: a Toolbox tile map object (`Ground`, `Meadow`, `Wall Ring`, ...), its `rows`, `legend` and position `at` (the top-left corner) |
| `objects` | Toolbox objects placed at a point (`"at": [x, y]`) or several (`"at": [[x, y], ...]`) |

Objects are placed as the Toolbox places them: objects made only of scripts
(the rules) go into **Server Scripts**, and the Darkness becomes the
**Atmosphere**'s ([game-structure.md](game-structure.md)).

Objects (in the legend or in `objects`) may also have:

- `"name"`: the entity's name;
- `"components"`: fields to change, as in scene files:
  `{"Light": {"radius": 72}}` (a component the object lacks is added);
- `"properties"`: script properties: `{"message": "Hello!"}` (on every script
  of the object that declares the property).

Platformer levels get a *kill plane* 48 units below their lowest tile map, so
falling off brings the player back.

Templates are checked when Studio loads them: a mistake (an unknown object,
component or game type, a missing `rows`) leaves that template out and is
shown on the Templates page and in Output. The templates in the repository
are written by `tools/generate_templates.py`; their pictures were made with
`px-player --screenshot` from projects made from them.

## Testing

`ctest` runs, from `tests/test_editor.cpp`:

- every template made into a project, saved, loaded again and played for a
  while without script errors (the Obby's checkpoints are counted, the
  dungeon must be dark with a light on the hero, and so on);
- the format checks (each kind of mistake has a clear message);
- a simple bot that finishes Crate Climb (it pushes the crate to the wall,
  climbs it, sends the boulder down into the towers of crates and reaches the
  flag).

Studio's tutorial smoke test also goes back to the start page after the
tutorial, opens the Templates page, chooses *Dark Dungeon* in the Create
dialog, makes it and plays it.

## Limitations

- Templates cannot be made from Studio yet (no "Save as Template"); write
  the JSON, or copy a project folder with a `copy` template.
- A level template has the Toolbox's objects only; scripts and art of your
  own need a copy template.
