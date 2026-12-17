#!/usr/bin/env python3
"""Generates the top-down example project in examples/topdown/.

A walled garden: find the gold key, which opens the gate in the hedge, then
reach the stairs. Gems are optional points; spike traps and a beetle guard
two of them. Everything comes from the starter library (library/), with the
library's asset ids, so inserting library objects into a copy of this
project never duplicates files.

Run tools/generate_library.py first. Requires Pillow (through it). The sounds
in sounds/ are made by tools/examples/make_sounds.py.
Usage: python3 tools/generate_topdown_example.py

The project is then rewritten with `px-headless examples/topdown --resave`
(found in build/*/apps/headless) so it is stored exactly as Studio saves it.
"""

import pathlib
import shutil
import subprocess
import uuid

import generate_example_project as example
import generate_library as lib

ROOT = pathlib.Path(__file__).resolve().parent.parent
OUT = ROOT / "examples" / "topdown"
NS = uuid.UUID("5d0b7f0e-3f7a-4d55-8f1c-2a4c9c6e1b77")

W, H = 24, 16  # tiles
GATE = (12, 7)
POND = (6, 2, 4, 3)  # x, y, width, height: bank row, then water
PATH = [(2, y) for y in range(1, 13)] + [(x, 7) for x in range(2, 23)] + [(22, y) for y in range(7, 13)]


def gid(name):
    return str(uuid.uuid5(NS, name))


def centre(cx, cy):
    return [cx * 16 + 8, cy * 16 + 8]


def ground_rows():
    rows = []
    for y in range(H):
        row = []
        for x in range(W):
            t = 1 if lib.scatter(x, y, 12) else 0  # flowers here and there
            px, py, pw, ph = POND
            if px - 1 <= x <= px + pw and py - 1 <= y <= py + ph:
                t = 3  # sand around the pond
            if (x, y) in PATH:
                t = 2
            row.append(t)
        rows.append(row)
    return rows


def wall_rows():
    rows = []
    for y in range(H):
        row = []
        for x in range(W):
            t = None
            if x in (0, W - 1) or y in (0, H - 1):
                t = 8  # stone wall
            elif x == GATE[0] and y != GATE[1]:
                t = 10  # hedge, with a gap for the gate
            px, py, pw, ph = POND
            if px <= x < px + pw and py <= y < py + ph:
                t = 11 if y == py else 4
            row.append(t)
        rows.append(row)
    return rows


