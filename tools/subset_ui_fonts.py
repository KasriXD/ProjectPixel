#!/usr/bin/env python3
"""Makes Studio's interface fonts: subsets Inter and JetBrains Mono to the
characters Studio needs and converts them to TrueType outlines (Dear ImGui's
rasterizer reads TrueType best).

    pip install fonttools
    python3 tools/subset_ui_fonts.py SOURCE.otf third_party/fonts/inter/Inter-Regular.ttf
"""
import sys
from fontTools.ttLib import TTFont, newTable
from fontTools.pens.cu2quPen import Cu2QuPen
from fontTools.pens.ttGlyphPen import TTGlyphPen
from fontTools import subset

UNICODES = "U+0020-007E,U+00A0-024F,U+0370-03FF,U+0400-04FF,U+2000-206F,U+20AC,U+2122,U+2190-21FF,U+2212,U+25A0-25FF,U+2713,U+2717"

def otf_to_ttf(font):
    glyph_order = font.getGlyphOrder()
    font["loca"] = newTable("loca")
    font["glyf"] = glyf = newTable("glyf")
    glyf.glyphOrder = glyph_order
    glyf.glyphs = {}
    gs = font.getGlyphSet()
    for name in glyph_order:
        pen = TTGlyphPen(gs)
        gs[name].draw(Cu2QuPen(pen, 1.0, reverse_direction=True))
        glyf[name] = pen.glyph()
    font["maxp"] = maxp = newTable("maxp"); maxp.tableVersion = 0x00010000
    for attr in ("maxZones","maxTwilightPoints","maxStorage","maxFunctionDefs","maxInstructionDefs","maxStackElements","maxSizeOfInstructions","maxComponentElements"):
        setattr(maxp, attr, 0)
    maxp.maxZones = 1
    maxp.maxComponentDepth = 0
    font["head"].indexToLocFormat = 0
    font["head"].glyphDataFormat = 0
    font["post"].formatType = 3.0
    del font["CFF "]
    if "VORG" in font: del font["VORG"]
    font.sfntVersion = "\x00\x01\x00\x00"

def build(src, dst):
    opts = subset.Options(); opts.layout_features = ["kern","liga","calt"]; opts.name_IDs=["*"]; opts.notdef_outline=True
    f = TTFont(src)
    s = subset.Subsetter(opts); s.populate(unicodes=subset.parse_unicodes(UNICODES)); s.subset(f)
    if "CFF " in f: otf_to_ttf(f)
    f.save(dst)

build(sys.argv[1], sys.argv[2])
