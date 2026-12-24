#!/usr/bin/env python3
"""Generates Studio's starter library in library/.

The library is what Studio's Toolbox offers: images, tilesets, Luau
behaviours and ready-made objects (a coin with its collider, animation and
script; a patrolling enemy; a locked block and its key; ...). Inserting an
object copies the files it needs into the project, keeping their ids, so
inserting the same thing twice never duplicates files.

Produces:
  library/art/*.png                 images (platformer art is shared with examples/platformer)
  library/scripts/*.luau            behaviours (the hand-written ones are not generated;
                                    coin, level_rules and moving_platform are copied from the example)
  library/shaders/*.shader          ready-made shaders (hand-written, not generated)
  library/objects/*.entities.json   ready-made objects ("px.entities" documents, like Studio's clipboard)
  library/library.json              the index (format "px.library")

Ids are deterministic (UUIDv5), and assets shared with the platformer example
keep the example's ids, so a project made from that example already has them.

Requires Pillow:  python3 -m pip install pillow
Usage:            python3 tools/generate_library.py
"""

import json
import pathlib
import shutil
import uuid

import generate_example_project as example
import library_art
import make_avatar_items

ROOT = pathlib.Path(__file__).resolve().parent.parent
LIB = ROOT / "library"
EXAMPLE = ROOT / "examples" / "platformer"
NS = uuid.UUID("0c1a9a3e-56f1-4f0c-9d0e-7b7f3c2a8e41")

P, T = "platformer", "topdown"
BOTH = [P, T]


def lid(name: str) -> str:
    return str(uuid.uuid5(NS, name))


# --------------------------------------------------------------------------- assets

# key: (file, type, display name, category, game types, extra)
# Platformer art and three scripts come from the example (same files, same ids).
SHARED_TEXTURES = {
    "tiles": ("tiles.png", "Platformer Tiles", "Tiles", [P], {"tileSize": [16, 16], "tilesetColumns": 4}),
    "player": ("player.png", "Platformer Hero", "Characters", [P], {}),
    "coin": ("coin.png", "Coin", "Items", BOTH, {}),
    "scenery": ("scenery.png", "Scenery", "Decoration", [P], {}),
    "platform": ("platform.png", "Platform", "Platforms", [P], {}),
    "player_sheet": ("player_sheet.png", "Platformer Hero Sheet", "Characters", [P], {}),
}
# Animation clips: the platformer hero's come from the example, the top-down hero's are made here.
SHARED_ANIMATIONS = {name: f"player_{name}.anim.json" for name in example.PLAYER_CLIPS}
SHARED_SCRIPTS = {
    "coin": ("coin.luau", "Coin", "Collect a coin: adds points, then disappears"),
    "level_rules": ("level_rules.luau", "Level Rules", "Counts collected coins and can end the level"),
    "moving_platform": ("moving_platform.luau", "Moving Platform", "Glides back and forth, carrying riders"),
    "best_time": ("best_time.luau", "Best Time", "Puts each player's time on a leaderboard when the level is complete"),
}
LIBRARY_TEXTURES = {
    "topdown_tiles": ("topdown_tiles.png", "Top-down Tiles", "Tiles", [T],
                      {"tileSize": [16, 16], "tilesetColumns": 8}),
    "hero": ("hero.png", "Top-down Hero", "Characters", [T], {}),
    "hero_sheet": ("hero_sheet.png", "Top-down Hero Sheet", "Characters", [T], {}),
    "slime": ("slime.png", "Slime", "Enemies", [P], {}),
    "beetle": ("beetle.png", "Beetle", "Enemies", [T], {}),
    "gem": ("gem.png", "Gem", "Items", BOTH, {}),
    "key": ("key.png", "Key", "Items", BOTH, {}),
    "lock_block": ("lock_block.png", "Lock Block", "Items", BOTH, {}),
    "spikes": ("spikes.png", "Spikes", "Hazards", [P], {}),
    "spike_trap": ("spike_trap.png", "Spike Trap", "Hazards", [T], {}),
    "spring": ("spring.png", "Spring", "Platforms", [P], {}),
    "checkpoint": ("checkpoint.png", "Checkpoint", "Goals", BOTH, {}),
    "goal_flag": ("goal_flag.png", "Goal Flag", "Goals", [P], {}),
    "stairs": ("stairs.png", "Stairs", "Goals", [T], {}),
    "tree": ("tree.png", "Tree", "Decoration", [T], {}),
    "rock": ("rock.png", "Rock", "Decoration", [T], {}),
    "shrub": ("shrub.png", "Shrub", "Decoration", [T], {}),
    "avatar_icon": ("avatar_icon.png", "Avatar Hero", "Characters", BOTH, {}),
    "torch": ("torch.png", "Torch", "Effects", BOTH, {}),
    "ball": ("ball.png", "Ball", "Physics", BOTH, {}),
    "barrel": ("barrel.png", "Barrel", "Physics", BOTH, {}),
    "boulder": ("boulder.png", "Boulder", "Physics", BOTH, {}),
    "plank": ("plank.png", "Plank", "Physics", [P], {}),
    "log": ("log.png", "Log", "Physics", [P], {}),
    "ramp": ("ramp.png", "Ramp", "Platforms", [P], {}),
    "hill": ("hill.png", "Hill", "Ground", [P], {}),
}
LIBRARY_SCRIPTS = {
    "hazard": ("hazard.luau", "Hazard", "Sends the player back to its spawn point on touch"),
    "patrol": ("patrol.luau", "Patrol", "Walks back and forth"),
    "spring": ("spring.luau", "Spring", "Launches what lands on it"),
    "goal": ("goal.luau", "Goal", "Completes the level when the player arrives"),
    "checkpoint": ("checkpoint.luau", "Checkpoint", "The player respawns here from now on"),
    "key": ("key.luau", "Key", "Picked up; opens lock blocks with the same name"),
    "lock_block": ("lock_block.luau", "Lock Block", "Disappears when its key is collected"),
    "sign": ("sign.luau", "Sign", "Shows a message while the player stands at it"),
    "shop": ("shop.luau", "Shop", "Offers something the game sells (Project Settings: Store) on touch"),
    "chaser": ("chaser.luau", "Chaser", "Goes after the nearest player, around walls (top-down)"),
}
# Ready-made shaders (docs/shaders.md), hand-written in library/shaders; the test
# games and the top-down example use the same files.
LIBRARY_SHADERS = {
    "outline": ("outline.shader", "Outline", "A line of colour around the sprite's shape"),
    "flash": ("flash.shader", "Flash", "Turns the sprite towards a colour (a script sets amount for a hit)"),
    "shimmer": ("shimmer.shader", "Shimmer", "A band of light sweeps across the sprite again and again"),
    "grey": ("grey.shader", "Grey", "Takes the colour away (frozen, locked, out of reach)"),
    "swap": ("swap.shader", "Colour Swap", "One colour of the picture becomes another (team colours)"),
    "dissolve": ("dissolve.shader", "Dissolve", "The sprite breaks up into pieces as amount goes from 0 to 1"),
    "scanlines": ("scanlines.shader", "Scan Lines", "Every other row a little darker, like an old screen"),
}

