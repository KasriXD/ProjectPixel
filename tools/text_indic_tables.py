"""The letter categories of Indian and South-East Asian scripts.

A port of HarfBuzz 8.3's gen-indic-table.py and gen-use-table.py (Old MIT
licence, docs/dependencies.md), reading ICU's ppucd.txt instead of the
separate Unicode files, and Microsoft's additions to them
(third_party/unicode/ms-use, MIT). tools/generate_unicode_tables.py calls
indic_categories() and use_categories(); the engine's shapers
(engine/text/src/ShaperIndic.cpp and friends) read the results.
"""

from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
MS_USE = ROOT / "third_party/unicode/ms-use"

# --- the Indic, Khmer and Myanmar shapers' categories (gen-indic-table.py) ----

INDIC_CAT = {"X": 0, "C": 1, "V": 2, "N": 3, "H": 4, "ZWNJ": 5, "ZWJ": 6, "M": 7, "SM": 8, "A": 9, "VD": 9,
             "PLACEHOLDER": 10, "DOTTEDCIRCLE": 11, "RS": 12, "MPst": 13, "Repha": 14, "Ra": 15, "CM": 16,
             "Symbol": 17, "CS": 18,
             # Khmer
             "VAbv": 20, "VBlw": 21, "VPre": 22, "VPst": 23, "Robatic": 25, "Xgroup": 26, "Ygroup": 27,
             # Myanmar
             "IV": 2, "DB": 3, "GB": 10, "As": 32, "MH": 35, "MR": 36, "MW": 37, "MY": 38, "PT": 39, "VS": 40,
             "ML": 41}
INDIC_POS = {"START": 0, "RA_TO_BECOME_REPH": 1, "PRE_M": 2, "PRE_C": 3, "BASE_C": 4, "AFTER_MAIN": 5,
             "ABOVE_C": 6, "BEFORE_SUB": 7, "BELOW_C": 8, "AFTER_SUB": 9, "BEFORE_POST": 10, "POST_C": 11,
             "AFTER_POST": 12, "SMVD": 13, "END": 14}

ALLOWED_SINGLES = [0x00A0, 0x25CC]
# ppucd's short block names for HarfBuzz's list.
ALLOWED_BLOCKS = ["ASCII", "Latin_1_Sup", "Devanagari", "Bengali", "Gurmukhi", "Gujarati", "Oriya", "Tamil",
                  "Telugu", "Kannada", "Malayalam", "Myanmar", "Khmer", "Vedic_Ext", "Punctuation",
                  "Super_And_Sub", "Devanagari_Ext", "Myanmar_Ext_B", "Myanmar_Ext_A"]

CATEGORY_MAP = {
    "Other": "X", "Avagraha": "Symbol", "Bindu": "SM", "Brahmi_Joining_Number": "PLACEHOLDER",
    "Cantillation_Mark": "A", "Consonant": "C", "Consonant_Dead": "C", "Consonant_Final": "CM",
    "Consonant_Head_Letter": "C", "Consonant_Initial_Postfixed": "C", "Consonant_Killer": "M",
    "Consonant_Medial": "CM", "Consonant_Placeholder": "PLACEHOLDER", "Consonant_Preceding_Repha": "Repha",
    "Consonant_Prefixed": "X", "Consonant_Subjoined": "CM", "Consonant_Succeeding_Repha": "CM",
    "Consonant_With_Stacker": "CS", "Gemination_Mark": "SM", "Invisible_Stacker": "H", "Joiner": "ZWJ",
    "Modifying_Letter": "X", "Non_Joiner": "ZWNJ", "Nukta": "N", "Number": "PLACEHOLDER",
    "Number_Joiner": "PLACEHOLDER", "Pure_Killer": "M", "Register_Shifter": "RS", "Syllable_Modifier": "SM",
    "Tone_Letter": "X", "Tone_Mark": "N", "Virama": "H", "Visarga": "SM", "Vowel": "V",
    "Vowel_Dependent": "M", "Vowel_Independent": "V",
}
POSITION_MAP = {
    "NA": "END", "Left": "PRE_C", "Top": "ABOVE_C", "Bottom": "BELOW_C", "Right": "POST_C",
    "Bottom_And_Right": "POST_C", "Left_And_Right": "POST_C", "Top_And_Bottom": "BELOW_C",
    "Top_And_Bottom_And_Left": "BELOW_C", "Top_And_Bottom_And_Right": "POST_C", "Top_And_Left": "ABOVE_C",
    "Top_And_Left_And_Right": "POST_C", "Top_And_Right": "POST_C", "Overstruck": "AFTER_MAIN",
    "Visual_Order_Left": "PRE_M",
}
CATEGORY_OVERRIDES = {}
for u in range(0xFE00, 0xFE10):
    CATEGORY_OVERRIDES[u] = "VS"
