"""Smooth, high-resolution art for the test games (tools/generate_test_games.py).

Everything is drawn four times larger and scaled down, so edges are smooth
(anti-aliased) like art from a drawing program, the opposite of the pixel
art the examples use. Shapes face right where they turn (rotation 0 = right).
"""

import math
import random

from PIL import Image, ImageDraw, ImageFilter

SS = 4  # drawn this many times larger, then scaled down


def hexrgb(h, alpha=255):
    h = h.lstrip("#")
    return (int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16), alpha)


def mix(a, b, t):
    return tuple(int(round(a[i] + (b[i] - a[i]) * t)) for i in range(4))


class Canvas:
    """A picture drawn at SS times its size; coordinates are in final pixels."""

    def __init__(self, w, h):
        self.w, self.h = w, h
        self.img = Image.new("RGBA", (w * SS, h * SS), (0, 0, 0, 0))
        self.d = ImageDraw.Draw(self.img)

    def s(self, *v):
        return [x * SS for x in v]

    def ellipse(self, x0, y0, x1, y1, fill, outline=None, width=0):
        self.d.ellipse(self.s(x0, y0, x1, y1), fill=fill, outline=outline, width=int(width * SS))

    def rect(self, x0, y0, x1, y1, fill, radius=0, outline=None, width=0):
        self.d.rounded_rectangle(self.s(x0, y0, x1, y1), radius=radius * SS, fill=fill, outline=outline,
                                 width=int(width * SS))

    def poly(self, points, fill, outline=None, width=0):
        self.d.polygon([(x * SS, y * SS) for x, y in points], fill=fill, outline=outline,
                       width=int(width * SS) if outline else 0)

    def line(self, points, fill, width):
        self.d.line([(x * SS, y * SS) for x, y in points], fill=fill, width=int(width * SS), joint="curve")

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
        return self.img.resize((self.w, self.h), Image.LANCZOS)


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
    # 6 slope up to the right, 7 up to the left: dirt under a grassy edge.
    for i, rising_right in ((6, True), (7, False)):
        x0, y0 = at(i)
        m, md = c.mask()
        tri = [(x0, y0 + T), (x0 + T, y0), (x0 + T, y0 + T)] if rising_right else [(x0, y0), (x0 + T, y0 + T),
                                                                                (x0, y0 + T)]
        md.polygon([(x * SS, y * SS) for x, y in tri], fill=255)
        _dirt(c, x0, y0, mask=m, seed=i)
        edge = [(x0 - 1, y0 + T + 1), (x0 + T + 1, y0 - 1)] if rising_right else [(x0 - 1, y0 - 1),
                                                                              (x0 + T + 1, y0 + T + 1)]
        c.line(edge, GRASS, 18)
        shift = [(x0 + 4, y0 + T - 6), (x0 + T - 6, y0 + 4)] if rising_right else [(x0 + 6, y0 + 4),
                                                                                (x0 + T - 4, y0 + T - 6)]
        c.line(shift, GRASS_LIGHT, 4)
    # 8, 9: one-way wooden planks (only their top 20 pixels are drawn).
    for i in (8, 9):
        x0, y0 = at(i)
        c.rect(x0 - 1, y0 + 2, x0 + T + 1, y0 + 20, hexrgb("#9a6236"), radius=4)
        c.rect(x0 + 2, y0 + 4, x0 + T - 2, y0 + 9, hexrgb("#c48a55"), radius=2)
        for bx in (x0 + 14, x0 + 50):
            c.ellipse(bx - 3, y0 + 12, bx + 3, y0 + 18, hexrgb("#5e3a20"))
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
            y = base + math.sin(x / 140 + phase) * amp * 0.6 + math.sin(x / 57 + phase * 2) * amp * 0.25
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
    """Seen from above, facing right: two treads and a hull."""
    c = Canvas(size, size)
    for y0 in (8, size - 24):
        c.rect(6, y0, size - 6, y0 + 16, hexrgb("#2b2f3a"), radius=7)
        for x in range(10, size - 8, 9):
            c.rect(x, y0 + 2, x + 4, y0 + 14, hexrgb("#4b5162"), radius=1.5)
    c.rect(12, 18, size - 10, size - 18, hexrgb("#4f9a5a"), radius=10)
    c.rect(16, 22, size - 22, 30, hexrgb("#7fc98a"), radius=3)
    c.poly([(size - 14, 26), (size - 6, size / 2), (size - 14, size - 26)], hexrgb("#3c7a45"))
    return c.done()


def make_turret(size=80):
    """A turret seen from above with its barrel to the right (its centre is the middle)."""
    c = Canvas(size, size)
    c.rect(size / 2, size / 2 - 5, size - 2, size / 2 + 5, hexrgb("#2f3644"), radius=3)
    c.rect(size - 12, size / 2 - 7, size - 2, size / 2 + 7, hexrgb("#1d222c"), radius=3)
    c.ellipse(size / 2 - 17, size / 2 - 17, size / 2 + 17, size / 2 + 17, hexrgb("#6fbf7a"))
    c.ellipse(size / 2 - 11, size / 2 - 13, size / 2 + 3, size / 2 - 3, hexrgb("#a8e3b0"))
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
