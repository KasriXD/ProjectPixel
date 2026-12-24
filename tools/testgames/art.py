"""Smooth, high-resolution art for the test games (tools/generate_test_games.py).

Everything is drawn four times larger and scaled down, so edges are smooth
(anti-aliased) like art from a drawing program, the opposite of the pixel
art the examples use. Shapes face right where they turn (rotation 0 = right).
"""

import math
import random

from PIL import Image, ImageDraw, ImageFilter

SS = 4  # drawn this many times larger, then scaled down
# Picture pixels per game pixel (docs/high-resolution.md#detail): with 2, every
# picture comes out twice as large as its size in the game (the HD platformer).
DETAIL = 1


def hexrgb(h, alpha=255):
    h = h.lstrip("#")
    return (int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16), alpha)


def mix(a, b, t):
    return tuple(int(round(a[i] + (b[i] - a[i]) * t)) for i in range(4))


class Canvas:
    """A picture drawn at SS times its size; coordinates are in final pixels."""

    def __init__(self, w, h, blend=False):
        """With blend, see-through colours are laid over what is under them; without, they replace it."""
        self.w, self.h = w, h
        self.img = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
        self.d = ImageDraw.Draw(self.img)
        self.blend = blend

    def _shape(self, draw):
        if not self.blend:
            draw(self.d)
            return
        layer = Image.new("RGBA", self.img.size, (0, 0, 0, 0))
        draw(ImageDraw.Draw(layer))
        self.img.alpha_composite(layer)

    def s(self, *v):
        return [x * SS for x in v]

    def ellipse(self, x0, y0, x1, y1, fill, outline=None, width=0):
        self._shape(lambda d: d.ellipse(self.s(x0, y0, x1, y1), fill=fill, outline=outline, width=int(width * SS)))

    def rect(self, x0, y0, x1, y1, fill, radius=0, outline=None, width=0):
        self._shape(lambda d: d.rounded_rectangle(self.s(x0, y0, x1, y1), radius=radius * SS, fill=fill,
                                                  outline=outline, width=int(width * SS)))

    def poly(self, points, fill, outline=None, width=0):
        self._shape(lambda d: d.polygon([(x * SS, y * SS) for x, y in points], fill=fill, outline=outline,
                                        width=int(width * SS) if outline else 0))

    def wedge(self, x0, y0, x1, y1, start, end, fill):
        """A slice of the ellipse in a box, from one angle to another (degrees, clockwise)."""
        self._shape(lambda d: d.pieslice(self.s(x0, y0, x1, y1), start, end, fill=fill))

    def line(self, points, fill, width):
        self._shape(lambda d: d.line([(x * SS, y * SS) for x, y in points], fill=fill, width=int(width * SS),
                                     joint="curve"))

    def vgradient(self, x0, y0, x1, y1, top, bottom, mask=None):
        """A vertical gradient in a box, optionally only where `mask` (an L image of the whole canvas) is set."""
        layer = Image.new("RGBA", self.img.size, (0, 0, 0, 0))
        ld = ImageDraw.Draw(layer)
        for y in range(int(y0 * SS), int(y1 * SS)):
            t = (y - y0 * SS) / max(1, (y1 - y0) * SS - 1)
            ld.line([(x0 * SS, y), (x1 * SS - 1, y)], fill=mix(top, bottom, t))
        if mask is not None:
            layer.putalpha(Image.composite(layer.getchannel("A"), Image.new("L", self.img.size, 0), mask))
        self.img.alpha_composite(layer)

    def mask(self):
        m = Image.new("L", self.img.size, 0)
        return m, ImageDraw.Draw(m)

    def done(self):
        return self.img.resize((self.w * DETAIL, self.h * DETAIL), Image.LANCZOS)


def sheet(frames):
    """Frames of the same size side by side."""
    w, h = frames[0].size
    out = Image.new("RGBA", (w * len(frames), h), (0, 0, 0, 0))
    for i, f in enumerate(frames):
        out.alpha_composite(f, (i * w, 0))
    return out


# --- The HD platformer ---------------------------------------------------------------------------------------

T = 64  # tile size

GRASS = hexrgb("#6cc24a")
GRASS_LIGHT = hexrgb("#a6e36e")
GRASS_DARK = hexrgb("#3f8f3a")
DIRT_TOP = hexrgb("#b9744a")
DIRT_BOTTOM = hexrgb("#7d4630")
DEEP = hexrgb("#5a3024")


def _dirt(c, x0, y0, mask=None, seed=0, deep=False):
    c.vgradient(x0, y0, x0 + T, y0 + T, DIRT_BOTTOM if deep else DIRT_TOP, DEEP if deep else DIRT_BOTTOM, mask)
    rnd = random.Random(seed)
    for _ in range(5):
        px, py = x0 + rnd.uniform(8, T - 8), y0 + rnd.uniform(10, T - 8)
        r = rnd.uniform(2.5, 5)
        if mask is None or mask.getpixel((int(px * SS), int(py * SS))):
            c.ellipse(px - r, py - r * 0.7, px + r, py + r * 0.7, hexrgb("#c98d63", 200 if not deep else 90))


def _grass_cap(c, x0, y0, left_round=False, right_round=False):
    # A soft band of grass with a lighter rim and little blades hanging down.
    c.rect(x0 - (0 if left_round else 2), y0, x0 + T + (0 if right_round else 2), y0 + 18, GRASS,
           radius=9 if (left_round or right_round) else 0)
    c.rect(x0 + (6 if left_round else -2), y0 + 2, x0 + T - (6 if right_round else -2), y0 + 7, GRASS_LIGHT, radius=3)
    for k in range(5):
        bx = x0 + 6 + k * 13
        c.poly([(bx, y0 + 16), (bx + 8, y0 + 16), (bx + 4, y0 + 24)], GRASS_DARK)