def main():
    for sub in ("assets", "scripts", "scenes", "tests"):
        (OUT / sub).mkdir(parents=True, exist_ok=True)

    textures = ["topdown_tiles", "hero", "hero_sheet", "gem", "key", "lock_block", "spike_trap", "beetle", "stairs", "tree",
                "rock", "shrub", "scenery"]
    scripts = ["coin", "level_rules", "key", "lock_block", "hazard", "patrol", "goal", "sign", "best_time"]
    assets = []
    for key in textures:
        file, name, *_ = lib.SHARED_TEXTURES.get(key) or lib.LIBRARY_TEXTURES[key]
        shutil.copyfile(lib.LIB / "art" / file, OUT / "assets" / file)
        assets.append({"id": lib.TEX[key], "type": "texture", "name": name, "path": "assets/" + file,
                       "filter": "nearest"})
    for key in scripts:
        file, name, _ = lib.SHARED_SCRIPTS.get(key) or lib.LIBRARY_SCRIPTS[key]
        shutil.copyfile(lib.LIB / "scripts" / file, OUT / "scripts" / file)
        assets.append({"id": lib.SCRIPT[key], "type": "script", "name": name, "path": "scripts/" + file})
    # Shaders from the library (docs/shaders.md): the key has an outline, the gems shimmer.
    (OUT / "shaders").mkdir(parents=True, exist_ok=True)
    for key in ("outline", "shimmer"):
        file, name, _ = lib.LIBRARY_SHADERS[key]
        shutil.copyfile(lib.LIB / "shaders" / file, OUT / "shaders" / file)
        assets.append({"id": lib.SHADER[key], "type": "shader", "name": name, "path": "shaders/" + file})
    # What the tiles are (floors do not block, water is tagged): from the library.
    (OUT / "tilesets").mkdir(parents=True, exist_ok=True)
    shutil.copyfile(lib.LIB / "tilesets" / "topdown_tiles.tileset.json", OUT / "tilesets" / "topdown_tiles.tileset.json")
    assets.append({"id": lib.TILESET["topdown_tiles"], "type": "tileset", "name": "Top-down Tiles",
                   "path": "tilesets/topdown_tiles.tileset.json"})
    # The hero's animation clips come from the library (same ids).
    (OUT / "animations").mkdir(parents=True, exist_ok=True)
    for key in ("idle", "walk"):
        file = f"hero_{key}.anim.json"
        shutil.copyfile(lib.LIB / "animations" / file, OUT / "animations" / file)
        assets.append({"id": lib.CLIP["hero_" + key], "type": "animation", "name": f"Hero {key.title()}",
                       "path": "animations/" + file})
    # The sparkle effect comes from the platformer example; gems spawn it (prefabs below).
    shutil.copyfile(ROOT / "examples" / "platformer" / "scripts" / "sparkle.luau", OUT / "scripts" / "sparkle.luau")
    sparkle_script = gid("script/sparkle")
    assets.append({"id": sparkle_script, "type": "script", "name": "Sparkle", "path": "scripts/sparkle.luau"})
    prefab = {name: gid("asset/prefab/" + name) for name in ("gem", "sparkle")}
    assets.append({"id": prefab["gem"], "type": "prefab", "name": "Gem", "path": "prefabs/gem.prefab.json"})
    assets.append({"id": prefab["sparkle"], "type": "prefab", "name": "Sparkle", "path": "prefabs/sparkle.prefab.json"})
    sounds = {"coin": ("Gem", "coin.wav"), "key": ("Key", "key.wav"), "door": ("Gate", "door.wav"),
              "complete": ("Complete", "complete.wav"), "theme": ("Theme", "theme.ogg"),
              "typing": ("Typing", "typing.wav")}
    for key, (name, file) in sounds.items():
        assets.append({"id": gid("asset/sound/" + key), "type": "sound", "name": name, "path": "sounds/" + file})
    scene_id = gid("asset/garden")
    assets.append({"id": scene_id, "type": "scene", "name": "Garden", "path": "scenes/garden.scene.json"})

    T, S = lib.TEX, lib.SCRIPT
    hero_id = gid("entity/hero")

    def e(key, name, components, parent=None):
        out = {"id": gid("entity/" + key), "name": name}
        if parent:
            out["parent"] = gid("entity/" + parent)
        out["components"] = components
        return out

    def sprite(tex, size, source=None, layer=5):
        s = {"texture": T[tex], "size": size, "layer": layer}
        if source:
            s["source"] = source
        return s

    def trigger(size, offset=(0, 0)):
        return {"size": list(size), "offset": list(offset), "isTrigger": True}

    entities = [
        e("camera", "Main Camera", {"Transform": {"position": [160, 90]},
                                    "Camera": {"follow": hero_id, "zoom": 1, "clampToBounds": True}}),
        e("ground", "Ground", {"Transform": {"position": [0, 0]},
                               "Tilemap": {"tileset": T["topdown_tiles"], "tileSize": [16, 16], "tilesetColumns": 8,
                                           "solid": False, "layer": -10, "rows": lib.tile_rows(ground_rows())}}),
        e("walls", "Walls", {"Transform": {"position": [0, 0]},
                             "Tilemap": {"tileset": T["topdown_tiles"], "tileSize": [16, 16], "tilesetColumns": 8,
                                         "solid": True, "layer": 0, "rows": lib.tile_rows(wall_rows())}}),
        e("rules", "Level Rules", {"Scripts": [{"script": S["level_rules"], "properties": {
            "tag": "coin", "label": "GEMS", "message": "ALL GEMS FOUND!", "complete": False, "music": "Theme",
            "completeSound": "Complete", "scoreText": "Score"}},
            {"script": S["best_time"], "properties": {"board": "fastest"}}]}),
        # The score at the top of the screen, in the middle (the HUD): the
        # top-right corner is where phones show the touch controls' pause button.
        e("hud/score", "Score", {"Transform": {"position": [0, 6]},
                                 "Text": {"text": "SCORE 0", "anchor": "top", "align": "center",
                                          "color": "#fff3b0", "shadow": "#1d2b53", "screen": True}}),
        e("sign", "Sign", {"Transform": {"position": centre(4, 12)},
                           "Sprite": sprite("scenery", [16, 16], [16, 16, 16, 16], -1),
                           "BoxCollider": trigger((16, 16)),
                           "Scripts": [{"script": S["sign"], "properties": {
                               "message": "Find the key, open the gate, take the stairs!"}}]}),
        e("key", "Gold Key", {"Transform": {"position": centre(2, 1)},
                              "Sprite": {**sprite("key", [16, 16]), "shader": lib.SHADER["outline"],
                                         "shaderParams": ["edge=#fff6a0"]},
                              "BoxCollider": trigger((12, 8)),
                              "Scripts": [{"script": S["key"], "properties": {"keyName": "gold", "sound": "Key"}}]}),
        e("gate", "Gate", {"Transform": {"position": centre(*GATE)}, "Sprite": sprite("lock_block", [16, 16], layer=2),
                           "BoxCollider": {"size": [16, 16]},
                           "Scripts": [{"script": S["lock_block"], "properties": {"keyName": "gold", "sound": "Gate"}}]}),
        e("stairs", "Exit Stairs", {"Transform": {"position": centre(22, 12)},
                                    "Sprite": sprite("stairs", [16, 16], layer=1), "BoxCollider": trigger((10, 10)),
                                    "Scripts": [{"script": S["goal"],
                                                 "properties": {"message": "YOU ESCAPED THE GARDEN!"}}]}),
        e("gems", "Gems", {}),
    ]
    def gem(position):
        return {"Transform": {"position": position},
                "Sprite": {**sprite("gem", [16, 16], [0, 0, 16, 16]), "shader": lib.SHADER["shimmer"],
                           "shaderParams": ["speed=0.4", "strength=0.3"]},
                "SpriteAnimation": {"frames": [[k * 16, 0, 16, 16] for k in range(4)], "framesPerSecond": 6},
                "BoxCollider": trigger((10, 10)), "Tags": ["coin"],
                "Scripts": [{"script": S["coin"], "properties": {"value": 5, "effect": "Sparkle", "sound": "Gem"}}]}

    # Every gem is a copy of the Gem prefab; collected gems spawn the Sparkle prefab.
    for i, (cx, cy) in enumerate([(2, 7), (7, 7), (17, 7), (22, 2), (9, 13)], start=1):
        entities.append(e(f"gem/{i}", f"Gem {i}", {**gem(centre(cx, cy)), "PrefabInstance": {"prefab": prefab["gem"]}},
                          parent="gems"))
    (OUT / "prefabs").mkdir(parents=True, exist_ok=True)
    prefabs = {
        "gem": {"id": gid("prefab-entity/gem"), "name": "Gem", "components": gem([0, 0])},
        "sparkle": {"id": gid("prefab-entity/sparkle"), "name": "Sparkle", "components": {
            "Transform": {"position": [0, 0]},
            "Sprite": {"texture": T["gem"], "source": [0, 0, 16, 16], "size": [10, 10], "tint": "#e0fff8",
                       "layer": 20},
            "Scripts": [{"script": sparkle_script, "properties": {"lifetime": 0.35, "rise": 30}}]}},
    }
    for name, root in prefabs.items():
        doc = {"format": "px.prefab", "formatVersion": 1, "sceneFormatVersion": 3, "entities": [root]}
        (OUT / "prefabs" / f"{name}.prefab.json").write_text(example.dump_pretty(doc) + "\n")
    entities.append(e("hazards", "Hazards", {}))
    for i, (cx, cy) in enumerate([(21, 2), (22, 3), (21, 3)], start=1):
        entities.append(e(f"trap/{i}", "Spike Trap", {
            "Transform": {"position": centre(cx, cy)}, "Sprite": sprite("spike_trap", [16, 16], layer=1),
            "BoxCollider": trigger((12, 12)), "Scripts": [{"script": S["hazard"], "properties": {}}]},
            parent="hazards"))
    entities.append(e("beetle", "Beetle", {
        "Transform": {"position": centre(8, 10)},
        "Sprite": sprite("beetle", [16, 16], [0, 0, 16, 16], 6),
        "SpriteAnimation": {"frames": [[0, 0, 16, 16], [16, 0, 16, 16]], "framesPerSecond": 6},
        "BoxCollider": trigger((10, 10)),
        "Scripts": [{"script": S["patrol"], "properties": {"offset": [0, 48], "period": 3}},
                    {"script": S["hazard"], "properties": {}}]}, parent="hazards"))
    entities.append(e("nature", "Nature", {}))
    for i, (x, y) in enumerate([(296, 72), (248, 40), (232, 208), (312, 216)], start=1):
        entities.append(e(f"tree/{i}", "Tree", {
            "Transform": {"position": [x, y]}, "Sprite": sprite("tree", [32, 32], layer=8),
            "BoxCollider": {"size": [10, 8], "offset": [0, 10]}}, parent="nature"))
    for i, (cx, cy) in enumerate([(5, 10), (20, 9)], start=1):
        entities.append(e(f"rock/{i}", "Rock", {
            "Transform": {"position": centre(cx, cy)}, "Sprite": sprite("rock", [16, 16], layer=4),
            "BoxCollider": {"size": [12, 10], "offset": [0, 2]}}, parent="nature"))
    for i, (cx, cy) in enumerate([(11, 13), (9, 2), (15, 11), (19, 13)], start=1):
        entities.append(e(f"shrub/{i}", "Shrub", {
            "Transform": {"position": centre(cx, cy)}, "Sprite": sprite("shrub", [16, 16], layer=4)},
            parent="nature"))
    entities.append(e("hero", "Hero", {
        "Transform": {"position": centre(2, 12)}, "Sprite": sprite("hero_sheet", [16, 16], [0, 0, 16, 16], layer=10),
        "Animator": {"idle": lib.CLIP["hero_idle"], "run": lib.CLIP["hero_walk"]},
        "BoxCollider": {"size": [10, 8], "offset": [0, 4]}, "KinematicBody": {}, "TopDownController": {},
        "Player": {}}))
    assert entities[-1]["id"] == hero_id

    scene = {"format": "px.scene", "formatVersion": 3, "name": "Garden",
             "settings": {"backgroundColor": "#3e8e41"}, "entities": entities}
    (OUT / "scenes" / "garden.scene.json").write_text(example.dump_pretty(scene) + "\n")
    project = {
        "format": "px.project", "formatVersion": 2, "id": gid("project"), "name": "Example Top-down",
        "description": "Explore a little garden from above: collect the gems, find the gold key to open the gate and reach the stairs, and watch out for spike traps and the beetle. It is an example that comes with Project Pixel: open it in Studio to see how it is made.",
        "engineVersion": "0.8.0", "startScene": scene_id,
        "settings": {"gameType": "topdown", "tickRate": 60,
                     "display": {"virtualResolution": [320, 180], "scaling": "integer", "windowScale": 3,
                                 "fit": "expand", "screenScale": {"phones": 1.5}},
                     "scripting": {"apiVersion": 1}},
        "input": {"actions": {"move_left": ["Left", "A"], "move_right": ["Right", "D"],
                              "move_up": ["Up", "W"], "move_down": ["Down", "S"]}},
        "leaderboards": [{"id": "fastest", "title": "Fastest gem hunt", "order": "lowest", "format": "time"}],
        "assets": assets,
    }
    (OUT / "project.json").write_text(example.dump_pretty(project) + "\n")
    print(f"Wrote {OUT}")
    build = ROOT / "build"
    tools = list(build.glob("*/apps/headless/px-headless")) + list(build.glob("*/apps/headless/px-headless.exe"))
    tools.sort(key=lambda p: p.stat().st_mtime, reverse=True)
    if tools:
        subprocess.run([str(tools[0]), str(OUT), "--resave"], check=True)
    else:
        print("Build px-headless and run: px-headless examples/topdown --resave")


if __name__ == "__main__":
    main()
