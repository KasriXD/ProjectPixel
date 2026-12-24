#!/usr/bin/env python3
"""Generates the test games in testgames/ (ROADMAP.md, Milestones 34 and 35).

Test games are permanent checks that push the engine the way real games
would, and show what it cannot do yet (docs/test-games.md):

  testgames/hd-platformer  a smooth, high-resolution platformer: 1280 x 720,
                           the smooth look with 2x art (64-pixel tiles of
                           128 picture pixels), art with soft edges (linear
                           filtering), slopes, one-way planks, a turning saw,
                           a moving platform, a spring, a smooth font.
  testgames/shooter        a top-down shooter with rotating sprites: a tank
                           whose body and turret turn on their own, drones
                           that turn to face where they fly, with blades
                           spinning on top, bullets turned the way they fly.
  testgames/physics-puzzle a physics puzzle: crates to push and stack, pressure
                           plates that open gates, a heavy steel block kicked
                           by a piston into an acid pit, a bouncing ball.
  testgames/isometric      an isometric island: diamond cells, a plateau with
                           stairs, trees to walk behind, a bridge, six
                           crystals and a portal; depth and heights are done
                           by its scripts (the Iso module).

It also writes tests/data/turning-pixels, a small pixel-art scene of turning,
growing and sliding sprites with smooth movement, for the picture checks of
the pixel-art shader (docs/smooth-movement.md#pixel-art); tests/data/camera-views,
for the cameras' (docs/cameras.md); tests/data/layers, parallax layers,
a layer sorted by height and a hidden one, for the layers' (docs/layers.md);
tests/data/materials and tests/data/effects for the shaders' and the screen
effects'; and tests/data/shadows, soft lights and shadows with layers the
darkness does not cover, for the lighting's (docs/lighting.md).

The art is drawn by tools/testgames/art.py; the scripts written for the
test games are in tools/testgames/scripts/, the rest come from the starter
library (library/) and the platformer example. Needs Pillow and a built
px-headless (for the fonts, made from Inter by --bake-font, and to store the
projects exactly as Studio does).

Usage: python3 tools/generate_test_games.py
"""

import pathlib
import shutil
import subprocess
import sys
import uuid

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent / "testgames"))

import art  # noqa: E402
import generate_example_project as example  # noqa: E402
import generate_library as lib  # noqa: E402

ROOT = pathlib.Path(__file__).resolve().parent.parent
OUT = ROOT / "testgames"
HERE = ROOT / "tools"
NS = uuid.UUID("2b8f1d64-7c3e-4a59-b0d2-9e41c6a7f3b5")
OWN_SCRIPTS = pathlib.Path(__file__).resolve().parent / "testgames" / "scripts"
OWN_SHADERS = ROOT / "library" / "shaders"
dump = example.dump_pretty


def gid(name):
    return str(uuid.uuid5(NS, name))


def px_headless():
    build = ROOT / "build"
    # One that runs here: px-headless.exe on Windows (a MinGW build is not run elsewhere).
    name = "px-headless.exe" if sys.platform == "win32" else "px-headless"
    tools = list(build.glob(f"*/apps/headless/{name}"))
    tools.sort(key=lambda p: p.stat().st_mtime, reverse=True)
    if not tools:
        sys.exit("Build px-headless first (cmake --build build/dev): it makes the fonts and resaves the games.")
    return str(tools[0])


class Project:
    """Collects the files and the asset list of one test game."""

    def __init__(self, folder, out=OUT):
        self.dir = out / folder
        self.key = folder
        if self.dir.exists():
            shutil.rmtree(self.dir)
        self.dir.mkdir(parents=True)
        self.assets = []

    def id(self, name):
        return gid(f"{self.key}/{name}")

    def write(self, rel, text):
        path = self.dir / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text)

    def texture(self, key, name, image, filter="linear", detail=1):
        path = f"assets/{key}.png"
        (self.dir / "assets").mkdir(exist_ok=True)
        image.save(self.dir / path, optimize=True)
        tid = self.id("texture/" + key)
        entry = {"id": tid, "type": "texture", "name": name, "path": path, "filter": filter}
        if detail != 1:
            entry["detail"] = detail  # picture pixels per game pixel
        self.assets.append(entry)
        return tid

    def normal_map(self, key, name, of, filter="linear", detail=1, *options):
        """A normal map guessed from the texture `of` (its key) by px-headless
        --make-normal-map, as Studio's Normal Map window makes them
        (docs/lighting.md#normal-maps)."""
        path = f"assets/{key}.png"
        subprocess.run([px_headless(), "--make-normal-map", str(self.dir / f"assets/{of}.png"), "--output",
                        str(self.dir / path), *options], check=True, stdout=subprocess.DEVNULL)
        tid = self.id("texture/" + key)
        entry = {"id": tid, "type": "texture", "name": name, "path": path, "filter": filter}
        if detail != 1:
            entry["detail"] = detail
        self.assets.append(entry)
        return tid

    def script(self, file, name, source_dir, asset_id=None):
        (self.dir / "scripts").mkdir(exist_ok=True)
        shutil.copyfile(source_dir / file, self.dir / "scripts" / file)
        sid = asset_id or self.id("script/" + file)
        self.assets.append({"id": sid, "type": "script", "name": name, "path": "scripts/" + file})
        return sid

    def shader(self, file, name, source_dir=None):
        """A shader (docs/shaders.md) from library/shaders (the Toolbox's ready-made ones)."""
        (self.dir / "shaders").mkdir(exist_ok=True)
        shutil.copyfile((source_dir or OWN_SHADERS) / file, self.dir / "shaders" / file)
        sid = self.id("shader/" + file)
        self.assets.append({"id": sid, "type": "shader", "name": name, "path": "shaders/" + file})
        return sid

    def sound(self, name, source):
        (self.dir / "sounds").mkdir(exist_ok=True)
        shutil.copyfile(source, self.dir / "sounds" / source.name)
        sid = self.id("sound/" + name)
        self.assets.append({"id": sid, "type": "sound", "name": name, "path": "sounds/" + source.name})
        return sid

    def font(self, key, name, size, detail=1):
        """A smooth bitmap font baked from Inter SemiBold (SIL Open Font License, third_party/fonts/inter);
        with detail, its letters are made that many times larger (sharp on phones)."""
        (self.dir / "fonts").mkdir(exist_ok=True)
        texture_id = self.id("texture/font-" + key)
        subprocess.run([px_headless(), "--bake-font", str(ROOT / "third_party/fonts/inter/Inter-SemiBold.ttf"),
                        "--size", str(size), "--smooth", "--detail", str(detail),
                        "--output", str(self.dir / "fonts" / key),
                        "--texture-id", texture_id, "--source", "Inter SemiBold (SIL Open Font License 1.1)"],
                       check=True, stdout=subprocess.DEVNULL)
        entry = {"id": texture_id, "type": "texture", "name": name + " Letters", "path": f"fonts/{key}.png",
                 "filter": "linear"}
        if detail != 1:
            entry["detail"] = detail
        self.assets.append(entry)
        fid = self.id("font/" + key)
        self.assets.append({"id": fid, "type": "font", "name": name, "path": f"fonts/{key}.font.json"})
        return fid

    def outline_font(self, key, name, size, source=None, pixel=False, characters=None):
        """An outline font (docs/text.md#outline-fonts) imported from Inter SemiBold (SIL Open Font License,
        third_party/fonts/inter) or `source`: drawn at any size a text asks for; `size` is its own."""
        (self.dir / "fonts").mkdir(exist_ok=True)
        source = source or ROOT / "third_party/fonts/inter/Inter-SemiBold.ttf"
        args = [px_headless(), "--import-font", str(source), "--size", str(size),
                "--output", str(self.dir / "fonts" / f"{key}.pxfont")]
        if pixel:
            args.append("--pixel")
        if characters:
            args += ["--characters", characters]
        subprocess.run(args, check=True, stdout=subprocess.DEVNULL)
        fid = self.id("font/" + key)
        self.assets.append({"id": fid, "type": "font", "name": name, "path": f"fonts/{key}.pxfont"})
        return fid

    def prefab(self, key, name, entities):
        doc = {"format": "px.prefab", "formatVersion": 1, "sceneFormatVersion": 6, "entities": entities}
        self.write(f"prefabs/{key}.prefab.json", dump(doc) + "\n")
        pid = self.id("prefab/" + key)
        self.assets.append({"id": pid, "type": "prefab", "name": name, "path": f"prefabs/{key}.prefab.json"})
        return pid

    def scene(self, key, name, settings, entities):
        doc = {"format": "px.scene", "formatVersion": 6, "name": name, "settings": settings, "entities": entities}
        self.write(f"scenes/{key}.scene.json", dump(doc) + "\n")
        sid = self.id("scene/" + key)
        self.assets.append({"id": sid, "type": "scene", "name": name, "path": f"scenes/{key}.scene.json"})
        return sid

    def finish(self, project):
        project["assets"] = self.assets
        self.write("project.json", dump(project) + "\n")
        subprocess.run([px_headless(), str(self.dir), "--resave"], check=True, stdout=subprocess.DEVNULL)
        # The recorded playthroughs (tools/testgames/inputs/<game>-*.input)
        # go into the game's tests/ folder, where ctest and the docs find them.
        for src in sorted((HERE / "testgames" / "inputs").glob(self.key + "-*.input")):
            self.write("tests/" + src.name[len(self.key) + 1:], src.read_text())
        print(f"Wrote {self.dir.relative_to(ROOT)} ({len(self.assets)} assets)")


# The Layers service's fixed id (scene::serviceId), for scenes that name their layers.
LAYERS_SERVICE = "50585345-5256-4943-4500-00000000000c"
# The Screen Effects service's fixed id, for scenes with screen effects (docs/screen-effects.md).
EFFECTS_SERVICE = "50585345-5256-4943-4500-00000000000d"


def entity(p, key, name, components, parent=None):
    out = {"id": p.id("entity/" + key), "name": name}
    if parent:
        out["parent"] = p.id("entity/" + parent)
    out["components"] = components
    return out


# --- The HD platformer -------------------------------------------------------------------------------------

T = art.T
D = 2  # the HD platformer's detail: picture pixels per game pixel
# The level, 64 x 12 tiles of 64 pixels (4096 x 768). Ground: G grass, L/R
# grass ends, S stone, / and \ slopes, = one-way planks; dirt is filled in
# under the ground. Things: P start, o gem, X spikes, K checkpoint, W saw,
# M moving platform (its left end), J spring, F goal flag.
def _platformer_level():
    W, H = 64, 12
    g = [["."] * W for _ in range(H)]

    def put(x, y, c):
        g[y][x] = c

    for y in range(H):
        for x in (0, 1, W - 2, W - 1):
            put(x, y, "S")
    for x in range(2, 15):
        put(x, 9, "G")
    put(15, 8, "/")  # up a slope...
    for x in range(16, 22):
        put(x, 8, "G")
    put(22, 8, "R")  # ...over a pit...
    put(26, 8, "L")
    for x in range(27, 34):
        put(x, 8, "G")
    put(34, 8, "\\")  # ...down a slope...
    for x in range(35, 44):
        put(x, 9, "G")
    put(44, 9, "R")  # ...a pit with a moving platform...
    put(51, 9, "L")
    for x in range(52, 62):
        put(x, 9, "G")
    for x in range(36, 39):
        put(x, 6, "=")  # one-way planks
    for x in range(55, 59):
        put(x, 4, "=")  # high planks, reached from the spring
    for c, x, y in (("P", 4, 8), ("X", 30, 7), ("K", 32, 7), ("W", 40, 8), ("M", 45, 9), ("J", 53, 8),
                    ("F", 60, 8)):
        put(x, y, c)
    for x, y in ((7, 7), (9, 6), (11, 7), (19, 6), (24, 6), (30, 5), (37, 5), (48, 7), (53, 4), (56, 3),
                 (57, 3)):
        put(x, y, "o")
    return ["".join(r) for r in g]


PLATFORMER_LEVEL = _platformer_level()
PLATFORMER_TILES = {"G": 0, "D": 1, "S": 2, "L": 3, "R": 4, "E": 5, "/": 6, "\\": 7, "=": 8}
PLATFORMER_TILE_INFO = [
    {"tile": 6, "collision": "slopeUpRight"},
    {"tile": 7, "collision": "slopeUpLeft"},
    {"tile": 8, "collision": "oneWay"},
    {"tile": 9, "collision": "oneWay"},
]


def platformer_ground():
    rows = [list(r) for r in PLATFORMER_LEVEL]
    height, width = len(rows), len(rows[0])
    things = []
    for y in range(height):
        for x in range(width):
            ch = rows[y][x]
            if ch in "PoXKWMJF":
                things.append((ch, x, y))
                rows[y][x] = "."
    # Dirt under every column's ground, deep dirt on the bottom row.
    for x in range(width):
        top = next((y for y in range(height) if rows[y][x] in "GLR/\\"), None)
        if top is None:
            continue
        for y in range(top + 1, height):
            if rows[y][x] == ".":
                rows[y][x] = "E" if y == height - 1 else "D"
    tiles = [" ".join(str(PLATFORMER_TILES[c]) if c in PLATFORMER_TILES else "." for c in r) for r in rows]
    return tiles, things, width, height