CATEGORY_OVERRIDES.update({
    0x2015: "PLACEHOLDER", 0x2022: "PLACEHOLDER", 0x25FB: "PLACEHOLDER", 0x25FC: "PLACEHOLDER",
    0x25FD: "PLACEHOLDER", 0x25FE: "PLACEHOLDER",
    0x0930: "Ra", 0x09B0: "Ra", 0x09F0: "Ra", 0x0A30: "Ra", 0x0AB0: "Ra", 0x0B30: "Ra", 0x0BB0: "Ra",
    0x0C30: "Ra", 0x0CB0: "Ra", 0x0D30: "Ra",
    0x0953: "SM", 0x0954: "SM", 0x0A40: "MPst", 0x0A72: "C", 0x0A73: "C", 0x1CF5: "C", 0x1CF6: "C",
    0x1CE2: "A", 0x1CE3: "A", 0x1CE4: "A", 0x1CE5: "A", 0x1CE6: "A", 0x1CE7: "A", 0x1CE8: "A", 0x1CED: "A",
    0xA8F2: "Symbol", 0xA8F3: "Symbol", 0xA8F4: "Symbol", 0xA8F5: "Symbol", 0xA8F6: "Symbol",
    0xA8F7: "Symbol", 0x1CE9: "Symbol", 0x1CEA: "Symbol", 0x1CEB: "Symbol", 0x1CEC: "Symbol",
    0x1CEE: "Symbol", 0x1CEF: "Symbol", 0x1CF0: "Symbol", 0x1CF1: "Symbol",
    0x0A51: "M", 0x11301: "SM", 0x11302: "SM", 0x11303: "SM", 0x1133B: "N", 0x1133C: "N", 0x0AFB: "N",
    0x0B55: "N", 0x09FC: "PLACEHOLDER", 0x0C80: "PLACEHOLDER", 0x0D04: "PLACEHOLDER", 0x25CC: "DOTTEDCIRCLE",
    # Khmer
    0x179A: "Ra", 0x17CC: "Robatic", 0x17C9: "Robatic", 0x17CA: "Robatic", 0x17C6: "Xgroup",
    0x17CB: "Xgroup", 0x17CD: "Xgroup", 0x17CE: "Xgroup", 0x17CF: "Xgroup", 0x17D0: "Xgroup",
    0x17D1: "Xgroup", 0x17C7: "Ygroup", 0x17C8: "Ygroup", 0x17DD: "Ygroup", 0x17D3: "Ygroup",
    0x17D9: "PLACEHOLDER",
    # Myanmar
    0x104E: "C", 0x1004: "Ra", 0x101B: "Ra", 0x105A: "Ra", 0x1032: "A", 0x1036: "A", 0x103A: "As",
    0x103E: "MH", 0x1060: "ML", 0x103C: "MR", 0x103D: "MW", 0x1082: "MW", 0x103B: "MY", 0x105E: "MY",
    0x105F: "MY", 0x1063: "PT", 0x1064: "PT", 0x1069: "PT", 0x106A: "PT", 0x106B: "PT", 0x106C: "PT",
    0x106D: "PT", 0xAA7B: "PT", 0x1038: "SM", 0x1087: "SM", 0x1088: "SM", 0x1089: "SM", 0x108A: "SM",
    0x108B: "SM", 0x108C: "SM", 0x108D: "SM", 0x108F: "SM", 0x109A: "SM", 0x109B: "SM", 0x109C: "SM",
    0x104A: "PLACEHOLDER",
})
POSITION_OVERRIDES = {0x0A51: "BELOW_C", 0x0B01: "BEFORE_SUB"}


