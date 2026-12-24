#!/usr/bin/env python3
"""Writes Studio's templates (templates/*.template.json, docs/templates.md).

Each level is drawn on a grid of characters with small helpers, so the rows
in the files stay readable and easy to change by hand too. Platformer
numbers to keep levels possible: a jump rises about 3 tiles and crosses
about 4; a spring lifts about 6.

    python3 tools/generate_templates.py
"""
import json
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "templates")

# Platformer tiles (library "tiles"): 0 grass top, 4/5 grass top with a left/right
# edge, 1 dirt, 6 dark dirt, 2 stone, 7 metal, 10 wooden plank and 11 stone ledge
# (both one-way: jump up through them), 8/9 slopes (up to the right, up to the left).
PLATFORMER_TILES = {"=": 0, "[": 4, "]": 5, "#": 1, "%": 6, "S": 2, "M": 7, "-": 10, "~": 11, "/": 8, "\\": 9}
# Top-down floor (library "topdown_tiles", not solid): 0 grass, 1 flowers, 2 path,
# 3 sand, 5 stone floor, 6 wood floor, 13 cobbles, 14 carpet, 15 tiles.
TOPDOWN_FLOOR = {",": 0, "*": 1, ":": 2, ";": 3, "_": 5, "w": 6, "c": 13, "r": 14, "t": 15}
# Top-down walls (the same image, solid): 8 stone wall, 9 bricks, 10 hedge, 4 water.
TOPDOWN_WALLS = {"#": 8, "B": 9, "H": 10, "~": 4}


class Grid:
    def __init__(self, width, height, fill=" "):
        self.w, self.h = width, height
        self.cells = [[fill] * width for _ in range(height)]

    def put(self, x, y, c):
        if 0 <= x < self.w and 0 <= y < self.h:
            self.cells[y][x] = c

    def fill(self, x0, y0, x1, y1, c):
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                self.put(x, y, c)

    def ground(self, x0, x1, top, bottom=None):
        """Grass on top (with edges), dirt below, down to the last row."""
        bottom = self.h - 1 if bottom is None else bottom
        for x in range(x0, x1 + 1):
            self.put(x, top, "[" if x == x0 else ("]" if x == x1 else "="))
            for y in range(top + 1, bottom + 1):
                self.put(x, y, "%" if y > top + 2 else "#")

    def box(self, x0, y0, x1, y1, wall, floor=None):
        """A room: walls around, floor inside."""
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                edge = x in (x0, x1) or y in (y0, y1)
                if edge:
                    self.put(x, y, wall)
                elif floor is not None:
                    self.put(x, y, floor)

    def rows(self):
        return ["".join(r).rstrip() or " " for r in self.cells]


def piece(obj, **extra):
    p = {"object": obj}
    p.update(extra)
    return p


def write(name, data):
    data = {"format": "px.template", "formatVersion": 1, **data}
    with open(os.path.join(OUT, name + ".template.json"), "w", encoding="utf-8") as f:
        f.write(json.dumps(data, indent=2, ensure_ascii=False) + "\n")


def platformer_legend(**pieces):
    legend = dict(PLATFORMER_TILES)
    legend.update(pieces)
    return legend


def empty_platformer():
    g = Grid(48, 14)
    g.ground(0, 47, 11)
    g.put(4, 10, "P")
    write("empty-platformer", {
        "name": "Empty Platformer", "order": 10, "gameType": "platformer", "projectName": "My Platformer",
        "description": "A hero on a long strip of ground and nothing else: build your own level with the Toolbox.",
        "features": ["Side view", "Blank level"],
        "maps": [{"object": "Ground", "name": "Ground", "rows": g.rows(),
                  "legend": platformer_legend(P=piece("Platformer Hero"))}],
    })


