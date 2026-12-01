#!/usr/bin/env python3
"""Avatars: the body in ten skin tones and the catalog's items, drawn
procedurally (docs/avatars.md). All art is original.

    python3 tools/make_avatar_items.py   # writes engine/avatar/data/{atlas.png,catalog.json}

Every body and item is a *sheet* of 24x32 cells, 4 across and 7 down:

    row 0  side, standing (2 frames)     row 3  front, standing (2)
    row 1  side, walking (4)             row 4  front, walking (4)
    row 2  side, jumping, falling        row 5  back, standing (2)
                                         row 6  back, walking (4)

Side views face right (the engine mirrors them for left). Sheets are drawn
in two passes so arms can be in front of the body: the "back" pass (far
limbs, legs, torso, head and everything on them) and the "front" pass (the
near arms and sleeves). A look is drawn as every back pass in slot order,
then every front pass, then a dark outline around the whole figure
(engine/avatar/src/Avatar.cpp does the same as the website's page).

All sheets go into one atlas: sheet i is at column i % 16, row i // 16.
"""
import json
import os

from PIL import Image

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
OUT = os.path.join(ROOT, "engine", "avatar", "data")

CELL_W, CELL_H = 24, 32
COLS, ROWS = 4, 7
SHEET_W, SHEET_H = CELL_W * COLS, CELL_H * ROWS
ATLAS_COLS = 16
OUTLINE = "#1c1626"

# (view, pose, frames) per row.
ROW_DEFS = [
    ("side", "idle", 2), ("side", "walk", 4), ("side", "air", 2),
    ("front", "idle", 2), ("front", "walk", 4),
    ("back", "idle", 2), ("back", "walk", 4),
]

SLOTS = ["face", "hair", "hat", "glasses", "neck", "back", "shirt", "pants", "shoes"]
# Back passes in this order, then the front passes (body, shirt).
DRAW_ORDER = ["body", "shoes", "pants", "shirt", "neck", "back", "face", "hair", "glasses", "hat"]

SKINS = ["#ffe1c6", "#f6cba3", "#e9b285", "#d39a68", "#b47a4c", "#93603a", "#704629", "#4f301c",
         "#f9d64a", "#a9dca0"]
SKIN_NAMES = ["Porcelain", "Light", "Warm beige", "Golden", "Tan", "Bronze", "Brown", "Deep brown",
              "Classic yellow", "Mint"]


def rgb(h, a=255):
    h = h.lstrip("#")
    return (int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16), a)


def mix(c, factor):
    """Lighter (factor > 1) or darker (< 1) version of a colour."""
    r, g, b, a = c
    if factor >= 1:
        t = factor - 1
        return (int(r + (255 - r) * t), int(g + (255 - g) * t), int(b + (255 - b) * t), a)
    return (int(r * factor), int(g * factor), int(b * factor), a)


# --- the skeleton: where each body part is in a frame ---------------------------------------