TEX = {k: example.gid("asset/" + k) for k in SHARED_TEXTURES}
TEX.update({k: lid("asset/texture/" + k) for k in LIBRARY_TEXTURES})
SCRIPT = {k: example.gid("script/" + k) for k in SHARED_SCRIPTS}
CLIP = {"player_" + k: example.gid("asset/animation/player_" + k) for k in SHARED_ANIMATIONS}
# Tilesets (what each tile is): the platformer's comes from the example.
TILESET = {"tiles": example.gid("asset/tileset/tiles"), "topdown_tiles": lid("asset/tileset/topdown_tiles")}
# Top-down tiles: floors do not block (so one solid tilemap can hold floors and walls), water is tagged.
TOPDOWN_TILE_INFO = [{"tile": t, "collision": "none"} for t in (0, 1, 2, 3, 5, 6, 7, 12, 14, 15)] + [
    {"tile": 4, "collision": "solid", "tags": ["water"]},
    {"tile": 11, "collision": "solid", "tags": ["water"]},
]
CLIP.update({"hero_" + k: lid("asset/animation/hero_" + k) for k in library_art.HERO_CLIPS})
SCRIPT.update({k: lid("asset/script/" + k) for k in LIBRARY_SCRIPTS})
SHADER = {k: lid("asset/shader/" + k) for k in LIBRARY_SHADERS}


# --------------------------------------------------------------------------- components

def transform(x=0, y=0):
    return {"Transform": {"position": [x, y]}}


def sprite(texture, size, source=None, layer=5, pivot=None):
    s = {"texture": TEX[texture], "size": list(size), "layer": layer}
    if pivot:
        s["pivot"] = list(pivot)
    if source:
        s["source"] = list(source)
    return {"Sprite": s}


def animation(frames, fps=8):
    return {"SpriteAnimation": {"frames": [list(f) for f in frames], "framesPerSecond": fps}}


def collider(size, offset=(0, 0), trigger=False, upright=False):
    c = {"size": list(size), "offset": list(offset), "isTrigger": trigger}
    if upright:  # characters: it stays as it is, however the picture is turned
        c["upright"] = True
    return {"BoxCollider": c}


def circle(radius):
    return {"CircleCollider": {"radius": radius, "offset": [0, 0], "isTrigger": False}}