def empty_topdown():
    floor = Grid(28, 18)
    floor.fill(0, 0, 27, 17, ",")
    for (x, y) in [(5, 4), (6, 4), (20, 12), (21, 13), (9, 14), (17, 3)]:
        floor.put(x, y, "*")
    walls = Grid(28, 18)
    walls.box(0, 0, 27, 17, "H")
    walls.put(13, 9, "P")
    write("empty-topdown", {
        "name": "Empty Top-down", "order": 20, "gameType": "topdown", "projectName": "My Top-down Game",
        "description": "A hero in a field with a hedge around it: build your world with the Toolbox.",
        "features": ["Seen from above", "Blank level"],
        "maps": [
            {"object": "Meadow", "name": "Floor", "rows": floor.rows(), "legend": TOPDOWN_FLOOR},
            {"object": "Wall Ring", "name": "Walls", "rows": walls.rows(),
             "legend": dict(TOPDOWN_WALLS, P=piece("Top-down Hero"))},
        ],
    })


def obby():
    g = Grid(112, 15)
    top = 12
    g.ground(0, 15, top)
    g.put(3, top - 1, "P")
    g.put(7, top - 1, "s")
    g.ground(19, 22, top - 1)            # up one
    g.ground(26, 29, top - 2)            # up one more
    for x0, y in [(33, top - 3), (39, top - 4), (45, top - 3)]:   # planks
        g.fill(x0, y, x0 + 2, y, "-")
    g.put(40, top - 6, "o")
    g.ground(50, 63, top)                # down: the first checkpoint
    g.put(52, top - 1, "K")
    g.put(56, top - 1, "^")
    g.put(57, top - 1, "^")
    g.put(56, top - 4, "o")
    g.put(61, top - 1, "J")              # the spring to the high ledge
    g.fill(63, top - 5, 67, top - 5, "~")  # 5 tiles up: only the spring gets there
    g.put(70, top - 6, "m")              # moving platform across the gap
    g.fill(80, top - 5, 85, top - 5, "~")
    g.put(83, top - 6, "K")
    g.put(75, top - 9, "o")
    g.fill(88, top - 4, 90, top - 4, "-")  # down again
    g.fill(93, top - 2, 95, top - 2, "-")
    g.ground(98, 111, top)
    g.put(102, top - 1, "e")
    g.put(108, top - 1, "F")
    for x in (24, 31, 36, 42, 66, 82, 91):
        g.put(x, top - 6 if x in (66, 82) else top - 5, "o")
    g.put(100, top - 3, "o")
    write("obby", {
        "name": "Obby", "order": 30, "gameType": "platformer", "projectName": "My Obby",
        "description": "A jumping course: gaps, spikes, a spring, a moving platform and checkpoints, with a flag "
                       "at the end. Falling brings you back to the last checkpoint.",
        "features": ["Checkpoints", "Spring", "Moving platform"],
        "background": "#86c8f2",
        "maps": [{"object": "Ground", "name": "Course", "rows": g.rows(), "legend": platformer_legend(
            P=piece("Platformer Hero"),
            s=piece("Sign", properties={"message": "Reach the flag! Fall and you go back to the last checkpoint."}),
            K=piece("Checkpoint"), J=piece("Spring"), F=piece("Goal Flag"), e=piece("Slime"),
            m=piece("Moving Platform", properties={"offset": [80, 0], "period": 4}),
            o=piece("Coin"), **{"^": piece("Spikes")})}],
    })


def coin_rush():
    g = Grid(70, 18)
    top = 15
    g.ground(0, 21, top)
    g.ground(22, 33, top - 2)
    g.ground(34, 47, top)
    g.ground(48, 69, top - 1)
    g.put(3, top - 1, "P")
    g.put(6, top - 1, "s")
    # One-way planks, each at most 3 tiles above what is below it.
    for x0, x1, y in [(5, 9, 12), (12, 16, 9), (25, 29, 10), (31, 35, 7), (39, 43, 12), (52, 57, 11), (60, 65, 8)]:
        g.fill(x0, y, x1, y, "-")
        for x in range(x0 + 1, x1, 2):
            g.put(x, y - 1, "o")
    for x in (10, 18, 24, 30, 37, 45, 50, 66):
        g.put(x, (top - 3 if 22 <= x <= 33 else (top - 2 if x >= 48 else top - 1)), "o")
    g.put(19, top - 1, "J")
    g.put(19, 9, "o")                    # above the spring
    g.put(40, top - 1, "e")
    g.put(58, top - 2, "e")
    write("coin-rush", {
        "name": "Coin Rush", "order": 40, "gameType": "platformer", "projectName": "Coin Rush",
        "description": "Collect every coin to win: platforms to jump through, a spring, slimes to dodge. The "
                       "Collect-All Rules count the coins on the screen.",
        "features": ["Collect them all", "Slimes", "Spring"],
        "background": "#9fd8ff",
        "maps": [{"object": "Ground", "name": "Hills", "rows": g.rows(), "legend": platformer_legend(
            P=piece("Platformer Hero"), J=piece("Spring"), e=piece("Slime"), o=piece("Coin"),
            s=piece("Sign", properties={"message": "Collect every coin to win!"}))}],
        "objects": [{"object": "Collect-All Rules", "at": [0, 0]},
                    {"object": "Cloud", "at": [[60, 40], [220, 24], [430, 52], [700, 30], [940, 44]]}],
    })


