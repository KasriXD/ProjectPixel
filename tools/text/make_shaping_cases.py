#!/usr/bin/env python3
"""Writes tests/data/shaping/*.txt: texts shaped by HarfBuzz, which the engine's
shaper must match (tests/test_text.cpp, "Shaping matches HarfBuzz").

Needs the system's HarfBuzz library (libharfbuzz.so.0, read with ctypes); it is
a tool for making test data only, never part of the engine. Each line:
characters (hex) TAB ltr|rtl TAB [font glyph=cluster@x,y+advance|...]
Texts with a character the font lacks are left out: the engine draws nothing
there (HarfBuzz draws the font's empty box)."""
import ctypes, os, random, sys

hb = ctypes.CDLL("libharfbuzz.so.0")
class Info(ctypes.Structure):
    _fields_ = [("codepoint", ctypes.c_uint32), ("mask", ctypes.c_uint32), ("cluster", ctypes.c_uint32),
                ("v1", ctypes.c_uint32), ("v2", ctypes.c_uint32)]
class Pos(ctypes.Structure):
    _fields_ = [("xa", ctypes.c_int32), ("ya", ctypes.c_int32), ("xo", ctypes.c_int32), ("yo", ctypes.c_int32),
                ("v", ctypes.c_uint32)]
hb.hb_blob_create_from_file.restype = ctypes.c_void_p
hb.hb_face_create.restype = ctypes.c_void_p
hb.hb_face_create.argtypes = [ctypes.c_void_p, ctypes.c_uint]
hb.hb_font_create.restype = ctypes.c_void_p
hb.hb_font_create.argtypes = [ctypes.c_void_p]
hb.hb_buffer_create.restype = ctypes.c_void_p
hb.hb_buffer_destroy.argtypes = [ctypes.c_void_p]
hb.hb_buffer_add_utf32.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_uint32), ctypes.c_int, ctypes.c_uint, ctypes.c_int]
hb.hb_buffer_set_direction.argtypes = [ctypes.c_void_p, ctypes.c_int]
hb.hb_buffer_set_flags.argtypes = [ctypes.c_void_p, ctypes.c_int]
hb.hb_buffer_guess_segment_properties.argtypes = [ctypes.c_void_p]
hb.hb_shape.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p, ctypes.c_uint]
hb.hb_buffer_get_glyph_infos.restype = ctypes.POINTER(Info)
hb.hb_buffer_get_glyph_infos.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_uint)]
hb.hb_buffer_get_glyph_positions.restype = ctypes.POINTER(Pos)
hb.hb_buffer_get_glyph_positions.argtypes = [ctypes.c_void_p, ctypes.POINTER(ctypes.c_uint)]
hb.hb_version_string.restype = ctypes.c_char_p

def shape(font, text, rtl):
    buf = hb.hb_buffer_create()
    arr = (ctypes.c_uint32 * len(text))(*[ord(c) for c in text])
    hb.hb_buffer_add_utf32(buf, arr, len(text), 0, len(text))
    hb.hb_buffer_set_flags(buf, 1 | 2 | 8)  # beginning and end of text, remove default ignorables
    hb.hb_buffer_set_direction(buf, 5 if rtl else 4)
    hb.hb_buffer_guess_segment_properties(buf)
    hb.hb_shape(font, buf, None, 0)
    n = ctypes.c_uint()
    infos = hb.hb_buffer_get_glyph_infos(buf, ctypes.byref(n))
    pos = hb.hb_buffer_get_glyph_positions(buf, ctypes.byref(n))
    out, missing = [], False
    for i in range(n.value):
        missing |= infos[i].codepoint == 0
        s = f"{infos[i].codepoint}={infos[i].cluster}"
        if pos[i].xo or pos[i].yo:
            s += f"@{pos[i].xo},{pos[i].yo}"
        out.append(s + f"+{pos[i].xa}")
    hb.hb_buffer_destroy(buf)
    return None if missing else "[" + "|".join(out) + "]"

ALPHABETS = {
    "arabic": [chr(c) for c in range(0x621, 0x653)] + list("ٰٕٔ ـ‌‍یپچکگژ٠١"),
    "hebrew": [chr(c) for c in range(0x5D0, 0x5EB)] + [chr(c) for c in range(0x5B0, 0x5BE)] + list("ׇֿׁׂ "),
    "latin": list("AVTWYafiflLoeTyrvP.,;:-+> <=()0123456789éÅffil"),
}


def block(lo, hi, extra=""):
    """A script's block (assigned characters only, as far as Python knows) with its
    virama or coeng given more weight, so syllables join, and the joiners."""
    import unicodedata
    out = [chr(c) for c in range(lo, hi + 1) if unicodedata.category(chr(c)) != "Cn"]
    return out + list(extra) * 3 + ["\u200c", "\u200d", "\u25cc", " "]

