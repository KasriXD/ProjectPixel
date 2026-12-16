#!/usr/bin/env python3
"""Writes engine/text/src/UnicodeTables.inc from Unicode's character data.

The engine needs a few properties of every character to put text in the
order a reader expects and to join letters (docs/text.md#right-to-left-and-
joined-letters): its bidirectional class, its mirror image and bracket pair,
how it joins (Arabic), its script, its general category, its combining class
and whether it is drawn at all; and, for the shapers of Indian and
South-East Asian scripts, each letter's category (tools/text_indic_tables.py). They come from ICU's "preparsed UCD"
(ppucd.txt), one file that holds every property of the Unicode Character
Database (third_party/unicode/README.md says where it comes from and its
licence). Run:

    python3 tools/generate_unicode_tables.py path/to/ppucd.txt

The output is deterministic; tests/test_text.cpp checks a few characters of
every table.
"""

import hashlib
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import text_indic_tables  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "engine/text/src/UnicodeTables.inc"

# The order of these lists is the order of the C++ enums in
# engine/text/include/px/text/Unicode.hpp.
BIDI = ["L", "R", "AL", "EN", "ES", "ET", "AN", "CS", "NSM", "BN", "B", "S", "WS", "ON",
        "LRE", "LRO", "RLE", "RLO", "PDF", "LRI", "RLI", "FSI", "PDI"]
GC = ["Cn", "Lu", "Ll", "Lt", "Lm", "Lo", "Mn", "Mc", "Me", "Nd", "Nl", "No", "Pc", "Pd", "Ps",
      "Pe", "Pi", "Pf", "Po", "Sm", "Sc", "Sk", "So", "Zs", "Zl", "Zp", "Cc", "Cf", "Cs", "Co"]
JT = ["U", "C", "D", "R", "L", "T"]
# Line_Break classes (UAX #14), in the order of text::LineBreakClass.
LB = ["XX", "BK", "CR", "LF", "NL", "SP", "ZW", "WJ", "GL", "CB", "CM", "ZWJ", "BA", "BB", "B2", "HY", "CL", "CP",
      "EX", "IN", "NS", "OP", "QU", "IS", "NU", "PO", "PR", "SY", "AI", "AL", "CJ", "EB", "EM", "H2", "H3", "HL", "ID",
      "JL", "JV", "JT", "RI", "SA", "AK", "AP", "AS", "VF", "VI", "SG"]


def parse(path):
    """Every code point's properties: a dict of the ones we need."""
    defaults = {}
    blocks = []  # (first, last, props)
    lines = []   # (first, last, props, kind)
    version = None
    for raw in Path(path).read_text(encoding="utf-8").splitlines():
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        fields = line.split(";")
        kind = fields[0]
        if kind == "ucd":
            version = fields[1]
            continue
        if kind not in ("defaults", "block", "cp", "unassigned"):
            continue
        rng = fields[1]
        first, _, last = rng.partition("..")
        first = int(first, 16)
        last = int(last, 16) if last else first
        props = {}
        for f in fields[2:]:
            if "=" in f:
                k, v = f.split("=", 1)
                props[k] = v
            elif f.startswith("-"):
                props[f[1:]] = False
            elif f:
                props[f] = True
        if kind == "defaults":
            defaults = props
        elif kind == "block":
            blocks.append((first, last, props))
        else:
            lines.append((first, last, props, kind))
    return version, defaults, blocks, lines