def dungeon():
    w, h = 34, 22
    floor = Grid(w, h)
    floor.fill(0, 0, w - 1, h - 1, "_")
    floor.fill(1, 1, 11, 9, "c")        # the first room: cobbles
    floor.fill(23, 12, 32, 20, "t")     # the treasure room: tiles
    floor.fill(13, 4, 21, 6, "r")       # a carpet hall
    walls = Grid(w, h)
    walls.box(0, 0, w - 1, h - 1, "B")
    walls.fill(12, 0, 12, 10, "B")      # between the first room and the hall
    walls.put(12, 5, " ")               # door
    walls.fill(1, 10, 21, 10, "B")      # below the first room and hall
    walls.put(6, 10, " ")
    walls.fill(22, 0, 22, 21, "B")      # the east wall
    walls.put(22, 5, " ")
    walls.fill(23, 11, 32, 11, "B")     # the treasure room's top wall
    walls.put(27, 11, "L")              # its locked door
    walls.put(4, 4, "P")
    walls.put(8, 7, "s")
    walls.put(17, 15, "k")              # the key, in the south cave
    walls.fill(14, 13, 14, 19, "B")
    walls.put(14, 16, " ")
    walls.put(5, 15, "h")
    walls.put(19, 18, "h")
    walls.put(28, 4, "h")
    for x, y in [(9, 13), (10, 13), (26, 7), (30, 3)]:
        walls.put(x, y, "x")
    for x, y in [(1, 1), (11, 1), (1, 9), (11, 9), (13, 4), (21, 4), (1, 11), (21, 20), (23, 1), (32, 1),
                 (23, 12), (32, 12), (23, 20), (32, 20)]:
        walls.put(x, y, "T")
    walls.put(30, 17, "X")
    for x, y in [(3, 13), (8, 18), (17, 5), (25, 15), (31, 18), (27, 2)]:
        walls.put(x, y, "g")
    write("dungeon", {
        "name": "Dark Dungeon", "order": 50, "gameType": "topdown", "projectName": "Dark Dungeon",
        "description": "Explore by torchlight: find the key, open the treasure room and reach the stairs. "
                       "Hunting beetles chase you around the walls.",
        "features": ["Lighting", "Key and door", "Hunting beetles"],
        "background": "#101018",
        "maps": [
            {"object": "Meadow", "name": "Floor", "rows": floor.rows(), "legend": TOPDOWN_FLOOR},
            {"object": "Wall Ring", "name": "Walls", "rows": walls.rows(), "legend": dict(
                TOPDOWN_WALLS,
                P=piece("Top-down Hero", components={"Light": {"radius": 72, "intensity": 1.5,
                                                               "color": "#ffe8c8"}}),
                s=piece("Sign", properties={"message": "Find the key. The treasure room is in the south-east."}),
                k=piece("Key"), L=piece("Lock Block"), h=piece("Hunting Beetle"), x=piece("Spike Trap"),
                T=piece("Torch"), X=piece("Exit Stairs"), g=piece("Gem"))},
        ],
        "objects": [{"object": "Darkness", "at": [0, 0], "components": {"Lighting": {"ambient": "#24223c"}}}],
    })


