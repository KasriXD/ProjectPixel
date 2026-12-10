#include "px/fontbake/FontBaker.hpp"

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

// OpenType's pair positioning (the GPOS table's "kern" feature), which
// stb_truetype reads only partly (not inside extension lookups, as Inter
// keeps it). Every read is checked against the table's end.
class Gpos {
public:
    Gpos(std::span<const std::uint8_t> table) : m_t(table) {}

    // Font units between each pair of `glyphs` (stb_truetype's glyph indices)
    // the font moves, keyed by their positions in `glyphs`.
    std::map<std::pair<std::size_t, std::size_t>, int> kerning(const std::vector<int>& glyphs) {
        std::map<std::pair<std::size_t, std::size_t>, int> out;
        for (std::size_t i = 0; i < glyphs.size(); ++i)
            m_position.emplace(glyphs[i], i);
        if (u16(0) != 1) return out;
        const std::size_t features = u16(6), lookups = u16(8);
        std::vector<int> used; // lookup indices the "kern" feature names, in order
        const std::size_t featureCount = u16(features);
        for (std::size_t f = 0; f < featureCount && f < 512; ++f) {
            const std::size_t record = features + 2 + f * 6;
            if (u32(record) != 0x6B65726Eu) continue; // "kern"
            const std::size_t feature = features + u16(record + 4);
            const std::size_t count = u16(feature + 2);
            for (std::size_t k = 0; k < count && k < 512; ++k)
                used.push_back(static_cast<int>(u16(feature + 4 + k * 2)));
        }
        std::sort(used.begin(), used.end());
        used.erase(std::unique(used.begin(), used.end()), used.end());
        const std::size_t lookupCount = u16(lookups);
        for (int index : used) {
            if (static_cast<std::size_t>(index) >= lookupCount) continue;
            const std::size_t lookup = lookups + u16(lookups + 2 + static_cast<std::size_t>(index) * 2);
            std::size_t type = u16(lookup);
            const std::size_t subtables = u16(lookup + 4);
            std::set<std::pair<std::size_t, std::size_t>> done; // pairs an earlier subtable of this lookup set
            std::set<std::size_t> doneFirst;                    // first letters a class-based subtable covered
            for (std::size_t s = 0; s < subtables && s < 512 && m_ok; ++s) {
                std::size_t sub = lookup + u16(lookup + 6 + s * 2);
                std::size_t subType = type;
                if (type == 9) { // extension: the real subtable further on
                    subType = u16(sub + 2);
                    sub += u32(sub + 4);
                }
                if (subType != 2) continue;
                pairs(sub, out, done, doneFirst);
            }
        }
        if (!m_ok) out.clear();
        return out;
    }

private:
    std::size_t u16(std::size_t at) {
        if (at + 2 > m_t.size()) {
            m_ok = false;
            return 0;
        }
        return (std::size_t{m_t[at]} << 8) | m_t[at + 1];
    }
    std::size_t u32(std::size_t at) { return (u16(at) << 16) | u16(at + 2); }
    int s16(std::size_t at) { return static_cast<std::int16_t>(static_cast<std::uint16_t>(u16(at))); }