def matra_pos_right(u, block):
    return {"Devanagari": "AFTER_SUB", "Bengali": "AFTER_POST", "Gurmukhi": "AFTER_POST",
            "Gujarati": "AFTER_POST", "Oriya": "AFTER_POST", "Tamil": "AFTER_POST",
            "Telugu": "BEFORE_SUB" if u <= 0x0C42 else "AFTER_SUB",
            "Kannada": "BEFORE_SUB" if u < 0x0CC3 or u > 0x0CD6 else "AFTER_SUB",
            "Malayalam": "AFTER_POST"}.get(block, "AFTER_SUB")


def matra_pos_top(u, block):
    return {"Devanagari": "AFTER_SUB", "Gurmukhi": "AFTER_POST", "Gujarati": "AFTER_SUB",
            "Oriya": "AFTER_MAIN", "Tamil": "AFTER_SUB", "Telugu": "BEFORE_SUB",
            "Kannada": "BEFORE_SUB"}.get(block, "AFTER_SUB")


def matra_pos_bottom(u, block):
    return {"Devanagari": "AFTER_SUB", "Bengali": "AFTER_SUB", "Gurmukhi": "AFTER_POST",
            "Gujarati": "AFTER_POST", "Oriya": "AFTER_SUB", "Tamil": "AFTER_POST", "Telugu": "BEFORE_SUB",
            "Kannada": "BEFORE_SUB", "Malayalam": "AFTER_POST"}.get(block, "AFTER_SUB")


def indic_matra_position(u, pos, block):
    if pos == "PRE_C":
        return "PRE_M"
    if pos == "POST_C":
        return matra_pos_right(u, block)
    if pos == "ABOVE_C":
        return matra_pos_top(u, block)
    if pos == "BELOW_C":
        return matra_pos_bottom(u, block)
    raise AssertionError(hex(u))


def position_to_category(pos):
    return {"PRE_C": "VPre", "ABOVE_C": "VAbv", "BELOW_C": "VBlw", "POST_C": "VPst"}[pos]


def indic_categories(props):
    """{code point: (category number, position number)} for the code points
    that are not (X, END)."""
    data = {}
    for u, p in enumerate(props):
        if u in ALLOWED_SINGLES or p["blk"] in ALLOWED_BLOCKS:
            data[u] = (CATEGORY_MAP[p["InSC"]], POSITION_MAP[p["InPC"]], p["blk"])
    for u, cat in CATEGORY_OVERRIDES.items():
        _, pos, _ = data.get(u, ("X", "END", None))
        data[u] = (cat, pos, props[u]["blk"])
    positioned = ("CM", "SM", "RS", "H", "M", "MPst")
    for u, (cat, pos, block) in data.items():
        if cat not in positioned:
            data[u] = (cat, "END", block)
    consonants = ("C", "CS", "Ra", "CM", "V", "PLACEHOLDER", "DOTTEDCIRCLE")
    for u, (cat, pos, block) in data.items():
        if cat in consonants:
            pos = "BASE_C"
        elif cat in ("M", "MPst"):
            if block.startswith("Khmer") or block.startswith("Myanmar"):
                cat = position_to_category(pos)
            else:
                pos = indic_matra_position(u, pos, block)
        elif cat in ("SM", "VD", "A", "Symbol"):
            pos = "SMVD"
        data[u] = (cat, pos, block)
    for u, pos in POSITION_OVERRIDES.items():
        cat, _, _ = data.get(u, ("X", "END", None))
        data[u] = (cat, pos, props[u]["blk"])
    out = {}
    for u, (cat, pos, _) in data.items():
        v = (INDIC_CAT[cat], INDIC_POS[pos])
        if v != (0, INDIC_POS["END"]):
            out[u] = v
    return out