def capsule(size):
    return {"CapsuleCollider": {"size": list(size), "offset": [0, 0], "isTrigger": False}}


def polygon(points):
    return {"PolygonCollider": {"points": [list(p) for p in points], "offset": [0, 0], "isTrigger": False}}


def body(**settings):
    return {"PhysicsBody": settings}


def scripts(*items):
    return {"Scripts": [{"script": SCRIPT[name], "properties": props} for name, props in items]}


def strip(n, w=16, h=16):
    return [[i * w, 0, w, h] for i in range(n)]


def entity(key, name, *component_dicts, parent=None):
    components = {}
    for c in component_dicts:
        components.update(c)
    e = {"id": lid("object/entity/" + key), "name": name}
    if parent:
        e["parent"] = lid("object/entity/" + parent)
    e["components"] = components
    return e


def scatter(x, y, one_in):
    """True for about one cell in `one_in`, spread without visible lines (an integer hash)."""
    h = (x * 374761393 + y * 668265263) & 0xFFFFFFFF
    h = ((h ^ (h >> 13)) * 1274126177) & 0xFFFFFFFF
    return (h ^ (h >> 16)) % one_in == 0


def tile_rows(grid):
    return [" ".join("." if t is None else str(t) for t in row) for row in grid]


def tilemap(texture, columns, grid, solid, layer):
    return {"Tilemap": {"tileset": TEX[texture], "tileSize": [16, 16], "tilesetColumns": columns,
                        "solid": solid, "layer": layer, "rows": tile_rows(grid)}}


# --------------------------------------------------------------------------- objects