    // The coverage index of `glyph`, or -1.
    long coverage(std::size_t at, int glyph) {
        const std::size_t format = u16(at), count = u16(at + 2);
        if (format == 1) {
            for (std::size_t i = 0; i < count && m_ok; ++i) {
                if (u16(at + 4 + i * 2) == static_cast<std::size_t>(glyph)) return static_cast<long>(i);
            }
        } else if (format == 2) {
            for (std::size_t i = 0; i < count && m_ok; ++i) {
                const std::size_t r = at + 4 + i * 6;
                if (static_cast<std::size_t>(glyph) >= u16(r) && static_cast<std::size_t>(glyph) <= u16(r + 2)) {
                    return static_cast<long>(u16(r + 4) + static_cast<std::size_t>(glyph) - u16(r));
                }
            }
        }
        return -1;
    }
    std::size_t glyphClass(std::size_t at, int glyph) {
        const std::size_t format = u16(at);
        const auto g = static_cast<std::size_t>(glyph);
        if (format == 1) {
            const std::size_t start = u16(at + 2), count = u16(at + 4);
            return g >= start && g < start + count ? u16(at + 6 + (g - start) * 2) : 0;
        }
        if (format == 2) {
            const std::size_t count = u16(at + 2);
            for (std::size_t i = 0; i < count && m_ok; ++i) {
                const std::size_t r = at + 4 + i * 6;
                if (g >= u16(r) && g <= u16(r + 2)) return u16(r + 4);
            }
        }
        return 0;
    }
    static std::size_t valueSize(std::size_t format) {
        return static_cast<std::size_t>(std::popcount(format & 0xFF)) * 2;
    }
    // The x advance inside a value record (bit 2), or 0.
    int xAdvance(std::size_t record, std::size_t format) {
        if ((format & 4) == 0) return 0;
        return s16(record + static_cast<std::size_t>(std::popcount(format & 3)) * 2);
    }

    void pairs(std::size_t sub, std::map<std::pair<std::size_t, std::size_t>, int>& out,
               std::set<std::pair<std::size_t, std::size_t>>& done, std::set<std::size_t>& doneFirst) {
        const std::size_t format = u16(sub);
        const std::size_t cover = sub + u16(sub + 2);
        const std::size_t vf1 = u16(sub + 4), vf2 = u16(sub + 6);
        const std::size_t size1 = valueSize(vf1), size2 = valueSize(vf2);
        for (const auto& [glyph, a] : m_position) {
            if (doneFirst.contains(a)) continue;
            const long index = coverage(cover, glyph);
            if (index < 0) continue;
            if (format == 1) {
                const std::size_t setCount = u16(sub + 8);
                if (static_cast<std::size_t>(index) >= setCount) continue;
                const std::size_t set = sub + u16(sub + 10 + static_cast<std::size_t>(index) * 2);
                const std::size_t count = u16(set);
                for (std::size_t i = 0; i < count && m_ok; ++i) {
                    const std::size_t record = set + 2 + i * (2 + size1 + size2);
                    const auto second = m_position.find(static_cast<int>(u16(record)));
                    if (second == m_position.end()) continue;
                    const std::pair key{a, second->second};
                    if (!done.insert(key).second) continue;
                    const int value = xAdvance(record + 2, vf1);
                    if (value != 0) out[key] += value;
                }
            } else if (format == 2) {
                // Every second letter is covered once the first is: later
                // subtables of this lookup do not apply to it.
                doneFirst.insert(a);
                const std::size_t classDef1 = sub + u16(sub + 8), classDef2 = sub + u16(sub + 10);
                const std::size_t class1Count = u16(sub + 12), class2Count = u16(sub + 14);
                const std::size_t c1 = glyphClass(classDef1, glyph);
                if (c1 >= class1Count) continue;
                for (const auto& [glyph2, b] : m_position) {
                    const std::pair key{a, b};
                    if (done.contains(key)) continue;
                    const std::size_t c2 = glyphClass(classDef2, glyph2);
                    if (c2 >= class2Count) continue;
                    const std::size_t record = sub + 16 + (c1 * class2Count + c2) * (size1 + size2);
                    const int value = xAdvance(record, vf1);
                    if (value != 0) out[key] += value;
                }
            }
            if (!m_ok) return;
        }
    }

