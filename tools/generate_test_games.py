#!/usr/bin/env python3
"""Generates the test games in testgames/ (ROADMAP.md, Milestone 34).

Test games are permanent checks that push the engine the way real games
would, and show what it cannot do yet (docs/test-games.md):

  testgames/hd-platformer  a smooth, high-resolution platformer: 1280 x 720,
                           64-pixel tiles, art with soft edges (linear
                           filtering), slopes, one-way planks, a turning saw,
                           a moving platform, a spring, a smooth font.
  testgames/shooter        a top-down shooter with rotating sprites: a tank
                           whose body and turret turn on their own, drones
                           that turn to face where they fly, with blades
                           spinning on top, bullets turned the way they fly.

The art is drawn by tools/testgames/art.py; the scripts written for the
shooter are in tools/testgames/scripts/, the rest come from the starter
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

    def __init__(self, folder):
        self.dir = OUT / folder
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

    def texture(self, key, name, image, filter="linear"):
        path = f"assets/{key}.png"
        (self.dir / "assets").mkdir(exist_ok=True)
        image.save(self.dir / path, optimize=True)
        tid = self.id("texture/" + key)
        self.assets.append({"id": tid, "type": "texture", "name": name, "path": path, "filter": filter})
        return tid

    def script(self, file, name, source_dir, asset_id=None):
        (self.dir / "scripts").mkdir(exist_ok=True)
        shutil.copyfile(source_dir / file, self.dir / "scripts" / file)
        sid = asset_id or self.id("script/" + file)
        self.assets.append({"id": sid, "type": "script", "name": name, "path": "scripts/" + file})
        return sid

    def sound(self, name, source):
        (self.dir / "sounds").mkdir(exist_ok=True)
        shutil.copyfile(source, self.dir / "sounds" / source.name)
        sid = self.id("sound/" + name)
        self.assets.append({"id": sid, "type": "sound", "name": name, "path": "sounds/" + source.name})
        return sid

    def font(self, key, name, size):
        """A smooth bitmap font baked from Inter SemiBold (SIL Open Font License, third_party/fonts/inter)."""
        (self.dir / "fonts").mkdir(exist_ok=True)
        texture_id = self.id("texture/font-" + key)
        subprocess.run([px_headless(), "--bake-font", str(ROOT / "third_party/fonts/inter/Inter-SemiBold.ttf"),
                        "--size", str(size), "--smooth", "--output", str(self.dir / "fonts" / key),
                        "--texture-id", texture_id, "--source", "Inter SemiBold (SIL Open Font License 1.1)"],
                       check=True, stdout=subprocess.DEVNULL)
        self.assets.append({"id": texture_id, "type": "texture", "name": name + " Letters",
                            "path": f"fonts/{key}.png", "filter": "linear"})
        fid = self.id("font/" + key)
        self.assets.append({"id": fid, "type": "font", "name": name, "path": f"fonts/{key}.font.json"})
        return fid

    def prefab(self, key, name, entities):
        doc = {"format": "px.prefab", "formatVersion": 1, "sceneFormatVersion": 3, "entities": entities}
        self.write(f"prefabs/{key}.prefab.json", dump(doc) + "\n")
        pid = self.id("prefab/" + key)
        self.assets.append({"id": pid, "type": "prefab", "name": name, "path": f"prefabs/{key}.prefab.json"})
        return pid

    def scene(self, key, name, settings, entities):
        doc = {"format": "px.scene", "formatVersion": 3, "name": name, "settings": settings, "entities": entities}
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


def entity(p, key, name, components, parent=None):
    out = {"id": p.id("entity/" + key), "name": name}
    if parent:
        out["parent"] = p.id("entity/" + parent)
    out["components"] = components
    return out


# --- The HD platformer -------------------------------------------------------------------------------------

T = art.T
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
    tex = {
        "tiles": p.texture("tiles", "HD Tiles", art.make_platformer_tiles()),
        "hero": p.texture("hero", "HD Hero", art.make_hero_sheet()),
        "gem": p.texture("gem", "HD Gem", art.make_gem_sheet()),
        "saw": p.texture("saw", "Saw Blade", art.make_saw()),
        "platform": p.texture("platform", "HD Platform", art.make_platform()),
        "spring": p.texture("spring", "HD Spring", art.make_spring()),
        "spikes": p.texture("spikes", "HD Spikes", art.make_spikes()),
        "checkpoint": p.texture("checkpoint", "HD Checkpoint", art.make_checkpoint()),
        "flag": p.texture("flag", "HD Flag", art.make_flag()),
        "hills": p.texture("hills", "Hills", art.make_hills()),
        "cloud": p.texture("cloud", "Cloud", art.make_cloud()),
        "sun": p.texture("sun", "Sun", art.make_sun()),
    }
    tileset_id = p.id("tileset/tiles")
    p.write("tilesets/tiles.tileset.json", dump({"format": "px.tileset", "formatVersion": 1, "texture": tex["tiles"],
                                                 "tileSize": [T, T], "tiles": PLATFORMER_TILE_INFO}) + "\n")
    p.assets.append({"id": tileset_id, "type": "tileset", "name": "HD Tiles", "path": "tilesets/tiles.tileset.json"})
    clips = {}
    for name, (frames, fps, loop) in art.HERO_CLIPS.items():
        doc = example.clip_document(tex["hero"], frames, fps, loop, cell=(64, 96))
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
    font = p.font("hud", "HUD Font", 36)
    # Clouds drift with the platformer example's visual script.
    (p.dir / "graphs").mkdir(exist_ok=True)
    shutil.copyfile(ROOT / "examples" / "platformer" / "graphs" / "drift.graph.json", p.dir / "graphs" / "drift.graph.json")
    drift = p.id("graph/drift")
    p.assets.append({"id": drift, "type": "graph", "name": "Drift", "path": "graphs/drift.graph.json"})

    def gem_components(position):
        return {"Transform": {"position": position},
                "Sprite": {"texture": tex["gem"], "source": [0, 0, 48, 48], "size": [48, 48], "layer": 5},
                "SpriteAnimation": {"frames": [[k * 48, 0, 48, 48] for k in range(8)], "framesPerSecond": 10},
                "BoxCollider": {"size": [36, 36], "isTrigger": True}, "Tags": ["coin"],
                "Scripts": [{"script": S["coin"], "properties": {"value": 10, "effect": "Sparkle", "sound": "Coin"}}]}

    gem_prefab = p.prefab("gem", "Gem", [{"id": p.id("prefab-entity/gem"), "name": "Gem",
                                          "components": gem_components([0, 0])}])
    p.prefab("sparkle", "Sparkle", [{"id": p.id("prefab-entity/sparkle"), "name": "Sparkle", "components": {
        "Transform": {"position": [0, 0]},
        "Sprite": {"texture": tex["gem"], "source": [0, 0, 48, 48], "size": [32, 32], "tint": "#e8fbff", "layer": 20},
        "Scripts": [{"script": S["sparkle"], "properties": {"lifetime": 0.35, "rise": 90}}]}}])

    tiles, things, width, height = platformer_ground()
    hero_id = p.id("entity/hero")
    E = []
    E.append(entity(p, "camera", "Main Camera", {"Transform": {"position": [640, 360]},
                                                  "Camera": {"follow": hero_id, "zoom": 1, "clampToBounds": True}}))
    E.append(entity(p, "level", "Level", {"Transform": {"position": [0, 0]}, "Tilemap": {
        "tileset": tex["tiles"], "tileSize": [T, T], "tilesetColumns": 4, "solid": True, "layer": 0, "rows": tiles}}))
    # Far away: the sun, hills and drifting clouds (they scroll with the level:
    # no parallax yet, Milestone 41).
    E.append(entity(p, "scenery", "Scenery", {}))
    E.append(entity(p, "sun", "Sun", {"Transform": {"position": [900, 150]},
                                      "Sprite": {"texture": tex["sun"], "size": [192, 192], "layer": -40}}, "scenery"))
    for i in range(4):
        E.append(entity(p, f"hills/{i}", "Hills", {
            "Transform": {"position": [512 + i * 1024, 9 * T - 180 + 40]},
            "Sprite": {"texture": tex["hills"], "size": [1024, 360], "layer": -30}}, "scenery"))
    for i, (x, y, speed) in enumerate(((300, 120, 14), (1400, 200, 9), (2300, 90, 12), (3300, 170, 10))):
        E.append(entity(p, f"cloud/{i}", "Cloud", {
            "Transform": {"position": [x, y]}, "Sprite": {"texture": tex["cloud"], "size": [256, 112], "layer": -20},
            "Scripts": [{"script": drift, "properties": {"speed": speed}}]}, "scenery"))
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
            # The saw turns (Spin) and sends the player back (Hazard).
            E.append(entity(p, f"saw/{x}", "Saw", {
                "Transform": {"position": [cx, floor - 26]},
                "Sprite": {"texture": tex["saw"], "size": [112, 112], "layer": -1},
                "BoxCollider": {"size": [76, 52], "offset": [0, -8], "isTrigger": True},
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
        "text": "Smooth art at 1280 x 720", "font": font, "anchor": "bottom", "align": "center",
        "color": "#ffffff", "shadow": "#5a2f3a", "layer": 3}}))
    E.append(entity(p, "hero", "Hero", {
        "Transform": {"position": spawn},
        "Sprite": {"texture": tex["hero"], "source": [0, 0, 64, 96], "size": [64, 96], "layer": 10},
        "Animator": {"idle": clips["idle"], "run": clips["run"], "jump": clips["jump"], "fall": clips["fall"]},
        "BoxCollider": {"size": [36, 80], "offset": [0, 8]},
        "KinematicBody": {},
        # The example's numbers, four times larger: the tiles are 64 pixels, not 16.
        "PlatformerController": {"maxSpeed": 440, "acceleration": 4000, "deceleration": 5200,
                                 "airAcceleration": 3200, "jumpSpeed": 1250, "gravity": 3600,
                                 "maxFallSpeed": 1800},
        "Player": {},
        "Scripts": [{"script": S["player_sounds"], "properties": {"jump": "Jump"}}]}))
    scene = p.scene("heights", "Sunset Heights", {"backgroundColor": "#f6c7a0", "killPlaneY": height * T + 120}, E)
    p.finish({
        "format": "px.project", "formatVersion": 2, "id": p.id("project"), "name": "Test: HD Platformer",
        "description": "A test game: a smooth, high-resolution platformer (1280 x 720, soft-edged art, a smooth "
                       "font, slopes, one-way planks, a turning saw). It checks the engine with something unlike "
                       "pixel art; what it cannot do yet is listed in docs/test-games.md.",
        "engineVersion": "0.34.0", "startScene": scene,
        "settings": {"gameType": "platformer", "tickRate": 60,
                     "display": {"virtualResolution": [1280, 720], "scaling": "letterbox", "windowScale": 1,
                                 "fit": "expand", "orientation": "landscape"},
                     "scripting": {"apiVersion": 1}},
        "input": {"actions": {"move_left": ["Left", "A"], "move_right": ["Right", "D"], "move_up": ["Up", "W"],
                              "move_down": ["Down", "S"], "jump": ["Space", "Z", "Up", "W"]}},
    })
    return gem_count


# --- The top-down shooter ----------------------------------------------------------------------------------

ARENA_W, ARENA_H = 24, 14
PILLARS = [(6, 4), (16, 4), (6, 8), (16, 8)]  # 2 x 2 blocks of wall
PADS = [(3, 3), (20, 3), (3, 10), (20, 10), (11, 2)]


def arena_tiles():
    floor, walls = [], []
    for y in range(ARENA_H):
        frow, wrow = [], []
        for x in range(ARENA_W):
            near_pad = any(abs(x - px) + abs(y - py) == 1 for px, py in PADS)
            frow.append(3 if near_pad else (x * 7 + y * 13) % 3)
            wall = x in (0, ARENA_W - 1) or y in (0, ARENA_H - 1) or any(
                px <= x < px + 2 and py <= y < py + 2 for px, py in PILLARS)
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
    }
    S = {name: p.script(f"{name}.luau", title, OWN_SCRIPTS) for name, title in (
        ("tank", "Tank"), ("bullet", "Bullet"), ("drone", "Drone"), ("waves", "Waves"), ("boom", "Boom"),
        ("spin", "Spin"))}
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
            "Transform": {"position": [0, 0]}, "Sprite": {"texture": tex["drone"], "size": [72, 72], "layer": 12},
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
        "Transform": {"position": [ARENA_W * T // 2, ARENA_H * T // 2 + 16]},
        "BoxCollider": {"size": [56, 56]}, "KinematicBody": {},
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
    scene = p.scene("arena", "Arena", {"backgroundColor": "#1c2030"}, E)
    p.finish({
        "format": "px.project", "formatVersion": 2, "id": p.id("project"), "name": "Test: Rotating Shooter",
        "description": "A test game: a top-down shooter with rotating sprites (a tank whose body and turret turn, "
                       "drones that turn as they fly, spinning blades, bullets turned the way they fly), in smooth "
                       "art at 960 x 540. What it cannot do yet is listed in docs/test-games.md.",
        "engineVersion": "0.34.0", "startScene": scene,
        "settings": {"gameType": "topdown", "tickRate": 60,
                     "display": {"virtualResolution": [960, 540], "scaling": "letterbox", "windowScale": 1,
                                 "fit": "expand", "orientation": "landscape"},
                     "scripting": {"apiVersion": 1}},
        "input": {"actions": {"move_left": ["Left", "A"], "move_right": ["Right", "D"], "move_up": ["Up", "W"],
                              "move_down": ["Down", "S"], "fire": ["Space", "J", "LeftCtrl"]}},
    })


def main():
    gems = make_hd_platformer()
    make_shooter()
    print(f"HD platformer: {gems} gems")


if __name__ == "__main__":
    main()