def objects():
    """(key, name, category, game types, description, icon (texture, source), entities)."""
    out = []

    def add(key, name, category, types, description, icon, *entities):
        out.append((key, name, category, types, description, icon, list(entities)))

    # Characters. (Studio's Create > Player makes the same for the project's game type.)
    add("platformer_player", "Platformer Hero", "Characters", [P],
        "The player: runs and jumps with the arrow keys and Space.", ("player", None),
        entity("platformer_player", "Player", transform(), sprite("player_sheet", (16, 16), (0, 0, 16, 16), layer=10),
               {"Animator": {k: CLIP["player_" + k] for k in ("idle", "run", "jump", "fall")}},
               collider((10, 14), (0, 1), upright=True), {"KinematicBody": {}}, {"PlatformerController": {}},
               {"Player": {}}))
    add("topdown_player", "Top-down Hero", "Characters", [T],
        "The player: walks in every direction with the arrow keys or WASD.", ("hero", None),
        entity("topdown_player", "Player", transform(), sprite("hero_sheet", (16, 16), (0, 0, 16, 16), layer=10),
               {"Animator": {"idle": CLIP["hero_idle"], "run": CLIP["hero_walk"]}},
               collider((10, 8), (0, 4), upright=True), {"KinematicBody": {}}, {"TopDownController": {}},
               {"Player": {}}))

    # Avatar heroes (docs/avatars.md): each player looks like their own avatar from the website.
    add("platformer_avatar", "Avatar Hero", "Characters", [P],
        "The player, looking like each player's own avatar from the website: runs and jumps with the arrow "
        "keys and Space.", ("avatar_icon", None),
        entity("platformer_avatar", "Player", transform(), {"Avatar": {"layer": 10}},
               collider((10, 26), (0, 2), upright=True), {"KinematicBody": {}}, {"PlatformerController": {}},
               {"Player": {}}))
    add("topdown_avatar", "Avatar Hero", "Characters", [T],
        "The player, looking like each player's own avatar from the website: walks in every direction and "
        "turns to face the way it goes.", ("avatar_icon", None),
        entity("topdown_avatar", "Player", transform(), {"Avatar": {"layer": 10, "facing": "down"}},
               collider((10, 8), (0, 11), upright=True), {"KinematicBody": {}}, {"TopDownController": {}},
               {"Player": {}}))

    # Items.
    add("coin", "Coin", "Items", BOTH, "Collect for 1 point. Counted by Level Rules.", ("coin", (0, 0, 16, 16)),
        entity("coin", "Coin", transform(), sprite("coin", (16, 16), (0, 0, 16, 16)), animation(strip(4)),
               collider((10, 12), trigger=True), {"Tags": ["coin"]}, scripts(("coin", {"value": 1}))))
    add("gem", "Gem", "Items", BOTH, "Collect for 5 points. Counted by Level Rules like coins.",
        ("gem", (0, 0, 16, 16)),
        entity("gem", "Gem", transform(), sprite("gem", (16, 16), (0, 0, 16, 16)), animation(strip(4), 6),
               collider((10, 10), trigger=True), {"Tags": ["coin"]}, scripts(("coin", {"value": 5}))))
    add("key", "Key", "Items", BOTH, "Picked up by the player; opens Lock Blocks with the same key name.",
        ("key", None),
        entity("key", "Key", transform(), sprite("key", (16, 16)), collider((12, 8), trigger=True),
               scripts(("key", {"keyName": "gold"}))))
    add("lock_block", "Lock Block", "Items", BOTH, "A solid block that disappears when its Key is collected.",
        ("lock_block", None),
        entity("lock_block", "Lock Block", transform(), sprite("lock_block", (16, 16), layer=2),
               collider((16, 16)), scripts(("lock_block", {"keyName": "gold"}))))

    # Hazards and enemies.
    add("spikes", "Spikes", "Hazards", [P], "Touching them sends the player back to its spawn point.",
        ("spikes", None),
        entity("spikes", "Spikes", transform(), sprite("spikes", (16, 16), layer=2),
               collider((14, 8), (0, 4), trigger=True), scripts(("hazard", {}))))
    add("spike_trap", "Spike Trap", "Hazards", [T], "Stepping on it sends the player back to its spawn point.",
        ("spike_trap", None),
        entity("spike_trap", "Spike Trap", transform(), sprite("spike_trap", (16, 16), layer=1),
               collider((12, 12), trigger=True), scripts(("hazard", {}))))
    add("slime", "Slime", "Enemies", [P], "Patrols left and right; touching it sends the player back.",
        ("slime", (0, 0, 16, 16)),
        entity("slime", "Slime", transform(), sprite("slime", (16, 16), (0, 0, 16, 16), layer=6),
               animation(strip(2), 3), collider((12, 9), (0, 3), trigger=True),
               scripts(("patrol", {"offset": [48, 0], "period": 3}), ("hazard", {}))))
    add("hunter", "Hunting Beetle", "Enemies", [T],
        "Goes after the player when they come near, finding its way around walls; touching it sends them back.",
        ("beetle", (0, 0, 16, 16)),
        entity("hunter", "Hunting Beetle", transform(), sprite("beetle", (16, 16), (0, 0, 16, 16), layer=6),
               animation(strip(2), 8), collider((10, 10), trigger=True, upright=True), {"KinematicBody": {}},
               scripts(("chaser", {"speed": 40, "range": 120}), ("hazard", {}))))
    add("beetle", "Beetle", "Enemies", [T], "Patrols up and down; touching it sends the player back.",
        ("beetle", (0, 0, 16, 16)),
        entity("beetle", "Beetle", transform(), sprite("beetle", (16, 16), (0, 0, 16, 16), layer=6),
               animation(strip(2), 6), collider((10, 10), trigger=True),
               scripts(("patrol", {"offset": [0, 48], "period": 3}), ("hazard", {}))))

    # Platforms.
    add("spring", "Spring", "Platforms", [P], "Launches the player high into the air.", ("spring", None),
        entity("spring", "Spring", transform(), sprite("spring", (16, 16), layer=2),
               collider((12, 6), (0, 3), trigger=True), scripts(("spring", {"strength": 420}))))
    add("moving_platform", "Moving Platform", "Platforms", [P], "Glides back and forth, carrying the player.",
        ("platform", None),
        entity("moving_platform", "Moving Platform", transform(), sprite("platform", (48, 16), layer=1),
               collider((48, 16)), scripts(("moving_platform", {"offset": [80, 0], "period": 4}))))
    add("crate", "Crate", "Platforms", BOTH, "A solid block to stand on or walk around.", ("tiles", (48, 0, 16, 16)),
        entity("crate", "Crate", transform(), sprite("tiles", (16, 16), (48, 0, 16, 16), layer=2),
               collider((16, 16))))
    add("ramp", "Ramp", "Platforms", [P],
        "A wooden slope to walk up, and for things to roll down. Turn it, mirror it or make it longer in Properties "
        "(its shape is a Polygon Collider).", ("ramp", None),
        # Its position is the middle of its lowest row of tiles: dropped on the grid it stands on the ground.
        entity("ramp", "Ramp", transform(), sprite("ramp", (48, 24), layer=2, pivot=(0.5, 0.6666667)),
               polygon([(24, -16), (24, 8), (-24, 8)])))

    # Things the physics moves (docs/physics.md): they fall, roll, tip over, bounce and stack, and characters push
    # them. In games seen from above nothing pulls them down, and the floor slows them.
    add("push_crate", "Pushable Crate", "Physics", [P],
        "A crate that falls and can be pushed: walk into it. Stand on it to reach higher. It never tips over.",
        ("tiles", (48, 0, 16, 16)),
        entity("push_crate", "Pushable Crate", transform(), sprite("tiles", (16, 16), (48, 0, 16, 16), layer=2),
               collider((16, 16)), body(gravity=900, friction=900, mass=1.5, turns=False)))
    add("push_block", "Pushable Block", "Physics", [T],
        "A heavy block the player pushes by walking into it: puzzles, blocking paths.",
        ("topdown_tiles", (0, 16, 16, 16)),
        entity("push_block", "Pushable Block", transform(), sprite("topdown_tiles", (16, 16), (0, 16, 16, 16), layer=2),
               collider((15, 15)), body(gravity=0, friction=900, mass=2, turns=False)))
    add("loose_crate", "Loose Crate", "Physics", [P],
        "A light crate that tumbles: it slides, tips over edges and falls on its side. Good for stacks to knock over.",
        ("tiles", (48, 0, 16, 16)),
        entity("loose_crate", "Loose Crate", transform(), sprite("tiles", (16, 16), (48, 0, 16, 16), layer=2),
               collider((16, 16)), body(friction=500, bounce=0.1, mass=0.5)))
    add("loose_crate_topdown", "Loose Crate", "Physics", [T],
        "A light crate that slides and turns when it is pushed at a corner.", ("tiles", (48, 0, 16, 16)),
        entity("loose_crate_topdown", "Loose Crate", transform(),
               sprite("tiles", (16, 16), (48, 0, 16, 16), layer=2), collider((16, 16)),
               body(gravity=0, friction=300, bounce=0.2, mass=0.5)))
    add("ball", "Ball", "Physics", [P], "A ball that rolls and bounces: push it, or drop it from high up.",
        ("ball", None),
        entity("ball", "Ball", transform(), sprite("ball", (16, 16), layer=3), circle(8),
               body(bounce=0.7, friction=600, rollingFriction=25, mass=0.4)))
    add("ball_topdown", "Ball", "Physics", [T], "A ball to kick around: walk into it. It bounces off walls.",
        ("ball", None),
        entity("ball_topdown", "Ball", transform(), sprite("ball", (16, 16), layer=3), circle(8),
               body(gravity=0, bounce=0.8, friction=45, mass=0.4)))
    add("barrel", "Barrel", "Physics", [P], "A barrel on its side: it rolls down slopes and over whatever is there.",
        ("barrel", None),
        entity("barrel", "Barrel", transform(), sprite("barrel", (16, 16), layer=3), circle(8),
               body(bounce=0.15, friction=700, rollingFriction=15, mass=1.5)))
    add("barrel_topdown", "Barrel", "Physics", [T], "A barrel to push out of the way; it does not catch on corners.",
        ("barrel", None),
        entity("barrel_topdown", "Barrel", transform(), sprite("barrel", (16, 16), layer=3), circle(8),
               body(gravity=0, bounce=0.2, friction=300, mass=1.5)))
    add("boulder", "Boulder", "Physics", [P],
        "A heavy round rock: hard to get moving, and hard to stop. It throws crates aside.", ("boulder", None),
        entity("boulder", "Boulder", transform(), sprite("boulder", (32, 32), layer=3), circle(16),
               body(bounce=0.05, friction=500, rollingFriction=10, mass=8)))
    add("boulder_topdown", "Boulder", "Physics", [T], "A heavy round rock: it takes a while to push it away.",
        ("boulder", None),
        entity("boulder_topdown", "Boulder", transform(), sprite("boulder", (32, 32), layer=3), circle(16),
               body(gravity=0, bounce=0.05, friction=250, mass=8)))
    add("plank", "Plank", "Physics", [P],
        "A long board to build with: on two crates it is a table, over a barrel a seesaw. It tips where somebody "
        "stands.", ("plank", None),
        entity("plank", "Plank", transform(), sprite("plank", (48, 8), layer=2), collider((48, 8)),
               body(friction=500, mass=0.7)))
    add("log", "Log", "Physics", [P], "A piece of a tree with round ends (a Capsule Collider): it slides and tips.",
        ("log", None),
        entity("log", "Log", transform(), sprite("log", (32, 12), layer=2), capsule((32, 12)),
               body(friction=700, mass=2)))

    # Goals and rules.
    add("checkpoint", "Checkpoint", "Goals", BOTH, "After touching it, the player respawns here.",
        ("checkpoint", (0, 0, 16, 16)),
        entity("checkpoint", "Checkpoint", transform(), sprite("checkpoint", (16, 16), (0, 0, 16, 16), layer=2),
               animation(strip(2), 3), collider((10, 16), trigger=True), scripts(("checkpoint", {}))))
    add("goal_flag", "Goal Flag", "Goals", [P], "Reaching it completes the level.", ("goal_flag", None),
        entity("goal_flag", "Goal Flag", transform(), sprite("goal_flag", (16, 32), layer=2),
               collider((10, 28), (0, 2), trigger=True), scripts(("goal", {"message": "LEVEL COMPLETE!"}))))
    add("stairs", "Exit Stairs", "Goals", [T], "Reaching them completes the level.", ("stairs", None),
        entity("stairs", "Exit Stairs", transform(), sprite("stairs", (16, 16), layer=1),
               collider((10, 10), trigger=True), scripts(("goal", {"message": "LEVEL COMPLETE!"}))))
    add("level_rules", "Collect-All Rules", "Goals", BOTH,
        "Shows how many coins and gems are left on the HUD and completes the level when all are collected.",
        ("coin", (0, 0, 16, 16)),
        entity("level_rules", "Level Rules",
               scripts(("level_rules", {"tag": "coin", "label": "COINS", "message": "ALL COINS COLLECTED!",
                                        "complete": True}))))
    add("sign", "Sign", "Goals", BOTH, "Shows a message while the player stands at it.", ("scenery", (16, 16, 16, 16)),
        entity("sign", "Sign", transform(), sprite("scenery", (16, 16), (16, 16, 16, 16), layer=-1),
               collider((16, 16), trigger=True), scripts(("sign", {"message": "Hello! Collect everything you can."}))))
    add("shop_sign", "Shop Sign", "Goals", BOTH,
        "Offers something the game sells when the player touches it. Add the product in Project Settings (Store) first.",
        ("scenery", (16, 16, 16, 16)),
        entity("shop_sign", "Shop Sign", transform(), sprite("scenery", (16, 16), (16, 16, 16, 16), layer=-1),
               collider((16, 16), trigger=True), scripts(("shop", {"product": "item_1", "thanks": "Thank you!"}))))

    # Effects: light, darkness, particles.
    flame = {"rate": 28, "lifetime": 0.7, "lifetimeVariance": 0.3, "speed": 20, "speedVariance": 0.4,
             "direction": -90, "spread": 36, "area": [4, 2], "startSize": 3, "endSize": 1,
             "startColor": "#ffd24aff", "endColor": "#ff3c1400", "maxParticles": 60, "layer": 6, "additive": True}
    add("torch", "Torch", "Effects", BOTH,
        "A flickering torch: a light that shows in the dark (add Darkness too) and flame particles.",
        ("torch", None),
        entity("torch", "Torch", transform(), sprite("torch", (16, 16), layer=1),
               {"Light": {"color": "#ffc078", "radius": 72, "intensity": 1.3, "offset": [0, -4], "flicker": 0.5}},
               {"ParticleEmitter": dict(flame)}))
    add("darkness", "Darkness", "Effects", BOTH,
        "Makes the level dark: only lights (Torch, or a Light on the player) show the way. Change its ambient "
        "colour for dusk or night.",
        ("torch", None),
        entity("darkness", "Darkness", {"Lighting": {"ambient": "#26264a"}}))
    # Soft light and shadows (docs/lighting.md).
    add("spotlight", "Spotlight", "Effects", BOTH,
        "A light that shines one way, in a cone: turn it to aim it (its angle says where it points). Things with "
        "a Shadow Caster stop its light. Add Darkness too.",
        ("torch", None),
        entity("spotlight", "Spotlight", transform(), sprite("torch", (16, 16), layer=1),
               {"Light": {"color": "#e0f0ff", "radius": 128, "intensity": 1.2, "cone": 60, "angle": 90,
                          "coneSoftness": 0.3, "size": 4}}))
    add("sunlight", "Sunlight", "Effects", BOTH,
        "Light from far away over the whole level, falling one way, with long shadows from everything that has a "
        "Shadow Caster. Add Darkness too (a dusk colour looks best).",
        ("torch", None),
        entity("sunlight", "Sunlight", transform(),
               {"Light": {"kind": "sun", "color": "#ffe2b8", "intensity": 0.6, "angle": 60, "size": 3,
                          "shadowLength": 32}}))
    add("shadow_block", "Shadow Block", "Effects", BOTH,
        "A solid block that stops light: lights behind it cast its shadow. Give anything a Shadow Caster to do "
        "the same (a box, a circle, the outline of its picture, or a tilemap's solid tiles).",
        ("lock_block", None),
        entity("shadow_block", "Shadow Block", transform(), sprite("lock_block", (16, 16), layer=2),
               collider((16, 16)), {"ShadowCaster": {"shape": "box"}}))
    add("sparkles", "Sparkles", "Effects", BOTH,
        "Glittering particles rising from a spot: treasure, magic, a portal.", ("gem", (0, 0, 16, 16)),
        entity("sparkles", "Sparkles", transform(),
               {"ParticleEmitter": {"rate": 8, "lifetime": 1.2, "speed": 10, "spread": 360, "area": [14, 10],
                                    "startSize": 2, "endSize": 0, "startColor": "#fff7b0ff", "endColor": "#7ad7ff00",
                                    "layer": 7, "additive": True}}))

    # Game UI on the screen.
    add("health_bar", "Health Bar", "UI", BOTH,
        "A bar on the screen, top left. Scripts set how full it is: "
        "World.find(\"Health Bar\"):set(\"Bar\", \"value\", 2).",
        ("torch", None),
        entity("health_bar", "Health Bar", transform(8, 8),
               {"Bar": {"value": 3, "max": 3, "size": [60, 6], "anchor": "top-left", "screen": True,
                        "fillColor": "#e2445a", "backColor": "#1a1a2ae0", "borderColor": "#ffffffa0"}}))
    add("button", "Button", "UI", BOTH,
        "A button on the screen, bottom right. Clicking or tapping it presses an input action (set its action; "
        "scripts read it with Input.wasPressed).",
        ("torch", None),
        entity("button", "Button", transform(-8, -8),
               {"Button": {"label": "JUMP", "action": "jump", "size": [56, 18], "anchor": "bottom-right"}}))

    # Ground and walls.
    ground = [[0] * 16, [1] * 16, [6] * 16]
    add("ground_strip", "Ground", "Ground", [P], "A solid strip of grass and dirt, 16 tiles wide. Paint more in it.",
        ("tiles", (0, 0, 16, 16)),
        entity("ground_strip", "Ground", transform(), tilemap("tiles", 4, ground, True, 0)))
    # As high as tools/library_art.py draws it, down to where its picture ends in the ground.
    outline = [(x - 64, round(8 - library_art.hill_height(x), 2)) for x in range(0, 129, 8)]
    add("hill", "Hill", "Ground", [P],
        "A round grassy hill to walk over, and for balls to roll down. Drop it just above the ground: its lowest row "
        "of tiles covers the grass. Its shape is a Polygon Collider.", ("hill", None),
        entity("hill", "Hill", transform(), sprite("hill", (128, 48), layer=1),
               polygon(outline + [(64, 24), (-64, 24)])))
    meadow = [[1 if scatter(x, y, 10) else 0 for x in range(20)] for y in range(12)]
    add("meadow", "Meadow", "Ground", [T], "A 20 x 12 field of grass to walk on (not solid).",
        ("topdown_tiles", (0, 0, 16, 16)),
        entity("meadow", "Meadow", transform(), tilemap("topdown_tiles", 8, meadow, False, -10)))
    walls = [[8 if x in (0, 19) or y in (0, 11) else None for x in range(20)] for y in range(12)]
    add("wall_ring", "Wall Ring", "Ground", [T], "Solid stone walls around a 20 x 12 area. Paint more in it.",
        ("topdown_tiles", (0, 16, 16, 16)),
        entity("wall_ring", "Walls", transform(), tilemap("topdown_tiles", 8, walls, True, 0)))
    pond = [[11] * 4] + [[4] * 4 for _ in range(2)]
    add("pond", "Pond", "Ground", [T], "A small pond; the water is solid.", ("topdown_tiles", (64, 0, 16, 16)),
        entity("pond", "Pond", transform(), tilemap("topdown_tiles", 8, pond, True, -5)))

    # Decoration.
    add("cloud", "Cloud", "Decoration", [P], "A cloud in the background.", ("scenery", (0, 0, 32, 16)),
        entity("cloud", "Cloud", transform(), sprite("scenery", (32, 16), (0, 0, 32, 16), layer=-20)))
    add("bush", "Bush", "Decoration", [P], "A bush to stand in front of.", ("scenery", (32, 0, 32, 16)),
        entity("bush", "Bush", transform(), sprite("scenery", (32, 16), (32, 0, 32, 16), layer=-1)))
    add("flowers", "Flowers", "Decoration", BOTH, "A few flowers.", ("scenery", (0, 16, 16, 16)),
        entity("flowers", "Flowers", transform(), sprite("scenery", (16, 16), (0, 16, 16, 16), layer=-1)))
    add("tree", "Tree", "Decoration", [T], "A tree; its trunk is solid.", ("tree", None),
        entity("tree", "Tree", transform(), sprite("tree", (32, 32), layer=8), collider((10, 8), (0, 10))))
    add("rock", "Rock", "Decoration", [T], "A solid rock.", ("rock", None),
        entity("rock", "Rock", transform(), sprite("rock", (16, 16), layer=4), collider((12, 10), (0, 2))))
    add("shrub", "Shrub", "Decoration", [T], "A small berry bush (not solid).", ("shrub", None),
        entity("shrub", "Shrub", transform(), sprite("shrub", (16, 16), layer=4)))
    return out