# --- the Universal Shaping Engine's categories (gen-use-table.py) -------------

USE_CAT = {"O": 0, "B": 1, "N": 4, "GB": 5, "CGJ": 6, "SUB": 11, "H": 12, "HN": 13, "ZWNJ": 14, "WJ": 16,
           "R": 18, "CS": 43, "IS": 44, "Sk": 48, "G": 49, "J": 50, "SB": 51, "SE": 52, "HVM": 53, "HM": 54,
           "HR": 55, "FAbv": 24, "FBlw": 25, "FPst": 26, "MAbv": 27, "MBlw": 28, "MPst": 29, "MPre": 30,
           "CMAbv": 31, "CMBlw": 32, "VAbv": 33, "VBlw": 34, "VPst": 35, "VPre": 22, "VMAbv": 37, "VMBlw": 38,
           "VMPst": 39, "VMPre": 23, "SMAbv": 41, "SMBlw": 42, "FMAbv": 45, "FMBlw": 46, "FMPst": 47}
DISABLED_SCRIPTS = {"Arab", "Laoo", "Samr", "Syrc", "Thai"}


def read_additional(name):
    out = {}
    for line in (MS_USE / name).read_text(encoding="utf-8").splitlines():
        line = line.split("#", 1)[0]
        fields = [x.strip() for x in line.split(";")]
        if len(fields) < 2:
            continue
        first, _, last = fields[0].partition("..")
        for u in range(int(first, 16), int(last or first, 16) + 1):
            out[u] = fields[1]
    return out


def is_base(u, sc, di, gc, jt):
    return (sc in ("Number", "Consonant", "Consonant_Head_Letter", "Tone_Letter", "Vowel_Independent")
            or (jt in "CDLR" and sc != "Joiner")
            or (gc == "Lo" and sc in ("Avagraha", "Bindu", "Consonant_Final", "Consonant_Medial",
                                      "Consonant_Subjoined", "Vowel", "Vowel_Dependent")))


def is_base_other(u, sc, di, gc, jt):
    return sc == "Consonant_Placeholder" or u in (0x2015, 0x2022, 0x25FB, 0x25FC, 0x25FD, 0x25FE)


def is_cgj(u, sc, di, gc, jt):
    return sc == "Joiner" or (di and gc in ("Mc", "Me", "Mn"))


def is_sym_mod(u, sc, di, gc, jt):
    return sc == "Symbol_Modifier"


def is_word_joiner(u, sc, di, gc, jt):
    return ((di and u not in (0x115F, 0x1160, 0x3164, 0xFFA0, 0x1BCA0, 0x1BCA1, 0x1BCA2, 0x1BCA3)
             and sc == "Other" and not is_cgj(u, sc, di, gc, jt)) or gc == "Cn")