    std::span<const std::uint8_t> m_t;
    std::map<int, std::size_t> m_position;
    bool m_ok = true;
};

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

} // namespace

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

    std::vector<int> glyphIndex; // stb_truetype's index of each letter, for kerning
    for (const auto& [first, last] : options.ranges) {
        for (char32_t c = first; c <= last && c >= first; ++c) {
            if (c >= 0xD800 && c <= 0xDFFF) continue;
            if (font.glyphs.size() >= project::kMaxOutlineGlyphs) break;
            const int glyph = stbtt_FindGlyphIndex(&info, static_cast<int>(c));
            if (glyph == 0) {
                imported.missing.push_back(c);
                continue;
            }
            project::OutlineGlyph g;
            g.codepoint = c;
            int advance = 0, bearing = 0;
            stbtt_GetGlyphHMetrics(&info, glyph, &advance, &bearing);
            g.advance = static_cast<std::int16_t>(std::clamp(advance, 0, 32767));
            stbtt_vertex* vertices = nullptr;
            const int count = stbtt_GetGlyphShape(&info, glyph, &vertices);
            g.commands = outlineOf(vertices, count);
            stbtt_FreeShape(&info, vertices);
            if (g.commands.size() > project::kMaxOutlineCommands) {
                return makeError(ErrorCode::LimitExceeded, "The letter U+{:04X} has {} outline steps; at most {}",
                                 static_cast<std::uint32_t>(c), g.commands.size(), project::kMaxOutlineCommands);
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
            font.glyphs.push_back(std::move(g));
            glyphIndex.push_back(glyph);
        }
    }
    if (font.glyphs.empty()) return makeError(ErrorCode::InvalidData, "The font has none of the characters asked for");

    // Sorted, without letters asked for twice (overlapping ranges).
    std::vector<std::size_t> order(font.glyphs.size());
    for (std::size_t i = 0; i < order.size(); ++i)
        order[i] = i;
    std::stable_sort(order.begin(), order.end(),
                     [&](std::size_t a, std::size_t b) { return font.glyphs[a].codepoint < font.glyphs[b].codepoint; });
    std::vector<project::OutlineGlyph> glyphs;
    std::vector<int> indices;
    for (std::size_t i : order) {
        if (!glyphs.empty() && glyphs.back().codepoint == font.glyphs[i].codepoint) continue;
        glyphs.push_back(std::move(font.glyphs[i]));
        indices.push_back(glyphIndex[i]);
    }
    font.glyphs = std::move(glyphs);

    // Kerning (the font's kern table or OpenType pair positioning) between
    // the letters of Latin, Greek and Cyrillic: every pair is asked, so the
    // set stays small enough to ask quickly.
    if (options.kerning) {
        std::vector<std::size_t> kernable;
        for (std::size_t i = 0; i < font.glyphs.size(); ++i) {
            if (font.glyphs[i].codepoint < 0x530 ||
                (font.glyphs[i].codepoint >= 0x2018 && font.glyphs[i].codepoint <= 0x2026)) {
                kernable.push_back(i);
            }
        }
        std::vector<int> kernGlyphs;
        for (std::size_t i : kernable)
            kernGlyphs.push_back(indices[i]);
        // OpenType pair positioning first; the old kern table when there is none.
        std::map<std::pair<std::size_t, std::size_t>, int> pairs;
        if (const auto gpos = findTable(ttf.subspan(0), 0x47504F53u); !gpos.empty()) { // "GPOS"
            pairs = Gpos(gpos).kerning(kernGlyphs);
        }
        if (pairs.empty()) {
            for (std::size_t a = 0; a < kernable.size(); ++a) {
                for (std::size_t b = 0; b < kernable.size(); ++b) {
                    const int value = stbtt_GetGlyphKernAdvance(&info, kernGlyphs[a], kernGlyphs[b]);
                    if (value != 0) pairs[{a, b}] = value;
                }
            }
        }
        for (const auto& [key, value] : pairs) { // in (left, right) order: kernable is sorted
            if (value == 0) continue;
            if (font.kerning.size() >= project::kMaxOutlineKerning) break;
            font.kerning.push_back({font.glyphs[kernable[key.first]].codepoint,
                                    font.glyphs[kernable[key.second]].codepoint,
                                    static_cast<std::int16_t>(std::clamp(value, -32768, 32767))});
        }
    }
    return imported;
}

} // namespace px::fontbake
