# Unicode character data

The engine's tables of character properties (`engine/text/src/UnicodeTables.inc`)
are generated from the Unicode Character Database 15.1.0 by
`tools/generate_unicode_tables.py`, reading ICU's preparsed copy of it, which
holds every property in one file:

| File | Where from | SHA-256 |
|---|---|---|
| `ppucd.txt` (UCD 15.1.0) | https://raw.githubusercontent.com/unicode-org/icu/release-74-2/icu4c/source/data/unidata/ppucd.txt | `25f17ce733703f0d2c6320e228079d401b5b30b957aa635cb902ba55ebcbea49` |
| `BidiCharacterTest.txt` 15.1.0 | https://raw.githubusercontent.com/unicode-org/unicodetools/main/unicodetools/data/ucd/15.1.0/BidiCharacterTest.txt | `18507f7ec57ec8155b7771dbc88f3e3201ad08eba4dba70e4e095ef628020fa8` |
| `BidiTest.txt` 15.1.0 | https://raw.githubusercontent.com/unicode-org/unicodetools/main/unicodetools/data/ucd/15.1.0/BidiTest.txt | `23413900dddcd2a246440f1f0cf27a3e1e62b3d0aebfa8f44ce241f5950fe956` |
| `LineBreakTest.txt` 15.1.0 | https://raw.githubusercontent.com/unicode-org/unicodetools/main/unicodetools/data/ucd/15.1.0/auxiliary/LineBreakTest.txt | `ae7af38ceb2d34e8382b43f08abce0835b1d44aba3b98a1d17ea8f5252284376` |

The files themselves are not kept here (they are large); samples of the
test files are in `tests/data/unicode/` and `tests/test_text.cpp` runs them.
To check every case, point `PX_BIDI_CHARACTER_TEST` and `PX_BIDI_TEST` at the
whole files and run `px_tests -tc="*bidirectional*"`, and `PX_LINE_BREAK_TEST`
at `LineBreakTest.txt` for `px_tests -tc="Line breaking*"` (line breaking,
docs/text.md#where-lines-break: the line break classes, East Asian width and
Extended_Pictographic come from `ppucd.txt` too).

The Indic and South-East Asian shapers' categories (Indic syllabic and
positional categories, the Universal Shaping Engine's categories and the
vowel sequences that get a dotted circle) also read Microsoft's additions,
as HarfBuzz 8.3 does (`tools/text_indic_tables.py`), kept in `ms-use/`:

| File | Where from | SHA-256 |
|---|---|---|
| `ms-use/IndicSyllabicCategory-Additional.txt` | https://raw.githubusercontent.com/harfbuzz/harfbuzz/8.3.0/src/ms-use/IndicSyllabicCategory-Additional.txt | `22dd33cd8a2ad1a3488ae9c619898b87565054304fbe0fafa8e3e617330cdadf` |
| `ms-use/IndicPositionalCategory-Additional.txt` | https://raw.githubusercontent.com/harfbuzz/harfbuzz/8.3.0/src/ms-use/IndicPositionalCategory-Additional.txt | `ddfa23d559bcd3791fd4a965753c3b75d500c12d6cbf05dc15a7cc2df7569da8` |
| `ms-use/IndicShapingInvalidCluster.txt` | https://raw.githubusercontent.com/harfbuzz/harfbuzz/8.3.0/src/ms-use/IndicShapingInvalidCluster.txt | `02024d4289864665721e14ec99eb320ce187f289514b793449b4f6a8ddaf5944` |
| `ms-use/COPYING` | https://raw.githubusercontent.com/harfbuzz/harfbuzz/8.3.0/src/ms-use/COPYING | `c2cfccb812fe482101a8f04597dfc5a9991a6b2748266c47ac91b6a5aae15383` |

Licence: the Unicode License v3 ([LICENSE.txt](LICENSE.txt)); the `ms-use`
files: MIT License, Microsoft Corporation ([ms-use/COPYING](ms-use/COPYING)).