# --------------------------------------------------------------------------- output

def main():
    for sub in ("art", "objects", "animations", "tilesets"):
        if (LIB / sub).exists():
            shutil.rmtree(LIB / sub)
        (LIB / sub).mkdir(parents=True)
    (LIB / "scripts").mkdir(parents=True, exist_ok=True)

    assets = []
    for key, (file, name, category, types, extra) in SHARED_TEXTURES.items():
        shutil.copyfile(EXAMPLE / "assets" / file, LIB / "art" / file)
        assets.append({"id": TEX[key], "type": "texture", "name": name, "path": "art/" + file, "filter": "nearest",
                       "category": category, "gameTypes": types, **extra})
    images = library_art.make_all()
    images["avatar_icon.png"] = make_avatar_items.figure()  # Toolbox picture of the avatar heroes
    for key, (file, name, category, types, extra) in LIBRARY_TEXTURES.items():
        images[file].save(LIB / "art" / file)
        assets.append({"id": TEX[key], "type": "texture", "name": name, "path": "art/" + file, "filter": "nearest",
                       "category": category, "gameTypes": types, **extra})
    for key, (file, name, description) in SHARED_SCRIPTS.items():
        shutil.copyfile(EXAMPLE / "scripts" / file, LIB / "scripts" / file)
        assets.append({"id": SCRIPT[key], "type": "script", "name": name, "path": "scripts/" + file,
                       "category": "Behaviours", "gameTypes": BOTH, "description": description})
    (LIB / "animations").mkdir(parents=True, exist_ok=True)
    for key, file in SHARED_ANIMATIONS.items():
        shutil.copyfile(EXAMPLE / "animations" / file, LIB / "animations" / file)
        assets.append({"id": CLIP["player_" + key], "type": "animation", "name": f"Platformer Hero {key.title()}",
                       "path": "animations/" + file, "category": "Characters", "gameTypes": [P]})
    for key, (frames, fps, loop) in library_art.HERO_CLIPS.items():
        doc = example.clip_document(TEX["hero_sheet"], frames, fps, loop)
        (LIB / "animations" / f"hero_{key}.anim.json").write_text(example.dump_pretty(doc) + "\n")
        assets.append({"id": CLIP["hero_" + key], "type": "animation", "name": f"Top-down Hero {key.title()}",
                       "path": f"animations/hero_{key}.anim.json", "category": "Characters", "gameTypes": [T]})
    (LIB / "tilesets").mkdir(parents=True, exist_ok=True)
    shutil.copyfile(EXAMPLE / "tilesets" / "tiles.tileset.json", LIB / "tilesets" / "tiles.tileset.json")
    assets.append({"id": TILESET["tiles"], "type": "tileset", "name": "Platformer Tiles",
                   "path": "tilesets/tiles.tileset.json", "category": "Tiles", "gameTypes": [P]})
    doc = {"format": "px.tileset", "formatVersion": 1, "texture": TEX["topdown_tiles"], "tileSize": [16, 16],
           "tiles": sorted(TOPDOWN_TILE_INFO, key=lambda t: t["tile"])}
    (LIB / "tilesets" / "topdown_tiles.tileset.json").write_text(example.dump_pretty(doc) + "\n")
    assets.append({"id": TILESET["topdown_tiles"], "type": "tileset", "name": "Top-down Tiles",
                   "path": "tilesets/topdown_tiles.tileset.json", "category": "Tiles", "gameTypes": [T]})
    for key, (file, name, description) in LIBRARY_SCRIPTS.items():
        assert (LIB / "scripts" / file).exists(), f"library/scripts/{file} is missing"
        assets.append({"id": SCRIPT[key], "type": "script", "name": name, "path": "scripts/" + file,
                       "category": "Behaviours", "gameTypes": BOTH, "description": description})
    for key, (file, name, description) in LIBRARY_SHADERS.items():
        assert (LIB / "shaders" / file).exists(), f"library/shaders/{file} is missing"
        assets.append({"id": SHADER[key], "type": "shader", "name": name, "path": "shaders/" + file,
                       "category": "Shaders", "gameTypes": BOTH, "description": description})

    object_list = []
    for key, name, category, types, description, icon, entities in objects():
        path = f"objects/{key}.entities.json"
        doc = {"format": "px.entities", "formatVersion": 1, "sceneFormatVersion": 6, "entities": entities}
        (LIB / path).write_text(example.dump_pretty(doc) + "\n")
        texture, source = icon
        item = {"id": lid("object/" + key), "name": name, "category": category, "gameTypes": types,
                "description": description, "path": path, "icon": {"texture": TEX[texture]}}
        if source:
            item["icon"]["source"] = list(source)
        object_list.append(item)

    library = {"format": "px.library", "formatVersion": 1, "name": "Starter Library", "assets": assets,
               "objects": object_list}
    (LIB / "library.json").write_text(example.dump_pretty(library) + "\n")
    print(f"Wrote {LIB}: {len(assets)} assets, {len(object_list)} objects")


if __name__ == "__main__":
    main()