def crate_climb():
    g = Grid(116, 16)
    top = 13
    high = top - 4                             # the high ground: 4 tiles up
    g.ground(0, 22, top)
    g.put(3, top - 1, "P")
    g.put(6, top - 1, "s")
    g.put(12, top - 1, "C")
    g.put(16, top - 1, "C")
    g.fill(23, high, 52, high, "=")
    g.fill(23, high + 1, 52, 15, "#")
    g.put(23, high, "[")
    for i in range(4):                         # a slope down at its right end
        g.put(49 + i, high + i, "\\")
        for y in range(high, high + i):
            g.put(49 + i, y, " ")
    g.put(28, high - 1, "J")                   # up to the planks and their coins
    g.fill(31, high - 5, 35, high - 5, "-")
    g.put(47, high - 1, "O")                   # the boulder...
    g.ground(53, 115, top)
    g.put(53, top, "=")
    # ...and what it rolls into: two towers of crates, each with a plank across it and a crate on
    # both ends of that, as good as in balance.
    crates, planks = [], []
    for middle, crates_high in ((63 * 16, 3), (71 * 16, 2)):
        roof = top * 16 - 16 * crates_high
        crates += [[middle, top * 16 - 8 - 16 * i] for i in range(crates_high)]
        planks.append([middle, roof - 4])
        crates += [[middle + side, roof - 16] for side in (-16, 16)]
    g.put(82, top - 1, "h")                    # a hill: 8 tiles wide
    g.put(77, top - 1, "b")
    g.put(92, top - 1, "r")
    g.put(101, top - 1, "C")
    g.put(110, top - 1, "F")
    for x, y in [(25, high - 1), (32, high - 6), (34, high - 6), (41, high - 1), (57, top - 1), (81, top - 5),
                 (83, top - 5), (101, top - 4)]:
        g.put(x, y, "o")
    write("crate-climb", {
        "name": "Crate Climb", "order": 60, "gameType": "platformer", "projectName": "Crate Climb",
        "description": "Physics to play with: push a crate to the wall and climb it, roll a boulder down into "
                       "towers of crates, kick a ball over a hill, then reach the flag.",
        "features": ["Physics", "Crates to push and climb", "Things that roll and tumble"],
        "background": "#a6d6f0",
        "maps": [{"object": "Ground", "name": "Ground", "rows": g.rows(), "legend": platformer_legend(
            # A bit more jump: a crate (1 tile) and a jump get up 4 tiles; a jump alone does not.
            P=piece("Platformer Hero", components={"PlatformerController": {"jumpSpeed": 320}}),
            C=piece("Pushable Crate"), J=piece("Spring"), F=piece("Goal Flag"),
            O=piece("Boulder"), b=piece("Ball"), r=piece("Barrel"), h=piece("Hill"),
            o=piece("Coin"),
            s=piece("Sign", properties={"message": "Too high? Push a crate to the wall and climb on it."}))}],
        "objects": [{"object": "Loose Crate", "at": crates}, {"object": "Plank", "at": planks}],
    })


def examples():
    write("platformer-example", {
        "name": "Sunny Hills", "order": 70, "gameType": "platformer", "projectName": "Sunny Hills",
        "description": "The platformer example: a finished little level with art, animations, sounds and "
                       "scripts to look into.",
        "features": ["Example", "Scripts", "Sounds"],
        "copy": "../examples/platformer",
    })
    write("topdown-example", {
        "name": "Garden Quest", "order": 80, "gameType": "topdown", "projectName": "Garden Quest",
        "description": "The top-down example: a garden with keys, gates, beetles and an exit, with all its "
                       "scripts to look into.",
        "features": ["Example", "Scripts", "Keys and gates"],
        "copy": "../examples/topdown",
    })


def main():
    os.makedirs(OUT, exist_ok=True)
    empty_platformer()
    empty_topdown()
    obby()
    coin_rush()
    dungeon()
    crate_climb()
    examples()
    print("Wrote", len([f for f in os.listdir(OUT) if f.endswith(".template.json")]), "templates to", OUT)


if __name__ == "__main__":
    main()