def make_hd_platformer():
    p = Project("hd-platformer")
    # The smooth look with 2x art (Milestone 38, docs/high-resolution.md): every
    # picture has twice the pixels of its size in the game, sharp on phones.
    art.DETAIL = D
    tex = {
        "tiles": p.texture("tiles", "HD Tiles", art.make_platformer_tiles(), detail=D),
        "hero": p.texture("hero", "HD Hero", art.make_hero_sheet(), detail=D),
        "gem": p.texture("gem", "HD Gem", art.make_gem_sheet(), detail=D),
        "saw": p.texture("saw", "Saw Blade", art.make_saw(), detail=D),
        "platform": p.texture("platform", "HD Platform", art.make_platform(), detail=D),
        "spring": p.texture("spring", "HD Spring", art.make_spring(), detail=D),
        "spikes": p.texture("spikes", "HD Spikes", art.make_spikes(), detail=D),
        "checkpoint": p.texture("checkpoint", "HD Checkpoint", art.make_checkpoint(), detail=D),
        "flag": p.texture("flag", "HD Flag", art.make_flag(), detail=D),
        "hills": p.texture("hills", "Hills", art.make_hills(), detail=D),
        "cloud": p.texture("cloud", "Cloud", art.make_cloud(), detail=D),
        "sun": p.texture("sun", "Sun", art.make_sun(), detail=D),
    }
    # Shaders (docs/shaders.md): the gems shimmer, a band of light sweeping
    # across them (smooth art: their smaller copies are made from the shimmer).
    shimmer = p.shader("shimmer.shader", "Shimmer")
    art.DETAIL = 1
    tileset_id = p.id("tileset/tiles")
    p.write("tilesets/tiles.tileset.json", dump({"format": "px.tileset", "formatVersion": 1, "texture": tex["tiles"],
                                                 "tileSize": [T, T], "tiles": PLATFORMER_TILE_INFO}) + "\n")
    p.assets.append({"id": tileset_id, "type": "tileset", "name": "HD Tiles", "path": "tilesets/tiles.tileset.json"})
    clips = {}
    for name, (frames, fps, loop) in art.HERO_CLIPS.items():
        doc = example.clip_document(tex["hero"], frames, fps, loop, cell=(64 * D, 96 * D))
        p.write(f"animations/hero_{name}.anim.json", dump(doc) + "\n")
        clips[name] = p.id("animation/" + name)
        p.assets.append({"id": clips[name], "type": "animation", "name": f"HD Hero {name.title()}",
                         "path": f"animations/hero_{name}.anim.json"})
    lib_dir = ROOT / "library" / "scripts"
    examples_scripts = ROOT / "examples" / "platformer" / "scripts"
    S = {
        "coin": p.script("coin.luau", "Coin", lib_dir, lib.SCRIPT["coin"]),
        "level_rules": p.script("level_rules.luau", "Level Rules", lib_dir, lib.SCRIPT["level_rules"]),
        "moving_platform": p.script("moving_platform.luau", "Moving Platform", lib_dir, lib.SCRIPT["moving_platform"]),
        "hazard": p.script("hazard.luau", "Hazard", lib_dir, lib.SCRIPT["hazard"]),
        "checkpoint": p.script("checkpoint.luau", "Checkpoint", lib_dir, lib.SCRIPT["checkpoint"]),
        "spring": p.script("spring.luau", "Spring", lib_dir, lib.SCRIPT["spring"]),
        "goal": p.script("goal.luau", "Goal", lib_dir, lib.SCRIPT["goal"]),
        "sparkle": p.script("sparkle.luau", "Sparkle", examples_scripts),
        "player_sounds": p.script("player_sounds.luau", "Player Sounds", examples_scripts),
        "spin": p.script("spin.luau", "Spin", OWN_SCRIPTS),
    }
    sounds = ROOT / "examples" / "platformer" / "sounds"
    for name, file in (("Coin", "coin.wav"), ("Jump", "jump.wav"), ("Complete", "complete.wav"),
                       ("Theme", "theme.ogg")):
        p.sound(name, sounds / file)
    # Inter as an outline font (docs/text.md#outline-fonts): sharp at any size on every screen.
    font = p.outline_font("inter", "Inter", 36)

    def gem_components(position):
        return {"Transform": {"position": position},
                "Sprite": {"texture": tex["gem"], "source": [0, 0, 48 * D, 48 * D], "size": [48, 48], "layer": 5,
                           "shader": shimmer, "shaderParams": ["speed=0.6", "strength=0.35"]},
                "SpriteAnimation": {"frames": [[k * 48 * D, 0, 48 * D, 48 * D] for k in range(8)],
                                    "framesPerSecond": 10},
                "BoxCollider": {"size": [36, 36], "isTrigger": True}, "Tags": ["coin"],
                "Scripts": [{"script": S["coin"], "properties": {"value": 10, "effect": "Sparkle", "sound": "Coin"}}]}

    gem_prefab = p.prefab("gem", "Gem", [{"id": p.id("prefab-entity/gem"), "name": "Gem",
                                          "components": gem_components([0, 0])}])
    p.prefab("sparkle", "Sparkle", [{"id": p.id("prefab-entity/sparkle"), "name": "Sparkle", "components": {
        "Transform": {"position": [0, 0]},
        "Sprite": {"texture": tex["gem"], "source": [0, 0, 48 * D, 48 * D], "size": [32, 32], "tint": "#e8fbff",
                   "layer": 20},
        "Scripts": [{"script": S["sparkle"], "properties": {"lifetime": 0.35, "rise": 90}}]}}])

    tiles, things, width, height = platformer_ground()
    hero_id = p.id("entity/hero")
    E = []
    # Cameras 2.0 (docs/cameras.md#following): it looks ahead the way the hero
    # runs, lets small hops happen inside a dead zone and catches up smoothly.
    E.append(entity(p, "camera", "Main Camera", {"Transform": {"position": [640, 360]},
                                                  "Camera": {"follow": hero_id, "zoom": 1, "clampToBounds": True,
                                                             "lookAhead": [160, 0], "deadZone": [48, 120],
                                                             "smoothing": 0.12}}))
    E.append(entity(p, "level", "Level", {"Transform": {"position": [0, 0]}, "Tilemap": {
        "tileset": tex["tiles"], "tileSize": [T, T], "tilesetColumns": 4, "solid": True, "layer": 0, "rows": tiles}}))
    # Far away (docs/layers.md): the sun, the hills and the clouds are on
    # named layers (in the Layers service, below) that move slower than the
    # level: parallax. One picture of hills repeats; the clouds drift and repeat.
    E.append(entity(p, "scenery", "Scenery", {}))
    E.append(entity(p, "sun", "Sun", {"Transform": {"position": [900, 150]},
                                      "Sprite": {"texture": tex["sun"], "size": [192, 192], "layer": -40}}, "scenery"))
    E.append(entity(p, "hills", "Hills", {
        "Transform": {"position": [512, 9 * T - 180 + 40]},
        "Sprite": {"texture": tex["hills"], "size": [1024, 360], "layer": -30}}, "scenery"))
    for i, (x, y) in enumerate(((300, 120), (1000, 200), (1650, 90))):
        E.append(entity(p, f"cloud/{i}", "Cloud", {
            "Transform": {"position": [x, y]}, "Sprite": {"texture": tex["cloud"], "size": [256, 112], "layer": -20}},
                        "scenery"))
    E.append(entity(p, "gems", "Gems", {}))
    E.append(entity(p, "hazards", "Hazards", {}))
    spawn = None
    gem_count = 0
    for ch, x, y in things:
        cx, cy = x * T + T // 2, y * T + T // 2
        floor = (y + 1) * T  # the top of the ground under this cell
        if ch == "P":
            spawn = [cx, floor - 48]
        elif ch == "o":
            gem_count += 1
            E.append(entity(p, f"gem/{gem_count}", f"Gem {gem_count}",
                            {**gem_components([cx, cy]), "PrefabInstance": {"prefab": gem_prefab}}, "gems"))
        elif ch == "X":
            E.append(entity(p, f"spikes/{x}", "Spikes", {
                "Transform": {"position": [cx, cy]}, "Sprite": {"texture": tex["spikes"], "size": [T, T], "layer": 2},
                "BoxCollider": {"size": [52, 26], "offset": [0, 18], "isTrigger": True},
                "Scripts": [{"script": S["hazard"], "properties": {}}]}, "hazards"))
        elif ch == "W":
            # The saw turns (Spin) and sends the player back (Hazard). It is
            # round, and so is its shape: the blade inside the teeth, the same
            # however far it has turned.
            E.append(entity(p, f"saw/{x}", "Saw", {
                "Transform": {"position": [cx, floor - 26]},
                "Sprite": {"texture": tex["saw"], "size": [112, 112], "layer": -1},
                "CircleCollider": {"radius": 40, "isTrigger": True},
                "Scripts": [{"script": S["spin"], "properties": {"speed": 240}},
                            {"script": S["hazard"], "properties": {}}]}, "hazards"))
        elif ch == "K":
            E.append(entity(p, f"checkpoint/{x}", "Checkpoint", {
                "Transform": {"position": [cx, floor - 48]},
                "Sprite": {"texture": tex["checkpoint"], "size": [48, 96], "layer": 1},
                "BoxCollider": {"size": [40, 96], "isTrigger": True},
                "Scripts": [{"script": S["checkpoint"], "properties": {}}]}))
        elif ch == "M":
            E.append(entity(p, "moving-platform", "Moving Platform", {
                "Transform": {"position": [x * T + 96, y * T + 20]},
                "Sprite": {"texture": tex["platform"], "size": [192, 40], "layer": 1},
                "BoxCollider": {"size": [192, 40]},
                "Scripts": [{"script": S["moving_platform"], "properties": {"offset": [192, 0], "period": 4}}]}))
        elif ch == "J":
            E.append(entity(p, "spring", "Spring", {
                "Transform": {"position": [cx, floor - 32]},
                "Sprite": {"texture": tex["spring"], "size": [T, T], "layer": 2},
                "BoxCollider": {"size": [48, 30], "offset": [0, 4], "isTrigger": True},
                "Scripts": [{"script": S["spring"], "properties": {"strength": 1900}}]}))
        elif ch == "F":
            E.append(entity(p, "goal", "Goal Flag", {
                "Transform": {"position": [cx, floor - 80]},
                "Sprite": {"texture": tex["flag"], "size": [96, 160], "layer": 1},
                # A finish line as tall as the screen: the spring before it can throw
                # the player over a flag-sized trigger.
                "BoxCollider": {"size": [64, 560], "offset": [-28, -200], "isTrigger": True},
                "Scripts": [{"script": S["goal"], "properties": {"message": "LEVEL COMPLETE!",
                                                                 "sound": "Complete"}}]}))
    E.append(entity(p, "rules", "Level Rules", {"Scripts": [{"script": S["level_rules"], "properties": {
        "tag": "coin", "label": "GEMS", "message": "EVERY GEM!", "complete": False, "music": "Theme",
        "scoreText": "Score"}}]}))
    # Top centre: the engine's objective line and, on phones, the Chat
    # button take the top left corner, the pause button the top right.
    E.append(entity(p, "hud/score", "Score", {"Transform": {"position": [0, 14]}, "Text": {
        "text": "SCORE 0", "font": font, "anchor": "top", "align": "center", "color": "#fff8e8", "shadow": "#5a2f3a",
        "screen": True}}))
    E.append(entity(p, "hint", "Hint", {"Transform": {"position": [spawn[0] + 220, spawn[1] - 120]}, "Text": {
        "text": "Smooth art at 1280 x 720", "font": font, "size": 30, "anchor": "bottom", "align": "center",
        "color": "#ffffff", "shadow": "#5a2f3a", "layer": 3}}))
    E.append(entity(p, "hero", "Hero", {
        "Transform": {"position": spawn},
        "Sprite": {"texture": tex["hero"], "source": [0, 0, 64 * D, 96 * D], "size": [64, 96], "layer": 10},
        "Animator": {"idle": clips["idle"], "run": clips["run"], "jump": clips["jump"], "fall": clips["fall"]},
        "BoxCollider": {"size": [36, 80], "offset": [0, 8], "upright": True},
        "KinematicBody": {},
        # The example's numbers, four times larger: the tiles are 64 pixels, not 16.
        "PlatformerController": {"maxSpeed": 440, "acceleration": 4000, "deceleration": 5200,
                                 "airAcceleration": 3200, "jumpSpeed": 1250, "gravity": 3600,
                                 "maxFallSpeed": 1800},
        "Player": {},
        "Scripts": [{"script": S["player_sounds"], "properties": {"jump": "Jump"}}]}))
    # The layers (docs/layers.md), measured from where the camera starts
    # (anchor): the sun hardly moves, the hills move at 0.3 of the level's
    # speed sideways (and with it up and down, so they never leave the
    # ground) and repeat every 1024, the clouds at half of it, drifting left.
    E.append({"id": LAYERS_SERVICE, "name": "Layers", "components": {"Service": {"kind": "layers"}}})
    for key, name, layer in (
            ("sky", "Sky", {"number": -40, "parallax": [0.05, 0.05], "anchor": [640, 360]}),
            ("hills", "Far Hills", {"number": -30, "parallax": [0.3, 1], "anchor": [640, 360], "repeat": [1024, 0]}),
            ("clouds", "Clouds", {"number": -20, "parallax": [0.5, 0.8], "anchor": [640, 360], "scroll": [-14, 0],
                                  "repeat": [2100, 0]})):
        E.append({"id": p.id("layer/" + key), "name": name, "parent": LAYERS_SERVICE, "components": {"Layer": layer}})
    # Screen effects (docs/screen-effects.md): the brightest things (gems, the sun, the clouds) glow softly. The
    # threshold sits above the peach sky's brightest channel (246 of 255), so the sky itself does not glow.
    E.append({"id": EFFECTS_SERVICE, "name": "Screen Effects", "components": {"Service": {"kind": "screenEffects"}}})
    E.append({"id": p.id("effect/glow"), "name": "Gem Glow", "parent": EFFECTS_SERVICE,
              "components": {"Glow": {"threshold": 0.97, "strength": 0.8, "radius": 8}}})
    scene = p.scene("heights", "Sunset Heights", {"backgroundColor": "#f6c7a0", "killPlaneY": height * T + 120}, E)
    p.finish({
        "format": "px.project", "formatVersion": 2, "id": p.id("project"), "name": "Test: HD Platformer",
        "description": "A test game: a smooth, high-resolution platformer (1280 x 720, the smooth look with 2x "
                       "soft-edged art, a smooth font, slopes, one-way planks, a turning saw). It checks the engine with something unlike "
                       "pixel art; what it cannot do yet is listed in docs/test-games.md.",
        "engineVersion": "0.45.0", "startScene": scene,
        "settings": {"gameType": "platformer", "tickRate": 60,
                     "display": {"virtualResolution": [1280, 720], "scaling": "letterbox", "windowScale": 1,
                                 "fit": "expand", "orientation": "landscape", "look": "smooth",
                                 # Closer on phones: 1280 x 720 of world is too small to read there
                                 # (docs/cameras.md#phones).
                                 "worldZoom": {"phones": 1.5, "tablets": 1.2},
                                 # The engine's own words (objective, hints) in Inter too.
                                 "uiFont": font},
                     "scripting": {"apiVersion": 1}},
        "input": {"actions": {"move_left": ["Left", "A"], "move_right": ["Right", "D"], "move_up": ["Up", "W"],
                              "move_down": ["Down", "S"], "jump": ["Space", "Z", "Up", "W"]}},
    })
    return gem_count


# --- The top-down shooter ----------------------------------------------------------------------------------

ARENA_W, ARENA_H = 24, 14
PILLARS = [(6, 4), (16, 4), (6, 8), (16, 8)]  # 2 x 2 blocks of wall
PADS = [(3, 3), (20, 3), (3, 10), (20, 10), (11, 2)]
# A wall with a gap one tile (64) wide: the tank, 70 long and 48 wide, only gets through it
# because its collider turns with it.
BUNKER = [(9, 10), (10, 10), (11, 10), (13, 10), (14, 10), (15, 10)]
# Loose things to push about, to hide behind and to shoot at: (x, y, turned).
BARRELS = [(676, 302), (948, 470), (420, 448), (1130, 420), (1220, 500), (330, 620)]
CRATES = [(604, 392, 10), (1000, 330, -20), (600, 560, 30), (980, 590, 0), (330, 300, 45), (1240, 640, 15)]


def arena_tiles():
    floor, walls = [], []
    for y in range(ARENA_H):
        frow, wrow = [], []
        for x in range(ARENA_W):
            near_pad = any(abs(x - px) + abs(y - py) == 1 for px, py in PADS)
            frow.append(3 if near_pad else (x * 7 + y * 13) % 3)
            wall = x in (0, ARENA_W - 1) or y in (0, ARENA_H - 1) or any(
                px <= x < px + 2 and py <= y < py + 2 for px, py in PILLARS) or (x, y) in BUNKER
            wrow.append((5 if (x + y) % 5 == 0 else 4) if wall else None)
        floor.append(frow)
        walls.append(wrow)
    return lib.tile_rows(floor), lib.tile_rows(walls)