USE_MAPPING = [
    ("B", is_base),
    ("N", lambda u, sc, di, gc, jt: sc == "Brahmi_Joining_Number"),
    ("GB", is_base_other),
    ("CGJ", is_cgj),
    ("F", lambda u, sc, di, gc, jt: (sc == "Consonant_Final" and gc != "Lo") or sc == "Consonant_Succeeding_Repha"),
    ("FM", lambda u, sc, di, gc, jt: sc == "Syllable_Modifier"),
    ("M", lambda u, sc, di, gc, jt: (sc == "Consonant_Medial" and gc != "Lo") or sc == "Consonant_Initial_Postfixed"),
    ("CM", lambda u, sc, di, gc, jt: sc in ("Nukta", "Gemination_Mark", "Consonant_Killer")),
    ("SUB", lambda u, sc, di, gc, jt: sc == "Consonant_Subjoined" and gc != "Lo"),
    ("CS", lambda u, sc, di, gc, jt: sc == "Consonant_With_Stacker"),
    ("H", lambda u, sc, di, gc, jt: sc == "Virama" and u != 0x0DCA),
    ("HVM", lambda u, sc, di, gc, jt: u == 0x0DCA),
    ("HN", lambda u, sc, di, gc, jt: sc == "Number_Joiner"),
    ("IS", lambda u, sc, di, gc, jt: sc == "Invisible_Stacker" and u != 0x1A60),
    ("G", lambda u, sc, di, gc, jt: sc == "Hieroglyph"),
    ("HM", lambda u, sc, di, gc, jt: sc == "Hieroglyph_Modifier"),
    ("HR", lambda u, sc, di, gc, jt: sc == "Hieroglyph_Mirror"),
    ("J", lambda u, sc, di, gc, jt: sc == "Hieroglyph_Joiner"),
    ("SB", lambda u, sc, di, gc, jt: sc in ("Hieroglyph_Mark_Begin", "Hieroglyph_Segment_Begin")),
    ("SE", lambda u, sc, di, gc, jt: sc in ("Hieroglyph_Mark_End", "Hieroglyph_Segment_End")),
    ("ZWNJ", lambda u, sc, di, gc, jt: sc == "Non_Joiner"),
    ("O", lambda u, sc, di, gc, jt: ((gc == "Po" or sc in ("Consonant_Dead", "Joiner", "Modifying_Letter", "Other"))
                                     and not is_base(u, sc, di, gc, jt) and not is_base_other(u, sc, di, gc, jt)
                                     and not is_cgj(u, sc, di, gc, jt) and not is_sym_mod(u, sc, di, gc, jt)
                                     and not is_word_joiner(u, sc, di, gc, jt))),
    ("R", lambda u, sc, di, gc, jt: sc in ("Consonant_Preceding_Repha", "Consonant_Prefixed")),
    ("Sk", lambda u, sc, di, gc, jt: u == 0x1A60),
    ("SM", is_sym_mod),
    ("V", lambda u, sc, di, gc, jt: sc == "Pure_Killer" or (gc != "Lo" and sc in ("Vowel", "Vowel_Dependent"))),
    ("VM", lambda u, sc, di, gc, jt: sc in ("Tone_Mark", "Cantillation_Mark", "Register_Shifter", "Visarga")
     or (gc != "Lo" and sc == "Bindu")),
    ("WJ", is_word_joiner),
]
USE_POSITIONS = {
    "F": {"Abv": ["Top"], "Blw": ["Bottom"], "Pst": ["Right"]},
    "M": {"Abv": ["Top"], "Blw": ["Bottom", "Bottom_And_Left", "Bottom_And_Right"], "Pst": ["Right"],
          "Pre": ["Left", "Top_And_Bottom_And_Left"]},
    "CM": {"Abv": ["Top"], "Blw": ["Bottom", "Overstruck"]},
    "V": {"Abv": ["Top", "Top_And_Bottom", "Top_And_Bottom_And_Right", "Top_And_Right"],
          "Blw": ["Bottom", "Overstruck", "Bottom_And_Right"], "Pst": ["Right"],
          "Pre": ["Left", "Top_And_Left", "Top_And_Left_And_Right", "Left_And_Right"]},
    "VM": {"Abv": ["Top"], "Blw": ["Bottom", "Overstruck"], "Pst": ["Right"], "Pre": ["Left"]},
    "SM": {"Abv": ["Top"], "Blw": ["Bottom"]},
    "FM": {"Abv": ["Top"], "Blw": ["Bottom"], "Pst": ["Not_Applicable"]},
}