def make_platformer_tiles():
    """4 x 3 tiles of 64 x 64: see PLATFORMER_TILES in generate_test_games.py."""
    c = Canvas(4 * T, 3 * T)

    def at(i):
        return (i % 4) * T, (i // 4) * T

    # 0 grass on dirt, 1 dirt, 3/4 grass ends (left, right), 5 deep dirt.
    for i, (lr, rr) in ((0, (False, False)), (3, (True, False)), (4, (False, True))):
        x0, y0 = at(i)
        _dirt(c, x0, y0, seed=i)
        _grass_cap(c, x0, y0, lr, rr)
    x0, y0 = at(1)
    _dirt(c, x0, y0, seed=1)
    x0, y0 = at(5)
    _dirt(c, x0, y0, seed=5, deep=True)
    # 2 stone block: a rounded block with a light edge.
    x0, y0 = at(2)
    c.rect(x0 + 2, y0 + 2, x0 + T - 2, y0 + T - 2, hexrgb("#8d93a8"), radius=10)
    c.rect(x0 + 6, y0 + 6, x0 + T - 6, y0 + T - 10, hexrgb("#a9afc4"), radius=8)
    c.rect(x0 + 12, y0 + 10, x0 + 30, y0 + 16, hexrgb("#d0d5e6"), radius=3)
    # Tiles whose strokes run past their edge are drawn on their own and laid in
    # their cell, cut at its edge: nothing spills into the next tile.
    def in_cell(i, draw):
        cell = Canvas(T, T)
        draw(cell)
        x0, y0 = at(i)
        c.img.alpha_composite(cell.img, (x0 * SS, y0 * SS))

    # 6 slope up to the right, 7 up to the left: dirt under a grassy edge.
    def slope(cell, i, rising_right):
        m, md = cell.mask()
        tri = [(0, T), (T, 0), (T, T)] if rising_right else [(0, 0), (T, T), (0, T)]
        md.polygon([(x * SS, y * SS) for x, y in tri], fill=255)
        _dirt(cell, 0, 0, mask=m, seed=i)
        edge = [(-1, T + 1), (T + 1, -1)] if rising_right else [(-1, -1), (T + 1, T + 1)]
        cell.line(edge, GRASS, 18)
        shift = [(4, T - 6), (T - 6, 4)] if rising_right else [(6, 4), (T - 4, T - 6)]
        cell.line(shift, GRASS_LIGHT, 4)

    for i, rising_right in ((6, True), (7, False)):
        in_cell(i, lambda cell, i=i, r=rising_right: slope(cell, i, r))

    # 8, 9: one-way wooden planks (only their top 20 pixels are drawn).
    def plank(cell):
        cell.rect(-1, 2, T + 1, 20, hexrgb("#9a6236"), radius=4)
        cell.rect(2, 4, T - 2, 9, hexrgb("#c48a55"), radius=2)
        for bx in (14, 50):
            cell.ellipse(bx - 3, 12, bx + 3, 18, hexrgb("#5e3a20"))

    for i in (8, 9):
        in_cell(i, plank)
    return c.done()


def hero_frame(pose, t):
    """The HD hero, 64 x 96: a round body, big eyes, a scarf and two legs.
    pose: idle, run, jump, fall; t: 0..1 through the cycle."""
    c = Canvas(64, 96)
    bob = math.sin(t * 2 * math.pi) * (2 if pose == "idle" else 3 if pose == "run" else 0)
    body_y = 26 + (bob if pose != "jump" else -2)
    # Legs: two rounded strokes swinging opposite ways while running.
    if pose == "run":
        a = math.sin(t * 2 * math.pi) * 0.7
        legs = [a, -a]
    elif pose == "jump":
        legs = [-0.6, 0.35]
    elif pose == "fall":
        legs = [0.25, -0.25]
    else:
        legs = [0.08, -0.08]
    shoe = hexrgb("#3b2a4a")
    for i, angle in enumerate(legs):
        hip = (28 + i * 10, body_y + 50)
        foot = (hip[0] + math.sin(angle) * 20, hip[1] + math.cos(angle) * 18 - (4 if pose == "jump" and i == 0 else 0))
        c.line([hip, foot], hexrgb("#d9583a"), 9)
        c.ellipse(foot[0] - 7, foot[1] - 4, foot[0] + 8, foot[1] + 5, shoe)
    # Body with a soft shine.
    m, md = c.mask()
    md.ellipse([8 * SS, body_y * SS, 56 * SS, (body_y + 56) * SS], fill=255)
    c.vgradient(8, body_y, 56, body_y + 56, hexrgb("#ffa36b"), hexrgb("#e2582f"), m)
    c.ellipse(16, body_y + 6, 30, body_y + 16, hexrgb("#ffd9bf", 170))
    # Scarf, blowing back while moving.
    c.rect(10, body_y + 34, 54, body_y + 42, hexrgb("#3d7cc9"), radius=4)
    flap = 6 if pose in ("run", "jump", "fall") else 0
    c.poly([(12, body_y + 36), (2 - flap, body_y + 44 + flap * 0.3), (6 - flap, body_y + 50), (16, body_y + 42)],
           hexrgb("#2f63a8"))
    # Eyes looking ahead (right).
    for ex in (36, 48):
        c.ellipse(ex - 6, body_y + 14, ex + 5, body_y + 28, hexrgb("#ffffff"))
        c.ellipse(ex - 1, body_y + 18, ex + 4, body_y + 25, hexrgb("#1d1b2e"))
        c.ellipse(ex + 1, body_y + 18, ex + 3, body_y + 20, hexrgb("#ffffff"))
    if pose == "jump":
        c.ellipse(40, body_y + 30, 46, body_y + 35, hexrgb("#8c2f39"))
    return c.done()


HERO_FRAMES = [("idle", 0.0), ("idle", 0.5)] + [("run", k / 6) for k in range(6)] + [("jump", 0), ("fall", 0)]
HERO_CLIPS = {"idle": ([0, 1], 2, True), "run": ([2, 3, 4, 5, 6, 7], 12, True), "jump": ([8], 1, False),
              "fall": ([9], 1, False)}


def make_hero_sheet():
    return sheet([hero_frame(p, t) for p, t in HERO_FRAMES])


def gem_frame(k, n=8, size=48):
    """A faceted gem turning: its width follows the cosine of the turn."""
    c = Canvas(size, size)
    turn = abs(math.cos(k / n * math.pi))
    half = max(3, 20 * turn)
    cx, top, mid, bottom = size / 2, 4, 18, size - 4
    face = hexrgb("#45d0ff") if k % n < n / 2 else hexrgb("#33b4f0")
    c.poly([(cx - half, mid), (cx, top), (cx + half, mid), (cx, bottom)], face, hexrgb("#1b6ea8"), 1.5)
    c.poly([(cx - half, mid), (cx, top), (cx - half * 0.2, mid)], hexrgb("#bff2ff"))
    c.poly([(cx + half * 0.3, mid), (cx + half, mid), (cx, bottom)], hexrgb("#1f8fd0", 200))
    c.ellipse(cx - half * 0.5 - 2, top + 6, cx - half * 0.5 + 3, top + 11, hexrgb("#ffffff", 230))
    return c.done()


def make_gem_sheet():
    return sheet([gem_frame(k) for k in range(8)])


def make_saw(size=112):
    """A round saw blade with teeth; it turns (a script rotates it)."""
    c = Canvas(size, size)
    cx = cy = size / 2
    teeth = 14
    points = []
    for k in range(teeth * 2):
        a = k / (teeth * 2) * 2 * math.pi
        r = size / 2 - 1 if k % 2 == 0 else size / 2 - 12
        points.append((cx + math.cos(a) * r, cy + math.sin(a) * r))
    c.poly(points, hexrgb("#b8c0cc"), hexrgb("#5d6675"), 2)
    c.ellipse(cx - 36, cy - 36, cx + 36, cy + 36, hexrgb("#d5dbe4"))
    for k in range(3):
        a = k / 3 * 2 * math.pi
        c.line([(cx, cy), (cx + math.cos(a) * 30, cy + math.sin(a) * 30)], hexrgb("#8a93a3"), 6)
    c.ellipse(cx - 11, cy - 11, cx + 11, cy + 11, hexrgb("#4a5260"))
    c.ellipse(cx - 4, cy - 8, cx + 2, cy - 2, hexrgb("#ffffff", 180))
    return c.done()


def make_platform(width=192, height=40):
    c = Canvas(width, height)
    c.rect(2, 2, width - 2, height - 2, hexrgb("#6a7bb8"), radius=12)
    c.rect(8, 6, width - 8, 14, hexrgb("#9fb0ea"), radius=4)
    for x in range(24, width - 16, 36):
        c.ellipse(x - 4, height - 16, x + 4, height - 8, hexrgb("#3e4a80"))
    return c.done()


def make_spring(size=64):
    c = Canvas(size, size)
    for k in range(3):
        y = 30 + k * 9
        c.line([(14, y), (50, y + 4)], hexrgb("#9aa3b2"), 5)
    c.rect(6, 52, 58, 62, hexrgb("#5d6675"), radius=4)
    c.rect(4, 18, 60, 30, hexrgb("#ff5a6e"), radius=6)
    c.rect(10, 20, 40, 24, hexrgb("#ffb3bd"), radius=2)
    return c.done()


def make_spikes(size=64):
    c = Canvas(size, size)
    for k in range(4):
        x = k * 16
        c.poly([(x + 1, size - 2), (x + 8, size - 34), (x + 15, size - 2)], hexrgb("#cfd6e2"), hexrgb("#5d6675"), 1.5)
        c.poly([(x + 8, size - 34), (x + 10, size - 4), (x + 15, size - 2)], hexrgb("#9aa3b2"))
    return c.done()


def make_checkpoint(w=48, h=96):
    c = Canvas(w, h)
    c.rect(20, 10, 28, h - 4, hexrgb("#6b5a7a"), radius=3)
    c.ellipse(8, 2, 40, 34, hexrgb("#ffe08a"))
    c.ellipse(14, 8, 34, 28, hexrgb("#fff6c8"))
    c.rect(12, h - 12, 36, h - 2, hexrgb("#4a3d58"), radius=4)
    return c.done()


def make_flag(w=96, h=160):
    c = Canvas(w, h)
    c.rect(12, 6, 20, h - 6, hexrgb("#e9e4f2"), radius=4)
    c.ellipse(8, 0, 24, 16, hexrgb("#ffd23f"))
    c.poly([(20, 14), (90, 30), (20, 66)], hexrgb("#ff5a6e"))
    c.poly([(20, 14), (90, 30), (56, 32)], hexrgb("#ff8a98"))
    c.rect(4, h - 14, 30, h - 2, hexrgb("#6b5a7a"), radius=5)
    return c.done()


def make_hills(w=1024, h=360, seed=1):
    """Soft distant hills with a lighter far range (decoration behind the level)."""
    c = Canvas(w, h)
    rnd = random.Random(seed)
    for layer, (colour, base, amp) in enumerate(((hexrgb("#f2a77e"), 140, 60), (hexrgb("#d9836b"), 210, 70))):
        pts = [(0, h)]
        phase = rnd.uniform(0, 6)
        for x in range(0, w + 16, 16):
            # Whole waves across the picture: its right edge meets its left, so it can repeat (docs/layers.md).
            a = 2 * math.pi * x / w
            y = base + math.sin(a + phase) * amp * 0.6 + math.sin(a * 3 + phase * 2) * amp * 0.25
            pts.append((x, y))
        pts.append((w, h))
        c.poly(pts, colour)
    return c.done()


def make_cloud(w=256, h=112):
    c = Canvas(w, h)
    for x0, y0, x1, y1 in ((20, 40, 120, 104), (70, 10, 180, 100), (140, 36, 236, 104), (40, 60, 220, 108)):
        c.ellipse(x0, y0, x1, y1, hexrgb("#fff4ec", 235))
    return c.done()


def make_sun(size=192):
    c = Canvas(size, size)
    for k in range(6):
        r = size / 2 - k * 10
        c.ellipse(size / 2 - r, size / 2 - r, size / 2 + r, size / 2 + r, hexrgb("#fff1b3", 40 + k * 35))
    return c.done()


# --- The top-down shooter ------------------------------------------------------------------------------------

def make_arena_tiles():
    """4 x 2 tiles of 64 x 64: 0-2 floor plates, 3 floor with warning stripes, 4 wall, 5 wall with a light."""
    c = Canvas(4 * T, 2 * T)
    for i in range(3):
        x0 = i * T
        shade = (hexrgb("#3a4152"), hexrgb("#363d4d"), hexrgb("#3d4456"))[i]
        c.rect(x0 + 1, 1, x0 + T - 1, T - 1, shade, radius=6)
        c.rect(x0 + 4, 4, x0 + T - 4, 8, hexrgb("#4a5266"), radius=2)
        for bx, by in ((8, 8), (T - 8, 8), (8, T - 8), (T - 8, T - 8)):
            c.ellipse(x0 + bx - 2.5, by - 2.5, x0 + bx + 2.5, by + 2.5, hexrgb("#262b37"))
        if i == 1:
            c.line([(x0 + 16, 40), (x0 + 48, 24)], hexrgb("#2c3240"), 3)
    x0 = 3 * T
    c.rect(x0 + 1, 1, x0 + T - 1, T - 1, hexrgb("#3a4152"), radius=6)
    for k in range(-1, 4):
        sx = x0 + k * 20
        c.poly([(sx, T - 2), (sx + 10, T - 2), (sx + 30, 2), (sx + 20, 2)], hexrgb("#e0b23c", 160))
    for i in (4, 5):
        x0, y0 = (i - 4) * T, T
        c.rect(x0, y0, x0 + T, y0 + T, hexrgb("#1c2030"))
        c.rect(x0 + 3, y0 + 3, x0 + T - 3, y0 + T - 3, hexrgb("#596178"), radius=8)
        c.rect(x0 + 8, y0 + 8, x0 + T - 8, y0 + 22, hexrgb("#727b95"), radius=5)
        if i == 5:
            c.ellipse(x0 + 22, y0 + 32, x0 + 42, y0 + 52, hexrgb("#4fe3ff"))
            c.ellipse(x0 + 27, y0 + 37, x0 + 37, y0 + 47, hexrgb("#d6fbff"))
    # The images are cropped to the tiles used; the canvas is 4 x 2 tiles.
    return c.done()


def make_tank_body(size=80):
    """Seen from above, facing right: two treads and a hull, 70 long and 48 wide."""
    c = Canvas(size, size)
    for y0 in (16, size - 28):
        c.rect(5, y0, size - 5, y0 + 12, hexrgb("#2b2f3a"), radius=5)
        for x in range(9, size - 8, 9):
            c.rect(x, y0 + 2, x + 4, y0 + 10, hexrgb("#4b5162"), radius=1.5)
    c.rect(9, 23, size - 9, size - 23, hexrgb("#4f9a5a"), radius=8)
    c.rect(13, 26, size - 22, 32, hexrgb("#7fc98a"), radius=3)
    c.poly([(size - 14, 29), (size - 6, size / 2), (size - 14, size - 29)], hexrgb("#3c7a45"))
    return c.done()


def make_turret(size=80):
    """A turret seen from above with its barrel to the right (its centre is the middle)."""
    c = Canvas(size, size)
    c.rect(size / 2, size / 2 - 5, size - 2, size / 2 + 5, hexrgb("#2f3644"), radius=3)
    c.rect(size - 12, size / 2 - 7, size - 2, size / 2 + 7, hexrgb("#1d222c"), radius=3)
    c.ellipse(size / 2 - 17, size / 2 - 17, size / 2 + 17, size / 2 + 17, hexrgb("#6fbf7a"))
    c.ellipse(size / 2 - 11, size / 2 - 13, size / 2 + 3, size / 2 - 3, hexrgb("#a8e3b0"))
    return c.done()


def make_barrel_top(size=44):
    """An oil barrel from above: its rim, its lid and the two caps in it (they show how it turns)."""
    c = Canvas(size, size)
    c.ellipse(1, 1, size - 1, size - 1, hexrgb("#7a2f22"))
    c.ellipse(3, 3, size - 3, size - 3, hexrgb("#d86a3c"))
    c.ellipse(7, 7, size - 7, size - 7, hexrgb("#b84c2b"))
    c.rect(9, size / 2 - 2.5, size - 9, size / 2 + 2.5, hexrgb("#d86a3c"))
    c.ellipse(11, size / 2 - 4.5, 20, size / 2 + 4.5, hexrgb("#3a1912"))
    c.ellipse(size - 17, size / 2 - 3, size - 11, size / 2 + 3, hexrgb("#f2c14e"))
    return c.done()


def make_bullet(w=36, h=14):
    c = Canvas(w, h)
    c.rect(1, 1, w - 1, h - 1, hexrgb("#ffb347", 120), radius=7)
    c.rect(6, 3.5, w - 3, h - 3.5, hexrgb("#ffe08a"), radius=4)
    c.rect(w - 14, 4.5, w - 4, h - 4.5, hexrgb("#ffffff"), radius=3)
    return c.done()


def make_drone(size=72):
    """An enemy drone from above, nose to the right."""
    c = Canvas(size, size)
    cx = cy = size / 2
    for a in (45, 135, 225, 315):
        r = math.radians(a)
        ex, ey = cx + math.cos(r) * 24, cy + math.sin(r) * 24
        c.line([(cx, cy), (ex, ey)], hexrgb("#3a2f4a"), 6)
        c.ellipse(ex - 11, ey - 11, ex + 11, ey + 11, hexrgb("#6b5a8a", 120))
    c.poly([(cx - 18, cy - 14), (cx + 22, cy), (cx - 18, cy + 14), (cx - 10, cy)], hexrgb("#e2475b"),
           hexrgb("#7a1f2e"), 2)
    c.ellipse(cx - 2, cy - 5, cx + 8, cy + 5, hexrgb("#ffe066"))
    return c.done()


def make_rotor(size=72):
    """The drone's spinning blades (a child that turns fast)."""
    c = Canvas(size, size)
    cx = cy = size / 2
    for a in (0, 90, 180, 270):
        r = math.radians(a + 20)
        c.line([(cx, cy), (cx + math.cos(r) * 34, cy + math.sin(r) * 34)], hexrgb("#d8dcef", 150), 4)
    c.ellipse(cx - 4, cy - 4, cx + 4, cy + 4, hexrgb("#d8dcef", 200))
    return c.done()


def make_spark(size=24):
    c = Canvas(size, size)
    c.ellipse(1, 1, size - 1, size - 1, hexrgb("#ffb347", 90))
    c.ellipse(5, 5, size - 5, size - 5, hexrgb("#ffe9a8"))
    return c.done().filter(ImageFilter.GaussianBlur(0.6))


def make_pad(size=96):
    """A spawn pad on the floor where drones come in."""
    c = Canvas(size, size)
    c.ellipse(4, 4, size - 4, size - 4, hexrgb("#2a2f3d"), hexrgb("#e2475b", 200), 3)
    c.ellipse(20, 20, size - 20, size - 20, hexrgb("#e2475b", 60))
    return c.done()


# --- The physics puzzle --------------------------------------------------------------------------------------

LT = 48  # the lab's tile size

STEEL = hexrgb("#8a94a8")
STEEL_LIGHT = hexrgb("#c3cad8")
STEEL_DARK = hexrgb("#4d5566")
HAZARD = hexrgb("#ffc93c")


def _rivets(c, x0, y0, w, h, colour, inset=6, r=2.2):
    for x, y in ((x0 + inset, y0 + inset), (x0 + w - inset, y0 + inset), (x0 + inset, y0 + h - inset),
                 (x0 + w - inset, y0 + h - inset)):
        c.ellipse(x - r, y - r, x + r, y + r, colour)


def make_lab_tiles():
    """4 x 2 tiles of 48: 0 floor (a lit top edge), 1 wall, 2 back panel, 3 back panel with a pipe,
    4 wall with a light, 5 back panel with a vent."""
    c = Canvas(4 * LT, 2 * LT)

    def at(i):
        return (i % 4) * LT, (i // 4) * LT

    for i in (0, 1, 4):
        x0, y0 = at(i)
        c.vgradient(x0, y0, x0 + LT, y0 + LT, STEEL, STEEL_DARK)
        c.rect(x0 + 1, y0 + 1, x0 + LT - 1, y0 + LT - 1, None, radius=4, outline=hexrgb("#3b4250"),
               width=1.5)
        _rivets(c, x0, y0, LT, LT, STEEL_LIGHT)
        if i == 0:
            c.rect(x0, y0, x0 + LT, y0 + 7, STEEL_LIGHT)
            for k in range(4):
                bx = x0 + k * 12
                c.poly([(bx, y0 + 7), (bx + 6, y0 + 7), (bx + 12, y0 + 12), (bx + 6, y0 + 12)], HAZARD)
        if i == 4:
            c.ellipse(x0 + 17, y0 + 17, x0 + 31, y0 + 31, hexrgb("#7ef0ff"))
            c.ellipse(x0 + 20, y0 + 20, x0 + 28, y0 + 28, hexrgb("#e6fdff"))
    for i in (2, 3, 5):
        x0, y0 = at(i)
        c.rect(x0, y0, x0 + LT, y0 + LT, hexrgb("#262b38"))
        c.rect(x0 + 2, y0 + 2, x0 + LT - 2, y0 + LT - 2, hexrgb("#2d3343"), radius=3)
        if i == 3:
            c.rect(x0 + 18, y0, x0 + 30, y0 + LT, hexrgb("#3e475b"))
            c.rect(x0 + 16, y0 + 20, x0 + 32, y0 + 28, hexrgb("#55607a"), radius=2)
        if i == 5:
            for k in range(4):
                c.rect(x0 + 10, y0 + 12 + k * 7, x0 + 38, y0 + 15 + k * 7, hexrgb("#1c202a"), radius=1.5)
    return c.done()


def make_crate(size=40):
    c = Canvas(size, size)
    wood, dark, light = hexrgb("#c98a4b"), hexrgb("#7c4e27"), hexrgb("#e6b276")
    c.rect(0.5, 0.5, size - 0.5, size - 0.5, wood, radius=3, outline=dark, width=2)
    c.rect(4, 4, size - 4, size - 4, None, radius=2, outline=dark, width=2)
    c.line([(6, 6), (size - 6, size - 6)], dark, 3.5)
    c.line([(7, 5), (size - 5, size - 7)], light, 1.2)
    return c.done()


def make_steel_block(size=96):
    c = Canvas(size, size)
    c.vgradient(0, 0, size, size, hexrgb("#a9b3c6"), hexrgb("#5a6376"))
    c.rect(1, 1, size - 1, size - 1, None, radius=6, outline=hexrgb("#2e3440"), width=3)
    c.rect(10, 10, size - 10, size - 10, None, radius=4, outline=hexrgb("#7d879b"), width=2)
    _rivets(c, 0, 0, size, size, hexrgb("#dfe5ef"), inset=7, r=3)
    # A heavy band of warning stripes across the middle.
    c.rect(10, size / 2 - 10, size - 10, size / 2 + 10, hexrgb("#2e3440"), radius=3)
    for k in range(12, int(size) - 16, 14):
        c.poly([(k, size / 2 + 8), (k + 7, size / 2 - 8), (k + 14, size / 2 - 8), (k + 7, size / 2 + 8)], HAZARD)
    return c.done()


def make_ball(size=40):
    """A beach ball: slices in three colours show how it rolls."""
    c = Canvas(size, size)
    c.ellipse(0.5, 0.5, size - 0.5, size - 0.5, hexrgb("#8f2235"))
    for k, colour in enumerate(("#e2475b", "#fff3d6", "#ffd23f") * 2):
        c.wedge(2.5, 2.5, size - 2.5, size - 2.5, k * 60, k * 60 + 60, hexrgb(colour))
    c.ellipse(size / 2 - 4.5, size / 2 - 4.5, size / 2 + 4.5, size / 2 + 4.5, hexrgb("#8f2235"))
    c.ellipse(size / 2 - 2.5, size / 2 - 2.5, size / 2 + 2.5, size / 2 + 2.5, hexrgb("#fff3d6"))
    return c.done()


def make_plate(w=LT):
    """Two frames of w x 12 side by side: off, on (glowing)."""
    frames = []
    for on in (False, True):
        c = Canvas(w, 12)
        c.rect(0, 4, w, 12, STEEL_DARK, radius=2)
        c.rect(3, 0, w - 3, 7, hexrgb("#7ef0a0") if on else hexrgb("#d84a5c"), radius=3)
        if on:
            c.rect(6, 1, w - 6, 3, hexrgb("#e9fff0"), radius=1)
        frames.append(c.done())
    return sheet(frames)


def make_button():
    """Two frames of 48 x 20: up (red), pressed (green)."""
    frames = []
    for pressed in (False, True):
        c = Canvas(LT, 20)
        c.rect(2, 12, LT - 2, 20, STEEL_DARK, radius=3)
        top = 8 if pressed else 2
        c.rect(10, top, LT - 10, 14, hexrgb("#4fd37a") if pressed else hexrgb("#ff5a6e"), radius=5)
        c.rect(14, top + 1, LT - 14, top + 3, hexrgb("#ffffff", 150), radius=1)
        frames.append(c.done())
    return sheet(frames)


def make_gate(w=48, h=192):
    c = Canvas(w, h)
    c.rect(4, 0, w - 4, h, hexrgb("#353c4c"), radius=4)
    for k in range(0, h, 24):
        c.poly([(4, k), (w - 4, k + 12), (w - 4, k + 24), (4, k + 12)], HAZARD)
    for x in (12, w / 2, w - 12):
        c.rect(x - 2.5, 2, x + 2.5, h - 2, hexrgb("#c3cad8"), radius=2)
    c.rect(0, h - 10, w, h, STEEL_DARK, radius=3)
    return c.done()


def make_chute(w=48, h=96):
    c = Canvas(w, h)
    c.vgradient(4, 0, w - 4, h - 12, hexrgb("#6b7488"), hexrgb("#4d5566"))
    c.rect(0, h - 16, w, h, STEEL_LIGHT, radius=4)
    c.rect(6, h - 10, w - 6, h - 2, hexrgb("#1c202a"), radius=3)
    for k in range(3):
        c.rect(2, 10 + k * 24, w - 2, 16 + k * 24, STEEL, radius=2)
    return c.done()


def make_piston(w=48, h=64):
    c = Canvas(w, h)
    c.rect(0, 4, 26, h - 4, STEEL_DARK, radius=4)
    c.rect(26, h / 2 - 6, w - 8, h / 2 + 6, STEEL_LIGHT, radius=2)
    c.rect(w - 10, 8, w, h - 8, hexrgb("#ffc93c"), radius=3)
    _rivets(c, 0, 4, 26, h - 8, STEEL_LIGHT, inset=5, r=2)
    return c.done()


def make_exit_door(w=96, h=96):
    c = Canvas(w, h)
    c.rect(0, 0, w, h, STEEL_DARK, radius=10)
    c.rect(8, 8, w - 8, h, hexrgb("#1b2a35"), radius=6)
    for k in range(5):
        a = 60 + k * 35
        c.rect(14 + k * 3, 14 + k * 3, w - 14 - k * 3, h - k * 2, hexrgb("#7ef0ff", a), radius=5)
    c.rect(w / 2 - 22, 2, w / 2 + 22, 9, hexrgb("#4fd37a"), radius=3)
    return c.done()


def make_acid(w=48, h=24):
    c = Canvas(w, h)
    c.vgradient(0, 4, w, h, hexrgb("#9cff57", 230), hexrgb("#3e8f1f", 240))
    for x, y, r in ((10, 8, 3), (26, 12, 2.5), (38, 7, 3.5), (18, 16, 2)):
        c.ellipse(x - r, y - r, x + r, y + r, hexrgb("#e8ffd0", 200))
    c.line([(0, 4), (12, 2), (24, 5), (36, 2), (48, 4)], hexrgb("#d8ff9e"), 2)
    return c.done()


# --- The isometric game --------------------------------------------------------------------------------------

IW, IH = 128, 64  # a map cell's diamond on the screen
IZ = 32  # one height step on the screen
SEA = hexrgb("#3a9fc4")


def _diamond(x0, y0, w=IW, h=IH, grow=0.0):
    """A cell's diamond; grow makes it that much larger (a cell's top grows by 1 pixel to cover the
    soft edge of the cell behind it, so no sea shows through between cells)."""
    return [(x0 + w / 2, y0 - grow), (x0 + w + grow * 2, y0 + h / 2), (x0 + w / 2, y0 + h + grow),
            (x0 - grow * 2, y0 + h / 2)]


def _sides(c, x0, top, depth, left, right):
    """The two faces under a diamond whose top corner is at (x0 + IW / 2, top), `depth` tall. They
    start 2 pixels up, under the diamond, so no gap shows between the top and the sides."""
    c.poly([(x0, top + IH / 2 - 2), (x0 + IW / 2, top + IH - 2), (x0 + IW / 2, top + IH + depth),
            (x0, top + IH / 2 + depth)], left)
    c.poly([(x0 + IW / 2, top + IH - 2), (x0 + IW, top + IH / 2 - 2), (x0 + IW, top + IH / 2 + depth),
            (x0 + IW / 2, top + IH + depth)], right)


def _speckle(c, x0, y0, colour, count, seed, size=(2, 4)):
    """Little marks scattered inside the diamond at (x0, y0)."""
    rnd = random.Random(seed)
    for _ in range(count):
        u, v = rnd.uniform(0.12, 0.88), rnd.uniform(0.12, 0.88)
        x = x0 + (u - v) * IW / 2 + IW / 2
        y = y0 + (u + v) * IH / 2
        r = rnd.uniform(*size)
        c.ellipse(x - r, y - r * 0.55, x + r, y + r * 0.55, colour)


def _cell_point(u, v, x0=0, y0=0):
    """The point of a cell's diamond at u along the map's x axis and v along its y axis (0 to 1)."""
    return (x0 + IW / 2 + (u - v) * IW / 2, y0 + (u + v) * IH / 2)


def make_iso_tiles():
    """Five floor cells of 128 x 80 (a diamond with 16 pixels of earth under it):
    0 grass, 1 grass with flowers, 2 sand, 3 path, 4 a bridge of planks."""
    frames = []
    for kind in range(5):
        c = Canvas(IW, IH + 16, blend=True)
        if kind == 4:
            # Planks across the water (the bridge runs along the map's x axis), on a beam each side.
            for v in (0.12, 0.88):
                a, b = _cell_point(0, v), _cell_point(1, v)
                c.poly([a, b, (b[0], b[1] + 12), (a[0], a[1] + 12)], hexrgb("#5a3a22"))
            for k in range(8):
                u0, u1 = k / 8 + 0.008, (k + 1) / 8 - 0.008
                quad = [_cell_point(u0, 0.08), _cell_point(u1, 0.08), _cell_point(u1, 0.92), _cell_point(u0, 0.92)]
                c.poly(quad, hexrgb("#c08a52") if k % 2 else hexrgb("#b07b46"), outline=hexrgb("#6b4428"), width=1.2)
            for v in (0.1, 0.9):  # rope rails
                c.line([_cell_point(0, v), _cell_point(1, v)], hexrgb("#e8d3a0"), 2)
            frames.append(c.done())
            continue
        top = {0: GRASS, 1: GRASS, 2: hexrgb("#f1d79a"), 3: hexrgb("#d6b48a")}[kind]
        _sides(c, 0, 0, 16, hexrgb("#a8693f"), hexrgb("#7d4a2b"))
        if kind in (0, 1):
            _sides(c, 0, 0, 5, GRASS_DARK, hexrgb("#356f2f"))
        c.poly(_diamond(0, 0, grow=1), top)
        if kind in (0, 1):
            _speckle(c, 0, 0, GRASS_LIGHT, 9, 3 + kind)
            _speckle(c, 0, 0, GRASS_DARK, 6, 11 + kind, (1.5, 3))
        if kind == 1:
            rnd = random.Random(7)
            for _ in range(6):
                u, v = rnd.uniform(0.2, 0.8), rnd.uniform(0.2, 0.8)
                x, y = (u - v) * IW / 2 + IW / 2, (u + v) * IH / 2
                col = hexrgb(rnd.choice(["#ffffff", "#ffd23f", "#ff8fb1"]))
                for a in range(5):
                    ang = a * 2 * math.pi / 5
                    c.ellipse(x + math.cos(ang) * 2.6 - 1.8, y + math.sin(ang) * 1.5 - 1.2,
                              x + math.cos(ang) * 2.6 + 1.8, y + math.sin(ang) * 1.5 + 1.2, col)
                c.ellipse(x - 1.2, y - 0.8, x + 1.2, y + 0.8, hexrgb("#e2a33c"))
        if kind == 2:
            _speckle(c, 0, 0, hexrgb("#d9b874"), 10, 21, (1.5, 3))
        if kind == 3:
            _speckle(c, 0, 0, hexrgb("#b89470"), 7, 31, (3, 6))
            _speckle(c, 0, 0, hexrgb("#ead2b0"), 6, 37, (2, 4))
        c.poly(_diamond(0, 0), None, outline=hexrgb("#000000", 28), width=1)
        frames.append(c.done())
    return sheet(frames)


def make_iso_block(height=2):
    """A raised cell `height` steps tall: 128 x (64 + 32 * height), grass on top, rock sides."""
    depth = IZ * height
    c = Canvas(IW, IH + depth, blend=True)
    _sides(c, 0, 0, depth, hexrgb("#9c8f84"), hexrgb("#6f655d"))
    rnd = random.Random(height)
    for k in range(1, height * 2):  # rock layers
        y = k * depth / (height * 2)
        c.line([(0, IH / 2 + y), (IW / 2, IH + y), (IW, IH / 2 + y)], hexrgb("#5b524b", 120), 1.5)
    for _ in range(10):
        side = rnd.random() < 0.5
        u, v = rnd.uniform(0.1, 0.9), rnd.uniform(0.15, 0.9)
        x = u * IW / 2 + (IW / 2 if side else 0)
        y = (IH / 2 + u * IH / 2 if not side else IH - u * IH / 2) + v * depth
        c.ellipse(x - 3, y - 2, x + 3, y + 2, hexrgb("#b5aaa0", 150))
    _sides(c, 0, 0, 7, GRASS_DARK, hexrgb("#356f2f"))
    # A lighter top than the ground below, with a sunny rim on its back edges, so a plateau reads
    # as high ground even where only its top shows.
    c.poly(_diamond(0, 0, grow=1), mix(GRASS, GRASS_LIGHT, 0.3))
    _speckle(c, 0, 0, GRASS_LIGHT, 9, 41)
    c.line([(0, IH / 2), (IW / 2, 0), (IW, IH / 2)], hexrgb("#d8f7a8"), 2.5)
    return c.done()


def make_iso_stairs():
    """Stone stairs, 128 x 128: four steps rising from the ground at the cell's front (larger map y)
    to two steps up at its back, where they meet the plateau. The ground-level middle of the cell
    is at (64, 96)."""
    c = Canvas(IW, IH + 2 * IZ, blend=True)

    def at(u, v, z):
        return (IW / 2 + (u - v) * IW / 2, 2 * IZ + (u + v) * IH / 2 - z)

    for k in range(3, -1, -1):  # back (high) to front (low)
        v0, v1, z = 0.75 - 0.25 * k, 1.0 - 0.25 * k, 16 * (k + 1)
        c.poly([at(1, v0, z + 1), at(1, v1, z + 1), at(1, v1, 0), at(1, v0, 0)], hexrgb("#7d736b"))
        c.poly([at(0, v1, z + 1), at(1, v1, z + 1), at(1, v1, 0), at(0, v1, 0)], hexrgb("#a49a92"))
        c.poly([at(0, v0, z), at(1, v0, z), at(1, v1, z), at(0, v1, z)], mix(hexrgb("#e3dbd2"), hexrgb("#c3b9af"), k / 3))
        c.line([at(0, v1, z), at(1, v1, z)], hexrgb("#f4eee8"), 1.5)
    return c.done()


def make_iso_tree(w=128, h=192):
    """A round tree whose trunk stands at (w / 2, h - 16)."""
    c = Canvas(w, h, blend=True)
    c.ellipse(w / 2 - 30, h - 28, w / 2 + 30, h - 6, hexrgb("#000000", 60))
    c.rect(w / 2 - 9, h - 90, w / 2 + 9, h - 14, hexrgb("#8a5a36"), radius=5)
    c.rect(w / 2 - 9, h - 90, w / 2 - 2, h - 14, hexrgb("#a8714a"), radius=3)
    for x, y, r, col in ((w / 2, h - 118, 46, GRASS_DARK), (w / 2 - 24, h - 100, 32, GRASS_DARK),
                         (w / 2 + 24, h - 100, 32, hexrgb("#357a31")), (w / 2 - 6, h - 132, 36, GRASS),
                         (w / 2 + 16, h - 120, 28, GRASS), (w / 2 - 14, h - 146, 18, GRASS_LIGHT)):
        c.ellipse(x - r, y - r, x + r, y + r, col)
    return c.done()


def make_iso_rock(w=96, h=72):
    c = Canvas(w, h, blend=True)
    c.ellipse(10, h - 22, w - 10, h - 4, hexrgb("#000000", 60))
    c.poly([(14, h - 14), (22, 26), (46, 10), (74, 20), (84, h - 16), (50, h - 8)], hexrgb("#8d8a94"))
    c.poly([(46, 10), (74, 20), (84, h - 16), (50, h - 8)], hexrgb("#6c6974"))
    c.poly([(22, 26), (46, 10), (52, 30), (30, 38)], hexrgb("#b4b1bc"))
    return c.done()


def make_crystal(w=48, h=80):
    """A glowing crystal standing on its point at (w / 2, h - 8)."""
    c = Canvas(w, h, blend=True)
    c.ellipse(4, 8, w - 4, h - 20, hexrgb("#7ef0ff", 50))
    c.poly([(w / 2, 6), (w - 10, 30), (w / 2, h - 8), (10, 30)], hexrgb("#4fd2f0"))
    c.poly([(w / 2, 6), (w / 2, h - 8), (10, 30)], hexrgb("#9cecff"))
    c.poly([(w / 2, 6), (w / 2 + 6, 28), (w / 2, h - 18)], hexrgb("#e6fdff", 200))
    c.poly([(w / 2, 6), (w - 10, 30), (w / 2, h - 8), (10, 30)], None, outline=hexrgb("#1d7fa3"), width=1.5)
    return c.done()


def make_portal(w=128, h=176):
    """A stone ring on a step, its middle full of light; it stands at (w / 2, h - 20)."""
    c = Canvas(w, h, blend=True)
    c.ellipse(8, h - 44, w - 8, h - 4, hexrgb("#8d8a94"))
    c.ellipse(16, h - 40, w - 16, h - 12, hexrgb("#b4b1bc"))
    c.ellipse(18, 10, w - 18, h - 30, hexrgb("#6c6974"))
    c.ellipse(30, 22, w - 30, h - 42, hexrgb("#7ef0ff"))
    for k in range(4):
        c.ellipse(36 + k * 6, 28 + k * 8, w - 36 - k * 6, h - 48 - k * 8, hexrgb("#e6fdff", 60 + k * 40))
    for a in range(8):
        ang = a * math.pi / 4
        x, y = w / 2 + math.cos(ang) * (w / 2 - 24), (h - 20) / 2 + 2 + math.sin(ang) * ((h - 40) / 2 - 6)
        c.ellipse(x - 4, y - 4, x + 4, y + 4, hexrgb("#ffd23f"))
    return c.done()


def _iso_hero(back, step):
    c = Canvas(64, 96, blend=True)
    bob = -2 if step else 0
    lx, rx = (-4, 4) if step == 1 else ((4, -4) if step == 2 else (0, 0))
    # Feet and legs.
    for x, dy in ((24, lx), (40, rx)):
        c.rect(x - 6, 70 + dy * 0.5, x + 6, 90 + dy * 0.5, hexrgb("#3b3f6b"), radius=4)
        c.ellipse(x - 8, 84 + dy * 0.5, x + 8, 93 + dy * 0.5, hexrgb("#2a2333"))
    # Body.
    c.rect(14, 44 + bob, 50, 78 + bob, hexrgb("#e2475b"), radius=12)
    if back:
        c.rect(18, 46 + bob, 46, 72 + bob, hexrgb("#b0763c"), radius=8)  # a backpack
        c.rect(22, 50 + bob, 42, 56 + bob, hexrgb("#d39a5a"), radius=3)
    else:
        c.rect(26, 50 + bob, 38, 76 + bob, hexrgb("#ffd23f"), radius=4)
    # Head.
    c.ellipse(12, 6 + bob, 52, 48 + bob, hexrgb("#ffcf9e"))
    if back:
        c.ellipse(12, 4 + bob, 52, 44 + bob, hexrgb("#5a3a2a"))
    else:
        c.poly([(12, 22 + bob), (20, 6 + bob), (44, 4 + bob), (54, 20 + bob), (40, 14 + bob), (24, 16 + bob)],
               hexrgb("#5a3a2a"))
        for x in (24, 40):
            c.ellipse(x - 4, 24 + bob, x + 4, 33 + bob, hexrgb("#ffffff"))
            c.ellipse(x - 2, 27 + bob, x + 2.5, 32 + bob, hexrgb("#2a2333"))
        c.ellipse(28, 36 + bob, 36, 41 + bob, hexrgb("#c86a5a"))
    return c.done()


def make_iso_hero():
    """Six frames of 64 x 96: facing the viewer (idle, step, step), then facing away.
    Left and right are the same frames mirrored."""
    return sheet([_iso_hero(back, step) for back in (False, True) for step in (0, 1, 2)])


def make_shadow(w=48, h=20):
    c = Canvas(w, h, blend=True)
    c.ellipse(1, 1, w - 1, h - 1, hexrgb("#000000", 80))
    return c.done()
