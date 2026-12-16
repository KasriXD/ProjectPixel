#include "px/fontbake/FontBaker.hpp"

#include "Layout.hpp"
#include "px/text/Unicode.hpp"

#include <stb_truetype.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <map>
#include <set>

namespace px::fontbake {

std::vector<CharRange> defaultRanges() {
    return {
        {0x20, 0x7E},   // ASCII
        {0xA0, 0xFF},   // Latin-1 Supplement
        {0x100, 0x17F}, // Latin Extended-A
        {0x370, 0x3FF}, // Greek and Coptic
        {0x400, 0x4FF}, // Cyrillic
        {0x2018, 0x201E}, // quotation marks
        {0x2022, 0x2026}, // bullet, ellipsis
        {0x20AC, 0x20AC}, // euro sign
        {0xFFFD, 0xFFFD}, // replacement character (shown for broken text)
    };
}

namespace {

struct CjkBitmap {
    char32_t first;
    char32_t last;
    std::size_t count;
    const char* hex; // bit i of byte i/8: character first + i
};

#include "CjkSets.inc"

std::vector<CharRange> cjkRanges(const CjkBitmap& set, std::vector<CharRange> more = {}) {
    std::vector<CharRange> out;
    const auto nibble = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
    const std::size_t n = set.last - set.first + 1;
    for (std::size_t i = 0; i < n; ++i) {
        const int byte = nibble(set.hex[(i / 8) * 2]) * 16 + nibble(set.hex[(i / 8) * 2 + 1]);
        if ((byte >> (i % 8) & 1) == 0) continue;
        const char32_t c = set.first + static_cast<char32_t>(i);
        if (!out.empty() && out.back().second + 1 == c) {
            out.back().second = c;
        } else {
            out.emplace_back(c, c);
        }
    }
    out.insert(out.end(), more.begin(), more.end());
    return out;
}

} // namespace

const std::vector<CharacterSet>& characterSets() {
    // The direction marks and joiners go with right-to-left writing systems; every
    // writing system's set has the space.
    static const std::vector<CharacterSet> sets{
        {"Latin, Greek and Cyrillic", defaultRanges()},
        {"Accents as separate marks", {{0x300, 0x36F}}},
        {"Arabic",
         {{0x600, 0x6FF},
          {0x750, 0x77F},
          {0x870, 0x89F},
          {0x8A0, 0x8FF},
          {0xFB50, 0xFDFF},
          {0xFE70, 0xFEFF},
          {0x200C, 0x200F},
          {0x202A, 0x202E},
          {0x2066, 0x2069},
          {0x20, 0x20}}},
        {"Hebrew",
         {{0x591, 0x5FF}, {0xFB1D, 0xFB4F}, {0x200C, 0x200F}, {0x202A, 0x202E}, {0x2066, 0x2069}, {0x20, 0x20}}},
        // Indian and South-East Asian scripts: their letters combine and move by the
        // font's rules (docs/text.md#indic-and-south-east-asian-scripts). The joiners
        // choose forms, the dotted circle stands in for a missing letter, and the
        // other Indian scripts use Devanagari's full stops (danda).
        {"Devanagari (Hindi, Marathi, Nepali)",
         {{0x900, 0x97F}, {0xA8E0, 0xA8FF}, {0x1CD0, 0x1CFF}, {0x20, 0x20}, {0x200C, 0x200D}, {0x25CC, 0x25CC}},
         true},
        {"Bengali", {{0x980, 0x9FF}, {0x964, 0x965}, {0x20, 0x20}, {0x200C, 0x200D}, {0x25CC, 0x25CC}}, true},
        {"Gurmukhi (Punjabi)",
         {{0xA00, 0xA7F}, {0x964, 0x965}, {0x20, 0x20}, {0x200C, 0x200D}, {0x25CC, 0x25CC}},
         true},
        {"Gujarati", {{0xA80, 0xAFF}, {0x964, 0x965}, {0x20, 0x20}, {0x200C, 0x200D}, {0x25CC, 0x25CC}}, true},
        {"Oriya (Odia)", {{0xB00, 0xB7F}, {0x964, 0x965}, {0x20, 0x20}, {0x200C, 0x200D}, {0x25CC, 0x25CC}}, true},
        {"Tamil", {{0xB80, 0xBFF}, {0x964, 0x965}, {0x20, 0x20}, {0x200C, 0x200D}, {0x25CC, 0x25CC}}, true},
        {"Telugu", {{0xC00, 0xC7F}, {0x964, 0x965}, {0x20, 0x20}, {0x200C, 0x200D}, {0x25CC, 0x25CC}}, true},
        {"Kannada", {{0xC80, 0xCFF}, {0x964, 0x965}, {0x20, 0x20}, {0x200C, 0x200D}, {0x25CC, 0x25CC}}, true},
        {"Malayalam", {{0xD00, 0xD7F}, {0x964, 0x965}, {0x20, 0x20}, {0x200C, 0x200D}, {0x25CC, 0x25CC}}, true},
        {"Sinhala", {{0xD80, 0xDFF}, {0x20, 0x20}, {0x200C, 0x200D}, {0x25CC, 0x25CC}}, true},
        {"Thai", {{0xE00, 0xE7F}, {0x20, 0x20}, {0x200C, 0x200D}, {0x25CC, 0x25CC}}, true},
        {"Lao", {{0xE80, 0xEFF}, {0x20, 0x20}, {0x200C, 0x200D}, {0x25CC, 0x25CC}}, true},
        {"Myanmar (Burmese)",
         {{0x1000, 0x109F}, {0xA9E0, 0xA9FF}, {0xAA60, 0xAA7F}, {0x20, 0x20}, {0x200C, 0x200D}, {0x25CC, 0x25CC}},
         true},
        {"Khmer", {{0x1780, 0x17FF}, {0x19E0, 0x19FF}, {0x20, 0x20}, {0x200C, 0x200D}, {0x25CC, 0x25CC}}, true},
        {"Balinese", {{0x1B00, 0x1B7F}, {0x20, 0x20}, {0x200C, 0x200D}, {0x25CC, 0x25CC}}, true},
        // Chinese, Japanese and Korean (docs/text.md#chinese-japanese-and-korean): the
        // national standards' common characters (tools/text/make_cjk_sets.py), and all of them.
        {"Chinese, Japanese and Korean punctuation, full-width letters",
         {{0x3000, 0x303F}, {0xFF00, 0xFFEF}, {0x20, 0x20}}},
        {"Japanese kana (hiragana and katakana)", {{0x3040, 0x30FF}, {0x31F0, 0x31FF}, {0x20, 0x20}}},
        {"Chinese, simplified: 3755 common characters (GB 2312 level 1)", cjkRanges(kGb2312Level1, {{0x20, 0x20}})},
        {"Chinese, simplified: all 6763 of GB 2312", cjkRanges(kGb2312, {{0x20, 0x20}}), false, true},
        {"Chinese, traditional: 5401 common characters (Big5 level 1)", cjkRanges(kBig5Level1, {{0x20, 0x20}})},
        {"Japanese kanji: 2965 common (JIS level 1)", cjkRanges(kJisLevel1, {{0x20, 0x20}})},
        {"Japanese kanji: 6355 (JIS levels 1 and 2)", cjkRanges(kJisLevels12, {{0x20, 0x20}}), false, true},
        {"Korean: 2350 common Hangul syllables (KS X 1001)", cjkRanges(kKsHangul, {{0x3131, 0x318E}, {0x20, 0x20}})},
        {"Korean: all 11172 Hangul syllables and letters",
         {{0xAC00, 0xD7A3}, {0x1100, 0x11FF}, {0x3131, 0x318E}, {0xA960, 0xA97F}, {0xD7B0, 0xD7FF}, {0x20, 0x20}},
         false,
         true},
        {"Chinese characters: all (CJK Unified Ideographs and extensions)",
         {{0x2E80, 0x2FDF},
          {0x31C0, 0x31EF},
          {0x3400, 0x4DBF},
          {0x4E00, 0x9FFF},
          {0xF900, 0xFAFF},
          {0x20000, 0x2A6DF},
          {0x2A700, 0x2EBEF},
          {0x2F800, 0x2FA1F},
          {0x30000, 0x323AF},
          {0x20, 0x20}},
         false,
         true},
    };
    return sets;
}

bool sharedCharacters(char32_t first, char32_t last) {
    return (first == 0x20 && last == 0x20) || (first >= 0x200C && last <= 0x2069) ||
           (first == 0x25CC && last == 0x25CC) || (first >= 0x964 && last <= 0x965);
}

namespace {

struct Bitmap {
    char32_t codepoint = 0;
    int width = 0;
    int height = 0;
    int offsetX = 0;
    int offsetY = 0;
    int advance = 0;
    std::vector<std::uint8_t> alpha;
    int x = 0; // place in the image
    int y = 0;
};

// Trims rows and columns that are fully transparent, keeping the offset right.
void trim(Bitmap& b) {
    int left = b.width, right = -1, top = b.height, bottom = -1;
    for (int y = 0; y < b.height; ++y) {
        for (int x = 0; x < b.width; ++x) {
            if (b.alpha[static_cast<std::size_t>(y * b.width + x)] == 0) continue;
            left = std::min(left, x);
            right = std::max(right, x);
            top = std::min(top, y);
            bottom = std::max(bottom, y);
        }
    }
    if (right < 0) {
        b.width = b.height = 0;
        b.alpha.clear();
        return;
    }
    const int w = right - left + 1;
    const int h = bottom - top + 1;
    std::vector<std::uint8_t> out(static_cast<std::size_t>(w * h));
    for (int y = 0; y < h; ++y) {
        std::copy_n(b.alpha.begin() + (top + y) * b.width + left, w, out.begin() + y * w);
    }
    b.alpha = std::move(out);
    b.offsetX += left;
    b.offsetY += top;
    b.width = w;
    b.height = h;
}

// Shelf packing, tallest first. Returns the image height for `width`, or a
// height over `limit` if they do not fit.
int pack(std::vector<Bitmap*>& order, int width, int spacing, int limit) {
    int x = spacing, y = spacing, shelf = 0;
    for (Bitmap* b : order) {
        if (b->width == 0) continue;
        if (b->width + 2 * spacing > width) return limit + 1;
        if (x + b->width + spacing > width) {
            y += shelf + spacing;
            x = spacing;
            shelf = 0;
        }
        b->x = x;
        b->y = y;
        x += b->width + spacing;
        shelf = std::max(shelf, b->height);
        if (y + shelf + spacing > limit) return limit + 1;
    }
    return y + shelf + spacing;
}

std::uint32_t readU32(std::span<const std::uint8_t> d, std::size_t at) {
    return (std::uint32_t{d[at]} << 24) | (std::uint32_t{d[at + 1]} << 16) | (std::uint32_t{d[at + 2]} << 8) | d[at + 3];
}

// stb_truetype trusts the file's table directory. Checks that the directory
// and every table it lists are inside the file (a cut-off or damaged file
// then fails here instead of being read past its end).
bool tablesInside(std::span<const std::uint8_t> d) {
    std::size_t font = 0;
    if (d.size() >= 16 && readU32(d, 0) == 0x74746366u) font = readU32(d, 12); // "ttcf": the first font
    if (font > d.size() || d.size() - font < 12) return false;
    const std::size_t tables = (std::size_t{d[font + 4]} << 8) | d[font + 5];
    if (tables == 0 || (d.size() - font - 12) / 16 < tables) return false;
    for (std::size_t i = 0; i < tables; ++i) {
        const std::size_t record = font + 12 + i * 16;
        const std::uint64_t offset = readU32(d, record + 8);
        const std::uint64_t length = readU32(d, record + 12);
        if (offset + length > d.size()) return false;
    }
    return true;
}

std::string fontName(const stbtt_fontinfo& info, int id) {
    // Windows Unicode English first, then Mac Roman; printable ASCII only.
    int length = 0;
    if (const char* name = stbtt_GetFontNameString(&info, &length, STBTT_PLATFORM_ID_MICROSOFT,
                                                   STBTT_MS_EID_UNICODE_BMP, STBTT_MS_LANG_ENGLISH, id)) {
        std::string out;
        for (int i = 0; i + 1 < length; i += 2) {
            const auto c = static_cast<unsigned char>(name[i + 1]);
            if (name[i] == 0 && c >= 0x20 && c < 0x7F) out.push_back(static_cast<char>(c));
        }
        return out;
    }
    if (const char* name = stbtt_GetFontNameString(&info, &length, STBTT_PLATFORM_ID_MAC, STBTT_MAC_EID_ROMAN,
                                                   STBTT_MAC_LANG_ENGLISH, id)) {
        std::string out;
        for (int i = 0; i < length; ++i) {
            const auto c = static_cast<unsigned char>(name[i]);
            if (c >= 0x20 && c < 0x7F) out.push_back(static_cast<char>(c));
        }
        return out;
    }
    return {};
}

// Name ID 1: the family.
std::string familyName(const stbtt_fontinfo& info) { return fontName(info, 1); }

} // namespace

Result<BakedFont> bakeFont(std::span<const std::uint8_t> ttf, const BakeOptions& options) {
    if (options.pixelSize < 4 || options.pixelSize > 256) {
        return makeError(ErrorCode::InvalidArgument, "The size must be 4 to 256 pixels");
    }
    if (options.lineHeight < 0 || options.lineHeight > project::kMaxFontPixels) {
        return makeError(ErrorCode::InvalidArgument, "The line height must be at most {} pixels", project::kMaxFontPixels);
    }
    if (options.detail < 1 || options.detail > assets::kMaxPictureDetail) {
        return makeError(ErrorCode::InvalidArgument, "The detail must be 1 to {}", assets::kMaxPictureDetail);
    }
    // Made `detail` times larger (docs/high-resolution.md#detail).
    const int pixelSize = options.pixelSize * options.detail;
    const int lineHeight = options.lineHeight * options.detail;
    if (pixelSize > 512) {
        return makeError(ErrorCode::InvalidArgument, "The size times the detail must be at most 512 pixels");
    }
    if (lineHeight > project::kMaxFontPixels) {
        return makeError(ErrorCode::InvalidArgument, "The line height times the detail must be at most {} pixels",
                         project::kMaxFontPixels);
    }
    if (ttf.size() < 12 || ttf.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        return makeError(ErrorCode::InvalidData, "This is not a font file");
    }
    const int offset = tablesInside(ttf) ? stbtt_GetFontOffsetForIndex(ttf.data(), 0) : -1;
    stbtt_fontinfo info;
    if (offset < 0 || stbtt_InitFont(&info, ttf.data(), offset) == 0) {
        return makeError(ErrorCode::InvalidData, "This is not a TrueType or OpenType font");
    }
    const float scale = stbtt_ScaleForMappingEmToPixels(&info, static_cast<float>(pixelSize));
    int ascent = 0, descent = 0, lineGap = 0;
    stbtt_GetFontVMetrics(&info, &ascent, &descent, &lineGap);
    BakedFont baked;
    baked.familyName = familyName(info);
    baked.font.size = pixelSize;
    baked.font.detail = options.detail;
    baked.font.ascent = std::clamp(static_cast<int>(std::lround(static_cast<float>(ascent) * scale)), 0,
                                   project::kMaxFontPixels);
    baked.font.lineHeight = std::clamp(
        lineHeight > 0 ? lineHeight
                       : static_cast<int>(std::lround(static_cast<float>(ascent - descent + lineGap) * scale)),
        1, project::kMaxFontPixels);

    std::vector<Bitmap> bitmaps;
    for (const auto& [first, last] : options.ranges) {
        for (char32_t c = first; c <= last && c >= first; ++c) {
            if (c >= 0xD800 && c <= 0xDFFF) continue;
            if (bitmaps.size() >= project::kMaxFontGlyphs) break;
            const int glyph = stbtt_FindGlyphIndex(&info, static_cast<int>(c));
            if (glyph == 0) {
                baked.missing.push_back(c);
                continue;
            }
            Bitmap b;
            b.codepoint = c;
            int advance = 0, bearing = 0;
            stbtt_GetGlyphHMetrics(&info, glyph, &advance, &bearing);
            b.advance = std::clamp(static_cast<int>(std::lround(static_cast<float>(advance) * scale)), 0,
                                   project::kMaxFontPixels);
            int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
            stbtt_GetGlyphBitmapBox(&info, glyph, scale, scale, &x0, &y0, &x1, &y1);
            b.width = std::clamp(x1 - x0, 0, project::kMaxFontPixels);
            b.height = std::clamp(y1 - y0, 0, project::kMaxFontPixels);
            b.offsetX = x0;
            b.offsetY = baked.font.ascent + y0;
            if (b.width > 0 && b.height > 0) {
                b.alpha.resize(static_cast<std::size_t>(b.width * b.height));
                stbtt_MakeGlyphBitmap(&info, b.alpha.data(), b.width, b.height, b.width, scale, scale, glyph);
                if (!options.smooth) {
                    for (auto& a : b.alpha) a = a >= options.threshold ? 255 : 0;
                }
                trim(b);
            } else {
                b.width = b.height = 0;
            }
            bitmaps.push_back(std::move(b));
        }
    }
    if (bitmaps.empty()) return makeError(ErrorCode::InvalidData, "The font has none of the characters asked for");

    // The narrowest square-ish image they fit in.
    std::vector<Bitmap*> order;
    for (Bitmap& b : bitmaps) order.push_back(&b);
    std::stable_sort(order.begin(), order.end(), [](const Bitmap* a, const Bitmap* b) { return a->height > b->height; });
    int width = 0, height = 0;
    for (int w = 64; w <= options.maxImageSize; w *= 2) {
        const int h = pack(order, w, options.spacing, options.maxImageSize);
        if (h <= options.maxImageSize && h <= w) {
            width = w;
            height = h;
            break;
        }
    }
    if (width == 0) {
        const int h = pack(order, options.maxImageSize, options.spacing, options.maxImageSize);
        if (h > options.maxImageSize) {
            return makeError(ErrorCode::LimitExceeded, "The letters do not fit in a {0}x{0} image: choose a smaller "
                                                       "size or fewer characters", options.maxImageSize);
        }
        width = options.maxImageSize;
        height = h;
    }

    baked.image.width = width;
    baked.image.height = std::max(height, 1);
    baked.image.pixels.assign(static_cast<std::size_t>(baked.image.width) * static_cast<std::size_t>(baked.image.height) * 4u, 0);
    for (const Bitmap& b : bitmaps) {
        project::Glyph g;
        g.codepoint = b.codepoint;
        g.advance = static_cast<float>(b.advance);
        if (b.width > 0) {
            g.source = {static_cast<float>(b.x), static_cast<float>(b.y), static_cast<float>(b.width),
                        static_cast<float>(b.height)};
            g.offset = {static_cast<float>(std::clamp(b.offsetX, -project::kMaxFontPixels, project::kMaxFontPixels)),
                        static_cast<float>(std::clamp(b.offsetY, -project::kMaxFontPixels, project::kMaxFontPixels))};
            for (int y = 0; y < b.height; ++y) {
                for (int x = 0; x < b.width; ++x) {
                    auto* p = &baked.image.pixels[(static_cast<std::size_t>(b.y + y) * static_cast<std::size_t>(width) +
                                                   static_cast<std::size_t>(b.x + x)) * 4u];
                    p[0] = p[1] = p[2] = 255;
                    p[3] = b.alpha[static_cast<std::size_t>(y * b.width + x)];
                }
            }
        }
        baked.font.glyphs.push_back(g);
    }
    std::sort(baked.font.glyphs.begin(), baked.font.glyphs.end(),
              [](const project::Glyph& a, const project::Glyph& b) { return a.codepoint < b.codepoint; });
    baked.font.glyphs.erase(std::unique(baked.font.glyphs.begin(), baked.font.glyphs.end(),
                                        [](const project::Glyph& a, const project::Glyph& b) {
                                            return a.codepoint == b.codepoint;
                                        }),
                            baked.font.glyphs.end());
    return baked;
}

namespace {

std::int16_t unit(float v) { return static_cast<std::int16_t>(std::clamp(std::lround(v), -32768L, 32767L)); }

// One glyph's outline from stb_truetype's shape: moves, lines, quadratic
// curves; cubic curves (OpenType's CFF outlines) split into quadratics.
std::vector<project::OutlineCommand> outlineOf(const stbtt_vertex* v, int count) {
    using Kind = project::OutlineCommand::Kind;
    std::vector<project::OutlineCommand> out;
    float px = 0.0f, py = 0.0f;
    const auto add = [&](Kind kind, float x, float y, float cx = 0.0f, float cy = 0.0f) {
        project::OutlineCommand c;
        c.kind = kind;
        c.x = unit(x);
        c.y = unit(y);
        if (kind == Kind::Curve) {
            c.cx = unit(cx);
            c.cy = unit(cy);
        }
        out.push_back(c);
    };
    for (int i = 0; i < count; ++i) {
        const stbtt_vertex& s = v[i];
        const float x = s.x, y = s.y;
        switch (s.type) {
        case STBTT_vmove: add(Kind::Move, x, y); break;
        case STBTT_vline:
            if (!out.empty()) add(Kind::Line, x, y);
            break;
        case STBTT_vcurve:
            if (!out.empty()) add(Kind::Curve, x, y, s.cx, s.cy);
            break;
        case STBTT_vcubic: {
            if (out.empty()) break;
            // Pieces enough that each quadratic stays within half a font
            // unit of the cubic: the error of one is about
            // sqrt(3)/36 |p3 - 3 c2 + 3 c1 - p0|, shrinking with the cube
            // of the number of pieces.
            const float c1x = s.cx, c1y = s.cy, c2x = s.cx1, c2y = s.cy1;
            const float dx = x - 3.0f * c2x + 3.0f * c1x - px, dy = y - 3.0f * c2y + 3.0f * c1y - py;
            const float error = 0.0481125f * std::sqrt(dx * dx + dy * dy);
            const int pieces = std::clamp(static_cast<int>(std::ceil(std::cbrt(error / 0.5f))), 1, 16);
            const auto at = [&](float t, float& ox, float& oy) {
                const float u = 1.0f - t;
                ox = u * u * u * px + 3 * u * u * t * c1x + 3 * u * t * t * c2x + t * t * t * x;
                oy = u * u * u * py + 3 * u * u * t * c1y + 3 * u * t * t * c2y + t * t * t * y;
            };
            const auto slope = [&](float t, float& ox, float& oy) {
                const float u = 1.0f - t;
                ox = 3 * u * u * (c1x - px) + 6 * u * t * (c2x - c1x) + 3 * t * t * (x - c2x);
                oy = 3 * u * u * (c1y - py) + 6 * u * t * (c2y - c1y) + 3 * t * t * (y - c2y);
            };
            for (int k = 0; k < pieces; ++k) {
                const float t0 = static_cast<float>(k) / static_cast<float>(pieces);
                const float t1 = static_cast<float>(k + 1) / static_cast<float>(pieces);
                float ax = 0, ay = 0, bx = 0, by = 0, sax = 0, say = 0, sbx = 0, sby = 0;
                at(t0, ax, ay);
                at(t1, bx, by);
                slope(t0, sax, say);
                slope(t1, sbx, sby);
                // The piece's own control points, then the usual midpoint
                // quadratic: (3 (c1 + c2) - p0 - p3) / 4.
                const float h = (t1 - t0) / 3.0f;
                const float q1x = ax + sax * h, q1y = ay + say * h;
                const float q2x = bx - sbx * h, q2y = by - sby * h;
                add(Kind::Curve, k + 1 == pieces ? x : bx, k + 1 == pieces ? y : by,
                    (3.0f * (q1x + q2x) - ax - bx) / 4.0f, (3.0f * (q1y + q2y) - ay - by) / 4.0f);
            }
            break;
        }
        default: break;
        }
        px = x;
        py = y;
    }
    // A move with nothing after it draws nothing.
    std::vector<project::OutlineCommand> kept;
    for (std::size_t i = 0; i < out.size(); ++i) {
        if (out[i].kind == Kind::Move && (i + 1 == out.size() || out[i + 1].kind == Kind::Move)) continue;
        kept.push_back(out[i]);
    }
    return kept;
}

} // namespace

namespace {

// The table `tag` of the first font in `d` (tablesInside checked the directory).
std::span<const std::uint8_t> findTable(std::span<const std::uint8_t> d, std::uint32_t tag) {
    std::size_t font = 0;
    if (readU32(d, 0) == 0x74746366u) font = readU32(d, 12);
    const std::size_t tables = (std::size_t{d[font + 4]} << 8) | d[font + 5];
    for (std::size_t i = 0; i < tables; ++i) {
        const std::size_t record = font + 12 + i * 16;
        if (readU32(d, record) == tag) return d.subspan(readU32(d, record + 8), readU32(d, record + 12));
    }
    return {};
}

// Drops the classes no kept letter is in from a pair positioning's matrix
// (class 0, the letters in no range, always stays): a Chinese font's kerning
// has hundreds of classes a side, and a game keeps a few of its letters.
void compactClasses(project::PairClasses& c) {
    const auto used = [](const std::vector<project::ClassRange>& ranges, std::size_t count) {
        std::vector<int> number(count, -1);
        number[0] = 0;
        for (const project::ClassRange& r : ranges)
            if (r.cls < count) number[r.cls] = 0;
        int next = 0;
        for (int& n : number)
            if (n == 0) n = next++;
        return std::pair{number, next};
    };
    const auto [first, firstCount] = used(c.firstClasses, c.firstCount);
    const auto [second, secondCount] = used(c.secondClasses, c.secondCount);
    if (firstCount == c.firstCount && secondCount == c.secondCount) return;
    std::vector<project::PositionValue> values(static_cast<std::size_t>(firstCount) * secondCount * 2);
    for (std::size_t i = 0; i < c.firstCount; ++i) {
        if (first[i] < 0) continue;
        for (std::size_t j = 0; j < c.secondCount; ++j) {
            if (second[j] < 0) continue;
            const std::size_t from = (i * c.secondCount + j) * 2;
            const std::size_t to = (static_cast<std::size_t>(first[i]) * secondCount + second[j]) * 2;
            values[to] = c.values[from];
            values[to + 1] = c.values[from + 1];
        }
    }
    for (project::ClassRange& r : c.firstClasses)
        r.cls = static_cast<std::uint16_t>(first[r.cls]);
    for (project::ClassRange& r : c.secondClasses)
        r.cls = static_cast<std::uint16_t>(second[r.cls]);
    c.values = std::move(values);
    c.firstCount = static_cast<std::uint16_t>(firstCount);
    c.secondCount = static_cast<std::uint16_t>(secondCount);
}

// Numbers the rules' letters again (only the kept letters, in the font's
// order): `number` gives each of the font's letters its new number (-1: not
// kept), `keptBefore` how many kept letters come before it. A range of the
// font's letters becomes the range of the kept letters in it.
void remapShaping(project::ShapingTables& tables, const std::vector<int>& number, const std::vector<int>& keptBefore) {
    using project::GlyphId;
    const auto keptGlyph = [&](GlyphId g) { return number[g] >= 0; };
    const auto to = [&](GlyphId g) { return static_cast<GlyphId>(number[g]); };
    for (project::GlyphSet& set : tables.sets) {
        std::vector<project::GlyphRange> ranges;
        for (const project::GlyphRange& r : set.ranges) {
            const int first = keptBefore[r.first], last = keptBefore[std::size_t{r.last} + 1] - 1;
            if (first > last) continue;
            if (!ranges.empty() && ranges.back().last + 1 >= first) {
                ranges.back().last = static_cast<GlyphId>(std::max<int>(ranges.back().last, last));
            } else {
                ranges.push_back({static_cast<GlyphId>(first), static_cast<GlyphId>(last)});
            }
        }
        set.ranges = std::move(ranges);
    }
    const auto classes = [&](std::vector<project::ClassRange>& list) {
        std::vector<project::ClassRange> out;
        for (const project::ClassRange& r : list) {
            const int first = keptBefore[r.first], last = keptBefore[std::size_t{r.last} + 1] - 1;
            if (first > last) continue;
            if (!out.empty() && out.back().cls == r.cls && out.back().last + 1 == first) {
                out.back().last = static_cast<GlyphId>(last);
            } else {
                out.push_back({static_cast<GlyphId>(first), static_cast<GlyphId>(last), r.cls});
            }
        }
        list = std::move(out);
    };
    for (auto* table : {&tables.substitutions, &tables.positions}) {
        for (project::Lookup& l : *table) {
            for (project::Subtable& s : l.subtables) {
                std::erase_if(s.singles, [&](const auto& p) { return !keptGlyph(p.first) || !keptGlyph(p.second); });
                for (auto& [from, glyph] : s.singles) {
                    from = to(from);
                    glyph = to(glyph);
                }
                std::erase_if(s.sequences, [&](const auto& p) {
                    return !keptGlyph(p.first) ||
                           !std::all_of(p.second.begin(), p.second.end(), [&](GlyphId g) { return keptGlyph(g); });
                });
                for (auto& [from, glyphs] : s.sequences) {
                    from = to(from);
                    for (GlyphId& g : glyphs)
                        g = to(g);
                }
                std::erase_if(s.ligatures, [&](const project::LigatureRule& r) {
                    return !keptGlyph(r.glyph) || !std::all_of(r.components.begin(), r.components.end(),
                                                               [&](GlyphId g) { return keptGlyph(g); });
                });
                for (project::LigatureRule& r : s.ligatures) {
                    r.glyph = to(r.glyph);
                    for (GlyphId& g : r.components)
                        g = to(g);
                }
                std::erase_if(s.values, [&](const auto& p) { return !keptGlyph(p.first); });
                for (auto& [g, v] : s.values)
                    g = to(g);
                std::erase_if(s.pairs,
                              [&](const project::PairRule& p) { return !keptGlyph(p.first) || !keptGlyph(p.second); });
                for (project::PairRule& p : s.pairs) {
                    p.first = to(p.first);
                    p.second = to(p.second);
                }
                for (project::PairClasses& c : s.pairClasses) {
                    classes(c.firstClasses);
                    classes(c.secondClasses);
                    compactClasses(c);
                }
                std::erase_if(s.cursive, [&](const project::CursiveGlyph& c) { return !keptGlyph(c.glyph); });
                for (project::CursiveGlyph& c : s.cursive)
                    c.glyph = to(c.glyph);
                std::erase_if(s.marks, [&](const project::MarkGlyph& m) { return !keptGlyph(m.glyph); });
                for (project::MarkGlyph& m : s.marks)
                    m.glyph = to(m.glyph);
                std::erase_if(s.bases, [&](const project::BaseGlyph& b) { return !keptGlyph(b.glyph); });
                for (project::BaseGlyph& b : s.bases)
                    b.glyph = to(b.glyph);
            }
        }
    }
}

bool hasFeature(const std::vector<project::ScriptFeatures>& scripts, std::uint32_t feature) {
    for (const auto& s : scripts) {
        for (const auto& f : s.features) {
            if (f.tag == feature && !f.lookups.empty()) return true;
        }
    }
    return false;
}

// Adds a rule to a feature of a script (made when missing), and of every other script too.
void addFeature(std::vector<project::ScriptFeatures>& scripts, std::uint32_t script, std::uint32_t feature,
                std::uint16_t lookup) {
    if (std::none_of(scripts.begin(), scripts.end(), [&](const auto& s) { return s.tag == script; })) {
        scripts.push_back({script, {}});
    }
    for (auto& s : scripts) {
        auto f = std::find_if(s.features.begin(), s.features.end(), [&](const auto& x) { return x.tag == feature; });
        if (f == s.features.end()) {
            s.features.push_back({feature, {}});
            f = std::prev(s.features.end());
        }
        f->lookups.push_back(lookup);
    }
}

} // namespace

Result<std::size_t> fontHasCharacters(std::span<const std::uint8_t> ttf, std::span<const char32_t> characters) {
    if (ttf.size() < 12 || ttf.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        return makeError(ErrorCode::InvalidData, "This is not a font file");
    const int offset = tablesInside(ttf) ? stbtt_GetFontOffsetForIndex(ttf.data(), 0) : -1;
    stbtt_fontinfo info;
    if (offset < 0 || stbtt_InitFont(&info, ttf.data(), offset) == 0) {
        return makeError(ErrorCode::InvalidData, "This is not a TrueType or OpenType font");
    }
    std::size_t n = 0;
    for (char32_t c : characters)
        n += stbtt_FindGlyphIndex(&info, static_cast<int>(c)) > 0 ? 1 : 0;
    return n;
}

Result<std::vector<std::size_t>> charactersInSets(std::span<const std::uint8_t> ttf) {
    if (ttf.size() < 12 || ttf.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
        return makeError(ErrorCode::InvalidData, "This is not a font file");
    const int offset = tablesInside(ttf) ? stbtt_GetFontOffsetForIndex(ttf.data(), 0) : -1;
    stbtt_fontinfo info;
    if (offset < 0 || stbtt_InitFont(&info, ttf.data(), offset) == 0) {
        return makeError(ErrorCode::InvalidData, "This is not a TrueType or OpenType font");
    }
    std::vector<std::size_t> counts;
    for (const CharacterSet& set : characterSets()) {
        std::size_t n = 0;
        for (const auto& [first, last] : set.ranges) {
            // Joiners, direction marks, the dotted circle and the danda are shared by
            // several sets: they say nothing of the font.
            if (sharedCharacters(first, last)) continue;
            for (char32_t c = first; c <= last; ++c)
                n += stbtt_FindGlyphIndex(&info, static_cast<int>(c)) > 0 ? 1 : 0;
        }
        counts.push_back(n);
    }
    return counts;
}

Result<ImportedFont> importFont(std::span<const std::uint8_t> ttf, const ImportOptions& options) {
    if (options.size < 1 || options.size > project::kMaxOutlineSize) {
        return makeError(ErrorCode::InvalidArgument, "The size must be 1 to {} pixels", project::kMaxOutlineSize);
    }
    if (options.threshold < 1 || options.threshold > 255) {
        return makeError(ErrorCode::InvalidArgument, "The threshold must be 1 to 255");
    }
    if (ttf.size() < 12 || ttf.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        return makeError(ErrorCode::InvalidData, "This is not a font file");
    }
    const int offset = tablesInside(ttf) ? stbtt_GetFontOffsetForIndex(ttf.data(), 0) : -1;
    stbtt_fontinfo info;
    if (offset < 0 || stbtt_InitFont(&info, ttf.data(), offset) == 0) {
        return makeError(ErrorCode::InvalidData, "This is not a TrueType or OpenType font");
    }
    ImportedFont imported;
    imported.familyName = familyName(info);
    project::OutlineFont& font = imported.font;
    // stbtt_ScaleForMappingEmToPixels(1) = 1 / unitsPerEm.
    const float perUnit = stbtt_ScaleForMappingEmToPixels(&info, 1.0f);
    font.unitsPerEm = perUnit > 0.0f ? static_cast<int>(std::lround(1.0f / perUnit)) : 0;
    if (font.unitsPerEm < 16 || font.unitsPerEm > 16384) {
        return makeError(ErrorCode::InvalidData, "The font's units per em ({}) are not 16 to 16384", font.unitsPerEm);
    }
    int ascent = 0, descent = 0, lineGap = 0;
    stbtt_GetFontVMetrics(&info, &ascent, &descent, &lineGap);
    font.ascent = std::clamp(ascent, 0, 32767);
    font.descent = std::clamp(-descent, 0, 32767);
    font.lineGap = std::clamp(lineGap, 0, 32767);
    if (font.ascent + font.descent <= 0) font.ascent = font.unitsPerEm;
    font.smooth = options.smooth;
    font.threshold = options.threshold;
    font.size = options.size;
    std::string source = imported.familyName.empty() ? std::string("A font") : imported.familyName;
    if (const std::string copyright = fontName(info, 0); !copyright.empty()) source += ". " + copyright;
    if (const std::string licence = fontName(info, 13); !licence.empty()) source += ". Licence: " + licence;
    if (source.size() > 4096) source.resize(4096);
    font.source = source;

    // The characters asked for (all the font has when no ranges are given) and their letters.
    std::vector<std::pair<char32_t, int>> characters;
    const auto ask = [&](char32_t c) {
        if (c >= 0xD800 && c <= 0xDFFF) return;
        const int glyph = stbtt_FindGlyphIndex(&info, static_cast<int>(c));
        if (glyph > 0) {
            characters.emplace_back(c, glyph);
        } else if (!options.ranges.empty()) {
            imported.missing.push_back(c);
        }
    };
    if (options.ranges.empty()) {
        for (char32_t c = 0x20; c <= 0x10FFFF; ++c)
            ask(c);
    } else {
        for (const auto& [first, last] : options.ranges) {
            for (char32_t c = first; c <= last && c >= first && c <= 0x10FFFF; ++c)
                ask(c);
        }
    }
    std::sort(characters.begin(), characters.end());
    characters.erase(std::unique(characters.begin(), characters.end(),
                                 [](const auto& a, const auto& b) { return a.first == b.first; }),
                     characters.end());
    std::sort(imported.missing.begin(), imported.missing.end());
    imported.missing.erase(std::unique(imported.missing.begin(), imported.missing.end()), imported.missing.end());
    if (characters.empty()) return makeError(ErrorCode::InvalidData, "The font has none of the characters asked for");

    // The font's rules (joining, ligatures, marks, kerning), read in its own glyph numbers.
    const std::size_t fontGlyphs = static_cast<std::size_t>(std::max(info.numGlyphs, 0));
    layout::FontLayout rules;
    if (options.shaping) {
        rules = layout::readLayout(findTable(ttf, 0x47444546u), findTable(ttf, 0x47535542u),
                                   findTable(ttf, 0x47504F53u), fontGlyphs, options.kerning); // GDEF GSUB GPOS
    } else {
        rules.kinds.assign(fontGlyphs, project::GlyphKind::Unknown);
        rules.markClasses.assign(fontGlyphs, 0);
    }
    imported.warnings = rules.warnings;
    project::ShapingTables& tables = rules.tables;

    // The letters kept: those of the characters, and every form the rules make from them.
    std::vector<char> kept(fontGlyphs, 0);
    std::vector<project::GlyphKind> kind(fontGlyphs, project::GlyphKind::Unknown);
    // The font's own glyph 0 (".notdef") stays letter 0: characters drawn as nothing use it, and no
    // rule matches it (any other letter there would take part in ligatures and kerning).
    if (fontGlyphs > 0) kept[0] = 1;
    for (const auto& [c, g] : characters) {
        if (static_cast<std::size_t>(g) >= fontGlyphs) continue;
        kept[static_cast<std::size_t>(g)] = 1;
        if (kind[static_cast<std::size_t>(g)] == project::GlyphKind::Unknown) {
            kind[static_cast<std::size_t>(g)] = text::isMark(c) ? project::GlyphKind::Mark : project::GlyphKind::Base;
        }
    }
    for (bool changed = true; changed;) {
        changed = false;
        const auto add = [&](project::GlyphId g, project::GlyphKind k) {
            if (kept[g] != 0) return;
            kept[g] = 1;
            kind[g] = k;
            changed = true;
        };
        for (const project::Lookup& l : tables.substitutions) {
            for (const project::Subtable& s : l.subtables) {
                for (const auto& [from, to] : s.singles) {
                    if (kept[from] != 0) add(to, kind[from]);
                }
                for (const auto& [from, to] : s.sequences) {
                    if (kept[from] == 0) continue;
                    for (project::GlyphId g : to)
                        add(g, kind[from]);
                }
                for (const project::LigatureRule& lig : s.ligatures) {
                    if (std::all_of(lig.components.begin(), lig.components.end(),
                                    [&](project::GlyphId g) { return kept[g] != 0; })) {
                        add(lig.glyph, project::GlyphKind::Ligature);
                    }
                }
            }
        }
    }
    // New numbers: the kept letters in the font's order.
    std::vector<int> number(fontGlyphs, -1);
    std::vector<int> keptBefore(fontGlyphs + 1, 0); // kept letters before each of the font's numbers
    std::vector<int> fontGlyph;
    for (std::size_t g = 0; g < fontGlyphs; ++g) {
        keptBefore[g + 1] = keptBefore[g] + (kept[g] != 0 ? 1 : 0);
        if (kept[g] == 0) continue;
        number[g] = static_cast<int>(fontGlyph.size());
        fontGlyph.push_back(static_cast<int>(g));
    }
    if (fontGlyph.size() > project::kMaxOutlineGlyphs) {
        return makeError(ErrorCode::LimitExceeded, "The font would have {} letters; at most {}", fontGlyph.size(),
                         project::kMaxOutlineGlyphs);
    }
    remapShaping(tables, number, keptBefore);
    imported.fontGlyphs = fontGlyph;

    // The old kern table, when the rules have no kerning of their own.
    if (options.kerning && !hasFeature(tables.positionScripts, project::tag("kern"))) {
        const int length = stbtt_GetKerningTableLength(&info);
        if (length > 0) {
            std::vector<stbtt_kerningentry> entries(static_cast<std::size_t>(length));
            entries.resize(static_cast<std::size_t>(stbtt_GetKerningTable(&info, entries.data(), length)));
            project::Subtable pairs;
            for (const stbtt_kerningentry& e : entries) {
                if (e.advance == 0 || e.glyph1 < 0 || e.glyph2 < 0 ||
                    static_cast<std::size_t>(e.glyph1) >= fontGlyphs ||
                    static_cast<std::size_t>(e.glyph2) >= fontGlyphs) {
                    continue;
                }
                const int a = number[static_cast<std::size_t>(e.glyph1)],
                          b = number[static_cast<std::size_t>(e.glyph2)];
                if (a < 0 || b < 0) continue;
                project::PairRule p;
                p.first = static_cast<project::GlyphId>(a);
                p.second = static_cast<project::GlyphId>(b);
                p.a.advance = static_cast<std::int16_t>(std::clamp(e.advance, -32768, 32767));
                pairs.pairs.push_back(p);
            }
            std::sort(pairs.pairs.begin(), pairs.pairs.end(), [](const auto& x, const auto& y) {
                return x.first != y.first ? x.first < y.first : x.second < y.second;
            });
            pairs.pairs.erase(
                std::unique(pairs.pairs.begin(), pairs.pairs.end(),
                            [](const auto& x, const auto& y) { return x.first == y.first && x.second == y.second; }),
                pairs.pairs.end());
            if (!pairs.pairs.empty()) {
                project::Lookup kern;
                kern.kind = project::LookupKind::PairPosition;
                kern.subtables.push_back(std::move(pairs));
                const auto index = static_cast<std::uint16_t>(tables.positions.size());
                tables.positions.push_back(std::move(kern));
                addFeature(tables.positionScripts, project::tag("DFLT"), project::tag("kern"), index);
            }
        }
    }
    font.shaping = std::move(tables);

    // The letters themselves.
    font.glyphs.reserve(fontGlyph.size());
    for (int glyph : fontGlyph) {
        project::OutlineGlyph g;
        int advance = 0, bearing = 0;
        stbtt_GetGlyphHMetrics(&info, glyph, &advance, &bearing);
        g.advance = static_cast<std::int16_t>(std::clamp(advance, 0, 32767));
        stbtt_vertex* vertices = nullptr;
        const int count = stbtt_GetGlyphShape(&info, glyph, &vertices);
        g.commands = outlineOf(vertices, count);
        stbtt_FreeShape(&info, vertices);
        if (g.commands.size() > project::kMaxOutlineCommands) {
            return makeError(ErrorCode::LimitExceeded, "The font's letter {} has {} outline steps; at most {}", glyph,
                             g.commands.size(), project::kMaxOutlineCommands);
        }
        if (!g.commands.empty()) {
            g.xMin = g.yMin = 32767;
            g.xMax = g.yMax = -32768;
            const auto grow = [&](std::int16_t x, std::int16_t y) {
                g.xMin = std::min(g.xMin, x);
                g.yMin = std::min(g.yMin, y);
                g.xMax = std::max(g.xMax, x);
                g.yMax = std::max(g.yMax, y);
            };
            for (const auto& cmd : g.commands) {
                grow(cmd.x, cmd.y);
                if (cmd.kind == project::OutlineCommand::Kind::Curve) grow(cmd.cx, cmd.cy);
            }
        }
        const auto at = static_cast<std::size_t>(glyph);
        // The font's own classes; without them, what the characters are (as HarfBuzz does).
        // A letter the font's classes leave out is in none: Component, which no rule skips (as in
        // HarfBuzz); Unknown would make the shaper guess from the character.
        g.kind = !rules.hasGlyphClasses                           ? kind[at]
                 : rules.kinds[at] == project::GlyphKind::Unknown ? project::GlyphKind::Component
                                                                  : rules.kinds[at];
        g.markClass = rules.markClasses[at];
        font.glyphs.push_back(std::move(g));
    }
    for (const auto& [c, g] : characters) {
        const int n = number[static_cast<std::size_t>(g)];
        if (n < 0) continue;
        font.characters.push_back({c, static_cast<project::GlyphId>(n)});
        if (font.glyphs[static_cast<std::size_t>(n)].codepoint == 0)
            font.glyphs[static_cast<std::size_t>(n)].codepoint = c;
    }
    return imported;
}

} // namespace px::fontbake