def make_shooter():
    p = Project("shooter")
    tex = {
        "tiles": p.texture("arena", "Arena Tiles", art.make_arena_tiles()),
        "body": p.texture("tank_body", "Tank Body", art.make_tank_body()),
        "turret": p.texture("turret", "Turret", art.make_turret()),
        "bullet": p.texture("bullet", "Bullet", art.make_bullet()),
        "drone": p.texture("drone", "Drone", art.make_drone()),
        "rotor": p.texture("rotor", "Drone Blades", art.make_rotor()),
        "spark": p.texture("spark", "Spark", art.make_spark()),
        "pad": p.texture("pad", "Spawn Pad", art.make_pad()),
        "barrel": p.texture("barrel", "Barrel", art.make_barrel_top()),
        "crate": p.texture("crate", "Crate", art.make_crate(48)),
    }
    S = {name: p.script(f"{name}.luau", title, OWN_SCRIPTS) for name, title in (
        ("tank", "Tank"), ("bullet", "Bullet"), ("drone", "Drone"), ("waves", "Waves"), ("boom", "Boom"),
        ("spin", "Spin"))}
    # A drone hit by a bullet flashes white (docs/shaders.md#from-a-script).
    flash = p.shader("flash.shader", "Flash")
    sounds = ROOT / "examples" / "topdown" / "sounds"
    for name, file in (("Shot", ROOT / "examples" / "platformer" / "sounds" / "jump.wav"),
                       ("Complete", sounds / "complete.wav"), ("Theme", sounds / "theme.ogg")):
        p.sound(name, file)
    font = p.font("hud", "HUD Font", 28)

    def emitter(colour, end, size, speed, lifetime):
        return {"texture": tex["spark"], "emitting": False, "lifetime": lifetime, "speed": speed,
                "speedVariance": 0.6, "spread": 360, "startSize": size, "endSize": 2, "startColor": colour,
                "endColor": end, "drag": 2.5, "maxParticles": 80, "layer": 20, "additive": True}

    p.prefab("bullet", "Bullet", [{"id": p.id("prefab-entity/bullet"), "name": "Bullet", "components": {
        "Transform": {"position": [0, 0]}, "Sprite": {"texture": tex["bullet"], "size": [36, 14], "layer": 14},
        "Scripts": [{"script": S["bullet"], "properties": {}}]}}])
    p.prefab("spark", "Spark", [{"id": p.id("prefab-entity/spark"), "name": "Spark", "components": {
        "Transform": {"position": [0, 0]},
        "ParticleEmitter": emitter("#ffe08a", "#ffb34700", 12, 160, 0.25),
        "Scripts": [{"script": S["boom"], "properties": {"count": 6, "lifetime": 0.4}}]}}])
    p.prefab("boom", "Boom", [{"id": p.id("prefab-entity/boom"), "name": "Boom", "components": {
        "Transform": {"position": [0, 0]},
        "ParticleEmitter": emitter("#ffc46b", "#e2475b00", 26, 280, 0.6),
        "Scripts": [{"script": S["boom"], "properties": {"count": 28, "lifetime": 0.8}}]}}])
    drone_root = p.id("prefab-entity/drone")
    p.prefab("drone", "Drone", [
        {"id": drone_root, "name": "Drone", "components": {
            "Transform": {"position": [0, 0]}, "Sprite": {"texture": tex["drone"], "size": [72, 72], "layer": 12,
                                                          "shader": flash},
            "BoxCollider": {"size": [48, 48], "isTrigger": True}, "Tags": ["enemy"],
            "Scripts": [{"script": S["drone"], "properties": {}}]}},
        # The blades spin on top of the drone, which turns too: a turning child of a turning parent.
        {"id": p.id("prefab-entity/drone-rotor"), "name": "Blades", "parent": drone_root, "components": {
            "Transform": {"position": [0, 0]}, "Sprite": {"texture": tex["rotor"], "size": [72, 72], "layer": 13},
            "Scripts": [{"script": S["spin"], "properties": {"speed": 900}}]}},
    ])

    floor_rows, wall_rows = arena_tiles()
    hero_id = p.id("entity/tank")
    E = [
        entity(p, "camera", "Main Camera", {"Transform": {"position": [480, 270]},
                                            "Camera": {"follow": hero_id, "zoom": 1, "clampToBounds": True}}),
        # A radar in the top-right corner, under the pause button on phones:
        # a second camera far out, following the tank (docs/cameras.md#several-cameras).
        entity(p, "radar", "Radar", {"Transform": {"position": [480, 270]},
                                     "Camera": {"follow": hero_id, "zoom": 0.18, "clampToBounds": True, "order": 1,
                                                "area": [0.82, 0.14, 0.16, 0.28], "background": "#0c1220",
                                                "border": "#9fe8ff", "borderWidth": 2}}),
        entity(p, "floor", "Floor", {"Transform": {"position": [0, 0]}, "Tilemap": {
            "tileset": tex["tiles"], "tileSize": [T, T], "tilesetColumns": 4, "solid": False, "layer": -10,
            "rows": floor_rows}}),
        entity(p, "walls", "Walls", {"Transform": {"position": [0, 0]}, "Tilemap": {
            "tileset": tex["tiles"], "tileSize": [T, T], "tilesetColumns": 4, "solid": True, "layer": 0,
            "rows": wall_rows}}),
        entity(p, "pads", "Spawn Pads", {}),
    ]
    for i, (x, y) in enumerate(PADS, start=1):
        E.append(entity(p, f"pad/{i}", f"Pad {i}", {
            "Transform": {"position": [x * T + T // 2, y * T + T // 2]},
            "Sprite": {"texture": tex["pad"], "size": [96, 96], "layer": -5}, "Tags": ["pad"]}, "pads"))
    # Seen from above there is no gravity: friction with the floor slows loose things down everywhere.
    loose = {"gravity": 0, "friction": 700, "bounce": 0.2}
    E.append(entity(p, "loose", "Loose Things", {}))
    for i, (x, y) in enumerate(BARRELS, start=1):
        E.append(entity(p, f"barrel/{i}", f"Barrel {i}", {
            "Transform": {"position": [x, y]}, "Sprite": {"texture": tex["barrel"], "size": [44, 44], "layer": 5},
            "CircleCollider": {"radius": 21}, "PhysicsBody": {**loose, "mass": 0.8}}, "loose"))
    for i, (x, y, turned) in enumerate(CRATES, start=1):
        E.append(entity(p, f"crate/{i}", f"Crate {i}", {
            "Transform": {"position": [x, y], "rotation": turned},
            "Sprite": {"texture": tex["crate"], "size": [48, 48], "layer": 5},
            "BoxCollider": {"size": [48, 48]}, "PhysicsBody": {**loose, "mass": 1.2}}, "loose"))
    E.append(entity(p, "rules", "Waves", {"Scripts": [{"script": S["waves"], "properties": {}}]}))
    # Top centre: the engine's objective line and, on phones, the Chat
    # button take the top left corner, the pause button the top right.
    E.append(entity(p, "hud/score", "Score", {"Transform": {"position": [0, 48]}, "Text": {
        "text": "SCORE 0", "font": font, "anchor": "top", "align": "center", "color": "#fff3c4", "shadow": "#10131c",
        "screen": True}}))
    E.append(entity(p, "hud/wave", "Wave", {"Transform": {"position": [0, 14]}, "Text": {
        "text": "GET READY", "font": font, "anchor": "top", "align": "center", "color": "#9fe8ff",
        "shadow": "#10131c", "screen": True}}))
    E.append(entity(p, "tank", "Tank", {
        "Transform": {"position": [ARENA_W * T // 2 + T // 2, ARENA_H * T // 2 + 16]},
        "BoxCollider": {"size": [70, 48]}, "KinematicBody": {},
        "TopDownController": {"maxSpeed": 300, "acceleration": 2200, "deceleration": 2800},
        "Player": {}, "Scripts": [{"script": S["tank"], "properties": {}}]}))
    E.append(entity(p, "tank/body", "Body", {"Transform": {"position": [0, 0]},
                                             "Sprite": {"texture": tex["body"], "size": [80, 80], "layer": 10}},
                    "tank"))
    E.append(entity(p, "tank/turret", "Turret", {"Transform": {"position": [0, 0]},
                                                 "Sprite": {"texture": tex["turret"], "size": [80, 80],
                                                            "layer": 11}}, "tank"))
    # On the screen inside the player's character: only that player sees it.
    E.append(entity(p, "tank/health", "Health", {"Transform": {"position": [0, 82]}, "Text": {
        "text": "HEALTH |||||", "font": font, "anchor": "top", "align": "center", "color": "#a8f0b0", "shadow": "#10131c",
        "screen": True}}, "tank"))
    # Screen effects (docs/screen-effects.md): an arcade cabinet's screen over everything, the HUD too.
    E.append({"id": EFFECTS_SERVICE, "name": "Screen Effects", "components": {"Service": {"kind": "screenEffects"}}})
    E.append({"id": p.id("effect/arcade"), "name": "Arcade Monitor", "parent": EFFECTS_SERVICE,
              "components": {"RetroScreen": {"scanlines": 0.25, "curve": 0.08, "vignette": 0.25, "fringe": 0.3,
                                             "grille": 0.3, "noise": 0.02}}})
    scene = p.scene("arena", "Arena", {"backgroundColor": "#1c2030"}, E)
    p.finish({
        "format": "px.project", "formatVersion": 2, "id": p.id("project"), "name": "Test: Rotating Shooter",
        "description": "A test game: a top-down shooter with rotating sprites (a tank whose body and turret turn, "
                       "drones that turn as they fly, spinning blades, bullets turned the way they fly) and loose "
                       "barrels and crates to push and shoot at, in smooth art at 960 x 540, with smooth movement "
                       "(positions, turns and sizes between pixels and between ticks). What it cannot do yet is "
                       "listed in docs/test-games.md.",
        "engineVersion": "0.45.0", "startScene": scene,
        "settings": {"gameType": "topdown", "tickRate": 60,
                     "display": {"virtualResolution": [960, 540], "scaling": "letterbox", "windowScale": 1,
                                 "fit": "expand", "orientation": "landscape", "movement": "smooth"},
                     "scripting": {"apiVersion": 1}},
        "input": {"actions": {"move_left": ["Left", "A"], "move_right": ["Right", "D"], "move_up": ["Up", "W"],
                              "move_down": ["Down", "S"], "fire": ["Space", "J", "LeftCtrl"]}},
    })

# --- The physics puzzle ------------------------------------------------------------------------------------

LT = art.LT
# The lab, 44 x 12 tiles of 48 pixels (2112 x 576). # wall, = floor (a wall
# with a lit top), . back panel. Four rooms, left to right:
#   A  push the crate into the slot (x 9) onto the plate: gate 1 (x 12) opens;
#   B  step on the button (x 16): crates drop from the chute (x 20); stack two
#      to climb the ledge (3 tiles up: higher than a jump);
#   C  step on the switch (x 23): the piston kicks the heavy steel block into
#      the acid pit (x 28-32), where it becomes a stepping stone;
#   D  give the ball a push: it rolls into the wide slot (x 37-38): gate 2 (x 40)
#      opens to the exit.
LAB_W, LAB_H = 44, 12
LAB_LEDGE_TOP = 6  # the ledge's first row (y 288)
LAB_PIT = range(28, 33)
LAB_SLOTS = {"A": (9, 10, 1), "B": (37, LAB_LEDGE_TOP, 2)}  # the plates' first cell and width in tiles
LAB_GATES = {"A": (12, 6), "B": (40, 2)}  # each gate's column and top row (4 tiles tall)


def lab_grid():
    g = [["."] * LAB_W for _ in range(LAB_H)]
    for x in range(LAB_W):
        g[0][x] = "#"
    for y in range(LAB_H):
        g[y][0] = g[y][LAB_W - 1] = "#"
    for x in range(1, 21):
        g[10][x], g[11][x] = "=", "#"
    for x in range(21, LAB_W - 1):
        for y in range(LAB_LEDGE_TOP, LAB_H):
            g[y][x] = "=" if y == LAB_LEDGE_TOP else "#"
    for x in LAB_PIT:  # the pit, acid at its bottom
        for y in range(LAB_LEDGE_TOP, 10):
            g[y][x] = "."
        g[10][x] = "="
    for x, y, w in LAB_SLOTS.values():
        for i in range(w):
            g[y][x + i] = "."
    for x, top in LAB_GATES.values():  # wall above each gate
        for y in range(1, top):
            g[y][x] = "#"
    return g


def make_physics_puzzle():
    p = Project("physics-puzzle")
    tex = {
        "tiles": p.texture("lab", "Lab Tiles", art.make_lab_tiles()),
        "hero": p.texture("hero", "HD Hero", art.make_hero_sheet()),
        "crate": p.texture("crate", "Crate", art.make_crate()),
        "steel": p.texture("steel", "Steel Block", art.make_steel_block()),
        "ball": p.texture("ball", "Ball", art.make_ball()),
        "plate": p.texture("plate", "Pressure Plate", art.make_plate()),
        "plate_wide": p.texture("plate_wide", "Wide Pressure Plate", art.make_plate(2 * LT)),
        "button": p.texture("button", "Button", art.make_button()),
        "gate": p.texture("gate", "Gate", art.make_gate()),
        "chute": p.texture("chute", "Chute", art.make_chute()),
        "piston": p.texture("piston", "Piston", art.make_piston()),
        "exit": p.texture("exit", "Exit Door", art.make_exit_door()),
        "acid": p.texture("acid", "Acid", art.make_acid()),
        "checkpoint": p.texture("checkpoint", "HD Checkpoint", art.make_checkpoint()),
    }
    clips = {}
    for name, (frames, fps, loop) in art.HERO_CLIPS.items():
        doc = example.clip_document(tex["hero"], frames, fps, loop, cell=(64, 96))
        p.write(f"animations/hero_{name}.anim.json", dump(doc) + "\n")
        clips[name] = p.id("animation/" + name)
        p.assets.append({"id": clips[name], "type": "animation", "name": f"HD Hero {name.title()}",
                         "path": f"animations/hero_{name}.anim.json"})
    lib_dir = ROOT / "library" / "scripts"
    S = {
        "hazard": p.script("hazard.luau", "Hazard", lib_dir, lib.SCRIPT["hazard"]),
        "checkpoint": p.script("checkpoint.luau", "Checkpoint", lib_dir, lib.SCRIPT["checkpoint"]),
        "goal": p.script("goal.luau", "Goal", lib_dir, lib.SCRIPT["goal"]),
        "player_sounds": p.script("player_sounds.luau", "Player Sounds", ROOT / "examples" / "platformer" / "scripts"),
    }
    for name, title in (("plate", "Pressure Plate"), ("gate", "Gate"), ("dispenser", "Dispenser"),
                        ("blaster", "Blaster"), ("lab_rules", "Lab Rules")):
        S[name] = p.script(f"{name}.luau", title, OWN_SCRIPTS)
    topdown = ROOT / "examples" / "topdown" / "sounds"
    for name, file in (("Click", topdown / "coin.wav"), ("Door", topdown / "door.wav"), ("Key", topdown / "key.wav"),
                       ("Jump", ROOT / "examples" / "platformer" / "sounds" / "jump.wav"),
                       ("Complete", topdown / "complete.wav"), ("Theme", topdown / "theme.ogg")):
        p.sound(name, file)
    font = p.font("hud", "HUD Font", 26)

    # The crate for the slot stays level: one that turns could tip into it and get stuck there
    # (docs/physics.md#crates-and-holes). Those that drop from the chute tumble.
    def crate_components(position, turns=True):
        body = {"gravity": 1400, "friction": 900, "mass": 1}
        return {"Transform": {"position": position},
                "Sprite": {"texture": tex["crate"], "size": [40, 40], "layer": 4},
                "BoxCollider": {"size": [40, 40]},
                "PhysicsBody": body if turns else {**body, "turns": False}, "Tags": ["crate"]}

    p.prefab("crate", "Crate", [{"id": p.id("prefab-entity/crate"), "name": "Crate",
                                 "components": crate_components([0, 0])}])

    g = lab_grid()
    walls = [[None if c == "." else (0 if c == "=" else (4 if (x * 5 + y * 3) % 11 == 0 else 1))
              for x, c in enumerate(row)] for y, row in enumerate(g)]
    back = [[(3 if x % 9 == 4 else (5 if (x + y) % 7 == 0 else 2)) for x in range(LAB_W)] for y in range(LAB_H)]
    hero_id = p.id("entity/hero")
    floor_y = 10 * LT  # rooms A and B
    ledge_y = LAB_LEDGE_TOP * LT  # rooms C and D
    E = [
        entity(p, "camera", "Main Camera", {"Transform": {"position": [480, 270]},
                                            "Camera": {"follow": hero_id, "zoom": 1, "clampToBounds": True}}),
        entity(p, "back", "Back Wall", {"Transform": {"position": [0, 0]}, "Tilemap": {
            "tileset": tex["tiles"], "tileSize": [LT, LT], "tilesetColumns": 4, "solid": False, "layer": -20,
            "rows": lib.tile_rows(back)}}),
        entity(p, "walls", "Walls", {"Transform": {"position": [0, 0]}, "Tilemap": {
            "tileset": tex["tiles"], "tileSize": [LT, LT], "tilesetColumns": 4, "solid": True, "layer": 0,
            "rows": lib.tile_rows(walls)}}),
    ]

    def plate(key, channel):
        x, y, tiles = LAB_SLOTS[key]
        w = tiles * LT
        cx, bottom = x * LT + w // 2, (y + 1) * LT
        picture = tex["plate"] if tiles == 1 else tex["plate_wide"]
        # A thin solid at the slot's bottom: what drops in (40 high) ends level with the floor.
        E.append(entity(p, f"plate/{key}", f"Plate {key}", {
            "Transform": {"position": [cx, bottom - 4]},
            "Sprite": {"texture": picture, "source": [0, 0, w, 12], "size": [w, 12], "pivot": [0.5, 0.6667],
                       "layer": 2},
            "BoxCollider": {"size": [w, 8]},
            "Scripts": [{"script": S["plate"], "properties": {"channel": channel, "area": [w - 12, 14]}}]}))
        E.append(entity(p, f"plate/{key}/lit", "Lit", {
            "Transform": {"position": [0, 0]},
            "Sprite": {"texture": picture, "source": [w, 0, w, 12], "size": [w, 12], "pivot": [0.5, 0.6667],
                       "layer": 3, "visible": False}}, f"plate/{key}"))

    def gate(key, channel):
        x, top = LAB_GATES[key]
        # Behind the walls (layer -5): it slides up into the wall above it.
        E.append(entity(p, f"gate/{key}", f"Gate {key}", {
            "Transform": {"position": [x * LT + LT // 2, top * LT + 2 * LT]},
            "Sprite": {"texture": tex["gate"], "size": [LT, 4 * LT], "layer": -5},
            "BoxCollider": {"size": [LT - 8, 4 * LT]},
            "Scripts": [{"script": S["gate"], "properties": {"channel": channel, "lift": 4 * LT}}]}))

    def switch(key, name, x, y, script, properties):
        E.append(entity(p, key, name, {
            "Transform": {"position": [x * LT + LT // 2, y - 10]},
            "Sprite": {"texture": tex["button"], "source": [0, 0, LT, 20], "size": [LT, 20], "layer": 2},
            "BoxCollider": {"size": [36, 24], "offset": [0, -4], "isTrigger": True},
            "Scripts": [{"script": S[script], "properties": properties}]}))
        E.append(entity(p, key + "/pressed", "Pressed", {
            "Transform": {"position": [0, 0]},
            "Sprite": {"texture": tex["button"], "source": [LT, 0, LT, 20], "size": [LT, 20], "layer": 3,
                       "visible": False}}, key))

    # Room A: a crate, the slot with plate A, gate A.
    E.append(entity(p, "crate/start", "Crate", crate_components([5 * LT + LT // 2, floor_y - 20], turns=False)))
    plate("A", "A")
    gate("A", "A")
    # Room B: the button and the chute the crates drop from.
    switch("dispenser", "Crate Button", 16, floor_y, "dispenser", {"prefab": "Crate", "chute": "Chute", "most": 3})
    E.append(entity(p, "chute", "Chute", {"Transform": {"position": [20 * LT + LT // 2, LT + LT]},
                                          "Sprite": {"texture": tex["chute"], "size": [LT, 2 * LT], "layer": 6}}))
    # Room C: a checkpoint, the switch, the piston and the steel block over the acid pit.
    E.append(entity(p, "checkpoint", "Checkpoint", {
        "Transform": {"position": [22 * LT + LT // 2, ledge_y - 48]},
        "Sprite": {"texture": tex["checkpoint"], "size": [48, 96], "layer": 1},
        "BoxCollider": {"size": [40, 96], "isTrigger": True},
        "Scripts": [{"script": S["checkpoint"], "properties": {}}]}))
    switch("blaster", "Blast Switch", 23, ledge_y, "blaster", {
        "target": "Steel Block", "piston": "Piston", "impulse": [2000, 0]})
    E.append(entity(p, "piston", "Piston", {"Transform": {"position": [24 * LT + LT // 2 - 4, ledge_y - 40]},
                                            "Sprite": {"texture": tex["piston"], "size": [LT, 64], "layer": 3}}))
    # Four times as heavy as a crate: the switch's kick moves it a quarter as
    # fast, characters cannot push it, and it slides on the floor until friction stops it.
    E.append(entity(p, "steel", "Steel Block", {
        "Transform": {"position": [26 * LT, ledge_y - 48]},
        "Sprite": {"texture": tex["steel"], "size": [96, 96], "layer": 4},
        "BoxCollider": {"size": [96, 96]},
        "PhysicsBody": {"gravity": 1400, "friction": 300, "mass": 4, "pushable": False}}))
    E.append(entity(p, "acid", "Acid", {}))
    for x in LAB_PIT:
        E.append(entity(p, f"acid/{x}", "Acid Pool", {
            "Transform": {"position": [x * LT + LT // 2, floor_y - 12]},
            "Sprite": {"texture": tex["acid"], "size": [LT, 24], "layer": 5},
            "BoxCollider": {"size": [LT, 20], "offset": [0, 2], "isTrigger": True},
            "Scripts": [{"script": S["hazard"], "properties": {}}]}, "acid"))
    # Room D: the ball, plate B, gate B and the exit.
    E.append(entity(p, "ball", "Ball", {
        "Transform": {"position": [35 * LT + LT // 2, ledge_y - 20]},
        "Sprite": {"texture": tex["ball"], "size": [40, 40], "layer": 4},
        "CircleCollider": {"radius": 20},
        "PhysicsBody": {"gravity": 1400, "bounce": 0.6, "friction": 700, "rollingFriction": 30, "mass": 0.5}}))
    plate("B", "B")
    gate("B", "B")
    E.append(entity(p, "exit", "Exit", {
        "Transform": {"position": [42 * LT, ledge_y - 48]},
        "Sprite": {"texture": tex["exit"], "size": [96, 96], "layer": -4},
        "BoxCollider": {"size": [48, 96], "isTrigger": True},
        "Scripts": [{"script": S["goal"], "properties": {"message": "LAB COMPLETE!", "sound": "Complete"}}]}))
    E.append(entity(p, "rules", "Lab Rules", {"Scripts": [{"script": S["lab_rules"], "properties": {
        "steps": "0:PUSH THE CRATE ONTO THE PLATE;610:STEP ON THE BUTTON. STACK TWO CRATES;"
                 "1010:STEP ON THE SWITCH;1590:PUSH THE BALL ONTO THE PLATE",
        "music": "Theme", "hint": "Hint"}}]}))
    # Top centre: the engine's objective line and, on phones, the Chat
    # button take the top left corner, the pause button the top right.
    E.append(entity(p, "hud/hint", "Hint", {"Transform": {"position": [0, 14]}, "Text": {
        "text": "", "font": font, "anchor": "top", "align": "center", "color": "#e6fdff", "shadow": "#10131c",
        "screen": True}}))
    E.append(entity(p, "hero", "Hero", {
        "Transform": {"position": [2 * LT + LT // 2, floor_y - 36]},
        "Sprite": {"texture": tex["hero"], "source": [0, 0, 64, 96], "size": [48, 72], "layer": 10},
        "Animator": {"idle": clips["idle"], "run": clips["run"], "jump": clips["jump"], "fall": clips["fall"]},
        "BoxCollider": {"size": [28, 60], "offset": [0, 6], "upright": True},
        "KinematicBody": {},
        # A jump reaches 133 pixels up: a crate (40) helps, the ledge (144) needs two.
        "PlatformerController": {"maxSpeed": 260, "acceleration": 2600, "deceleration": 3400,
                                 "airAcceleration": 2000, "jumpSpeed": 800, "gravity": 2400,
                                 "maxFallSpeed": 1200},
        "Player": {},
        "Scripts": [{"script": S["player_sounds"], "properties": {"jump": "Jump"}}]}))
    scene = p.scene("lab", "Crate Lab", {"backgroundColor": "#1c202a", "killPlaneY": LAB_H * LT + 120}, E)
    p.finish({
        "format": "px.project", "formatVersion": 2, "id": p.id("project"), "name": "Test: Physics Puzzle",
        "description": "A test game: a physics puzzle (crates to push and stack, pressure plates that open gates, "
                       "a heavy steel block kicked into an acid pit, a rolling ball), in smooth art at 960 x 540. "
                       "What it cannot do yet is listed in docs/test-games.md.",
        "engineVersion": "0.45.0", "startScene": scene,
        "settings": {"gameType": "platformer", "tickRate": 60,
                     "display": {"virtualResolution": [960, 540], "scaling": "letterbox", "windowScale": 1,
                                 "fit": "expand", "orientation": "landscape"},
                     "scripting": {"apiVersion": 1}},
        "input": {"actions": {"move_left": ["Left", "A"], "move_right": ["Right", "D"], "move_up": ["Up", "W"],
                              "move_down": ["Down", "S"], "jump": ["Space", "Z", "Up", "W"]}},
    })


# --- The isometric game ------------------------------------------------------------------------------------

IW, IH, IZ = art.IW, art.IH, art.IZ
# The island, 18 x 14 map cells (see tools/testgames/scripts/iso.luau for the
# letters). Map x runs to the bottom right of the screen, map y to the bottom left.
ISLE_ROWS = [
    "~" * 18,
    "~~ssggTgf" + "~" * 9,
    "~sggcgggg" + "~" * 9,
    "~sTggggpgT" + "~" * 8,
    "~cgHHHgpggs" + "~" * 7,
    "~gTHCHgpgcs" + "~~" + "ssg" + "~~",
    "~gfHHHgpggs" + "~~" + "gggg" + "~",
    "~gSgguppppp" + "bb" + "pOgg~",
    "~ggRgggpggs" + "~~" + "sgcg" + "~",
    "~sgggTgpgTs" + "~~" + "sgg" + "~~",
    "~~sgcggpgs" + "~" * 8,
    "~~~ssggggs" + "~" * 8,
    "~~~~~ssss" + "~" * 9,
    "~" * 18,
]
ISLE_HEIGHT = {"H": 2, "C": 2, "u": 1}
ISLE_ORIGIN = (len(ISLE_ROWS) * IW // 2 + 64, 128)  # the screen point of the map's top corner


def iso_screen(mx, my, z=0):
    return [ISLE_ORIGIN[0] + (mx - my) * IW / 2, ISLE_ORIGIN[1] + (mx + my) * IH / 2 - z * IZ]


def iso_layer(i, j, raised=False):
    """The layer of something standing in the middle of cell (i, j); the same sum as Iso.layer."""
    return (i + j + 1) * 100 + (60 if raised else 50)


def make_isometric():
    p = Project("isometric")
    assert all(len(r) == len(ISLE_ROWS[0]) for r in ISLE_ROWS)
    tex = {
        "tiles": p.texture("iso_tiles", "Island Tiles", art.make_iso_tiles()),
        "block": p.texture("iso_block", "Plateau Block", art.make_iso_block(2)),
        "stairs": p.texture("iso_stairs", "Stairs", art.make_iso_stairs()),
        "tree": p.texture("iso_tree", "Tree", art.make_iso_tree()),
        "rock": p.texture("iso_rock", "Rock", art.make_iso_rock()),
        "crystal": p.texture("crystal", "Crystal", art.make_crystal()),
        # Normal maps (docs/lighting.md#normal-maps): the lantern lights the rocks' and crystals' near sides.
        "rock_normal": p.normal_map("iso_rock_normal", "Rock normal map", "iso_rock", "linear", 1,
                                    "--bevel", "10", "--bumps", "0.6", "--smoothing", "1"),
        "crystal_normal": p.normal_map("crystal_normal", "Crystal normal map", "crystal", "linear", 1,
                                       "--bevel", "6", "--bumps", "0.4", "--strength", "3"),
        "portal": p.texture("portal", "Portal", art.make_portal()),
        "hero": p.texture("iso_hero", "Island Hero", art.make_iso_hero()),
        "shadow": p.texture("shadow", "Shadow", art.make_shadow()),
    }
    # The module script shares the map: write it with this level in it.
    template = (OWN_SCRIPTS / "iso.luau").read_text()
    rows = "\n".join(f'    "{r}",' for r in ISLE_ROWS)
    module = template.replace("--[[ROWS]]", rows).replace(
        "--[[ORIGIN]]", f"Vec2({ISLE_ORIGIN[0]}, {ISLE_ORIGIN[1]})")
    p.write("scripts/iso.luau", module)
    iso_id = p.id("script/iso.luau")
    p.assets.append({"id": iso_id, "type": "script", "name": "Iso", "path": "scripts/iso.luau"})
    S = {name: p.script(f"{name}.luau", title, OWN_SCRIPTS) for name, title in (
        ("iso_walker", "Iso Walker"), ("crystal", "Crystal"), ("isle_rules", "Isle Rules"))}
    platformer_sounds = ROOT / "examples" / "platformer" / "sounds"
    topdown = ROOT / "examples" / "topdown" / "sounds"
    for name, file in (("Chime", platformer_sounds / "coin.wav"), ("Hop", platformer_sounds / "jump.wav"),
                       ("Portal", topdown / "door.wav"), ("Complete", platformer_sounds / "complete.wav"),
                       ("Theme", platformer_sounds / "theme.ogg")):
        p.sound(name, file)
    font = p.font("hud", "HUD Font", 28)

    hero_id = p.id("entity/hero")
    # The island has no tilemap to keep the camera in, so the camera has bounds
    # of its own: the land and a cell of sea round it (docs/cameras.md#bounds).
    land = [(i, j) for j, row in enumerate(ISLE_ROWS) for i, ch in enumerate(row) if ch != "~"]
    corners = [iso_screen(i + di, j + dj) for i, j in land for di, dj in ((0, 0), (1, 0), (0, 1), (1, 1))]
    left = min(c[0] for c in corners) - IW // 2
    right = max(c[0] for c in corners) + IW // 2
    top = min(c[1] for c in corners) - IH * 2  # room for raised cells and things standing on the top row
    bottom = max(c[1] for c in corners) + IH
    E = [entity(p, "camera", "Main Camera", {"Transform": {"position": [480, 270]},
                                             "Camera": {"follow": hero_id, "zoom": 1, "clampToBounds": True,
                                                        "bounds": [left, top, right - left, bottom - top]}}),
         entity(p, "island", "Island", {}), entity(p, "things", "Things", {})]
    floor_kind = {"g": 0, "f": 1, "s": 2, "p": 3, "b": 4, "T": 0, "R": 0, "c": 0, "S": 0, "O": 3}
    start = portal_cell = None
    crystals = 0
    for j, row in enumerate(ISLE_ROWS):
        for i, ch in enumerate(row):
            centre = (i + 0.5, j + 0.5)
            if ch == "~":
                continue
            if ch in floor_kind:
                kind = floor_kind[ch]
                if kind == 0 and (i * 7 + j * 3) % 5 == 0:
                    kind = 1  # a few flowers
                # Flat ground is drawn first, back to front, under everything.
                E.append(entity(p, f"cell/{i}/{j}", "Ground", {
                    "Transform": {"position": iso_screen(*centre)},
                    "Sprite": {"texture": tex["tiles"], "source": [kind * IW, 0, IW, IH + 16], "size": [IW, IH + 16],
                               "pivot": [0.5, 0.4], "layer": -100000 + i + j}}, "island"))
            else:
                # Raised cells are drawn in order with the things standing around them.
                # The plateau's block hangs from its top; the stairs (one step up for walking, drawn
                # rising from the ground to the plateau) stand on the ground.
                h = ISLE_HEIGHT[ch]
                tall = IH + 2 * IZ
                E.append(entity(p, f"cell/{i}/{j}", "Plateau" if h == 2 else "Stairs", {
                    "Transform": {"position": iso_screen(*centre, h if h == 2 else 0)},
                    "Sprite": {"texture": tex["block"] if h == 2 else tex["stairs"], "size": [IW, tall],
                               "pivot": [0.5, (IH / 2) / tall if h == 2 else (tall - IH / 2) / tall],
                               "layer": (i + j + 1) * 100}}, "island"))
            if ch == "T":
                E.append(entity(p, f"tree/{i}/{j}", "Tree", {
                    "Transform": {"position": iso_screen(*centre)},
                    "Sprite": {"texture": tex["tree"], "size": [128, 192], "pivot": [0.5, 176 / 192],
                               "layer": iso_layer(i, j)},
                    # Its trunk stops light: shadows on the ground (docs/lighting.md, Milestone 45).
                    "ShadowCaster": {"shape": "circle", "size": [28, 0], "opacity": 0.7}}, "things"))
            elif ch == "R":
                E.append(entity(p, f"rock/{i}/{j}", "Rock", {
                    "Transform": {"position": iso_screen(*centre)},
                    "Sprite": {"texture": tex["rock"], "size": [96, 72], "pivot": [0.5, 60 / 72],
                               "layer": iso_layer(i, j), "normalMap": tex["rock_normal"]},
                    "ShadowCaster": {"shape": "circle", "size": [60, 0], "offset": [0, -6], "opacity": 0.8}},
                                "things"))
            elif ch in "cC":
                crystals += 1
                h = ISLE_HEIGHT.get(ch, 0)
                layer = iso_layer(i, j, h > 0)
                E.append(entity(p, f"crystal/{crystals}", f"Crystal {crystals}", {
                    "Transform": {"position": iso_screen(*centre, h)},
                    "Sprite": {"texture": tex["shadow"], "size": [36, 14], "layer": layer - 1},
                    "Tags": ["crystal"],
                    "Scripts": [{"script": S["crystal"], "properties": {"cell": [i, j], "sound": "Chime"}}]},
                                "things"))
                E.append(entity(p, f"crystal/{crystals}/gem", "Gem", {
                    "Transform": {"position": [0, -10]},
                    "Sprite": {"texture": tex["crystal"], "size": [48, 80], "pivot": [0.5, 72 / 80],
                               "normalMap": tex["crystal_normal"],
                               "layer": layer},
                    # Each crystal glows in the dusk (the GPU renderer's lighting, Milestone 36).
                    "Light": {"color": "#a8f4ff", "radius": 150, "intensity": 1.2, "offset": [0, -30],
                              "shadowLength": 60}},
                                f"crystal/{crystals}"))
            elif ch == "S":
                start = centre
            elif ch == "O":
                portal_cell = (i, j)
                E.append(entity(p, "portal", "Portal", {
                    "Transform": {"position": iso_screen(*centre)},
                    "Sprite": {"texture": tex["portal"], "size": [128, 176], "pivot": [0.5, 156 / 176],
                               "layer": iso_layer(i, j), "visible": False},
                    "Light": {"enabled": False, "color": "#e0c0ff", "radius": 240, "intensity": 1.5,
                              "offset": [0, -70]}}, "things"))
    E.append(entity(p, "rules", "Isle Rules", {"Scripts": [{"script": S["isle_rules"], "properties": {
        "portal": "Portal", "portalCell": list(portal_cell), "counter": "Crystals", "music": "Theme"}}]}))
    # Top centre: the engine's objective line and, on phones, the Chat
    # button take the top left corner, the pause button the top right.
    E.append(entity(p, "hud/crystals", "Crystals", {"Transform": {"position": [0, 14]}, "Text": {
        "text": "CRYSTALS", "font": font, "anchor": "top", "align": "center", "color": "#e6fdff", "shadow": "#10324a",
        "screen": True}}))
    hint_at = iso_screen(*start)
    E.append(entity(p, "hint", "Hint", {"Transform": {"position": [hint_at[0], hint_at[1] - 110]},
                                        "Text": {"text": "Find the six crystals", "font": font, "anchor": "bottom",
                                                 "align": "center", "color": "#ffffff", "shadow": "#10324a",
                                                 "layer": 100000}}))
    E.append(entity(p, "hero", "Hero", {
        "Transform": {"position": iso_screen(*start)},
        "Sprite": {"texture": tex["hero"], "source": [0, 0, 64, 96], "size": [64, 96], "pivot": [0.5, 0.94],
                   "layer": iso_layer(int(start[0]), int(start[1]))},
        "Player": {},
        "Light": {"color": "#fff0d4", "radius": 280, "intensity": 1.0, "offset": [0, -40], "size": 12,
                  "shadowLength": 90},
        "Scripts": [{"script": S["iso_walker"], "properties": {"start": list(start)}}]}))
    E.append(entity(p, "hero/shadow", "Shadow", {
        "Transform": {"position": [0, 0]},
        "Sprite": {"texture": tex["shadow"], "size": [44, 18], "layer": iso_layer(int(start[0]), int(start[1])) - 1}},
                    "hero"))
    # The module script lives in Shared (with the services, after the other entities).
    # Dusk on the island (docs/effects.md#lighting): the Atmosphere darkens the
    # world, the hero's lantern, the crystals and the open portal light it.
    E.append({"id": "50585345-5256-4943-4500-000000000002", "name": "Atmosphere",
              "components": {"Service": {"kind": "atmosphere"}, "Lighting": {"ambient": "#8c84b4", "detail": 2}}})
    shared = "50585345-5256-4943-4500-000000000003"
    E.append({"id": shared, "name": "Shared", "components": {"Service": {"kind": "shared"}}})
    E.append({"id": p.id("entity/iso-module"), "name": "Iso", "parent": shared,
              "components": {"ModuleScript": {"script": iso_id}}})
    # Screen effects (docs/screen-effects.md): dusk's colours, a little warmer and stronger.
    E.append({"id": EFFECTS_SERVICE, "name": "Screen Effects", "components": {"Service": {"kind": "screenEffects"}}})
    E.append({"id": p.id("effect/dusk"), "name": "Dusk", "parent": EFFECTS_SERVICE,
              "components": {"ColorGrade": {"warmth": 0.25, "saturation": 1.1, "contrast": 1.05}}})
    scene = p.scene("isle", "Isle of Lights", {"backgroundColor": "#3a9fc4"}, E)
    p.finish({
        "format": "px.project", "formatVersion": 2, "id": p.id("project"), "name": "Test: Isometric",
        "description": "A test game: an isometric island (diamond cells, a raised plateau with stairs, trees to walk "
                       "behind, a bridge, six crystals and a portal), in smooth art at 960 x 540. Depth and height "
                       "are done by its scripts; what it cannot do yet is listed in docs/test-games.md.",
        "engineVersion": "0.45.0", "startScene": scene,
        "settings": {"gameType": "topdown", "tickRate": 60,
                     "display": {"virtualResolution": [960, 540], "scaling": "letterbox", "windowScale": 1,
                                 "fit": "expand", "orientation": "landscape"},
                     "scripting": {"apiVersion": 1}},
        "input": {"actions": {"move_left": ["Left", "A"], "move_right": ["Right", "D"], "move_up": ["Up", "W"],
                              "move_down": ["Down", "S"], "jump": ["Space", "Z"]}},
    })
    return crystals


# --- Turning pixels (the pixel-art shader's picture checks) --------------------------------------------------

def turning_pixels_picture():
    """A 16 x 16 pixel-art arrow with a checked tail and a one-pixel outline:
    hard edges everywhere, so mixing two pixels shows."""
    from PIL import Image
    image = Image.new("RGBA", (16, 16), (0, 0, 0, 0))
    ink, light, dark, gold = (24, 20, 40, 255), (240, 236, 220, 255), (70, 110, 200, 255), (250, 196, 60, 255)
    rows = [
        "................",
        ".........#......",
        ".........##.....",
        ".........#o#....",
        ".........#oo#...",
        ".#########ooo#..",
        ".#LDLDLDLDoooo#.",
        ".#DLDLDLDLooooo#",
        ".#LDLDLDLDooooo#",
        ".#DLDLDLDLoooo#.",
        ".#########ooo#..",
        ".........#oo#...",
        ".........#o#....",
        ".........##.....",
        ".........#......",
        "................",
    ]
    colours = {"#": ink, "L": light, "D": dark, "o": gold}
    for y, row in enumerate(rows):
        for x, c in enumerate(row):
            if c in colours:
                image.putpixel((x, y), colours[c])
    return image


def make_turning_pixels():
    p = Project("turning-pixels", out=ROOT / "tests" / "data")
    arrow = p.texture("arrow", "Arrow", turning_pixels_picture(), filter="nearest")
    spin = p.script("spin.luau", "Spin", OWN_SCRIPTS)
    slide = p.script("slide.luau", "Slide", OWN_SCRIPTS)

    def sprite(key, name, at, size=16, rotation=0, scale=1.0, scripts=(), flip=False):
        transform = {"position": at}
        if rotation:
            transform["rotation"] = rotation
        if scale != 1.0:
            transform["scale"] = [scale, scale]
        components = {"Transform": transform, "Sprite": {"texture": arrow, "size": [size, size], "flipX": flip}}
        if scripts:
            components["Scripts"] = [{"script": s, "properties": props} for s, props in scripts]
        return entity(p, key, name, components)

    E = [
        entity(p, "camera", "Main Camera", {"Transform": {"position": [160, 90]}, "Camera": {"zoom": 1}}),
        # Still and square: drawn exactly as nearest sampling draws it.
        sprite("still", "Still", [40, 40]),
        # Turning at an odd speed: every tick at a new angle.
        sprite("turning", "Turning", [100, 40], scripts=[(spin, {"speed": 37})]),
        # Grown by an odd amount and turning the other way.
        sprite("grown", "Grown", [170, 45], size=24, scale=1.37, scripts=[(spin, {"speed": -23})]),
        # Sliding by less than a pixel a tick (and mirrored).
        sprite("sliding", "Sliding", [30, 110], flip=True, scripts=[(slide, {"speed": 13, "distance": 48})]),
        # Turned a little and still: the edges a turn leaves.
        sprite("tilted", "Tilted", [250, 50], size=32, rotation=12),
        # Small: shrunk below its picture.
        sprite("small", "Small", [130, 120], size=11, rotation=-33),
        # Sliding and turning together.
        sprite("both", "Both", [200, 130], size=20,
               scripts=[(slide, {"speed": 9.5, "distance": 64}), (spin, {"speed": 61})]),
    ]
    scene = p.scene("main", "Turning Pixels", {"backgroundColor": "#3a4a5c"}, E)
    p.finish({
        "format": "px.project", "formatVersion": 2, "id": p.id("project"), "name": "Test: Turning Pixels",
        "description": "Pixel-art sprites turned, grown by odd amounts and sliding between pixels, with smooth "
                       "movement: the picture checks of the pixel-art shader (docs/smooth-movement.md#pixel-art).",
        "engineVersion": "0.45.0", "startScene": scene,
        "settings": {"gameType": "topdown", "tickRate": 60,
                     "display": {"virtualResolution": [320, 180], "scaling": "letterbox", "windowScale": 3,
                                 "movement": "smooth"},
                     "scripting": {"apiVersion": 1}},
        "input": {"actions": {"move_left": ["Left", "A"], "move_right": ["Right", "D"]}},
    })
    # Nothing to press: the route is time going by.
    p.write("tests/full_run.input", "# Turning pixels: nothing pressed; the sprites turn and slide by themselves.\n"
                                    "900 -\n")


# --- Camera views (the cameras' picture checks) ---------------------------------------------------------------

def camera_views_tiles():
    """Four 16 x 16 pixel-art tiles: grass, stone, water and brick, with hard
    edges (a turned camera must not blur them or show seams)."""
    from PIL import Image
    image = Image.new("RGBA", (64, 16), (0, 0, 0, 0))
    for x in range(16):
        for y in range(16):
            grass = (72, 150, 60, 255) if (x * 7 + y * 3) % 11 else (110, 190, 80, 255)
            stone = (120, 120, 132, 255) if (x // 4 + y // 4) % 2 else (150, 150, 160, 255)
            water = (40, 90, 170, 255) if (x + y * 2) % 8 else (120, 180, 230, 255)
            brick = (30, 22, 30, 255) if y % 8 == 0 or (x + (8 if y // 8 else 0)) % 16 == 0 else (170, 70, 50, 255)
            for k, colour in enumerate((grass, stone, water, brick)):
                image.putpixel((k * 16 + x, y), colour)
    return image


def make_camera_views():
    p = Project("camera-views", out=ROOT / "tests" / "data")
    arrow = p.texture("arrow", "Arrow", turning_pixels_picture(), filter="nearest")
    tiles = p.texture("tiles", "Tiles", camera_views_tiles(), filter="nearest")
    spin = p.script("spin.luau", "Spin", OWN_SCRIPTS)
    wander = p.script("wander.luau", "Wander", OWN_SCRIPTS)
    turn = p.script("turn_camera.luau", "Turn Camera", OWN_SCRIPTS)
    width, height = 40, 22  # tiles of 16: a 640 x 352 world
    rows = []
    for y in range(height):
        row = []
        for x in range(width):
            if x in (0, width - 1) or y in (0, height - 1):
                row.append(3)  # brick walls round the edge
            elif 15 <= x <= 22 and 8 <= y <= 12:
                row.append(2)  # a pond
            elif (x * 3 + y * 5) % 13 == 0:
                row.append(1)  # stones
            else:
                row.append(0)
        rows.append(row)
    runner_id = p.id("entity/runner")

    def arrow_at(key, name, at, size=16, rotation=0, scripts=()):
        transform = {"position": at}
        if rotation:
            transform["rotation"] = rotation
        components = {"Transform": transform, "Sprite": {"texture": arrow, "size": [size, size], "layer": 5}}
        if scripts:
            components["Scripts"] = [{"script": s, "properties": props} for s, props in scripts]
        return entity(p, key, name, components)

    E = [
        # The main camera: closer than the game's pixels (1.5x), turned to and
        # fro, following the runner with look-ahead, a dead zone and
        # smoothing, kept inside the walls (its own bounds).
        entity(p, "camera", "Main Camera", {
            "Transform": {"position": [320, 176]},
            "Camera": {"follow": runner_id, "zoom": 1.5, "lookAhead": [40, 16], "deadZone": [24, 16],
                       "smoothing": 0.2, "bounds": [0, 0, width * 16, height * 16]},
            # 7 seconds a swing: none of the picture checks' frames (120, 300, 900)
            # catches it unturned, where at zoom 1.5 a screen pixel's middle can
            # fall exactly between two picture pixels (docs/cameras.md#limits).
            "Scripts": [{"script": turn, "properties": {"swing": 14, "seconds": 7, "shakeEvery": 4}}]}),
        # A minimap in the top-right corner: the whole world, drawn over the main view.
        entity(p, "minimap", "Minimap", {
            "Transform": {"position": [width * 8, height * 8]},
            "Camera": {"zoom": 0.15, "clampToBounds": False, "order": 1, "area": [0.68, 0.04, 0.3, 0.3],
                       "background": "#101828", "border": "#fff4c0"}}),
        entity(p, "level", "Level", {"Transform": {"position": [0, 0]}, "Tilemap": {
            "tileset": tiles, "tileSize": [16, 16], "tilesetColumns": 4, "solid": False, "layer": 0,
            "rows": lib.tile_rows(rows)}}),
        entity(p, "runner", "Runner", {
            "Transform": {"position": [320, 176]},
            "Sprite": {"texture": arrow, "size": [16, 16], "layer": 10},
            "Light": {"radius": 70, "color": "#ffe6b0"},
            "Scripts": [{"script": wander, "properties": {"width": 220, "height": 70, "seconds": 9}}]}),
        arrow_at("spinner", "Spinner", [180, 120], size=24, scripts=[(spin, {"speed": 45})]),
        arrow_at("tilted", "Tilted", [460, 230], size=32, rotation=20),
        entity(p, "lamp", "Lamp", {"Transform": {"position": [460, 120]},
                                   "Light": {"radius": 56, "color": "#90c8ff", "intensity": 1.4}}),
        entity(p, "fountain", "Fountain", {"Transform": {"position": [296, 160]}, "ParticleEmitter": {
            "rate": 30, "lifetime": 1.2, "speed": 50, "spread": 50, "gravity": [0, 60], "startSize": 3,
            "endSize": 1, "startColor": "#d8f0ff", "endColor": "#5090ff00"}}),
        entity(p, "sign", "Sign", {"Transform": {"position": [320, 60]},
                                   "Text": {"text": "CAMERAS", "anchor": "center", "scale": 2, "color": "#fff4c0",
                                            "shadow": "#000000a0"}}),
        entity(p, "label", "Label", {"Transform": {"position": [4, 4]},
                                     "Text": {"text": "two views", "screen": True, "color": "#ffffff"}}),
        entity(p, "night", "Night", {"Lighting": {"ambient": "#8888b0"}}),
    ]
    scene = p.scene("main", "Camera Views", {"backgroundColor": "#203040"}, E)
    p.finish({
        "format": "px.project", "formatVersion": 2, "id": p.id("project"), "name": "Test: Camera Views",
        "description": "A turned, zoomed, shaking camera that follows with look-ahead, and a minimap camera in "
                       "a corner, with lights: the cameras' picture checks (docs/cameras.md).",
        "engineVersion": "0.45.0", "startScene": scene,
        "settings": {"gameType": "topdown", "tickRate": 60,
                     "display": {"virtualResolution": [320, 180], "scaling": "letterbox", "windowScale": 3},
                     "scripting": {"apiVersion": 1}},
        "input": {"actions": {"move_left": ["Left", "A"], "move_right": ["Right", "D"]}},
    })
    # Nothing to press: the route is time going by.
    p.write("tests/full_run.input", "# Camera views: nothing pressed; the runner wanders and the camera follows.\n"
                                    "900 -\n")


def make_layers():
    """Layers and parallax (docs/layers.md): a pixel-art valley seen through a
    camera that follows a wandering runner: far mountains (a third of the
    speed, repeating, tinted blue), drifting clouds (repeating), the ground
    sorted by height (the runner walks in front of and behind the posts and
    the fence), a near layer moving faster than the world, a lamp on the far
    layer, and a hidden layer that must not show."""
    p = Project("layers", out=ROOT / "tests" / "data")
    arrow = p.texture("arrow", "Arrow", turning_pixels_picture(), filter="nearest")
    tiles = p.texture("tiles", "Tiles", camera_views_tiles(), filter="nearest")
    wander = p.script("wander.luau", "Wander", OWN_SCRIPTS)
    width = 60  # tiles of 16: the valley is 960 wide
    # Mountains: a strip of stone peaks 20 tiles wide, repeated by its layer.
    mountains = []
    for y in range(6):
        mountains.append([1 if y >= 5 - (5 - abs(x % 10 - 5)) else None for x in range(20)])
    # The ground: grass, with a fence (bricks) across rows 3 and 7 to walk in front of and behind.
    ground = []
    for y in range(9):
        ground.append([3 if y in (3, 7) and x % 6 < 4 else (1 if (x * 3 + y * 5) % 13 == 0 else 0)
                       for x in range(width)])
    runner_id = p.id("entity/runner")
    E = [
        entity(p, "camera", "Main Camera", {
            "Transform": {"position": [480, 130]},
            "Camera": {"follow": runner_id, "zoom": 1, "clampToBounds": False, "offset": [0, -40]}}),
        entity(p, "mountains", "Mountains", {"Transform": {"position": [0, 32]}, "Tilemap": {
            "tileset": tiles, "tileSize": [16, 16], "tilesetColumns": 4, "solid": False, "layer": -20,
            "rows": lib.tile_rows(mountains)}}),
        entity(p, "lamp", "Lamp", {"Transform": {"position": [400, 70]},
                                   "Sprite": {"texture": arrow, "size": [8, 8], "layer": -20},
                                   "Light": {"radius": 40, "color": "#90c8ff"}}),
        entity(p, "ground", "Ground", {"Transform": {"position": [0, 128]}, "Tilemap": {
            "tileset": tiles, "tileSize": [16, 16], "tilesetColumns": 4, "solid": False, "layer": 0,
            "rows": lib.tile_rows(ground)}}),
    ]
    for i in range(4):
        E.append(entity(p, f"cloud/{i}", "Cloud", {"Transform": {"position": [340 + i * 70, 50 + (i % 2) * 14]},
                                                    "Sprite": {"texture": arrow, "size": [16, 16], "layer": -10,
                                                               "tint": "#ffffffc0"}}))
    for i in range(6):
        E.append(entity(p, f"post/{i}", "Post", {"Transform": {"position": [100 + i * 150, 160 + (i % 3) * 20]},
                                                  "Sprite": {"texture": arrow, "size": [12, 24], "pivot": [0.5, 1],
                                                             "layer": 0}}))
    E += [
        entity(p, "runner", "Runner", {
            "Transform": {"position": [480, 170]},
            "Sprite": {"texture": arrow, "size": [16, 16], "pivot": [0.5, 1], "layer": 0},
            "Light": {"radius": 60, "color": "#ffe6b0"},
            "Scripts": [{"script": wander, "properties": {"width": 260, "height": 30, "seconds": 8}}]}),
        entity(p, "bush", "Bush", {"Transform": {"position": [420, 208]},
                                   "Sprite": {"texture": arrow, "size": [40, 20], "layer": 20, "tint": "#305028"}}),
        entity(p, "ghost", "Ghost", {"Transform": {"position": [480, 150]},
                                     "Sprite": {"texture": arrow, "size": [64, 64], "layer": 30, "tint": "#ff00ff"}}),
        entity(p, "label", "Label", {"Transform": {"position": [4, 4]},
                                     "Text": {"text": "layers", "screen": True, "color": "#ffffff"}}),
        {"id": "50585345-5256-4943-4500-000000000002", "name": "Atmosphere",
         "components": {"Service": {"kind": "atmosphere"}, "Lighting": {"ambient": "#c0c0e0"}}},
        {"id": LAYERS_SERVICE, "name": "Layers", "components": {"Service": {"kind": "layers"}}},
    ]
    for key, name, layer in (
            ("mountains", "Mountains", {"number": -20, "parallax": [0.3, 0.3], "anchor": [480, 130],
                                        "repeat": [320, 0], "tint": "#8090c8"}),
            ("clouds", "Clouds", {"number": -10, "parallax": [0.6, 0.6], "anchor": [480, 130], "scroll": [-8, 0],
                                  "repeat": [280, 0]}),
            ("ground", "Ground", {"number": 0, "sortByY": True}),
            ("near", "Near", {"number": 20, "parallax": [1.5, 1], "anchor": [480, 130]}),
            ("hidden", "Hidden", {"number": 30, "visible": False})):
        E.append({"id": p.id("layer/" + key), "name": name, "parent": LAYERS_SERVICE, "components": {"Layer": layer}})
    scene = p.scene("main", "Layers", {"backgroundColor": "#88b0d8"}, E)
    p.finish({
        "format": "px.project", "formatVersion": 2, "id": p.id("project"), "name": "Test: Layers",
        "description": "Parallax layers (far mountains, drifting clouds, a near bush), a ground layer sorted by "
                       "height and a hidden layer, seen through a camera following a wandering runner: the "
                       "layers' picture checks (docs/layers.md).",
        "engineVersion": "0.45.0", "startScene": scene,
        "settings": {"gameType": "topdown", "tickRate": 60,
                     "display": {"virtualResolution": [320, 180], "scaling": "letterbox", "windowScale": 3},
                     "scripting": {"apiVersion": 1}},
        "input": {"actions": {"move_left": ["Left", "A"], "move_right": ["Right", "D"]}},
    })
    p.write("tests/full_run.input", "# Layers: nothing pressed; the runner wanders and the camera follows.\n"
                                    "900 -\n")


# --- Materials (the shaders' picture checks) -------------------------------------------------------------------

def make_materials():
    """Shaders, settings and blend modes (docs/shaders.md): pixel-art sprites
    drawn through each of the test shaders, settings changed by a script
    every few ticks, a shader that uses the time, an outline turned by quarter
    turns and one that is mirrored and grown, a multiply shadow and an add
    glow over tiles. The GPU renderer runs the shaders on the graphics chip, the
    classic renderer on the processor: the pictures must be the same."""
    p = Project("materials", out=ROOT / "tests" / "data")
    arrow = p.texture("arrow", "Arrow", turning_pixels_picture(), filter="nearest")
    tiles = p.texture("tiles", "Tiles", camera_views_tiles(), filter="nearest")
    quarter_turn = p.script("quarter_turn.luau", "Quarter Turn", OWN_SCRIPTS)
    pulse = p.script("pulse.luau", "Pulse", OWN_SCRIPTS)
    shaders = {key: p.shader(f"{key}.shader", name) for key, name in (
        ("flash", "Flash"), ("outline", "Outline"), ("grey", "Grey"), ("swap", "Colour Swap"),
        ("dissolve", "Dissolve"), ("shimmer", "Shimmer"), ("scanlines", "Scan Lines"))}

    # Every sprite is a whole multiple of its 16-pixel picture (32: twice), and
    # the turning one turns by quarter turns: where a screen pixel's middle
    # falls on the edge between two picture pixels, or nearly, renderers may
    # pick either one (SDL's own Vulkan and OpenGL ES renderers did, on the
    # Android emulator, for a picture drawn at 2.5 times and one turned to 225
    # degrees; docs/cameras.md#limits). Smooth turning is the turning-pixels
    # scene's check.
    def sprite(key, name, at, shader=None, params=None, size=32, scripts=(), **extra):
        s = {"texture": arrow, "size": [size, size], "layer": 1}
        if shader:
            s["shader"] = shaders[shader]
        if params:
            s["shaderParams"] = params
        transform = {"position": at}
        for field in ("rotation", "scale"):
            if field in extra:
                transform[field] = extra.pop(field)
        s.update(extra)
        components = {"Transform": transform, "Sprite": s}
        if scripts:
            components["Scripts"] = [{"script": sc, "properties": props} for sc, props in scripts]
        return entity(p, key, name, components)

    # Tiles under everything, so blend modes and see-through edges have something to lay over.
    rows = [[(x + y) % 4 for x in range(20)] for y in range(12)]
    E = [
        entity(p, "camera", "Main Camera", {"Transform": {"position": [160, 90]}, "Camera": {"zoom": 1}}),
        entity(p, "floor", "Floor", {"Transform": {"position": [0, 0]}, "Tilemap": {
            "tileset": tiles, "tileSize": [16, 16], "tilesetColumns": 4, "solid": False, "layer": 0,
            "rows": lib.tile_rows(rows)}}),
        # Top row: one shader each.
        sprite("plain", "Plain", [24, 30]),
        sprite("flash", "Flash", [60, 30], "flash", ["amount=0.5", "tint=#ffe080"]),
        sprite("outline", "Outline", [96, 30], "outline", ["edge=#ffff00"]),
        sprite("grey", "Grey", [132, 30], "grey"),
        sprite("swap", "Colour Swap", [168, 30], "swap", ["find=#e04040", "replace=#40c060", "near=0.3"]),
        sprite("dissolve", "Dissolve", [204, 30], "dissolve", ["amount=0.35", "grain=2"]),
        sprite("shimmer", "Shimmer", [240, 30], "shimmer", ["speed=0.75"]),
        sprite("scanlines", "Scan Lines", [276, 30], "scanlines", ["dark=0.5"]),
        # Middle row: settings changed by a script, an outline that turns, one mirrored and grown.
        sprite("pulse-flash", "Pulsing Flash", [40, 90], "flash", ["tint=#ff4040"],
               scripts=[(pulse, {"param": "amount", "seconds": 1.5})]),
        sprite("pulse-dissolve", "Coming and Going", [90, 90], "dissolve", ["grain=3"],
               scripts=[(pulse, {"param": "amount", "seconds": 3})]),
        sprite("turning-outline", "Turning Outline", [150, 90], "outline", ["edge=#00ffff"],
               scripts=[(quarter_turn, {"seconds": 0.7})]),
        sprite("grown-outline", "Grown Outline", [215, 95], "outline", ["edge=#ff80ff"], size=16, scale=[2, 2],
               pivot=[0.5, 1], flipX=True),
        sprite("tinted-grey", "Tinted Grey", [275, 90], "grey", ["amount=0.75"], tint="#a0c0ffff"),
        # Bottom row: blend modes over the tiles.
        sprite("shadow", "Shadow", [60, 150], blend="multiply", tint="#202040c0"),
        sprite("glow", "Glow", [140, 150], blend="add", tint="#ff8020ff"),
        sprite("shadow-outline", "Shadow Outline", [220, 150], "outline", ["edge=#000000"], blend="multiply"),
        entity(p, "label", "Label", {"Transform": {"position": [4, 4]},
                                     "Text": {"text": "materials", "screen": True, "color": "#ffffff"}}),
    ]
    scene = p.scene("main", "Materials", {"backgroundColor": "#283040"}, E)
    p.finish({
        "format": "px.project", "formatVersion": 2, "id": p.id("project"), "name": "Test: Materials",
        "description": "Pixel-art sprites through shaders (flash, outline, grey, colour swap, dissolve, shimmer, "
                       "scan lines), settings changed by scripts, a turning outline and multiply and add blend "
                       "modes: the shaders' picture checks (docs/shaders.md).",
        "engineVersion": "0.45.0", "startScene": scene,
        "settings": {"gameType": "topdown", "tickRate": 60,
                     "display": {"virtualResolution": [320, 180], "scaling": "letterbox", "windowScale": 3},
                     "scripting": {"apiVersion": 1}},
        "input": {"actions": {"move_left": ["Left", "A"], "move_right": ["Right", "D"]}},
    })
    p.write("tests/full_run.input", "# Materials: nothing pressed; the shaders' settings change by themselves.\n"
                                    "900 -\n")


# --- Effects (the screen effects' picture checks) --------------------------------------------------------------


def night_table(n=8):
    """A look-up picture (docs/screen-effects.md#look-up-pictures): n*n x n
    pixels, blue picking the square, red across it and green down it; this one
    makes a cool night (less red, a little more blue)."""
    from PIL import Image
    image = Image.new("RGBA", (n * n, n), (0, 0, 0, 255))
    for b in range(n):
        for g in range(n):
            for r in range(n):
                k = 255 / (n - 1)
                colour = (round(r * k * 0.6), round(g * k * 0.8), min(255, round(b * k * 0.9 + 40)), 255)
                image.putpixel((b * n + r, g), colour)
    return image


def make_effects():
    """Screen effects (docs/screen-effects.md): a pixel-art scene seen through
    every kind of effect at once: bright things glow, the colours go through a
    look-up picture, a ripple spreads from a point, a creator's shader takes
    some colour away, a blur that a script turns on and off, and an old screen
    over everything, the screen's text included. The GPU renderer works the
    effects out on the graphics chip, the classic renderer on the processor:
    the pictures must be the same."""
    p = Project("effects", out=ROOT / "tests" / "data")
    arrow = p.texture("arrow", "Arrow", turning_pixels_picture(), filter="nearest")
    tiles = p.texture("tiles", "Tiles", camera_views_tiles(), filter="nearest")
    table = p.texture("night", "Night Table", night_table(), filter="nearest")
    grey = p.shader("grey.shader", "Grey")
    quarter_turn = p.script("quarter_turn.luau", "Quarter Turn", OWN_SCRIPTS)
    switch = p.script("effect_switch.luau", "Effect Switch", OWN_SCRIPTS)

    # Pixel art at whole multiples, turned only by quarter turns, no tints or
    # lights: the picture under the effects is the same in every renderer, so
    # the effects get the same picture to work on (docs/shaders.md#limits).
    def sprite(key, name, at, size=32, scripts=()):
        components = {"Transform": {"position": at}, "Sprite": {"texture": arrow, "size": [size, size], "layer": 1}}
        if scripts:
            components["Scripts"] = [{"script": sc, "properties": props} for sc, props in scripts]
        return entity(p, key, name, components)

    rows = [[(x * 3 + y) % 4 if (x + y) % 5 else 2 for x in range(20)] for y in range(12)]
    E = [
        entity(p, "camera", "Main Camera", {"Transform": {"position": [160, 90]}, "Camera": {"zoom": 1}}),
        entity(p, "floor", "Floor", {"Transform": {"position": [0, 0]}, "Tilemap": {
            "tileset": tiles, "tileSize": [16, 16], "tilesetColumns": 4, "solid": False, "layer": 0,
            "rows": lib.tile_rows(rows)}}),
        sprite("left", "Left Arrow", [48, 48]),
        sprite("turning", "Turning Arrow", [160, 90], scripts=[(quarter_turn, {"seconds": 0.8})]),
        sprite("right", "Right Arrow", [272, 132], size=48),
        sprite("small", "Small Arrow", [80, 140], size=16),
        entity(p, "switch", "Effect Switch", {"Transform": {"position": [0, 0]},
                                               "Scripts": [{"script": switch, "properties": {"seconds": 2}}]}),
        entity(p, "label", "Label", {"Transform": {"position": [4, 4]},
                                     "Text": {"text": "effects", "screen": True, "color": "#ffffff"}}),
        {"id": EFFECTS_SERVICE, "name": "Screen Effects", "components": {"Service": {"kind": "screenEffects"}}},
    ]
    # In the order they are worked out: the world's effects, then the one over the screen.
    for key, name, components in (
            ("glow", "Bright Glow", {"Glow": {"threshold": 0.7, "strength": 1.2, "radius": 4}}),
            ("night", "Night", {"ColorGrade": {"lookup": table, "amount": 0.6, "saturation": 1.2,
                                               "warmth": 0.2}}),
            ("ripple", "Shock Wave", {"Distortion": {"kind": "ripple", "amount": 2, "size": 24, "speed": 0.5,
                                                     "centre": [0.3, 0.6]}}),
            ("grey", "Grey Wash", {"ScreenShader": {"shader": grey, "shaderParams": ["amount=0.3"]}}),
            ("blur", "Soft Focus", {"Blur": {"radius": 1.5, "enabled": False}}),
            ("old", "Old Screen", {"RetroScreen": {"scanlines": 0.3, "curve": 0.1, "vignette": 0.3,
                                                   "fringe": 0.5, "noise": 0.04, "flicker": 0.1}})):
        E.append({"id": p.id("effect/" + key), "name": name, "parent": EFFECTS_SERVICE, "components": components})
    scene = p.scene("main", "Effects", {"backgroundColor": "#283040"}, E)
    p.finish({
        "format": "px.project", "formatVersion": 2, "id": p.id("project"), "name": "Test: Effects",
        "description": "A pixel-art scene through glow, a look-up picture, a ripple, a shader, a blur turned on "
                       "and off by a script and an old screen over everything: the screen effects' picture "
                       "checks (docs/screen-effects.md).",
        "engineVersion": "0.45.0", "startScene": scene,
        "settings": {"gameType": "topdown", "tickRate": 60,
                     "display": {"virtualResolution": [320, 180], "scaling": "letterbox", "windowScale": 3},
                     "scripting": {"apiVersion": 1}},
        "input": {"actions": {"move_left": ["Left", "A"], "move_right": ["Right", "D"]}},
    })
    p.write("tests/full_run.input", "# Effects: nothing pressed; the blur is turned on and off by a script.\n"
                                    "900 -\n")


# --- Shadows (soft light and shadows' picture checks) -----------------------------------------------------------

def make_shadows():
    """Soft light and shadows (docs/lighting.md): a dark pixel-art yard under a
    bright sky that the darkness does not cover (an unlit layer), lit windows
    on a layer of their own between lit ones, a lantern carried around (a big
    light: soft shadow edges), a spotlight turning by quarter turns, a light
    in four bands, a low sun, and things that stop light: a wall of tiles, a
    box, a round barrel, an arrow by the outline of its picture (darkened in
    the lights too). The shadows are worked out on the processor and drawn by
    both renderers as triangles: the pictures must be the same."""
    p = Project("shadows", out=ROOT / "tests" / "data")
    arrow = p.texture("arrow", "Arrow", turning_pixels_picture(), filter="nearest")
    tiles = p.texture("tiles", "Tiles", camera_views_tiles(), filter="nearest")
    wander = p.script("wander.luau", "Wander", OWN_SCRIPTS)
    quarter_turn = p.script("quarter_turn.luau", "Quarter Turn", OWN_SCRIPTS)
    sky = [[(x + y) % 2 + 2 for x in range(20)] for y in range(3)]
    floor = [[0 if (x * 3 + y * 5) % 11 else 1 for x in range(20)] for y in range(9)]
    # Walls: a corner on the left, a pillar in the middle, a strip on the right.
    walls = [[None] * 20 for _ in range(9)]
    for y in range(1, 4):
        walls[y][3] = 3
    for x in range(3, 7):
        walls[1][x] = 3
    walls[5][10] = walls[5][11] = walls[6][10] = walls[6][11] = 3
    for y in range(3, 6):
        walls[y][16] = 3

    def thing(key, name, at, size, layer=2, **more):
        components = {"Transform": {"position": at}, "Sprite": {"texture": arrow, "size": [size, size],
                                                                "layer": layer}}
        components.update(more)
        return entity(p, key, name, components)

    E = [
        entity(p, "camera", "Main Camera", {"Transform": {"position": [160, 90]}, "Camera": {"zoom": 1}}),
        entity(p, "sky", "Sky", {"Transform": {"position": [0, 0]}, "Tilemap": {
            "tileset": tiles, "tileSize": [16, 16], "tilesetColumns": 4, "solid": False, "layer": -20,
            "rows": lib.tile_rows(sky)}}),
        entity(p, "floor", "Floor", {"Transform": {"position": [0, 36]}, "Tilemap": {
            "tileset": tiles, "tileSize": [16, 16], "tilesetColumns": 4, "solid": False, "layer": 0,
            "rows": lib.tile_rows(floor)}}),
        entity(p, "walls", "Walls", {"Transform": {"position": [0, 36]}, "Tilemap": {
            "tileset": tiles, "tileSize": [16, 16], "tilesetColumns": 4, "solid": True, "layer": 1,
            "rows": lib.tile_rows(walls)},
            "ShadowCaster": {"shape": "tiles"}}),
        thing("crate", "Crate", [120, 140], 32, ShadowCaster={"shape": "box"}),
        thing("barrel", "Barrel", [216, 140], 16, ShadowCaster={"shape": "circle", "opacity": 0.6}),
        thing("statue", "Statue", [72, 136], 32, ShadowCaster={"shape": "picture", "selfShadow": True}),
        thing("lantern", "Lantern", [150, 100], 16, layer=3,
              Light={"radius": 96, "color": "#ffd8a0", "intensity": 1.2, "softness": 0.8, "size": 8},
              Scripts=[{"script": wander, "properties": {"width": 80, "height": 12, "seconds": 6}}]),
        thing("spot", "Spotlight", [264, 72], 16, layer=3,
              Light={"radius": 120, "color": "#a0d0ff", "cone": 70, "angle": 90, "coneSoftness": 0.4,
                     "size": 2},
              Scripts=[{"script": quarter_turn, "properties": {"seconds": 1.1}}]),
        thing("bands", "Banded Light", [40, 80], 16, layer=3,
              Light={"radius": 56, "color": "#80ff90", "steps": 4, "softness": 1, "size": 0}),
        entity(p, "sun", "Low Sun", {"Transform": {"position": [0, 0]},
                                     "Light": {"kind": "sun", "angle": 60, "size": 3, "intensity": 0.3,
                                               "color": "#ffe0c0", "shadowLength": 24}}),
        thing("window1", "Window", [56, 44], 16, layer=5, Sprite={"texture": arrow, "size": [16, 16], "layer": 5,
                                                                  "tint": "#ffe080"}),
        thing("window2", "Window", [184, 124], 16, layer=5, Sprite={"texture": arrow, "size": [16, 16],
                                                                    "layer": 5, "tint": "#ffe080"}),
        thing("front", "Front Post", [192, 132], 16, layer=10),
        entity(p, "label", "Label", {"Transform": {"position": [4, 4]},
                                     "Text": {"text": "shadows", "screen": True, "color": "#ffffff"}}),
        {"id": "50585345-5256-4943-4500-000000000002", "name": "Atmosphere",
         "components": {"Service": {"kind": "atmosphere"}, "Lighting": {"ambient": "#202040"}}},
        {"id": LAYERS_SERVICE, "name": "Layers", "components": {"Service": {"kind": "layers"}}},
    ]
    for key, name, layer in (
            ("sky", "Sky", {"number": -20, "lit": False}),
            ("windows", "Windows", {"number": 5, "lit": False}),
            ("front", "Front", {"number": 10})):
        E.append({"id": p.id("layer/" + key), "name": name, "parent": LAYERS_SERVICE, "components": {"Layer": layer}})
    scene = p.scene("main", "Shadows", {"backgroundColor": "#305878"}, E)
    p.finish({
        "format": "px.project", "formatVersion": 2, "id": p.id("project"), "name": "Test: Shadows",
        "description": "A dark yard with a bright sky (a layer the darkness does not cover), lit windows, a "
                       "lantern carried around, a turning spotlight, banded light, a low sun, and a wall, a box, "
                       "a barrel and an arrow that cast shadows: the lighting's picture checks (docs/lighting.md).",
        "engineVersion": "0.45.0", "startScene": scene,
        "settings": {"gameType": "topdown", "tickRate": 60,
                     "display": {"virtualResolution": [320, 180], "scaling": "letterbox", "windowScale": 3},
                     "scripting": {"apiVersion": 1}},
        "input": {"actions": {"move_left": ["Left", "A"], "move_right": ["Right", "D"]}},
    })
    p.write("tests/full_run.input", "# Shadows: nothing pressed; the lantern wanders, the spotlight turns.\n"
                                    "900 -\n")


def normal_colour(nx, ny, nz):
    """A direction on the screen (x right, y down, z out) as a normal map's
    colour (docs/lighting.md#normal-maps): green is up."""
    import math
    length = math.sqrt(nx * nx + ny * ny + nz * nz) or 1.0
    nx, ny, nz = nx / length, ny / length, nz / length
    byte = lambda v: max(0, min(255, int(round((v + 1.0) * 127.5))))
    return (byte(nx), byte(-ny), byte(nz), 255)


def normals_from_heights(height, width, rows, wrap, strength=1.0):
    """Normal colours of a height field (a function of x, y), by its slopes;
    `wrap` joins the edges to the opposite ones (tiles)."""
    def h(x, y):
        if wrap:
            return height(x % width, y % rows)
        if x < 0 or y < 0 or x >= width or y >= rows:
            return 0.0
        return height(x, y)
    out = {}
    for y in range(rows):
        for x in range(width):
            dx = (h(x + 1, y) - h(x - 1, y)) * 0.5 * strength
            dy = (h(x, y + 1) - h(x, y - 1)) * 0.5 * strength
            out[(x, y)] = normal_colour(-dx, -dy, 1.0)
    return out


def normals_pictures():
    """A 16 x 16 pixel-art rock and its normal map (a dome, exact), and the
    four camera-views tiles' normal map (grass bumps, stone blocks, flat
    water, bricks with grooves), each tile joining its neighbours."""
    import math
    from PIL import Image
    rock = Image.new("RGBA", (16, 16), (0, 0, 0, 0))
    rock_normals = Image.new("RGBA", (16, 16), (128, 128, 255, 0))
    for y in range(16):
        for x in range(16):
            dx, dy = (x + 0.5 - 8) / 7.0, (y + 0.5 - 8.5) / 6.0
            r = dx * dx + dy * dy
            if r > 1.0:
                continue
            shade = 150 if (x * 5 + y * 3) % 7 else 120
            rock.putpixel((x, y), (shade, shade - 6, shade - 14, 255))
            rock_normals.putpixel((x, y), normal_colour(dx, dy, math.sqrt(max(0.0, 1.0 - r)) + 0.15))
    tiles = Image.new("RGBA", (64, 16), (128, 128, 255, 255))

    def grass(x, y):
        return 1.0 if (x * 7 + y * 3) % 11 == 0 else 0.0

    def stone(x, y):
        return min(x % 4, 3 - x % 4, y % 4, 3 - y % 4) * 0.8

    def water(x, y):
        return 0.0

    def brick(x, y):
        mortar = y % 8 == 0 or (x + (8 if y // 8 else 0)) % 16 == 0
        return 0.0 if mortar else 1.5

    for k, height in enumerate((grass, stone, water, brick)):
        for (x, y), colour in normals_from_heights(height, 16, 16, True).items():
            tiles.putpixel((k * 16 + x, y), colour)
    return rock, rock_normals, tiles


def make_normals():
    """Lighting: normal maps and colour (docs/lighting.md#normal-maps): a dark
    room of pixel-art tiles with a normal map, rocks whose normal maps are
    domes (one turned by quarter turns, one mirrored, one without a normal
    map), a lantern moving round them, a low sun, blue and red glass casting
    coloured shadows, and the light map at 2 light pixels a game pixel. The
    normal picture is drawn and shaded the same way by both renderers (the
    GPU on the graphics chip, the classic one on the processor): the
    pictures must be the same."""
    p = Project("normals", out=ROOT / "tests" / "data")
    rock_picture, rock_normal_picture, tile_normals = normals_pictures()
    rock = p.texture("rock", "Rock", rock_picture, filter="nearest")
    rock_normals = p.texture("rock_normal", "Rock normal map", rock_normal_picture, filter="nearest")
    tiles = p.texture("tiles", "Tiles", camera_views_tiles(), filter="nearest")
    tiles_normals = p.texture("tiles_normal", "Tiles normal map", tile_normals, filter="nearest")
    arrow = p.texture("arrow", "Arrow", turning_pixels_picture(), filter="nearest")
    wander = p.script("wander.luau", "Wander", OWN_SCRIPTS)
    quarter_turn = p.script("quarter_turn.luau", "Quarter Turn", OWN_SCRIPTS)
    floor = [[(x // 3 + y // 2) % 4 for x in range(20)] for y in range(12)]

    def rock_at(key, name, at, normals=True, **more):
        sprite = {"texture": rock, "size": [16, 16], "layer": 2}
        if normals:
            sprite["normalMap"] = rock_normals
        sprite.update(more.pop("Sprite", {}))
        components = {"Transform": {"position": at}, "Sprite": sprite}
        components.update(more)
        return entity(p, key, name, components)

    E = [
        entity(p, "camera", "Main Camera", {"Transform": {"position": [160, 90]}, "Camera": {"zoom": 1}}),
        entity(p, "floor", "Floor", {"Transform": {"position": [0, 0]}, "Tilemap": {
            "tileset": tiles, "tileSize": [16, 16], "tilesetColumns": 4, "solid": False, "layer": 0,
            "normalMap": tiles_normals, "rows": lib.tile_rows(floor)}}),
        rock_at("rock1", "Rock", [72, 64]),
        rock_at("rock2", "Turning Rock", [136, 112],
                Scripts=[{"script": quarter_turn, "properties": {"seconds": 1.3}}]),
        rock_at("rock3", "Mirrored Rock", [200, 64], Sprite={"flipX": True}),
        rock_at("rock4", "Plain Rock", [248, 120], normals=False),
        rock_at("big", "Big Rock", [104, 136], Sprite={"size": [32, 32]}),
        entity(p, "blue", "Blue Glass", {"Transform": {"position": [176, 92]},
                                          "Sprite": {"texture": arrow, "size": [16, 16], "layer": 2,
                                                     "tint": "#80a0ff"},
                                          "ShadowCaster": {"shape": "box", "color": "#3050ff", "opacity": 0.9}}),
        entity(p, "red", "Red Glass", {"Transform": {"position": [112, 84]},
                                        "Sprite": {"texture": arrow, "size": [16, 16], "layer": 2,
                                                   "tint": "#ff9080"},
                                        "ShadowCaster": {"shape": "circle", "color": "#ff3020",
                                                         "opacity": 0.7}}),
        entity(p, "lantern", "Lantern", {"Transform": {"position": [150, 96]},
                                          "Light": {"radius": 110, "color": "#ffe0b0", "intensity": 1.3,
                                                    "softness": 0.8, "size": 6, "height": 20},
                                          "Scripts": [{"script": wander, "properties": {
                                              "width": 90, "height": 30, "seconds": 7}}]}),
        entity(p, "torch", "Low Torch", {"Transform": {"position": [36, 150]},
                                          "Light": {"radius": 64, "color": "#80c0ff", "steps": 4, "size": 0,
                                                    "height": 6}}),
        entity(p, "sun", "Low Sun", {"Transform": {"position": [0, 0]},
                                     "Light": {"kind": "sun", "angle": 30, "size": 3, "intensity": 0.35,
                                               "color": "#ffd8b0", "shadowLength": 20, "elevation": 20}}),
        entity(p, "label", "Label", {"Transform": {"position": [4, 4]},
                                     "Text": {"text": "normals", "screen": True, "color": "#ffffff"}}),
        {"id": "50585345-5256-4943-4500-000000000002", "name": "Atmosphere",
         "components": {"Service": {"kind": "atmosphere"}, "Lighting": {"ambient": "#181828", "detail": 2}}},
    ]
    scene = p.scene("main", "Normal Maps", {"backgroundColor": "#101018"}, E)
    p.finish({
        "format": "px.project", "formatVersion": 2, "id": p.id("project"), "name": "Test: Normal Maps",
        "description": "A dark room of tiles and rocks with normal maps (one turning, one mirrored), a lantern "
                       "moving round them, a low torch, a low sun, blue and red glass casting coloured shadows, "
                       "and light detail 2: the normal maps' picture checks (docs/lighting.md#normal-maps).",
        "engineVersion": "0.46.0", "startScene": scene,
        "settings": {"gameType": "topdown", "tickRate": 60,
                     "display": {"virtualResolution": [320, 180], "scaling": "letterbox", "windowScale": 3},
                     "scripting": {"apiVersion": 1}},
        "input": {"actions": {"move_left": ["Left", "A"], "move_right": ["Right", "D"]}},
    })
    p.write("tests/full_run.input", "# Normal maps: nothing pressed; the lantern wanders, a rock turns.\n"
                                    "900 -\n")


def make_fonts():
    """Fonts at any size (docs/text.md#outline-fonts): Inter as a smooth
    outline font at several sizes (one growing and shrinking a pixel at a
    time), kerned pairs, Swedish and Russian letters, Press Start 2P as a
    pixel-art outline font at 8 and 16 pixels, a world text under a zoomed
    camera, screen texts, and the engine's objective line in Inter; Arabic
    (joined letters, lam-alef, marks) and Hebrew (points) right to left in
    Noto Sans, a wrapped Arabic sentence and a line mixing both directions
    (docs/text.md#right-to-left-and-joined-letters); Devanagari, Thai, Khmer
    and Sinhala letters that combine and move
    (docs/text.md#indic-and-south-east-asian-scripts); Chinese, Japanese and
    Korean from fallback fonts, and a Chinese sentence wrapped between its
    characters (docs/text.md#chinese-japanese-and-korean). The letters are drawn
    by the engine's own code into pictures both renderers draw: the
    pictures must be the same."""
    p = Project("fonts", out=ROOT / "tests" / "data")
    inter = p.outline_font("inter", "Inter", 12)
    pixel = p.outline_font("press_start", "Press Start 2P", 8,
                           source=ROOT / "third_party/fonts/press-start-2p/PressStart2P-Regular.ttf", pixel=True)
    arabic = p.outline_font("noto_arabic", "Noto Sans Arabic", 12,
                            source=ROOT / "third_party/fonts/noto/NotoSansArabic-Regular.ttf",
                            characters="20-7E,600-6FF,200C-200F,FB50-FDFF,FE70-FEFF")
    hebrew = p.outline_font("noto_hebrew", "Noto Sans Hebrew", 12,
                            source=ROOT / "third_party/fonts/noto/NotoSansHebrew-Regular.ttf",
                            characters="20-7E,591-5FF")
    # Indian and South-East Asian scripts (docs/text.md#indic-and-south-east-asian-scripts):
    # one of each kind of shaper (Indic, Thai, Khmer, the Universal Shaping Engine).
    noto = ROOT / "third_party/fonts/noto"
    devanagari = p.outline_font("noto_devanagari", "Noto Sans Devanagari", 12,
                                source=noto / "NotoSansDevanagari-Regular.ttf", characters="20,900-97F,200C-200D,25CC")
    thai = p.outline_font("noto_thai", "Noto Sans Thai", 12, source=noto / "NotoSansThai-Regular.ttf",
                          characters="20,E00-E7F,25CC")
    khmer = p.outline_font("noto_khmer", "Noto Sans Khmer", 12, source=noto / "NotoSansKhmer-Regular.ttf",
                           characters="20,1780-17FF,200C-200D,25CC")
    sinhala = p.outline_font("noto_sinhala", "Noto Sans Sinhala", 12, source=noto / "NotoSansSinhala-Regular.ttf",
                             characters="20,D80-DFF,200C-200D,25CC")
    # Chinese, Japanese and Korean (docs/text.md#chinese-japanese-and-korean): Noto Sans SC and KR
    # as fallback fonts (docs/text.md#fallback-fonts) for texts in Inter, with only the
    # characters these texts use (as Studio's "Characters the game's texts and scripts use").
    cjk_line = "你好 こんにちは 안녕"
    cjk_wrapped = "这是一段很长的中文句子，在框里换行。"
    used = sorted({c for c in cjk_line + cjk_wrapped if ord(c) > 0x7F})
    cjk_characters = ",".join(["20", "3002", "FF0C"] + [f"{ord(c):X}" for c in used])
    chinese = p.outline_font("noto_sc", "Noto Sans SC", 12, source=noto / "NotoSansSC-Regular.otf",
                             characters=cjk_characters)
    korean = p.outline_font("noto_kr", "Noto Sans KR", 12, source=noto / "NotoSansKR-Regular.otf",
                            characters=cjk_characters)
    grow = p.script("grow_text.luau", "Grow Text", OWN_SCRIPTS)
    rules = p.script("font_rules.luau", "Font Rules", OWN_SCRIPTS)

    def text(key, name, at, words, font, **more):
        fields = {"text": words, "font": font, "anchor": "top-left", "color": "#ffffff"}
        fields.update(more.pop("Text", {}))
        components = {"Transform": {"position": at}, "Text": fields}
        components.update(more)
        return entity(p, key, name, components)

    E = [
        entity(p, "camera", "Main Camera", {"Transform": {"position": [160, 90]}, "Camera": {"zoom": 1}}),
        text("title", "Title", [8, 26], "Fonts at any size", inter, Text={"size": 20, "shadow": "#303060"}),
        text("kerning", "Kerning", [8, 52], "AVATAR Toyota WAVE", inter, Text={"color": "#ffe8a0"}),
        text("letters", "Letters", [8, 68], "Åsa och Örjan · Привет", inter, Text={"size": 10}),
        text("small", "Small", [8, 84], "Small words at seven pixels stay readable", inter,
             Text={"size": 7, "color": "#c0d0ff"}),
        text("grow", "Growing", [8, 98], "Growing", inter, Scripts=[{"script": grow, "properties": {
            "from": 8, "to": 22, "seconds": 0.2}}]),
        text("pixel8", "Pixel 8", [8, 128], "PIXEL ART 8", pixel, Text={"color": "#a0ffa0"}),
        text("pixel16", "Pixel 16", [8, 140], "PIXEL 16", pixel, Text={"size": 16, "color": "#ffa0a0"}),
        text("wrapped", "Wrapped", [200, 64], "A longer text that wraps inside its box, centred.", inter,
             Text={"size": 9, "wrapWidth": 110, "align": "center", "background": "#20204080", "padding": 3}),
        # Right to left: joined Arabic letters with marks, Hebrew with points, a wrapped Arabic
        # sentence (lines right to left, aligned right) and a number inside Arabic (Noto's
        # Arabic and Hebrew fonts have no Latin letters or brackets: other fonts as fallbacks
        # are Milestone 47d's).
        text("arabic", "Arabic", [196, 92], "مرحبا بالعالم، لا بِسْمِ", arabic,
             Text={"color": "#a0e8ff"}),
        text("hebrew", "Hebrew", [196, 112], "שָׁלוֹם עולם", hebrew, Text={"size": 11}),
        text("arabic_wrapped", "Arabic Wrapped", [196, 128], "هذه جملة طويلة تلتف داخل صندوقها", arabic,
             Text={"size": 9, "wrapWidth": 100, "align": "right", "color": "#ffe0a0"}),
        text("mixed", "Mixed", [8, 156], "النتيجة 120 نقطة", arabic,
             Text={"size": 10, "direction": "rtl", "color": "#d0ffd0"}),
        # Letters that combine and move: a reph and conjuncts (धर्म क्षत्रिय), a vowel sign drawn
        # before its consonant (कि), Thai tone marks over vowels (น้ำ), a Khmer subscript
        # consonant (ស្រី) and Sinhala's joined ශ්‍රී.
        text("devanagari", "Devanagari", [200, 4], "नमस्ते धर्म क्षत्रिय कि", devanagari,
             Text={"size": 10, "color": "#ffd0a0"}),
        text("thai", "Thai", [200, 19], "สวัสดี น้ำ ป่า", thai, Text={"size": 10, "color": "#c0ffc0"}),
        text("khmer", "Khmer", [200, 33], "សួស្តី ស្រី", khmer, Text={"size": 9, "color": "#ffc0e0"}),
        text("sinhala", "Sinhala", [262, 33], "ශ්\u200dරී ලංකා", sinhala, Text={"size": 9, "color": "#c0e0ff"}),
        # Inter has no Chinese, Japanese or Korean letters: they come from the fallback fonts,
        # on Inter's line. A Chinese sentence wraps between characters, never before "。".
        text("cjk", "Chinese Japanese Korean", [200, 47], cjk_line, inter, Text={"size": 10, "color": "#ffe0c0"}),
        text("cjk_wrapped", "Chinese Wrapped", [100, 100], cjk_wrapped, inter,
             Text={"size": 9, "wrapWidth": 84, "background": "#30204080", "padding": 2, "color": "#e0ffe0"}),
        entity(p, "corner", "Corner", {"Transform": {"position": [-4, -4]}, "Text": {
            "text": "screen text", "font": inter, "size": 9, "screen": True, "anchor": "bottom-right",
            "color": "#ffd0f0"}}),
        entity(p, "rules", "Font Rules", {"Scripts": [{"script": rules, "properties": {
            "objective": "Read every size: AV Wa Åö"}}]}),
    ]
    scene = p.scene("main", "Fonts", {"backgroundColor": "#182030"}, E)
    p.finish({
        "format": "px.project", "formatVersion": 2, "id": p.id("project"), "name": "Test: Fonts",
        "description": "Inter as an outline font at many sizes (one growing and shrinking), kerning, Swedish and "
                       "Russian letters, Press Start 2P as pixel-art letters, wrapped and screen texts, the "
                       "objective line in Inter, Arabic and Hebrew right to left, Devanagari, Thai, Khmer and "
                       "Sinhala letters that combine, and Chinese, Japanese and Korean from fallback fonts, in "
                       "Noto Sans: the fonts' "
                       "picture checks (docs/text.md#outline-fonts).",
        "engineVersion": "0.47.3", "startScene": scene,
        "settings": {"gameType": "topdown", "tickRate": 60,
                     "display": {"virtualResolution": [320, 180], "scaling": "letterbox", "windowScale": 3,
                                 "uiFont": inter, "fallbackFonts": [chinese, korean]},
                     "scripting": {"apiVersion": 1}},
        "input": {"actions": {"move_left": ["Left", "A"], "move_right": ["Right", "D"]}},
    })
    p.write("tests/full_run.input", "# Fonts: nothing pressed; one text grows and shrinks.\n"
                                    "900 -\n")


def make_rich_text():
    """Rich text (docs/text.md#rich-text): words in colours (by name, #rgb and
    see-through), bold, slanted, underlined and struck through, in Inter (a
    smooth outline font: its bold and slanted letters are drawn by the engine
    from changed outlines), Press Start 2P as pixel art and the engine's
    built-in letters (bold and slanted made from the letters' pictures);
    pictures inside texts (a pixel-art coin, tiles of a tileset, part of a
    picture, a smooth gem at twice the detail, one larger than the letters);
    a wrapped box, a colour inside a joined Arabic word, a shadow and a
    screen text; text effects (docs/text.md#text-effects): waving and
    shaking words in pixel and smooth letters, a line under waving letters,
    and a text typing out (with a pause, a slower part and a line under it)
    that is part way at the picture checks' frames. Both renderers draw the
    same pictures: they must match."""
    from PIL import Image
    p = Project("rich-text", out=ROOT / "tests" / "data")
    inter = p.outline_font("inter", "Inter", 12)
    pixel = p.outline_font("press_start", "Press Start 2P", 8,
                           source=ROOT / "third_party/fonts/press-start-2p/PressStart2P-Regular.ttf", pixel=True)
    arabic = p.outline_font("noto_arabic", "Noto Sans Arabic", 12,
                            source=ROOT / "third_party/fonts/noto/NotoSansArabic-Regular.ttf",
                            characters="20-7E,600-6FF,FB50-FDFF,FE70-FEFF")
    # An 8 x 8 pixel-art coin, a sheet of four 8 x 8 items (a tileset) and a smooth 32 x 32 gem
    # at detail 2 (16 game pixels).
    coin = Image.new("RGBA", (8, 8), (0, 0, 0, 0))
    for y in range(8):
        for x in range(8):
            dx, dy = x - 3.5, y - 3.5
            if dx * dx + dy * dy <= 12.5:
                edge = dx * dx + dy * dy > 7.5
                coin.putpixel((x, y), (200, 130, 20, 255) if edge else (255, 210, 60, 255))
    coin.putpixel((3, 2), (255, 250, 200, 255))
    coin.putpixel((2, 3), (255, 250, 200, 255))
    p.texture("coin", "coin", coin, filter="nearest")
    sheet = Image.new("RGBA", (32, 8), (0, 0, 0, 0))
    colours = [(230, 60, 60, 255), (60, 200, 90, 255), (70, 120, 240, 255), (240, 240, 240, 255)]
    for i, c in enumerate(colours):
        for y in range(1, 7):
            for x in range(1, 7):
                if i == 0 and abs(x - 3.5) + abs(y - 3.5) > 3:  # a heart-ish diamond
                    continue
                if i == 1 and (x - 3.5) ** 2 + (y - 3.5) ** 2 > 7:  # a ball
                    continue
                if i == 2 and y < 7 - x:  # a ramp
                    continue
                sheet.putpixel((i * 8 + x, y), c)
        sheet.putpixel((i * 8 + 2, 2), (255, 255, 255, 255))
    items = p.texture("item_sheet", "Item Sheet", sheet, filter="nearest")
    tileset_id = p.id("tileset/items")
    p.write("tilesets/items.tileset.json", dump({"format": "px.tileset", "formatVersion": 1, "texture": items,
                                                 "tileSize": [8, 8], "tiles": []}) + "\n")
    p.assets.append({"id": tileset_id, "type": "tileset", "name": "Items", "path": "tilesets/items.tileset.json"})
    gem = Image.new("RGBA", (32, 32), (0, 0, 0, 0))
    for y in range(32):
        for x in range(32):
            d = abs(x - 15.5) + abs(y - 15.5)
            if d <= 15:
                shade = int(150 + 100 * (1 - d / 15))
                gem.putpixel((x, y), (60, shade, 255, 255 if d < 14 else int(255 * (15 - d))))
    p.texture("gem", "Gem", gem, filter="linear", detail=2)

    def text(key, name, at, words, font=None, **more):
        fields = {"text": words, "anchor": "top-left", "color": "#ffffff", "richText": True}
        if font:
            fields["font"] = font
        fields.update(more.pop("Text", {}))
        components = {"Transform": {"position": at}, "Text": fields}
        components.update(more)
        return entity(p, key, name, components)

    E = [
        entity(p, "camera", "Main Camera", {"Transform": {"position": [160, 90]}, "Camera": {"zoom": 1}}),
        text("title", "Title", [6, 4], "Rich text: [b]bold[/b], [i]slanted[/i], [b][i]both[/i][/b]", inter,
             Text={"size": 14, "shadow": "#303060"}),
        text("lines", "Lines", [6, 24],
             "[u]Underlined[/u] and [s]struck[/s], [color=gold]gold[/color] [color=#60c0ff]blue[/color] "
             "[color=#ff606080]faint[/color]", inter, Text={"size": 10}),
        text("builtin", "Built-in Letters", [6, 42], "[b]BOLD[/b] [i]SLANT[/i] [u]LINE[/u] [color=red]RED[/color] "
             "[s]gone[/s]"),
        text("pixel", "Pixel Art", [6, 56], "[b]Bold[/b] [i]Slant[/i] [color=lime]Lime[/color] [u]Line[/u]", pixel),
        text("pixel16", "Pixel Art 16", [6, 70], "[b]Big[/b] [i]Lean[/i]", pixel, Text={"size": 16}),
        text("icons", "Icons", [6, 94], "Coins [icon=coin] x12  Items [icon=Items tile=0][icon=Items tile=1]"
             "[icon=Items tile=2]  Gem [icon=Gem]", inter, Text={"size": 10, "color": "#e0e8ff"}),
        text("icons_builtin", "Icons Built-in", [6, 118],
             "[icon=coin] [icon=coin size=16] [icon=\"Item Sheet\" rect=24,0,8,8] [icon=Nothing] [[x] [bad]"),
        text("wrapped", "Wrapped", [204, 40], "A [b]wrapped[/b] box with [icon=coin] icons and [color=gold]colours"
             "[/color] that [u]break between lines[/u] as words do.", inter,
             Text={"size": 9, "wrapWidth": 110, "background": "#20204080", "padding": 3}),
        text("arabic", "Arabic", [204, 112], "مر[color=gold]حب[/color]ا [b]بالعالم[/b]", arabic,
             Text={"size": 12, "color": "#a0e8ff"}),
        text("faded", "Faded", [6, 140], "Half [color=#ff8080]see-through[/color] [icon=coin] [u]words[/u]", inter,
             Text={"size": 10, "color": "#ffffff80"}),
        entity(p, "corner", "Corner", {"Transform": {"position": [-4, -4]}, "Text": {
            "text": "[icon=coin] [b]12[/b] [color=gold]coins[/color]", "font": inter, "size": 9, "screen": True,
            "anchor": "bottom-right", "color": "#ffd0f0", "richText": True}}),
        entity(p, "plain", "Plain", {"Transform": {"position": [204, 140]}, "Text": {
            "text": "[b]not rich[/b]", "font": inter, "size": 9, "anchor": "top-left", "color": "#a0a0a0"}}),
        # Text effects (docs/text.md#text-effects), moving with the game's effects clock.
        text("effects_builtin", "Effects Built-in", [6, 156],
             "[wave]WAVE[/wave] [shake=1]SHAKE[/shake] [u][wave=2 speed=2]LINE[/wave][/u]",
             Text={"color": "#c0ffc0"}),
        text("effects_smooth", "Effects Smooth", [6, 166], "[wave]Smooth wave[/wave] [shake]shake[/shake] "
             "[i][wave=4 speed=0.5][color=gold]slow[/color][/wave][/i]", inter, Text={"size": 9}),
        # Typing out: two letters a second, so it is part way at frame 300 (5 s) and 900 (15 s).
        text("typing", "Typing", [204, 152], "Typing out: [pause=1][u]letter by letter[/u][speed=0.5]...[/speed]",
             inter, Text={"size": 8, "wrapWidth": 112, "typingSpeed": 2, "color": "#ffe0a0"}),
    ]
    scene = p.scene("main", "Rich Text", {"backgroundColor": "#182030"}, E)
    p.finish({
        "format": "px.project", "formatVersion": 2, "id": p.id("project"), "name": "Test: Rich Text",
        "description": "Words in colours, bold, slanted, underlined and struck through in a smooth outline font, "
                       "pixel-art letters and the built-in letters, pictures and tiles inside texts, a wrapped "
                       "box, a colour inside a joined Arabic word, a screen text, waving and shaking words and "
                       "a text typing out: the rich text picture checks (docs/text.md#rich-text, "
                       "docs/text.md#text-effects).",
        "engineVersion": "0.48.1", "startScene": scene,
        "settings": {"gameType": "topdown", "tickRate": 60,
                     "display": {"virtualResolution": [320, 180], "scaling": "letterbox", "windowScale": 3},
                     "scripting": {"apiVersion": 1}},
        "input": {"actions": {"move_left": ["Left", "A"], "move_right": ["Right", "D"]}},
    })
    p.write("tests/full_run.input", "# Rich text: nothing pressed; nothing moves.\n"
                                    "900 -\n")


MAKERS = {
    "hd-platformer": make_hd_platformer, "shooter": make_shooter, "physics-puzzle": make_physics_puzzle,
    "isometric": make_isometric, "turning-pixels": make_turning_pixels, "camera-views": make_camera_views,
    "layers": make_layers, "materials": make_materials, "effects": make_effects, "shadows": make_shadows,
    "normals": make_normals, "fonts": make_fonts, "rich-text": make_rich_text,
}


def main():
    if sys.argv[1:]:  # only the ones named (the others are already made)
        for name in sys.argv[1:]:
            if name not in MAKERS:
                sys.exit(f"Unknown test game '{name}': {', '.join(MAKERS)}")
            MAKERS[name]()
        return
    gems = make_hd_platformer()
    make_shooter()
    make_physics_puzzle()
    crystals = make_isometric()
    make_turning_pixels()
    make_camera_views()
    make_layers()
    make_materials()
    make_effects()
    make_shadows()
    make_normals()
    make_fonts()
    make_rich_text()
    print(f"HD platformer: {gems} gems; isometric: {crystals} crystals")


if __name__ == "__main__":
    main()
