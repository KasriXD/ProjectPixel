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

The files themselves are not kept here (they are large); samples of the two
test files are in `tests/data/unicode/` and `tests/test_text.cpp` runs them.
To check every case, point `PX_BIDI_CHARACTER_TEST` and `PX_BIDI_TEST` at the
whole files and run `px_tests -tc="*bidirectional*"`.

Licence: the Unicode License v3 ([LICENSE.txt](LICENSE.txt)).