# The Indic and South-East Asian scripts (Milestone 47c): name, block, the
# characters given more weight (virama, ra), samples of real words.
SYLLABIC = [
    ("devanagari", 0x900, 0x97F, "\u094d\u0930", ["नमस्ते", "हिन्दी", "क्षत्रिय", "र्क", "कि", "प्रेम", "द्ध", "श्री", "र्\u200dक"]),
    ("bengali", 0x980, 0x9FF, "\u09cd\u09b0", ["বাংলা", "কর্ম", "ক্ষ", "কো", "র\u200d্যা", "স্ত্রী"]),
    ("gurmukhi", 0xA00, 0xA7F, "\u0a4d\u0a30", ["ਪੰਜਾਬੀ", "ਕ੍ਰਿ", "ਸਿੱਖ"]),
    ("gujarati", 0xA80, 0xAFF, "\u0acd\u0ab0", ["ગુજરાતી", "ર્ક", "ક્ષ", "કિ"]),
    ("oriya", 0xB00, 0xB7F, "\u0b4d\u0b30", ["ଓଡ଼ିଆ", "କ୍ଷ", "ର୍କ", "କୋ"]),
    ("tamil", 0xB80, 0xBFF, "\u0bcd\u0bb0", ["தமிழ்", "கொ", "க்ஷ", "ஸ்ரீ"]),
    ("telugu", 0xC00, 0xC7F, "\u0c4d\u0c30", ["తెలుగు", "ర్క", "క్ష", "కొ"]),
    ("kannada", 0xC80, 0xCFF, "\u0ccd\u0cb0", ["ಕನ್ನಡ", "ರ್ಕ", "ಕೊ", "ರ್\u200dಕ"]),
    ("malayalam", 0xD00, 0xD7F, "\u0d4d\u0d30", ["മലയാളം", "ക്ഷ", "കൊ", "ൎക"]),
    ("sinhala", 0xD80, 0xDFF, "\u0dca\u0dbb", ["සිංහල", "ශ්\u200dරී", "කෝ", "ක්\u200dය"]),
    ("khmer", 0x1780, 0x17FF, "\u17d2\u179a", ["ភាសាខ្មែរ", "ស្រី", "កើ", "ក្រុម"]),
    ("myanmar", 0x1000, 0x109F, "\u1039\u103a", ["မြန်မာ", "သင်္ချိုင်း", "ကြေး"]),
    ("thai", 0xE00, 0xE7F, "", ["ภาษาไทย", "น้ำ", "กำ", "ปู่", "ที่"]),
    ("lao", 0xE80, 0xEFF, "", ["ພາສາລາວ", "ນ້ຳ", "ກຳ"]),
    ("balinese", 0x1B00, 0x1B7F, "\u1b44", ["ᬩᬲᬩᬮᬶ", "ᬓ᭄ᬭ", "ᬓᭀ"]),
]
for name, lo, hi, extra, _ in SYLLABIC:
    ALPHABETS[name] = block(lo, hi, extra)
FONTS = [
    ("arabic", "third_party/fonts/noto/NotoSansArabic-Regular.ttf", "arabic", True,
     ["سلام عليكم", "لا", "مرحبا بالعالم", "بِسْمِ اللَّهِ", "شَدَّة", "ل‍ا", "ب‌ب", "كتاب (جديد)", "پیام", "ـبـ"]),
    ("hebrew", "third_party/fonts/noto/NotoSansHebrew-Regular.ttf", "hebrew", True,
     ["שלום עולם", "בְּרֵאשִׁית", "שָׁלוֹם", "(מילה)"]),
    ("latin", "third_party/fonts/inter/Inter-Regular.ttf", "latin", False,
     ["AVATAR", "To be, or not", "office fifty", "Wave Tyre", "é", "Ångström"]),
]
FONTS += [(name, f"third_party/fonts/noto/NotoSans{name.capitalize()}-Regular.ttf", name, False, samples)
          for name, _, _, _, samples in SYLLABIC]

def main():
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..")
    for name, path, alphabet, rtl, samples in FONTS:
        blob = hb.hb_blob_create_from_file(os.path.join(root, path).encode())
        font = hb.hb_font_create(hb.hb_face_create(blob, 0))
        rnd = random.Random(47)
        texts = list(samples)
        while len(texts) < 400:
            texts.append("".join(rnd.choice(ALPHABETS[alphabet]) for _ in range(rnd.randint(1, 9))))
        lines = [f"# {path} shaped by HarfBuzz {hb.hb_version_string().decode()} (tools/text/make_shaping_cases.py)"]
        for t in texts:
            r = shape(font, t, rtl)
            if r is not None:
                lines.append(" ".join(f"{ord(c):X}" for c in t) + "\t" + ("rtl" if rtl else "ltr") + "\t" + r)
        with open(os.path.join(root, "tests", "data", "shaping", name + ".txt"), "w", encoding="utf-8") as f:
            f.write("\n".join(lines) + "\n")
        print(name, len(lines) - 1, "texts")

if __name__ == "__main__":
    main()
