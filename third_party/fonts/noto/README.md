# Noto Sans fonts for the scripts that need shaping

Fonts with the rules their scripts need: joined Arabic letters, Hebrew
points, and the Indic and South-East Asian scripts' reordered vowels,
conjuncts and stacked letters. The engine's tests compare its shaping with
HarfBuzz on them (tests/data/shaping), and the `fonts` test scene and the
examples show some of them (docs/text.md#right-to-left-and-joined-letters,
docs/text.md#indic-and-south-east-asian-scripts,
docs/text.md#chinese-japanese-and-korean). Noto Sans SC (Simplified
Chinese, with Japanese kana) and KR (Korean, with kana and 8 000 Chinese
characters) are OpenType files with CFF outlines, 8.3 and 4.6 MB: the
region subsets of Noto Sans CJK; Japanese and Traditional Chinese texts in
the tests use them too.

| File | Where from | Version | SHA-256 |
|---|---|---|---|
| `NotoSansArabic-Regular.ttf` | https://raw.githubusercontent.com/notofonts/notofonts.github.io/main/fonts/NotoSansArabic/unhinted/ttf/NotoSansArabic-Regular.ttf | 2.013 | `bd86ca02f087d7f3c3788ba458fb6b73744c7639ed276b8d870dba6def6c40d0` |
| `NotoSansHebrew-Regular.ttf` | https://raw.githubusercontent.com/notofonts/notofonts.github.io/main/fonts/NotoSansHebrew/hinted/ttf/NotoSansHebrew-Regular.ttf | 3.001 | `cdefaf8efd47045f6820928eba84db5bed7557539328952b5f828315485e02ee` |
| `NotoSansBalinese-Regular.ttf` | https://raw.githubusercontent.com/notofonts/notofonts.github.io/main/fonts/NotoSansBalinese/unhinted/ttf/NotoSansBalinese-Regular.ttf | 2.006 | `cee58a184e7e00c4332087ac01870a69ac52fd5fa17ea3783ac728c945af1827` |
| `NotoSansBengali-Regular.ttf` | https://raw.githubusercontent.com/notofonts/notofonts.github.io/main/fonts/NotoSansBengali/unhinted/ttf/NotoSansBengali-Regular.ttf | 3.011 | `5dceda02816fece18ea6796f474f5d3170f1d862f21b1e809cdc94b1caa4b6ec` |
| `NotoSansDevanagari-Regular.ttf` | https://raw.githubusercontent.com/notofonts/notofonts.github.io/main/fonts/NotoSansDevanagari/unhinted/ttf/NotoSansDevanagari-Regular.ttf | 2.007 | `9c7d935139ea6a1e6ad9dbac4f6d27ece1e04bca8123c8888d00a0f9df4724cd` |
| `NotoSansGujarati-Regular.ttf` | https://raw.githubusercontent.com/notofonts/notofonts.github.io/main/fonts/NotoSansGujarati/unhinted/ttf/NotoSansGujarati-Regular.ttf | 2.106 | `18727143b8eadade0a59dca80959ef784bf8d55e07285d1b4096594dbf829f0a` |
| `NotoSansGurmukhi-Regular.ttf` | https://raw.githubusercontent.com/notofonts/notofonts.github.io/main/fonts/NotoSansGurmukhi/unhinted/ttf/NotoSansGurmukhi-Regular.ttf | 2.004 | `2454c944fda799d2861f11c03e492c453e33083dd1e8d99bd6baac8de71ad0f0` |
| `NotoSansKannada-Regular.ttf` | https://raw.githubusercontent.com/notofonts/notofonts.github.io/main/fonts/NotoSansKannada/unhinted/ttf/NotoSansKannada-Regular.ttf | 2.006 | `2870274619c2a4abe5d6b11fcb7c4a372eba765b6b7881d459b0eb0a609a68eb` |
| `NotoSansKhmer-Regular.ttf` | https://raw.githubusercontent.com/notofonts/notofonts.github.io/main/fonts/NotoSansKhmer/unhinted/ttf/NotoSansKhmer-Regular.ttf | 2.004 | `60c10dbfae33a44f1897cd939789bd173aedb7c7dc0a9af389a737e33cb7e548` |
| `NotoSansLao-Regular.ttf` | https://raw.githubusercontent.com/notofonts/notofonts.github.io/main/fonts/NotoSansLao/unhinted/ttf/NotoSansLao-Regular.ttf | 2.003 | `d3976b0ac08702c54999ff42eae295d1597fd73b44e0c57d7f4917524e18afbe` |
| `NotoSansMalayalam-Regular.ttf` | https://raw.githubusercontent.com/notofonts/notofonts.github.io/main/fonts/NotoSansMalayalam/unhinted/ttf/NotoSansMalayalam-Regular.ttf | 2.104 | `cc39bb1f7d63b582a2aec1abf2469a43b805a3523a27e0a0eee8cd32702541d5` |
| `NotoSansMyanmar-Regular.ttf` | https://raw.githubusercontent.com/notofonts/notofonts.github.io/main/fonts/NotoSansMyanmar/unhinted/ttf/NotoSansMyanmar-Regular.ttf | 2.107 | `f4be6ef43871516d8347c5217a2033991b8ecda2dd1200007c2fb431a66d64db` |
| `NotoSansOriya-Regular.ttf` | https://raw.githubusercontent.com/notofonts/notofonts.github.io/main/fonts/NotoSansOriya/unhinted/ttf/NotoSansOriya-Regular.ttf | 2.007 | `a16645d056017927406546aa78e4ce15e782fd8783467267b75450453d007415` |
| `NotoSansSinhala-Regular.ttf` | https://raw.githubusercontent.com/notofonts/notofonts.github.io/main/fonts/NotoSansSinhala/unhinted/ttf/NotoSansSinhala-Regular.ttf | 3.000 | `46d5b54952a624e6e3981e0968aecc5464f3b1081131dd7a1fcd42fbf7966471` |
| `NotoSansTamil-Regular.ttf` | https://raw.githubusercontent.com/notofonts/notofonts.github.io/main/fonts/NotoSansTamil/unhinted/ttf/NotoSansTamil-Regular.ttf | 2.004 | `6634d9cc97a726e670df41281dd32b167a6b9b71f2036e19671ff08fdde0c292` |
| `NotoSansTelugu-Regular.ttf` | https://raw.githubusercontent.com/notofonts/notofonts.github.io/main/fonts/NotoSansTelugu/unhinted/ttf/NotoSansTelugu-Regular.ttf | 2.005 | `dcb86a5da09365a2d73d725e429403dca988e6d50c1b1d564579a25dbc18bd29` |
| `NotoSansThai-Regular.ttf` | https://raw.githubusercontent.com/notofonts/notofonts.github.io/main/fonts/NotoSansThai/unhinted/ttf/NotoSansThai-Regular.ttf | 2.002 | `d4303fe9c63ebb72759ca8b6d2040c8ae81689f7d08d7b91c656154382b49313` |
| `NotoSansSC-Regular.otf` | https://raw.githubusercontent.com/notofonts/noto-cjk/main/Sans/SubsetOTF/SC/NotoSansSC-Regular.otf | 2.004 | `faa6c9df652116dde789d351359f3d7e5d2285a2b2a1f04a2d7244df706d5ea9` |
| `NotoSansKR-Regular.otf` | https://raw.githubusercontent.com/notofonts/noto-cjk/main/Sans/SubsetOTF/KR/NotoSansKR-Regular.otf | 2.004 | `69975a0ac8472717870aefeab0a4d52739308d90856b9955313b2ad5e0148d68` |

Licence: SIL Open Font License 1.1, one file per font: [OFL-arabic.txt](OFL-arabic.txt), [OFL-hebrew.txt](OFL-hebrew.txt), [OFL-balinese.txt](OFL-balinese.txt), [OFL-bengali.txt](OFL-bengali.txt), [OFL-devanagari.txt](OFL-devanagari.txt), [OFL-gujarati.txt](OFL-gujarati.txt), [OFL-gurmukhi.txt](OFL-gurmukhi.txt), [OFL-kannada.txt](OFL-kannada.txt), [OFL-khmer.txt](OFL-khmer.txt), [OFL-lao.txt](OFL-lao.txt), [OFL-malayalam.txt](OFL-malayalam.txt), [OFL-myanmar.txt](OFL-myanmar.txt), [OFL-oriya.txt](OFL-oriya.txt), [OFL-sinhala.txt](OFL-sinhala.txt), [OFL-tamil.txt](OFL-tamil.txt), [OFL-telugu.txt](OFL-telugu.txt), [OFL-thai.txt](OFL-thai.txt), [OFL-cjk.txt](OFL-cjk.txt) (Noto Sans SC and KR, from https://raw.githubusercontent.com/notofonts/noto-cjk/main/Sans/LICENSE).