def use_categories(props):
    """{code point: USE category number} for the code points that are not O."""
    sc_add = read_additional("IndicSyllabicCategory-Additional.txt")
    pc_add = read_additional("IndicPositionalCategory-Additional.txt")
    out = {}
    for u, p in enumerate(props):
        insc, inpc = p["InSC"], p["InPC"]
        listed = insc != "Other" or inpc != "NA" or p["jt"] in ("C", "D", "L", "R") or p["DI"]
        if u in sc_add:
            insc = "Syllable_Modifier" if sc_add[u] == "Consonant_Final_Modifier" else sc_add[u]
            listed = True
        if u in pc_add:
            inpc = "NA" if pc_add[u] in ("NA", "Not_Applicable") else pc_add[u]
            listed = True
        if not listed or p["sc"] in DISABLED_SCRIPTS:
            continue
        if 0x1CE2 <= u <= 0x1CE8:
            insc = "Cantillation_Mark"
        if 0x0F18 <= u <= 0x0F19 or 0x0F3E <= u <= 0x0F3F:
            insc = "Vowel_Dependent"
        if u == 0x1CED:
            insc = "Tone_Mark"
        jt = p["jt"] if p["jt"] in ("C", "D", "L", "R") else "X"
        found = [k for k, f in USE_MAPPING if f(u, insc, p["DI"], p["gc"], jt)]
        if len(found) != 1:
            raise SystemExit(f"{u:04X}: USE categories {found}")
        use = found[0]
        if u in (0x11302, 0x11303, 0x114C1):
            inpc = "Top"
        inpc = "Not_Applicable" if inpc == "NA" else inpc
        positions = USE_POSITIONS.get(use)
        if positions:
            where = [k for k, v in positions.items() if inpc in v]
            if len(where) != 1:
                raise SystemExit(f"{u:04X}: USE {use} at {inpc}")
            use += where[0]
        if use != "O":
            out[u] = USE_CAT[use]
    return out


# --- vowel sequences that look like another vowel (gen-vowel-constraints.py) ---

class ConstraintSet:
    """HarfBuzz's tree of forbidden sequences, built the same way, so the
    sequences it lets through and where it puts the dotted circle match."""

    def __init__(self, constraint):
        self.c = constraint

    def add(self, constraint):
        if not constraint:
            return
        first, rest = constraint[0], constraint[1:]
        if isinstance(self.c, list):
            if constraint == self.c[:len(constraint)]:
                self.c = constraint
            elif self.c != constraint[:len(self.c)]:
                self.c = {self.c[0]: ConstraintSet(self.c[1:])}
        if isinstance(self.c, dict):
            if first in self.c:
                self.c[first].add(rest)
            else:
                self.c[first] = ConstraintSet(rest)

    def entries(self, path, index):
        """(sequence, letters kept before the circle after the first) as
        HarfBuzz's generated code matches them."""
        if isinstance(self.c, list):
            seq = path + self.c
            if len(self.c) == 0:
                assert index == 2
                return [(seq, 0)]
            if len(self.c) == 1:
                assert index == 1
                return [(seq, 0)]
            return [(seq, index)]
        out = []
        for first, rest in sorted(self.c.items()):
            out += rest.entries(path + [first], index + 1)
        return out


def vowel_constraints(props):
    """[(first, second, third or 0, kept)] sorted."""
    sets = {}
    for line in (MS_USE / "IndicShapingInvalidCluster.txt").read_text(encoding="utf-8").splitlines():
        line = line.split("#", 1)[0]
        seq = [int(x, 16) for x in line.split(";")[0].split()]
        if not seq:
            continue
        assert 2 <= len(seq) <= 3
        script = props[seq[0]]["sc"]
        if script in sets:
            sets[script].add(seq)
        else:
            sets[script] = ConstraintSet(seq)
    out = []
    for s in sets.values():
        for seq, kept in s.entries([], 0):
            assert 2 <= len(seq) <= 3 and kept <= len(seq) - 2
            out.append((seq[0], seq[1], seq[2] if len(seq) == 3 else 0, kept))
    out.sort()
    return out
