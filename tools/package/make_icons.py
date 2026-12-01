#!/usr/bin/env python3
"""Makes the programs' Windows icons (apps/common/windows/*.ico) from the
starter library's pixel art, so the icons and the games look alike.

    python3 tools/package/make_icons.py
"""
import os

from PIL import Image, ImageDraw

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
ART = os.path.join(ROOT, "library", "art")
OUT = os.path.join(ROOT, "apps", "common", "windows")
SIZES = [16, 24, 32, 48, 64, 128, 256]


# A small pencil (12x12), for "make".
PENCIL = [
    "..........kk",
    ".........kppk",
    "........kyypk",
    ".......kyyyk.",
    "......kyyyk..",
    ".....kyyyk...",
    "....kyyyk....",
    "...kyyyk.....",
    "..kwyyk......",
    "..kwwk.......",
    ".kddk........",
    ".kk..........",
]
COLOURS = {"k": (29, 35, 48, 255), "p": (240, 120, 150, 255), "y": (255, 205, 60, 255), "w": (240, 220, 180, 255),
           "d": (60, 60, 70, 255)}


def pencil():
    image = Image.new("RGBA", (13, 12), (0, 0, 0, 0))
    for y, row in enumerate(PENCIL):
        for x, c in enumerate(row):
            if c in COLOURS:
                image.putpixel((x, y), COLOURS[c])
    return image


def tile(background, sprite, frame=0, badge=None):
    """A 16x16 picture on a rounded square, scaled up without blurring."""
    canvas = Image.new("RGBA", (32, 32), (0, 0, 0, 0))
    ImageDraw.Draw(canvas).rounded_rectangle((0, 0, 31, 31), radius=6, fill=background)
    art = Image.open(os.path.join(ART, sprite)).convert("RGBA")
    art = art.crop((frame * 16, 0, frame * 16 + 16, 16))
    canvas.alpha_composite(art.resize((24, 24), Image.NEAREST), (4, 4))
    if badge:
        canvas.alpha_composite(badge[0], badge[1])
    return canvas


def save(image, name):
    big = image.resize((256, 256), Image.NEAREST)
    big.save(os.path.join(OUT, name), sizes=[(s, s) for s in SIZES])


def main():
    os.makedirs(OUT, exist_ok=True)
    save(tile((46, 104, 196, 255), "hero.png"), "player.ico")                            # play: the hero
    save(tile((232, 140, 48, 255), "hero.png", badge=(pencil(), (18, 18))), "studio.ico")  # make: hero and a pencil
    save(tile((52, 58, 72, 255), "coin.png"), "tool.ico")                                 # the other programs
    for name in sorted(os.listdir(OUT)):
        print(name, os.path.getsize(os.path.join(OUT, name)))


if __name__ == "__main__":
    main()