def build(version, defaults, blocks, lines):
    size = 0x110000
    keys = ["bc", "gc", "jt", "sc", "ccc", "DI", "bmg", "bpb", "bpt", "dm", "dt", "Comp_Ex", "InSC", "InPC", "blk", "lb",
            "ea", "ExtPict"]

    def pick(base, over):
        d = dict(base)
        d.update(over)
        return d

    base = {k: defaults.get(k) for k in keys}
    base["ccc"] = "0"
    base["DI"] = False
    base["ExtPict"] = False
    props = [None] * size
    # Blocks first: a code point in a block with no line of its own (most of
    # a CJK or Hangul block) takes the block's properties.
    plain = base
    for first, last, p in blocks:
        bp = pick(base, {k: v for k, v in p.items() if k in keys})
        for c in range(first, last + 1):
            props[c] = bp
    block_of = {}
    for first, last, p in blocks:
        block_of[(first, last)] = p
    sorted_blocks = sorted(blocks)
    import bisect
    starts = [b[0] for b in sorted_blocks]
    for first, last, p, kind in lines:
        if kind == "unassigned":
            start = base
        else:
            i = bisect.bisect_right(starts, first) - 1
            if i >= 0 and sorted_blocks[i][0] <= first <= sorted_blocks[i][1]:
                start = pick(base, {k: v for k, v in sorted_blocks[i][2].items() if k in keys})
            else:
                start = base
        cp = pick(start, {k: v for k, v in p.items() if k in keys})
        for c in range(first, last + 1):
            props[c] = cp
    for c in range(size):
        if props[c] is None:
            props[c] = plain
    return props


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    path = sys.argv[1]
    version, defaults, blocks, lines = parse(path)
    props = build(version, defaults, blocks, lines)
    scripts = sorted({p["sc"] for p in props})
    # Common and Inherited first: the engine checks them by number.
    for s in ("Zinh", "Zyyy", "Zzzz"):
        scripts.remove(s)
    scripts = ["Zzzz", "Zyyy", "Zinh"] + scripts
    sc_index = {s: i for i, s in enumerate(scripts)}

    def pack(p):
        bc = BIDI.index(p["bc"])
        gc = GC.index(p["gc"])
        jt = JT.index(p["jt"])
        di = 1 if p["DI"] else 0
        return bc | (gc << 5) | (jt << 10) | (di << 13) | (sc_index[p["sc"]] << 16)

    ranges = []
    last = None
    for c, p in enumerate(props):
        v = pack(p)
        if v != last:
            ranges.append((c, v))
            last = v
    ccc = []
    last = None
    for c, p in enumerate(props):
        v = int(p["ccc"])
        if v != last:
            ccc.append((c, v))
            last = v
    mirrors = []
    brackets = []
    for c, p in enumerate(props):
        bmg = p.get("bmg")
        if bmg and bmg != "<code point>" and int(bmg, 16) != c:
            mirrors.append((c, int(bmg, 16)))
        bpt = p.get("bpt")
        if bpt in ("o", "c"):
            brackets.append((c, int(p["bpb"], 16), 1 if bpt == "o" else 2))

    # Canonical decompositions (one step), the pairs that compose again
    # (composition exclusions left out), and Arabic presentation forms (for
    # fonts that have those letters but no joining rules).
    decompositions = []
    compositions = []
    forms = []
    form_kinds = {"Iso": 0, "Fin": 1, "Init": 2, "Med": 3}
    for c, p in enumerate(props):
        dm = p.get("dm")
        if not dm or dm == "<code point>" or 0xAC00 <= c <= 0xD7A3:
            continue
        parts = [int(x, 16) for x in dm.split()]
        dt = p.get("dt")
        if dt == "Can":
            if len(parts) > 2:
                sys.exit(f"{c:04X}: a canonical decomposition of more than two")
            decompositions.append((c, parts[0], parts[1] if len(parts) == 2 else 0))
            if len(parts) == 2 and not p.get("Comp_Ex"):
                compositions.append((parts[0], parts[1], c))
        elif dt in form_kinds and 0xFB50 <= c <= 0xFEFF:
            if len(parts) == 1:
                forms.append((parts[0], 0, form_kinds[dt], c))
            elif len(parts) == 2 and parts[0] == 0x644:
                forms.append((parts[0], parts[1], form_kinds[dt], c))  # lam with alef
    compositions.sort()
    forms.sort()

    # The categories the shapers of Indian and South-East Asian scripts sort
    # letters by (tools/text_indic_tables.py: HarfBuzz's generators ported).
    indic = text_indic_tables.indic_categories(props)
    use = text_indic_tables.use_categories(props)
    shaping = []
    last = None
    for c in range(len(props)):
        cat, pos = indic.get(c, (0, 14))
        v = cat | (pos << 6) | (use.get(c, 0) << 10)
        if v != last:
            shaping.append((c, v))
            last = v
    constraints = text_indic_tables.vowel_constraints(props)

    # Where lines may break (UAX #14): the Line_Break class, whether the
    # character is wide in East Asian text (East_Asian_Width F, W or H) and
    # whether it is a pictograph (Extended_Pictographic).
    breaks = []
    last = None
    for c, p in enumerate(props):
        wide = 1 if p["ea"] in ("F", "W", "H") else 0
        v = LB.index(p["lb"]) | (wide << 6) | ((1 if p["ExtPict"] else 0) << 7)
        if v != last:
            breaks.append((c, v))
            last = v

    sha = hashlib.sha256(Path(path).read_bytes()).hexdigest()
    out = []
    out.append("// Generated by tools/generate_unicode_tables.py from ICU's ppucd.txt")
    out.append(f"// (the Unicode Character Database {version}, sha256 {sha}).")
    out.append("// Unicode data: Copyright (c) 1991-2023 Unicode, Inc. Unicode License v3")
    out.append("// (third_party/unicode/LICENSE.txt). Do not edit by hand.")
    out.append("")
    out.append(f'inline constexpr const char* kUnicodeVersion = "{version}";')
    out.append("")
    out.append("// Scripts by number (ISO 15924 codes).")
    out.append(f"inline constexpr std::array<const char*, {len(scripts)}> kScriptCodes{{")
    for i in range(0, len(scripts), 10):
        out.append("    " + " ".join(f'"{s}",' for s in scripts[i:i + 10]))
    out.append("};")
    out.append("")
    out.append("// From each first code point on, until the next: bidirectional class (bits 0-4),")
    out.append("// general category (5-9), joining type (10-12), drawn-nothing (13), script (16-23).")
    out.append(f"inline constexpr std::array<std::uint32_t, {len(ranges)}> kRangeStarts{{")
    for i in range(0, len(ranges), 12):
        out.append("    " + " ".join(f"0x{c:X}," for c, _ in ranges[i:i + 12]))
    out.append("};")
    out.append(f"inline constexpr std::array<std::uint32_t, {len(ranges)}> kRangeValues{{")
    for i in range(0, len(ranges), 12):
        out.append("    " + " ".join(f"0x{v:X}," for _, v in ranges[i:i + 12]))
    out.append("};")
    out.append("")
    out.append("// Canonical combining classes, from each first code point on.")
    out.append(f"inline constexpr std::array<std::uint32_t, {len(ccc)}> kCombiningStarts{{")
    for i in range(0, len(ccc), 12):
        out.append("    " + " ".join(f"0x{c:X}," for c, _ in ccc[i:i + 12]))
    out.append("};")
    out.append(f"inline constexpr std::array<std::uint8_t, {len(ccc)}> kCombiningValues{{")
    for i in range(0, len(ccc), 20):
        out.append("    " + " ".join(f"{v}," for _, v in ccc[i:i + 20]))
    out.append("};")
    out.append("")
    out.append("// Mirror images (Bidi_Mirroring_Glyph): character, its mirror.")
    out.append(f"inline constexpr std::array<std::array<std::uint32_t, 2>, {len(mirrors)}> kMirrors{{{{")
    for i in range(0, len(mirrors), 6):
        out.append("    " + " ".join(f"{{0x{a:X}, 0x{b:X}}}," for a, b in mirrors[i:i + 6]))
    out.append("}};")
    out.append("")
    out.append("// Brackets (Bidi_Paired_Bracket): character, its pair, 1 opening or 2 closing.")
    out.append(f"inline constexpr std::array<std::array<std::uint32_t, 3>, {len(brackets)}> kBrackets{{{{")
    for i in range(0, len(brackets), 5):
        out.append("    " + " ".join(f"{{0x{a:X}, 0x{b:X}, {t}}}," for a, b, t in brackets[i:i + 5]))
    out.append("}};")
    out.append("")
    out.append("// Canonical decompositions (one step): character, first part, second part (0: none).")
    out.append(f"inline constexpr std::array<std::array<std::uint32_t, 3>, {len(decompositions)}> kDecompositions{{{{")
    for i in range(0, len(decompositions), 5):
        out.append("    " + " ".join(f"{{0x{a:X}, 0x{b:X}, 0x{c:X}}}," for a, b, c in decompositions[i:i + 5]))
    out.append("}};")
    out.append("")
    out.append("// Pairs that compose (sorted): first, second, the composed character.")
    out.append(f"inline constexpr std::array<std::array<std::uint32_t, 3>, {len(compositions)}> kCompositions{{{{")
    for i in range(0, len(compositions), 5):
        out.append("    " + " ".join(f"{{0x{a:X}, 0x{b:X}, 0x{c:X}}}," for a, b, c in compositions[i:i + 5]))
    out.append("}};")
    out.append("")
    out.append("// Arabic presentation forms (sorted): letter, second letter (lam with alef; else 0),")
    out.append("// form (0 alone, 1 final, 2 initial, 3 medial), the presentation form.")
    out.append(f"inline constexpr std::array<std::array<std::uint32_t, 4>, {len(forms)}> kArabicForms{{{{")
    for i in range(0, len(forms), 4):
        out.append("    " + " ".join(f"{{0x{a:X}, 0x{b:X}, {k}, 0x{c:X}}}," for a, b, k, c in forms[i:i + 4]))
    out.append("}};")
    out.append("")
    out.append("// Shaping categories, from each first code point on: Indic category (bits 0-5),")
    out.append("// Indic position (6-9), Universal Shaping Engine category (10-15); HarfBuzz's numbers.")
    out.append(f"inline constexpr std::array<std::uint32_t, {len(shaping)}> kShapingStarts{{")
    for i in range(0, len(shaping), 12):
        out.append("    " + " ".join(f"0x{c:X}," for c, _ in shaping[i:i + 12]))
    out.append("};")
    out.append(f"inline constexpr std::array<std::uint16_t, {len(shaping)}> kShapingValues{{")
    for i in range(0, len(shaping), 12):
        out.append("    " + " ".join(f"0x{v:X}," for _, v in shaping[i:i + 12]))
    out.append("};")
    out.append("")
    out.append("// Vowel sequences that look like another vowel (sorted): first, second, third (0: none),")
    out.append("// letters after the first kept before the dotted circle that goes between them.")
    out.append(f"inline constexpr std::array<std::array<std::uint32_t, 4>, {len(constraints)}> kVowelConstraints{{{{")
    for i in range(0, len(constraints), 4):
        out.append("    " + " ".join(f"{{0x{a:X}, 0x{b:X}, 0x{c:X}, {k}}}," for a, b, c, k in constraints[i:i + 4]))
    out.append("}};")
    out.append("")
    out.append("// Line breaking, from each first code point on: Line_Break class (bits 0-5), East Asian")
    out.append("// wide (6), Extended_Pictographic (7).")
    out.append(f"inline constexpr std::array<std::uint32_t, {len(breaks)}> kLineBreakStarts{{")
    for i in range(0, len(breaks), 12):
        out.append("    " + " ".join(f"0x{c:X}," for c, _ in breaks[i:i + 12]))
    out.append("};")
    out.append(f"inline constexpr std::array<std::uint8_t, {len(breaks)}> kLineBreakValues{{")
    for i in range(0, len(breaks), 16):
        out.append("    " + " ".join(f"{v}," for _, v in breaks[i:i + 16]))
    out.append("};")
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text("\n".join(out) + "\n", encoding="utf-8")
    print(f"{OUT.relative_to(ROOT)}: Unicode {version}, {len(ranges)} ranges, {len(ccc)} combining ranges, "
          f"{len(mirrors)} mirrors, {len(brackets)} brackets, {len(scripts)} scripts, {len(decompositions)} "
          f"decompositions, {len(compositions)} compositions, {len(forms)} Arabic forms, {len(shaping)} shaping ranges, {len(constraints)} vowel constraints, "
          f"{len(breaks)} line break ranges")


if __name__ == "__main__":
    main()