class Pose:
    def __init__(self, view, pose, frame):
        self.view, self.pose, self.frame = view, pose, frame
        self.parts = {}  # name -> (x0, y0, x1, y1, far)
        self.hands = {}  # arm name -> how far its forearm and hand swing (side views)
        self.bob = 0
        self.build()

    def part(self, name, x0, y0, x1, y1, far=False):
        self.parts[name] = (x0, y0, x1, y1, far)

    def build(self):
        v, p, f = self.view, self.pose, self.frame
        walking = p == "walk"
        # Standing breathes (down a pixel on its second frame). Walking from the side dips at
        # the contact frames (0 and 2: legs apart) and rises as the legs pass; from the front
        # and back the body stays level and only the legs and arms move.
        if p == "idle":
            b = 1 if f == 1 else 0
        elif walking and v == "side":
            b = 1 if f in (0, 2) else 0
        else:
            b = 0
        self.bob = b
        if v == "side":
            self.part("head", 7, 4 + b, 17, 13 + b)
            self.part("torso", 9, 14 + b, 15, 22)
            if p == "air":
                if f == 0:  # jumping: knees up, arms up
                    self.part("leg_far", 9, 22, 11, 27, True)
                    self.part("foot_far", 9, 28, 12, 29, True)
                    self.part("leg_near", 13, 21, 15, 25)
                    self.part("foot_near", 13, 26, 16, 27)
                    self.part("arm_far", 8, 12, 10, 18, True)
                    self.part("arm_near", 13, 12, 15, 19)
                else:  # falling: legs apart, arms out
                    self.part("leg_far", 9, 23, 11, 28, True)
                    self.part("foot_far", 9, 29, 12, 30, True)
                    self.part("leg_near", 13, 23, 15, 28)
                    self.part("foot_near", 13, 29, 16, 30)
                    self.part("arm_far", 7, 12, 9, 18, True)
                    self.part("arm_near", 15, 11, 17, 18)
                return
            swing = [2, 0, -2, 0][f] if walking else 0
            lift_near = 1 if walking and f == 3 else 0
            lift_far = 1 if walking and f == 1 else 0
            self.part("leg_far", 10 - swing, 23, 12 - swing, 28 - lift_far, True)
            self.part("foot_far", 10 - swing, 29 - lift_far, 13 - swing, 30 - lift_far, True)
            self.part("leg_near", 12 + swing, 23, 14 + swing, 28 - lift_near)
            self.part("foot_near", 12 + swing, 29 - lift_near, 15 + swing, 30 - lift_near)
            # The shoulders stay put; the forearms and hands swing against the legs.
            self.part("arm_far", 10, 14 + b, 12, 21 + b, True)
            self.part("arm_near", 11, 14 + b, 13, 21 + b)
            self.hands = {"arm_far": swing // 2, "arm_near": -(swing // 2)}
            return
        # front and back
        self.part("head", 6, 4 + b, 17, 13 + b)
        self.part("torso", 7, 14 + b, 16, 22)
        swing = [0, 1, 0, -1][f] if walking else 0
        lift_l = 1 if walking and f == 1 else 0
        lift_r = 1 if walking and f == 3 else 0
        self.part("leg_l", 8, 23, 10, 28 - lift_l)
        self.part("foot_l", 7, 29 - lift_l, 10, 30 - lift_l)
        self.part("leg_r", 13, 23, 15, 28 - lift_r)
        self.part("foot_r", 13, 29 - lift_r, 16, 30 - lift_r)
        self.part("arm_l", 5, 14 + b + max(0, swing), 6, 21 + b + max(0, swing))
        self.part("arm_r", 17, 14 + b + max(0, -swing), 18, 21 + b + max(0, -swing))

    def get(self, name):
        return self.parts.get(name)

    def limb_rows(self, name, bottom=None):
        """(x0, x1, y) for each row of an arm down to `bottom`: the upper arm under the
        shoulder, then the forearm and hand moved by its swing."""
        x0, y0, x1, y1, _ = self.parts[name]
        dx = self.hands.get(name, 0)
        rows = []
        for y in range(y0, (y1 if bottom is None else bottom) + 1):
            k = y - y0
            shift = 0 if k < 4 else dx
            rows.append((x0 + shift, x1 + shift, y))
        return rows

    def arms(self, front_pass):
        """Arms drawn in this pass: side views have the far arm behind, the near one in front."""
        if self.view == "side":
            return ["arm_near"] if front_pass else ["arm_far"]
        return ["arm_l", "arm_r"] if front_pass else []

    def legs(self):
        return ["leg_far", "leg_near"] if self.view == "side" else ["leg_l", "leg_r"]

    def feet(self):
        return ["foot_far", "foot_near"] if self.view == "side" else ["foot_l", "foot_r"]

    def head(self):
        return self.parts["head"][:4]


class Canvas:
    """One cell being drawn (clipped to the cell)."""

    def __init__(self, img, ox, oy):
        self.img, self.ox, self.oy = img, ox, oy

    def px(self, x, y, c):
        if 0 <= x < CELL_W and 0 <= y < CELL_H and c is not None:
            self.img.putpixel((self.ox + x, self.oy + y), c)

    def rect(self, x0, y0, x1, y1, c):
        for y in range(y0, y1 + 1):
            for x in range(x0, x1 + 1):
                self.px(x, y, c)

    def clear(self, x, y):
        if 0 <= x < CELL_W and 0 <= y < CELL_H:
            self.img.putpixel((self.ox + x, self.oy + y), (0, 0, 0, 0))

    def shaded(self, rect, c, far=False, right_shadow=True, top_light=False):
        x0, y0, x1, y1 = rect[:4]
        base = mix(c, 0.78) if far else c
        self.rect(x0, y0, x1, y1, base)
        if right_shadow and x1 > x0:
            self.rect(x1, y0, x1, y1, mix(base, 0.82))
        if top_light:
            self.rect(x0, y0, x1, y0, mix(base, 1.18))


def head_shape(cv, pose, c):
    x0, y0, x1, y1 = pose.head()
    cv.rect(x0, y0, x1, y1, c)
    cv.rect(x1, y0 + 1, x1, y1, mix(c, 0.88))
    cv.rect(x0 + 1, y1, x1, y1, mix(c, 0.9))
    for x, y in ((x0, y0), (x1, y0), (x0, y1), (x1, y1)):
        cv.clear(x, y)


# --- the body ---------------------------------------------------------------------------

UNDER = rgb("#8d93a6")  # plain clothes under everything


def draw_body(cv, pose, front_pass, skin):
    s = rgb(skin)
    if front_pass:
        for name in pose.arms(True):
            x0, y0, x1, y1, far = pose.get(name)
            if pose.view == "side":
                # Over the body: a darker edge on both sides so it reads as an arm.
                for ax0, ax1, y in pose.limb_rows(name):
                    cv.rect(ax0, y, ax1, y, s)
                    cv.px(ax0, y, mix(s, 0.68))
                    cv.px(ax1, y, mix(s, 0.84))
            else:
                cv.shaded((x0, y0, x1, y1), s, far)
        return
    for name in pose.arms(False):
        x0, y0, x1, y1, far = pose.get(name)
        if pose.view == "side":
            for ax0, ax1, y in pose.limb_rows(name):
                cv.rect(ax0, y, ax1, y, mix(s, 0.78))
        else:
            cv.shaded((x0, y0, x1, y1), s, far)
    for name in pose.legs():
        x0, y0, x1, y1, far = pose.get(name)
        cv.shaded((x0, y0, x1, y1), s, far)
        cv.rect(x0, y0, x1, min(y1, y0 + 1), mix(UNDER, 0.78) if far else UNDER)  # shorts
    for name in pose.feet():
        x0, y0, x1, y1, far = pose.get(name)
        cv.shaded((x0, y0, x1, y1), s, far)
    tx0, ty0, tx1, ty1, _ = pose.get("torso")
    cv.shaded((tx0, ty0, tx1, ty1), UNDER)
    head_shape(cv, pose, s)
    if pose.view == "side":  # an ear
        hx0, hy0, _, _ = pose.head()
        cv.px(hx0 + 4, hy0 + 5, mix(s, 0.82))
        cv.px(hx0 + 4, hy0 + 6, mix(s, 0.82))


# --- faces ------------------------------------------------------------------------------

INK = rgb("#2b1d33")
WHITE = rgb("#ffffff")


def eyes_at(pose):
    x0, y0, _, _ = pose.head()
    if pose.view == "front":
        return [(x0 + 3, y0 + 4), (x0 + 8, y0 + 4)], (x0 + 5, y0 + 7)
    if pose.view == "side":
        return [(x0 + 8, y0 + 4)], (x0 + 8, y0 + 7)
    return [], None


def face_drawer(kind):
    def draw(cv, pose, front_pass):
        if front_pass or pose.view == "back":
            return
        eyes, mouth = eyes_at(pose)
        side = pose.view == "side"
        mx, my = mouth
        cheek = rgb("#f08aa0", 255)
        for i, (ex, ey) in enumerate(eyes):
            style = kind
            if kind == "wink" and (i == 1 or side):
                style = "happy"
            if style in ("happy",):
                cv.px(ex - 1, ey + 1, INK)
                cv.px(ex, ey, INK)
                cv.px(ex + 1, ey + 1, INK)
            elif style == "sleepy":
                cv.rect(ex - 1, ey + 1, ex + 1, ey + 1, INK)
            elif style == "surprised":
                cv.rect(ex, ey, ex + 1, ey + 1, INK)
                cv.px(ex, ey, WHITE)
            elif style == "sparkle":
                cv.rect(ex, ey, ex + 1, ey + 1, INK)
                cv.px(ex + 1, ey, WHITE)
            elif style == "cool":
                cv.rect(ex - 1, ey - 1, ex + 1, ey - 1, INK)  # brow
                cv.rect(ex, ey + 1, ex, ey + 1, INK)
            elif style == "determined":
                cv.px(ex - 1 if i == 0 or side else ex + 1, ey - 1, INK)
                cv.px(ex, ey - 1, INK)
                cv.rect(ex, ey, ex, ey + 1, INK)
            else:
                cv.rect(ex, ey, ex, ey + 1, INK)
        if kind in ("smile", "wink", "freckles", "blush", "sparkle", "happy"):
            if side:
                cv.px(mx, my, INK)
                cv.px(mx + 1, my - 1, INK)
            else:
                cv.px(mx - 1, my - 1, INK)
                cv.rect(mx, my, mx + 1, my, INK)
                cv.px(mx + 2, my - 1, INK)
        elif kind == "grin":
            if side:
                cv.rect(mx, my - 1, mx + 1, my, INK)
                cv.px(mx, my - 1, WHITE)
            else:
                cv.rect(mx - 1, my - 1, mx + 2, my, INK)
                cv.rect(mx - 1, my - 1, mx + 2, my - 1, WHITE)
        elif kind == "surprised":
            cv.rect(mx, my - 1, mx + (0 if side else 1), my, INK)
        elif kind == "cool":
            cv.rect(mx, my, mx + 1, my, INK)
            cv.px(mx + (1 if side else 2), my - 1, INK)
        elif kind in ("sleepy", "determined"):
            cv.rect(mx, my, mx + (0 if side else 1), my, INK)
        if kind == "freckles":
            fr = rgb("#c07a50")
            for ex, ey in eyes:
                cv.px(ex - 1, ey + 3, fr)
                cv.px(ex + 1, ey + 3, fr)
        if kind == "blush":
            for ex, ey in eyes:
                cv.px(ex - 1 if side else ex - 1, ey + 2, cheek)
                cv.px(ex + (0 if side else 1), ey + 2, cheek)
    return draw


# --- hair -------------------------------------------------------------------------------

def hair_drawer(style, color):
    c = rgb(color)
    dark, light = mix(c, 0.75), mix(c, 1.25)

    def draw(cv, pose, front_pass):
        if front_pass:
            return
        x0, y0, x1, y1 = pose.head()
        v = pose.view
        if style == "buzz":
            if v == "back":
                cv.rect(x0, y0, x1, y1 - 3, dark)
            elif v == "front":
                cv.rect(x0 + 1, y0, x1 - 1, y0 + 1, dark)
                cv.rect(x0, y0 + 1, x0, y0 + 3, dark)
                cv.rect(x1, y0 + 1, x1, y0 + 3, dark)
            else:
                cv.rect(x0 + 1, y0, x1 - 2, y0 + 1, dark)
                cv.rect(x0, y0 + 1, x0 + 3, y0 + 5, dark)
            return
        top = y0 - 1
        if v == "back":
            length = {"long": y1 + 6, "ponytail": y1 - 1, "bob": y1 + 1, "curly": y1 + 1}.get(style, y1 - 2)
            cv.rect(x0, top + 1, x1, length, c)
            cv.rect(x0 + 1, top, x1 - 1, top, c)
            cv.rect(x1, top + 1, x1, length, dark)
            cv.rect(x0 + 2, top + 1, x0 + 4, top + 1, light)
            if style == "ponytail":
                cv.rect(x0 + 5, y1 - 1, x0 + 6, y1 + 6, c)
                cv.rect(x0 + 5, y1 - 1, x0 + 6, y1 - 1, rgb("#e84a6a"))
        elif v == "front":
            cv.rect(x0 + 1, top, x1 - 1, y0 + 2, c)
            cv.rect(x0, y0, x1, y0 + 2, c)
            cv.rect(x0 + 2, top, x0 + 5, top, light)
            side_to = {"long": y1 + 6, "bob": y1 + 1, "curly": y1, "ponytail": y0 + 5}.get(style, y0 + 5)
            cv.rect(x0, y0, x0, side_to, c)
            cv.rect(x1, y0, x1, side_to, dark)
            if style in ("long", "bob"):
                cv.rect(x0 + 1, y0, x0 + 1, side_to, c)
                cv.rect(x1 - 1, y0, x1 - 1, side_to, dark)
            if style == "bob":
                cv.rect(x0, y0 + 3, x1, y0 + 3, c)  # a straight fringe
            elif style in ("short", "spiky", "mohawk", "curly", "long", "ponytail"):
                cv.rect(x0 + 1, y0 + 3, x0 + 6, y0 + 3, c)  # a side-swept fringe
                cv.px(x0 + 7, y0 + 3, dark)
        else:  # side, facing right: hair at the back and top
            cv.rect(x0 + 1, top, x1 - 1, y0 + 2, c)
            cv.rect(x0, y0, x1, y0 + 1, c)
            cv.rect(x0 + 2, top, x0 + 5, top, light)
            back_to = {"long": y1 + 6, "bob": y1 + 1, "curly": y1, "ponytail": y1 - 2}.get(style, y0 + 6)
            cv.rect(x0, y0, x0 + 3, back_to, c)
            cv.rect(x0, y0 + 2, x0, back_to, dark)
            cv.rect(x1 - 1, y0 + 2, x1, y0 + 3, c)  # fringe at the front
            if style == "ponytail":
                cv.rect(x0 - 3, y0 + 4, x0 - 1, y0 + 9, c)
                cv.rect(x0 - 1, y0 + 4, x0 - 1, y0 + 5, rgb("#e84a6a"))
        if style == "spiky":
            for i, x in enumerate(range(x0 + 1, x1, 2)):
                cv.rect(x, top - 2 + (i % 2), x, top, c)
                cv.px(x, top - 2 + (i % 2), light)
        elif style == "mohawk":
            mid = (x0 + x1) // 2
            if v == "side":
                cv.rect(x0 + 2, top - 3, x1 - 2, top, c)
                cv.rect(x0 + 2, top - 3, x1 - 2, top - 3, light)
            else:
                cv.rect(mid - 1, top - 3, mid + 1, top, c)
                cv.rect(mid - 1, top - 3, mid + 1, top - 3, light)
        elif style == "curly":
            for x in range(x0, x1 + 1, 2):
                cv.px(x, top - 1, c)
            cv.px(x0 - 1, y0 + 2, c)
            if v != "side":
                cv.px(x1 + 1, y0 + 2, dark)
    return draw


# --- hats -------------------------------------------------------------------------------

def hat_drawer(kind, color, extra=None):
    c = rgb(color)
    dark, light = mix(c, 0.72), mix(c, 1.25)
    e = rgb(extra) if extra else None

    def draw(cv, pose, front_pass):
        if front_pass:
            return
        x0, y0, x1, y1 = pose.head()
        v = pose.view
        side = v == "side"
        if kind == "cap":
            cv.rect(x0 + 1, y0 - 2, x1 - 1, y0 + 1, c)
            cv.rect(x0, y0 - 1, x1, y0 + 2, c)
            cv.rect(x0 + 2, y0 - 2, x0 + 5, y0 - 2, light)
            if v == "front":
                cv.rect(x0 - 1, y0 + 3, x1 + 1, y0 + 3, dark)
                cv.rect(x0 + 5, y0 - 1, x0 + 6, y0, e or WHITE)
            elif side:
                cv.rect(x1 - 1, y0 + 2, x1 + 3, y0 + 3, dark)
            else:
                cv.rect(x0 + 4, y0 + 2, x1 - 4, y0 + 2, dark)
        elif kind == "beanie":
            cv.rect(x0 + 1, y0 - 3, x1 - 1, y0 + 2, c)
            cv.rect(x0, y0 - 1, x1, y0 + 3, c)
            cv.rect(x0, y0 + 2, x1, y0 + 3, dark)
            mid = (x0 + x1) // 2
            cv.rect(mid, y0 - 5, mid + 1, y0 - 4, e or WHITE)
        elif kind == "tophat":
            cv.rect(x0 + 2, y0 - 7, x1 - 2, y0 + 1, c)
            cv.rect(x0 + 2, y0 - 1, x1 - 2, y0, e or rgb("#c8323c"))
            cv.rect(x0 - 1 if not side else x0, y0 + 2, x1 + 1, y0 + 2, dark)
            cv.rect(x0 + 3, y0 - 7, x0 + 3, y0 - 2, light)
        elif kind == "crown":
            cv.rect(x0 + 1, y0 - 2, x1 - 1, y0 + 1, c)
            for x in range(x0 + 1, x1, 3):
                cv.rect(x, y0 - 4, x, y0 - 3, c)
            cv.rect(x0 + 1, y0 + 1, x1 - 1, y0 + 1, dark)
            if not v == "back":
                mid = (x0 + x1) // 2 + (2 if side else 0)
                cv.px(mid, y0 - 1, rgb("#e8304a"))
                cv.px(mid - 3, y0 - 1, rgb("#3a8ef0"))
        elif kind == "cowboy":
            cv.rect(x0 + 2, y0 - 4, x1 - 2, y0 + 1, c)
            cv.rect(x0 + 2, y0 - 1, x1 - 2, y0, dark)
            cv.rect(x0 - 3, y0 + 2, x1 + 3, y0 + 2, c)
            cv.rect(x0 - 3, y0 + 1, x0 - 2, y0 + 1, c)
            cv.rect(x1 + 2, y0 + 1, x1 + 3, y0 + 1, c)
            cv.rect(x0 + 3, y0 - 4, x0 + 5, y0 - 4, light)
        elif kind == "party":
            mid = (x0 + x1) // 2
            for i in range(8):
                y = y0 - 7 + i
                half = i // 2
                cv.rect(mid - half, y, mid + half + 1, y, c if i % 3 else e or rgb("#ffe066"))
            cv.rect(mid, y0 - 9, mid + 1, y0 - 8, e or rgb("#ffe066"))
        elif kind == "wizard":
            mid = (x0 + x1) // 2
            for i in range(9):
                y = y0 - 8 + i
                half = i // 2
                cv.rect(mid - half, y, mid + half + 1, y, c)
            cv.rect(x0 - 1, y0 + 1, x1 + 1, y0 + 1, dark)
            cv.px(mid + 2, y0 - 9, c)
            cv.px(mid + 3, y0 - 9, c)
            cv.px(mid, y0 - 3, e or rgb("#ffe066"))
            cv.px(mid + 1, y0 - 5, e or rgb("#ffe066"))
        elif kind == "headband":
            cv.rect(x0, y0 + 2, x1, y0 + 3, c)
            cv.rect(x0, y0 + 2, x1, y0 + 2, light)
            if side:
                cv.rect(x0 - 2, y0 + 3, x0 - 1, y0 + 5, c)
        elif kind == "viking":
            cv.rect(x0 + 1, y0 - 2, x1 - 1, y0 + 2, c)
            cv.rect(x0, y0, x1, y0 + 2, c)
            cv.rect(x0, y0 + 2, x1, y0 + 2, dark)
            cv.rect(x0 + 2, y0 - 2, x0 + 4, y0 - 2, light)
            horn = e or rgb("#f3ead2")
            if side:
                cv.rect(x0 + 2, y0 - 4, x0 + 3, y0 - 3, horn)
                cv.px(x0 + 1, y0 - 5, horn)
            else:
                cv.rect(x0 - 2, y0 - 1, x0 - 1, y0, horn)
                cv.px(x0 - 2, y0 - 3, horn)
                cv.px(x0 - 2, y0 - 2, horn)
                cv.rect(x1 + 1, y0 - 1, x1 + 2, y0, horn)
                cv.px(x1 + 2, y0 - 3, horn)
                cv.px(x1 + 2, y0 - 2, horn)
        elif kind == "chef":
            cv.rect(x0 + 1, y0 - 6, x1 - 1, y0 + 1, c)
            cv.rect(x0, y0 - 5, x1, y0 - 2, c)
            cv.rect(x0 + 1, y0 - 1, x1 - 1, y0 + 1, dark)
            cv.px(x0 + 4, y0 - 6, dark)
            cv.px(x0 + 8, y0 - 6, dark)
        elif kind == "ears":
            inner = e or rgb("#f7a8c0")
            if side:
                cv.rect(x0 + 3, y0 - 7, x0 + 5, y0, c)
                cv.rect(x0 + 4, y0 - 6, x0 + 4, y0 - 1, inner)
            else:
                for ex in (x0 + 2, x1 - 4):
                    cv.rect(ex, y0 - 7, ex + 2, y0, c)
                    if v == "front":
                        cv.rect(ex + 1, y0 - 6, ex + 1, y0 - 1, inner)
            cv.rect(x0, y0 + 1, x1, y0 + 1, dark)
        elif kind == "headphones":
            cv.rect(x0 + 1, y0 - 2, x1 - 1, y0 - 1, c)
            if side:
                cv.rect(x0 + 3, y0 + 3, x0 + 5, y0 + 7, c)
                cv.rect(x0 + 4, y0 + 4, x0 + 4, y0 + 6, e or rgb("#4fd1ff"))
            else:
                cv.rect(x0 - 1, y0 + 3, x0 + 1, y0 + 7, c)
                cv.rect(x1 - 1, y0 + 3, x1 + 1, y0 + 7, c)
                cv.rect(x0, y0 - 1, x0, y0 + 2, c)
                cv.rect(x1, y0 - 1, x1, y0 + 2, c)
    return draw


# --- clothes ----------------------------------------------------------------------------

def shirt_drawer(kind, color, extra=None):
    c = rgb(color)
    e = rgb(extra) if extra else None

    def sleeves(cv, pose, front_pass, color_, long_):
        for name in pose.arms(front_pass):
            x0, y0, x1, y1, far = pose.get(name)
            bottom = y1 - 2 if long_ else min(y1, y0 + 2)
            if pose.view == "side":
                base = mix(color_, 0.78) if far else color_
                rows = pose.limb_rows(name, bottom)
                for ax0, ax1, y in rows:
                    cv.rect(ax0, y, ax1, y, base)
                    cv.px(ax0, y, mix(base, 0.7))
                if long_ and kind in ("hoodie", "sweater"):
                    ax0, ax1, y = rows[-1]
                    cv.rect(ax0, y, ax1, y, mix(base, 0.8))
                continue
            cv.shaded((x0, y0, x1, bottom), color_, far, right_shadow=True)
            if long_ and kind in ("hoodie", "sweater"):
                cv.rect(x0, bottom, x1, bottom, mix(color_, 0.8))

    def draw(cv, pose, front_pass):
        long_ = kind in ("hoodie", "jacket", "sweater", "suit")
        if kind != "tank":
            sleeves(cv, pose, front_pass, c, long_)
        if front_pass:
            return
        tx0, ty0, tx1, ty1, _ = pose.get("torso")
        v = pose.view
        cv.shaded((tx0, ty0, tx1, ty1), c, top_light=True)
        mid = (tx0 + tx1) // 2
        if kind == "stripes":
            for y in range(ty0 + 1, ty1 + 1, 2):
                cv.rect(tx0, y, tx1, y, e)
        elif kind == "star" and v == "front":
            s = e or rgb("#ffe066")
            cv.rect(mid, ty0 + 2, mid + 1, ty0 + 5, s)
            cv.rect(mid - 1, ty0 + 3, mid + 2, ty0 + 3, s)
            cv.px(mid - 1, ty0 + 5, s)
            cv.px(mid + 2, ty0 + 5, s)
        elif kind == "hoodie":
            if v == "front":
                cv.rect(tx0 + 2, ty0, tx1 - 2, ty0, mix(c, 0.75))
                cv.px(mid, ty0 + 1, WHITE)
                cv.px(mid + 1, ty0 + 2, WHITE)
                cv.rect(tx0 + 2, ty1 - 3, tx1 - 2, ty1 - 2, mix(c, 0.85))
            elif v == "back":
                cv.rect(tx0 + 1, ty0, tx1 - 1, ty0 + 2, mix(c, 0.85))
            else:
                cv.rect(tx0, ty0, tx0 + 2, ty0 + 2, mix(c, 0.85))
        elif kind == "jacket":
            inner = e or rgb("#f2f2f2")
            if v == "front":
                cv.rect(mid, ty0, mid + 1, ty1, inner)
                cv.px(mid - 1, ty0, mix(c, 0.7))
                cv.px(mid + 2, ty0, mix(c, 0.7))
            elif v == "side":
                cv.rect(tx1 - 1, ty0, tx1, ty1, inner)
        elif kind == "sweater":
            band = e or WHITE
            cv.rect(tx0, ty0 + 3, tx1, ty0 + 3, band)
            for x in range(tx0, tx1 + 1, 2):
                cv.px(x, ty0 + 4, band)
            cv.rect(tx0, ty1, tx1, ty1, mix(c, 0.8))
        elif kind == "suit":
            if v == "front":
                cv.rect(mid - 1, ty0, mid + 2, ty0 + 3, WHITE)
                cv.rect(mid, ty0 + 1, mid + 1, ty0 + 5, e or rgb("#d0303a"))
            elif v == "side":
                cv.rect(tx1, ty0, tx1, ty0 + 3, WHITE)
        elif kind == "tank":
            if v != "side":
                cv.rect(tx0, ty0, tx0 + 1, ty0, (0, 0, 0, 0))
                cv.rect(tx1 - 1, ty0, tx1, ty0, (0, 0, 0, 0))
                cv.rect(mid - 1, ty0, mid + 2, ty0, (0, 0, 0, 0))
        elif kind == "jersey":
            if v == "back":
                num = e or WHITE
                cv.rect(mid - 1, ty0 + 2, mid + 1, ty0 + 2, num)
                cv.rect(mid + 1, ty0 + 3, mid + 1, ty0 + 6, num)
            elif v == "front":
                cv.rect(tx0, ty0 + 2, tx1, ty0 + 2, e or WHITE)
    return draw


def pants_drawer(kind, color, extra=None):
    c = rgb(color)

    def draw(cv, pose, front_pass):
        if front_pass:
            return
        for name in pose.legs():
            x0, y0, x1, y1, far = pose.get(name)
            if kind == "shorts":
                cv.shaded((x0, y0, x1, min(y1, y0 + 2)), c, far)
            elif kind == "skirt":
                continue
            else:
                cv.shaded((x0, y0, x1, y1), c, far)
                if kind == "joggers":
                    cv.rect(x0, y1, x1, y1, mix(c, 0.7 if not far else 0.55))
                elif kind == "cargo" and not far:
                    cv.px(x0 + (1 if pose.view == "side" else 0), y0 + 2, mix(c, 0.7))
                elif kind == "jeans":
                    cv.px(x0 + 1, y0 + 1, mix(c, 1.2))
        tx0, _, tx1, _, _ = pose.get("torso")
        if kind == "skirt":
            sc = c
            cv.rect(tx0, 22, tx1, 23, sc)
            cv.rect(tx0 - 1, 24, tx1 + 1, 25, sc)
            cv.rect(tx0 - 1, 25, tx1 + 1, 25, mix(sc, 0.78))
            if extra:
                for x in range(tx0, tx1 + 1, 2):
                    cv.px(x, 24, rgb(extra))
        else:
            cv.rect(tx0, 22, tx1, 22, mix(c, 0.85))  # the waist
    return draw


def shoes_drawer(kind, color, extra=None):
    c = rgb(color)
    sole = rgb(extra) if extra else rgb("#f4f4f4")

    def draw(cv, pose, front_pass):
        if front_pass:
            return
        for name in pose.feet():
            x0, y0, x1, y1, far = pose.get(name)
            top = y0 - (2 if kind == "boots" else 1 if kind == "hightops" else 0)
            if kind == "sandals":
                cv.rect(x0, y1, x1, y1, mix(c, 0.78) if far else c)
                cv.px(x0 + 1, y0, mix(c, 0.78) if far else c)
                continue
            cv.shaded((x0, top, x1, y1), c, far)
            cv.rect(x0, y1, x1, y1, mix(sole, 0.8) if far else sole)
            if kind == "hightops":
                cv.rect(x0, top, x1, top, mix(sole, 0.85))
    return draw


# --- accessories ------------------------------------------------------------------------

def glasses_drawer(kind, color):
    c = rgb(color)

    def draw(cv, pose, front_pass):
        if front_pass or pose.view == "back":
            return
        eyes, _ = eyes_at(pose)
        lens = {"sunglasses": rgb("#1b1b25"), "glasses": rgb("#cfefff", 255), "star": rgb("#2b1d33"),
                "visor": rgb("#45e0ff")}[kind]
        x0, y0, x1, _ = pose.head()
        if kind == "visor":
            ey = eyes[0][1]
            cv.rect(x0 + (5 if pose.view == "side" else 1), ey, x1, ey + 1, lens)
            cv.rect(x0 + (5 if pose.view == "side" else 1), ey, x1, ey, mix(lens, 1.3))
            return
        for ex, ey in eyes:
            cv.rect(ex - 1, ey - 1, ex + 1, ey + 1, c)
            cv.rect(ex, ey, ex, ey, lens)
            if kind == "sunglasses":
                cv.rect(ex - 1, ey, ex + 1, ey, lens)
            if kind == "star":
                cv.clear(ex - 1, ey - 1)
                cv.clear(ex + 1, ey - 1)
        if pose.view == "front" and len(eyes) == 2:
            cv.rect(eyes[0][0] + 2, eyes[0][1] - 1, eyes[1][0] - 2, eyes[0][1] - 1, c)
        if pose.view == "side":
            cv.rect(x0 + 5, eyes[0][1] - 1, eyes[0][0] - 2, eyes[0][1] - 1, c)
    return draw


def neck_drawer(kind, color, extra=None):
    c = rgb(color)
    e = rgb(extra) if extra else None

    def draw(cv, pose, front_pass):
        if front_pass:
            return
        tx0, ty0, tx1, _, _ = pose.get("torso")
        v = pose.view
        if kind == "scarf":
            cv.rect(tx0, ty0, tx1, ty0 + 1, c)
            cv.rect(tx0, ty0 + 1, tx1, ty0 + 1, mix(c, 0.8))
            if v == "front":
                cv.rect(tx0 + 2, ty0 + 2, tx0 + 3, ty0 + 5, c)
                if e:
                    cv.px(tx0 + 2, ty0 + 3, e)
            elif v == "side":
                cv.rect(tx0 - 2, ty0 + 1, tx0, ty0 + 4, c)
        elif kind == "bowtie" and v == "front":
            mid = (tx0 + tx1) // 2
            cv.rect(mid - 2, ty0, mid + 3, ty0 + 1, c)
            cv.rect(mid, ty0, mid + 1, ty0 + 1, mix(c, 0.7))
        elif kind == "medal" and v != "back":
            mid = (tx0 + tx1) // 2 + (2 if v == "side" else 0)
            cv.px(mid - 1, ty0, e or rgb("#3a6ee8"))
            cv.px(mid + 1, ty0, e or rgb("#3a6ee8"))
            cv.px(mid, ty0 + 1, e or rgb("#3a6ee8"))
            cv.rect(mid - 1, ty0 + 2, mid + 1, ty0 + 4, c)
            cv.px(mid, ty0 + 3, mix(c, 1.3))
        elif kind == "chain" and v != "back":
            for x in range(tx0 + 1, tx1, 1):
                if (x - tx0) % 2 == 0:
                    cv.px(x, ty0 + 1 + (1 if tx0 + 2 < x < tx1 - 2 else 0), c)
    return draw


def back_drawer(kind, color, extra=None):
    c = rgb(color)
    e = rgb(extra) if extra else None

    def draw(cv, pose, front_pass):
        if front_pass:
            return
        tx0, ty0, tx1, ty1, _ = pose.get("torso")
        v = pose.view
        if kind == "backpack":
            if v == "back":
                cv.rect(tx0 + 1, ty0 + 1, tx1 - 1, ty1 - 1, c)
                cv.rect(tx0 + 2, ty0 + 4, tx1 - 2, ty0 + 6, mix(c, 0.8))
                cv.rect(tx0 + 1, ty0 + 1, tx1 - 1, ty0 + 1, mix(c, 1.2))
            elif v == "side":
                cv.rect(tx0 - 3, ty0 + 1, tx0, ty1 - 1, c)
                cv.rect(tx0 - 3, ty0 + 4, tx0 - 2, ty0 + 6, mix(c, 0.8))
            else:
                cv.rect(tx0 + 1, ty0, tx0 + 1, ty0 + 5, mix(c, 0.8))
                cv.rect(tx1 - 1, ty0, tx1 - 1, ty0 + 5, mix(c, 0.8))
        elif kind == "wings":
            w = c
            if v == "back":
                for i in range(5):
                    cv.rect(tx0 - 4 + i, ty0 - 2 + i, tx0, ty0 - 2 + i, w)
                    cv.rect(tx1, ty0 - 2 + i, tx1 + 4 - i, ty0 - 2 + i, w)
            elif v == "side":
                for i in range(5):
                    cv.rect(tx0 - 5 + i, ty0 - 3 + i, tx0, ty0 - 3 + i, w)
            else:
                cv.rect(tx0 - 3, ty0, tx0 - 1, ty0 + 2, w)
                cv.rect(tx1 + 1, ty0, tx1 + 3, ty0 + 2, w)
        elif kind == "sword" and v in ("back", "side"):
            blade = e or rgb("#d8e0ea")
            x = tx1 - 2 if v == "back" else tx0 - 1
            for i in range(9):
                cv.px(x - i // 3 if v == "back" else x, ty0 - 3 + i, blade)
            cv.rect(x - 1, ty0 + 5, x + 1, ty0 + 5, c)
    return draw


# --- the catalog ------------------------------------------------------------------------

def catalog_items():
    """(id, name, slot, price, description, drawer, starter)"""
    items = []

    def add(id_, name, slot, price, description, drawer, starter=False):
        items.append((id_, name, slot, price, description, drawer, starter))

    faces = [("smile", "Smile", 0, True), ("grin", "Big Grin", 25, False), ("happy", "Happy Eyes", 25, False),
             ("wink", "Wink", 40, False), ("surprised", "Surprised", 30, False), ("cool", "Smirk", 50, False),
             ("sleepy", "Sleepy", 30, False), ("determined", "Determined", 40, False),
             ("freckles", "Freckles", 35, False), ("blush", "Blush", 35, False), ("sparkle", "Sparkle Eyes", 75, False)]
    for kind, name, price, starter in faces:
        add(f"face_{kind}", name, "face", price, f"A face: {name.lower()}.", face_drawer(kind), starter)

    hair_colors = {"brown": "#7a4a2a", "black": "#2a2230", "blonde": "#f0c85a", "red": "#c8492e",
                   "blue": "#3a7ee0", "pink": "#f07ab8", "white": "#e8e8f0", "green": "#3fbf6a",
                   "purple": "#8a54d0"}
    hair = [("short", "Short Hair", ["brown", "black", "blonde", "red", "blue"], 30),
            ("spiky", "Spiky Hair", ["black", "blonde", "green"], 60),
            ("long", "Long Hair", ["brown", "black", "blonde", "pink"], 60),
            ("ponytail", "Ponytail", ["brown", "red", "purple"], 50),
            ("bob", "Bob", ["black", "white"], 50),
            ("curly", "Curly Hair", ["brown", "black"], 50),
            ("mohawk", "Mohawk", ["green", "pink"], 90),
            ("buzz", "Buzz Cut", ["black"], 20)]
    for style, name, colors, price in hair:
        for col in colors:
            starter = (style, col) in (("short", "brown"), ("long", "black"))
            add(f"hair_{style}_{col}", f"{name} ({col.capitalize()})", "hair", 0 if starter else price,
                f"{name}, {col}.", hair_drawer(style, hair_colors[col]), starter)

    hats = [("cap_red", "Red Cap", "cap", "#d6383e", None, 40), ("cap_blue", "Blue Cap", "cap", "#2f6fd6", None, 40),
            ("cap_black", "Black Cap", "cap", "#2a2a34", "#ffd34a", 50),
            ("beanie_red", "Red Beanie", "beanie", "#d6383e", None, 45),
            ("beanie_green", "Green Beanie", "beanie", "#2f9e5a", "#ffffff", 45),
            ("beanie_yellow", "Yellow Beanie", "beanie", "#f2c230", "#e84a6a", 45),
            ("tophat", "Top Hat", "tophat", "#262230", None, 150),
            ("crown", "Golden Crown", "crown", "#f2c230", None, 500),
            ("cowboy", "Cowboy Hat", "cowboy", "#9a6a3c", None, 120),
            ("party", "Party Hat", "party", "#e84a9a", "#ffe066", 60),
            ("wizard", "Wizard Hat", "wizard", "#5a3ad0", "#ffe066", 200),
            ("headband", "Sport Headband", "headband", "#e8304a", None, 25),
            ("viking", "Viking Helmet", "viking", "#9aa4b2", None, 250),
            ("chef", "Chef Hat", "chef", "#f4f4f4", None, 80),
            ("bunny", "Bunny Ears", "ears", "#f4f4f4", "#f7a8c0", 90),
            ("headphones", "Headphones", "headphones", "#2a2a34", "#4fd1ff", 110)]
    for id_, name, kind, color, extra, price in hats:
        add(f"hat_{id_}", name, "hat", price, f"{name}.", hat_drawer(kind, color, extra))

    shirts = [("tee_blue", "Blue T-Shirt", "tee", "#3a78d8", None, 0, True),
              ("tee_red", "Red T-Shirt", "tee", "#d6383e", None, 20, False),
              ("tee_green", "Green T-Shirt", "tee", "#2f9e5a", None, 20, False),
              ("tee_white", "White T-Shirt", "tee", "#eeeef4", None, 20, False),
              ("tee_black", "Black T-Shirt", "tee", "#2a2a34", None, 20, False),
              ("tee_yellow", "Yellow T-Shirt", "tee", "#f2c230", None, 20, False),
              ("stripes_red", "Striped Shirt (Red)", "stripes", "#eeeef4", "#d6383e", 40, False),
              ("stripes_navy", "Striped Shirt (Navy)", "stripes", "#eeeef4", "#2a3a78", 40, False),
              ("star_tee", "Star T-Shirt", "star", "#7a3ad8", "#ffe066", 60, False),
              ("hoodie_grey", "Grey Hoodie", "hoodie", "#8a8e9a", None, 80, False),
              ("hoodie_orange", "Orange Hoodie", "hoodie", "#f08a2a", None, 80, False),
              ("hoodie_black", "Black Hoodie", "hoodie", "#2a2a34", None, 80, False),
              ("jacket_denim", "Denim Jacket", "jacket", "#4a6ea8", "#f2f2f2", 120, False),
              ("jacket_leather", "Leather Jacket", "jacket", "#3a2a26", "#d6383e", 150, False),
              ("sweater_green", "Holiday Sweater", "sweater", "#2f8e4a", "#f2f2f2", 100, False),
              ("suit", "Black Suit", "suit", "#262230", "#d0303a", 200, False),
              ("tank_white", "White Tank Top", "tank", "#eeeef4", None, 15, False),
              ("jersey_red", "Red Jersey", "jersey", "#d6383e", "#ffffff", 70, False)]
    for id_, name, kind, color, extra, price, starter in shirts:
        add(f"shirt_{id_}", name, "shirt", price, f"{name}.", shirt_drawer(kind, color, extra), starter)

    pants = [("jeans_blue", "Blue Jeans", "jeans", "#3a5ea0", None, 0, True),
             ("jeans_black", "Black Jeans", "jeans", "#2a2a34", None, 30, False),
             ("shorts_khaki", "Khaki Shorts", "shorts", "#c8b07a", None, 25, False),
             ("shorts_red", "Red Shorts", "shorts", "#d6383e", None, 25, False),
             ("joggers_grey", "Grey Joggers", "joggers", "#8a8e9a", None, 40, False),
             ("cargo_green", "Cargo Pants", "cargo", "#5a6a3a", None, 50, False),
             ("dress_black", "Dress Pants", "dress", "#262230", None, 60, False),
             ("skirt_pink", "Pink Skirt", "skirt", "#f07ab8", None, 40, False),
             ("skirt_plaid", "Plaid Skirt", "skirt", "#c8383e", "#2a2a34", 50, False)]
    for id_, name, kind, color, extra, price, starter in pants:
        add(f"pants_{id_}", name, "pants", price, f"{name}.", pants_drawer(kind, color, extra), starter)

    shoes = [("sneakers_white", "White Sneakers", "sneakers", "#eeeef4", "#c8c8d0", 0, True),
             ("sneakers_red", "Red Sneakers", "sneakers", "#d6383e", None, 30, False),
             ("sneakers_black", "Black Sneakers", "sneakers", "#2a2a34", None, 30, False),
             ("boots_brown", "Brown Boots", "boots", "#7a4a2a", "#3a2a20", 50, False),
             ("hightops_blue", "Blue High-Tops", "hightops", "#2f6fd6", None, 60, False),
             ("sandals", "Sandals", "sandals", "#9a6a3c", None, 15, False)]
    for id_, name, kind, color, extra, price, starter in shoes:
        add(f"shoes_{id_}", name, "shoes", price, f"{name}.", shoes_drawer(kind, color, extra), starter)

    glasses = [("glasses", "Round Glasses", "glasses", "#2a2230", 40),
               ("sunglasses", "Sunglasses", "sunglasses", "#1b1b25", 60),
               ("star", "Star Glasses", "star", "#f2c230", 90),
               ("visor", "Cyber Visor", "visor", "#45e0ff", 180)]
    for id_, name, kind, color, price in glasses:
        add(f"glasses_{id_}", name, "glasses", price, f"{name}.", glasses_drawer(kind, color))

    neck = [("scarf_red", "Red Scarf", "scarf", "#d6383e", "#f2f2f2", 40),
            ("scarf_blue", "Blue Scarf", "scarf", "#2f6fd6", None, 40),
            ("bowtie", "Bow Tie", "bowtie", "#d6383e", None, 30),
            ("medal", "Gold Medal", "medal", "#f2c230", None, 150),
            ("chain", "Gold Chain", "chain", "#f2c230", None, 120)]
    for id_, name, kind, color, extra, price in neck:
        add(f"neck_{id_}", name, "neck", price, f"{name}.", neck_drawer(kind, color, extra))

    back = [("backpack", "Yellow Backpack", "backpack", "#f2c230", None, 60),
            ("backpack_blue", "Blue Backpack", "backpack", "#2f6fd6", None, 60),
            ("wings", "Angel Wings", "wings", "#f4f4ff", None, 300),
            ("sword", "Sword on the Back", "sword", "#7a4a2a", "#d8e0ea", 220)]
    for id_, name, kind, color, extra, price in back:
        add(f"back_{id_}", name, "back", price, f"{name}.", back_drawer(kind, color, extra))
    return items


# --- making the sheets --------------------------------------------------------------------

def sheet(drawer, front_pass):
    img = Image.new("RGBA", (SHEET_W, SHEET_H), (0, 0, 0, 0))
    for row, (view, pose_name, frames) in enumerate(ROW_DEFS):
        for f in range(frames):
            pose = Pose(view, pose_name, f)
            drawer(Canvas(img, f * CELL_W, row * CELL_H), pose, front_pass)
    return img


def empty(img):
    return img.getbbox() is None


def compose_preview(layers):
    """For the contact sheet: layers in order, then the outline (as the engine does)."""
    out = Image.new("RGBA", (SHEET_W, SHEET_H), (0, 0, 0, 0))
    for layer in layers:
        out.alpha_composite(layer)
    src = out.copy()
    w, h = out.size
    o = rgb(OUTLINE)
    for y in range(h):
        for x in range(w):
            if src.getpixel((x, y))[3]:
                continue
            cx, cy = x % CELL_W, y % CELL_H
            for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                nx, ny = cx + dx, cy + dy
                if 0 <= nx < CELL_W and 0 <= ny < CELL_H and src.getpixel((x + dx, y + dy))[3]:
                    out.putpixel((x, y), o)
                    break
    return out


def figure(look=None, row=3, column=0):
    """One frame of a look (default: the catalog's default look, from the front), from the generated files."""
    catalog = json.load(open(os.path.join(OUT, "catalog.json"), encoding="utf-8"))
    atlas = Image.open(os.path.join(OUT, "atlas.png")).convert("RGBA")
    items = {it["id"]: it for it in catalog["items"]}
    tokens = (look or catalog["default"]).split(";")
    skin = catalog["skins"][int(tokens[0][1:])]
    worn = {items[t]["slot"]: items[t] for t in tokens[1:] if t in items}

    def sheet_at(i):
        c = catalog["atlasColumns"]
        x, y = (i % c) * SHEET_W, (i // c) * SHEET_H
        return atlas.crop((x, y, x + SHEET_W, y + SHEET_H))

    backs, fronts = [], [sheet_at(skin["front"])]
    for slot in catalog["drawOrder"]:
        if slot == "body":
            backs.append(sheet_at(skin["sheet"]))
        elif slot in worn:
            backs.append(sheet_at(worn[slot]["sheet"]))
            if "front" in worn[slot]:
                fronts.append(sheet_at(worn[slot]["front"]))
    sheet_img = compose_preview(backs + fronts)
    return sheet_img.crop((column * CELL_W, row * CELL_H, (column + 1) * CELL_W, (row + 1) * CELL_H))


def main():
    os.makedirs(OUT, exist_ok=True)
    sheets = []  # (image)
    catalog = {"format": "px.avatar-catalog", "version": 1, "cell": [CELL_W, CELL_H],
               "sheet": [COLS, ROWS], "atlasColumns": ATLAS_COLS, "outline": OUTLINE,
               "rows": [{"view": v, "pose": p, "frames": n} for v, p, n in ROW_DEFS],
               "slots": SLOTS, "drawOrder": DRAW_ORDER, "skins": [], "items": []}

    def add_sheet(img):
        sheets.append(img)
        return len(sheets) - 1

    for i, skin in enumerate(SKINS):
        back = add_sheet(sheet(lambda cv, p, fp, s=skin: draw_body(cv, p, fp, s), False))
        front = add_sheet(sheet(lambda cv, p, fp, s=skin: draw_body(cv, p, fp, s), True))
        catalog["skins"].append({"id": i, "name": SKIN_NAMES[i], "color": skin, "sheet": back, "front": front})

    for id_, name, slot, price, description, drawer, starter in catalog_items():
        back = sheet(drawer, False)
        front = sheet(drawer, True)
        entry = {"id": id_, "name": name, "slot": slot, "price": price, "description": description,
                 "sheet": add_sheet(back)}
        if not empty(front):
            entry["front"] = add_sheet(front)
        if starter:
            entry["starter"] = True
        catalog["items"].append(entry)

    catalog["default"] = "s2;face_smile;hair_short_brown;shirt_tee_blue;pants_jeans_blue;shoes_sneakers_white"
    rows = (len(sheets) + ATLAS_COLS - 1) // ATLAS_COLS
    atlas = Image.new("RGBA", (ATLAS_COLS * SHEET_W, rows * SHEET_H), (0, 0, 0, 0))
    for i, img in enumerate(sheets):
        atlas.paste(img, ((i % ATLAS_COLS) * SHEET_W, (i // ATLAS_COLS) * SHEET_H))
    atlas.save(os.path.join(OUT, "atlas.png"), optimize=True)
    with open(os.path.join(OUT, "catalog.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump(catalog, f, indent=1)
        f.write("\n")
    print(f"{len(catalog['items'])} items, {len(SKINS)} skins, {len(sheets)} sheets, atlas {atlas.size}")


if __name__ == "__main__":
    main()
