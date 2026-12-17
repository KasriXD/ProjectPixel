#include "px/render/OutlineText.hpp"

#include "px/core/Log.hpp"
#include "px/core/Utf8.hpp"
#include "px/text/Shaper.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace px::render {

namespace {

struct Point {
    float x;
    float y;
};

// Coverage by signed area: every edge adds, along each row it crosses, how
// much of each pixel lies to its right; the running sum across a row is then
// how much of each pixel is inside (the method of font-rs and stb_truetype's
// second rasteriser). Exact for straight edges, no special cases at corners.
class Accumulator {
public:
    Accumulator(int width, int height)
        : m_width(width), m_stride(width + 2), m_height(height),
          m_acc(static_cast<std::size_t>(m_stride) * static_cast<std::size_t>(height) + 1, 0.0f) {}

    void line(Point p0, Point p1) {
        // Outline points are inside the letter's box (the decoder checks), so
        // these clamps only catch rounding at the box's edges.
        p0 = clampPoint(p0);
        p1 = clampPoint(p1);
        if (p0.y == p1.y) return;
        float dir = 1.0f;
        if (p0.y > p1.y) {
            std::swap(p0, p1);
            dir = -1.0f;
        }
        const float dxdy = (p1.x - p0.x) / (p1.y - p0.y);
        float x = p0.x;
        const int yStart = static_cast<int>(std::floor(p0.y));
        const int yEnd = std::min(m_height, static_cast<int>(std::ceil(p1.y)));
        for (int y = std::max(yStart, 0); y < yEnd; ++y) {
            const float fy = static_cast<float>(y);
            const float dy = std::min(fy + 1.0f, p1.y) - std::max(fy, p0.y);
            const float xnext = x + dxdy * dy;
            const float d = dy * dir;
            const float x0 = std::min(x, xnext);
            const float x1 = std::max(x, xnext);
            const float x0floor = std::floor(x0);
            const int x0i = static_cast<int>(x0floor);
            const float x1ceil = std::ceil(x1);
            const int x1i = static_cast<int>(x1ceil);
            float* row = &m_acc[static_cast<std::size_t>(y) * static_cast<std::size_t>(m_stride)];
            if (x1i <= x0i + 1) {
                const float xmf = 0.5f * (x + xnext) - x0floor;
                add(row, x0i, d - d * xmf);
                add(row, x0i + 1, d * xmf);
            } else {
                const float s = 1.0f / (x1 - x0);
                const float x0f = x0 - x0floor;
                const float a0 = 0.5f * s * (1.0f - x0f) * (1.0f - x0f);
                const float x1f = x1 - x1ceil + 1.0f;
                const float am = 0.5f * s * x1f * x1f;
                add(row, x0i, d * a0);
                if (x1i == x0i + 2) {
                    add(row, x0i + 1, d * (1.0f - a0 - am));
                } else {
                    const float a1 = s * (1.5f - x0f);
                    add(row, x0i + 1, d * (a1 - a0));
                    for (int xi = x0i + 2; xi < x1i - 1; ++xi)
                        add(row, xi, d * s);
                    const float a2 = a1 + static_cast<float>(x1i - x0i - 3) * s;
                    add(row, x1i - 1, d * (1.0f - a2 - am));
                }
                add(row, x1i, d * am);
            }
            x = xnext;
        }
    }

    // A quadratic curve as straight pieces: as many as its bend needs (a
    // fixed rule, so the same everywhere).
    void curve(Point p0, Point c, Point p1) {
        const float ddx = p0.x - 2.0f * c.x + p1.x;
        const float ddy = p0.y - 2.0f * c.y + p1.y;
        const float devsq = ddx * ddx + ddy * ddy;
        if (devsq < 0.333f) {
            line(p0, p1);
            return;
        }
        const float tol = 3.0f;
        const int n = std::clamp(1 + static_cast<int>(std::floor(std::sqrt(std::sqrt(tol * devsq)))), 1, 64);
        Point prev = p0;
        const float step = 1.0f / static_cast<float>(n);
        for (int i = 1; i <= n; ++i) {
            const float t = i == n ? 1.0f : static_cast<float>(i) * step;
            const float u = 1.0f - t;
            const Point p{u * u * p0.x + 2.0f * u * t * c.x + t * t * p1.x,
                          u * u * p0.y + 2.0f * u * t * c.y + t * t * p1.y};
            line(prev, p);
            prev = p;
        }
    }

    void write(GlyphBitmap& out, int threshold) const {
        out.coverage.assign(static_cast<std::size_t>(m_width) * static_cast<std::size_t>(m_height), 0);
        for (int y = 0; y < m_height; ++y) {
            const float* row = &m_acc[static_cast<std::size_t>(y) * static_cast<std::size_t>(m_stride)];
            float sum = 0.0f;
            for (int x = 0; x < m_width; ++x) {
                sum += row[x];
                // Both directions of winding count as inside (fonts draw holes the other way round).
                const float a = std::min(std::fabs(sum), 1.0f);
                int v = static_cast<int>(a * 255.0f + 0.5f);
                if (threshold > 0) v = v >= threshold ? 255 : 0;
                out.coverage[static_cast<std::size_t>(y) * static_cast<std::size_t>(m_width) +
                             static_cast<std::size_t>(x)] = static_cast<std::uint8_t>(v);
            }
        }
    }

private:
    Point clampPoint(Point p) const {
        return {std::clamp(p.x, 0.0f, static_cast<float>(m_width)),
                std::clamp(p.y, 0.0f, static_cast<float>(m_height))};
    }
    void add(float* row, int x, float v) const {
        if (x >= 0 && x < m_stride) row[x] += v;
    }

    int m_width;
    int m_stride;
    int m_height;
    std::vector<float> m_acc;
};

constexpr int kSpacing = 2; // empty picture pixels around each letter (smooth letters are drawn filtered)
constexpr int kMaxAtlas = 4096;

} // namespace

GlyphBitmap rasterizeGlyph(const project::OutlineGlyph& glyph, float pixelsPerUnit, int threshold) {
    return rasterizeGlyph(glyph, glyph.commands, pixelsPerUnit, threshold);
}

GlyphBitmap rasterizeGlyph(const project::OutlineGlyph& glyph, std::span<const project::OutlineCommand> steps,
                           float pixelsPerUnit, int threshold) {
    GlyphBitmap out;
    if (steps.empty() || !(pixelsPerUnit > 0.0f)) return out;
    const float s = pixelsPerUnit;
    const int x0 = static_cast<int>(std::floor(static_cast<float>(glyph.xMin) * s));
    const int x1 = static_cast<int>(std::ceil(static_cast<float>(glyph.xMax) * s));
    const int y0 = static_cast<int>(std::floor(static_cast<float>(glyph.yMin) * s));
    const int y1 = static_cast<int>(std::ceil(static_cast<float>(glyph.yMax) * s));
    out.width = std::max(1, x1 - x0);
    out.height = std::max(1, y1 - y0);
    if (out.width > 4 * project::kMaxOutlineSize || out.height > 4 * project::kMaxOutlineSize) return {};
    out.left = x0;
    out.top = y1;
    Accumulator acc(out.width, out.height);
    // Font units (y up) to the bitmap's pixels (y down from its top).
    const auto at = [&](int x, int y) {
        return Point{static_cast<float>(x) * s - static_cast<float>(x0),
                     static_cast<float>(y1) - static_cast<float>(y) * s};
    };
    Point start{};
    Point pen{};
    bool open = false;
    for (const project::OutlineCommand& c : steps) {
        const Point p = at(c.x, c.y);
        switch (c.kind) {
        case project::OutlineCommand::Kind::Move:
            if (open) acc.line(pen, start); // contours close themselves
            start = pen = p;
            open = true;
            break;
        case project::OutlineCommand::Kind::Line:
            acc.line(pen, p);
            pen = p;
            break;
        case project::OutlineCommand::Kind::Curve:
            acc.curve(pen, at(c.cx, c.cy), p);
            pen = p;
            break;
        }
    }
    if (open) acc.line(pen, start);
    acc.write(out, threshold);
    return out;
}

OutlineAtlas::OutlineAtlas(const project::OutlineFont& font, int size, int detail)
    : m_font(font), m_size(std::clamp(size, 1, project::kMaxOutlineSize)), m_detail(std::clamp(detail, 1, 8)) {
    // At most kMaxOutlineSize picture pixels a letter, whatever the detail.
    while (m_detail > 1 && m_size * m_detail > project::kMaxOutlineSize)
        --m_detail;
    const int pixels = m_size * m_detail;
    m_scale = static_cast<float>(pixels) / static_cast<float>(std::max(font.unitsPerEm, 1));
    m_data.size = pixels;
    m_data.detail = m_detail;
    m_data.ascent = static_cast<int>(std::lround(static_cast<float>(font.ascent) * m_scale));
    m_data.lineHeight = std::max(
        1, static_cast<int>(std::lround(static_cast<float>(font.ascent + font.descent + font.lineGap) * m_scale)));
    m_data.source = font.source;
    m_data.outline = &font;
    m_data.unitScale = m_scale;
    m_image.width = 256;
    m_image.height = 64;
    m_image.pixels.assign(static_cast<std::size_t>(m_image.width * m_image.height) * 4, 0);
    (void)add("?"); // what missing letters are shown as
}

void OutlineAtlas::grow() {
    assets::Image bigger;
    bigger.width = m_image.width;
    bigger.height = m_image.height;
    if (bigger.height < bigger.width) {
        bigger.height *= 2;
    } else {
        bigger.width *= 2;
    }
    bigger.pixels.assign(static_cast<std::size_t>(bigger.width) * static_cast<std::size_t>(bigger.height) * 4, 0);
    for (int y = 0; y < m_image.height; ++y) {
        std::memcpy(&bigger.pixels[static_cast<std::size_t>(y * bigger.width) * 4],
                    &m_image.pixels[static_cast<std::size_t>(y * m_image.width) * 4],
                    static_cast<std::size_t>(m_image.width) * 4);
    }
    m_image = std::move(bigger);
    m_grew = true;
}

int boldStrength(const project::OutlineFont& font) {
    return std::max(1, static_cast<int>(std::lround(static_cast<double>(font.unitsPerEm) / 24.0)));
}

project::OutlineGlyph styledOutline(const project::OutlineGlyph& glyph, std::span<const project::OutlineCommand> steps,
                                    bool bold, bool italic, int strength) {
    project::OutlineGlyph out = glyph;
    out.commands.clear();
    out.packedAt = 0;
    out.packedSteps = 0;
    if (steps.empty()) return out;
    // Every point of every contour (curves' control points among them), in order.
    struct P {
        double x;
        double y;
    };
    std::vector<P> points;
    points.reserve(steps.size() * 2);
    for (const project::OutlineCommand& c : steps) {
        if (c.kind == project::OutlineCommand::Kind::Curve) points.push_back({double(c.cx), double(c.cy)});
        points.push_back({double(c.x), double(c.y)});
    }
    if (bold && strength > 0) {
        // Which side of its contours the ink is on: the outline's area, as a
        // whole (holes run the other way round, so they shrink as the ink grows).
        double area = 0.0;
        {
            std::size_t at = 0;
            std::size_t start = 0;
            for (std::size_t i = 0; i <= steps.size(); ++i) {
                const bool ends = i == steps.size() || steps[i].kind == project::OutlineCommand::Kind::Move;
                if (ends && i > 0) {
                    for (std::size_t k = start; k < at; ++k) {
                        const P& a = points[k];
                        const P& b = points[k + 1 < at ? k + 1 : start];
                        area += a.x * b.y - b.x * a.y;
                    }
                }
                if (i == steps.size()) break;
                if (steps[i].kind == project::OutlineCommand::Kind::Move) start = at;
                at += steps[i].kind == project::OutlineCommand::Kind::Curve ? 2 : 1;
            }
        }
        const double side = area >= 0.0 ? 1.0 : -1.0; // ink on the left of travel: push to the right
        const double half = static_cast<double>(strength) * 0.5;
        std::vector<P> moved = points;
        std::size_t at = 0;
        for (std::size_t i = 0; i < steps.size();) {
            // One contour: steps [i, j), points [at, end).
            std::size_t j = i + 1;
            std::size_t end = at + 1;
            while (j < steps.size() && steps[j].kind != project::OutlineCommand::Kind::Move) {
                end += steps[j].kind == project::OutlineCommand::Kind::Curve ? 2 : 1;
                ++j;
            }
            std::size_t n = end - at;
            // A contour that ends where it started: the last point is the first.
            const bool closed = n > 1 && points[end - 1].x == points[at].x && points[end - 1].y == points[at].y;
            if (closed) --n;
            for (std::size_t k = 0; k < n && n >= 2; ++k) {
                const P& cur = points[at + k];
                // The nearest different points before and after it.
                P prev = cur;
                P next = cur;
                for (std::size_t d = 1; d < n; ++d) {
                    prev = points[at + (k + n - d) % n];
                    if (prev.x != cur.x || prev.y != cur.y) break;
                }
                for (std::size_t d = 1; d < n; ++d) {
                    next = points[at + (k + d) % n];
                    if (next.x != cur.x || next.y != cur.y) break;
                }
                double ix = cur.x - prev.x;
                double iy = cur.y - prev.y;
                double ox = next.x - cur.x;
                double oy = next.y - cur.y;
                const double il = std::hypot(ix, iy);
                const double ol = std::hypot(ox, oy);
                if (il == 0.0 || ol == 0.0) continue;
                ix /= il;
                iy /= il;
                ox /= ol;
                oy /= ol;
                // Normals pointing away from the ink.
                const double n1x = iy * side;
                const double n1y = -ix * side;
                const double n2x = oy * side;
                const double n2y = -ox * side;
                const double d = 1.0 + n1x * n2x + n1y * n2y;
                // A sharp corner would reach far out: at most twice the push.
                const double scale = half / std::max(d, 0.5);
                moved[at + k] = {cur.x + (n1x + n2x) * scale, cur.y + (n1y + n2y) * scale};
            }
            if (closed) moved[end - 1] = moved[at];
            at = end;
            i = j;
        }
        // Moved right by the half it grew on the left: the left edge stays.
        for (P& p : moved)
            p.x += half;
        points = std::move(moved);
    }
    if (italic) {
        for (P& p : points)
            p.x += p.y * static_cast<double>(kItalicSlant);
    }
    const auto clamp16 = [](double v) {
        return static_cast<std::int16_t>(std::clamp(std::lround(v), -32768L, 32767L));
    };
    double xMin = 1e9;
    double yMin = 1e9;
    double xMax = -1e9;
    double yMax = -1e9;
    std::size_t at = 0;
    out.commands.reserve(steps.size());
    for (const project::OutlineCommand& c : steps) {
        project::OutlineCommand s = c;
        if (c.kind == project::OutlineCommand::Kind::Curve) {
            s.cx = clamp16(points[at].x);
            s.cy = clamp16(points[at].y);
            ++at;
        }
        s.x = clamp16(points[at].x);
        s.y = clamp16(points[at].y);
        ++at;
        out.commands.push_back(s);
    }
    for (const project::OutlineCommand& c : out.commands) {
        xMin =
            std::min({xMin, double(c.x), c.kind == project::OutlineCommand::Kind::Curve ? double(c.cx) : double(c.x)});
        xMax =
            std::max({xMax, double(c.x), c.kind == project::OutlineCommand::Kind::Curve ? double(c.cx) : double(c.x)});
        yMin =
            std::min({yMin, double(c.y), c.kind == project::OutlineCommand::Kind::Curve ? double(c.cy) : double(c.y)});
        yMax =
            std::max({yMax, double(c.y), c.kind == project::OutlineCommand::Kind::Curve ? double(c.cy) : double(c.y)});
    }
    out.xMin = clamp16(xMin);
    out.yMin = clamp16(yMin);
    out.xMax = clamp16(xMax);
    out.yMax = clamp16(yMax);
    if (bold) out.advance = clamp16(double(glyph.advance) + strength);
    return out;
}

bool OutlineAtlas::place(std::uint32_t key) {
    const project::GlyphId id = static_cast<project::GlyphId>(key & 0xFFFFu);
    if (id >= m_font.glyphs.size()) return false;
    const project::OutlineGlyph* g = &m_font.glyphs[id];
    const bool pixelArt = !m_font.smooth;
    std::vector<project::OutlineCommand> scratch;
    std::span<const project::OutlineCommand> steps = m_font.outline(id, scratch);
    project::OutlineGlyph styled;
    if ((key & (kStyleBold | kStyleItalic)) != 0 && !pixelArt) {
        styled = styledOutline(*g, steps, (key & kStyleBold) != 0, (key & kStyleItalic) != 0, boldStrength(m_font));
        g = &styled;
        steps = styled.commands;
    }
    const GlyphBitmap b = rasterizeGlyph(*g, steps, m_scale, pixelArt ? m_font.threshold : 0);
    project::Glyph glyph;
    glyph.codepoint = key;
    glyph.advance = static_cast<float>(g->advance) * m_scale;
    // Pixel art keeps every letter on whole pixels.
    if (pixelArt) glyph.advance = std::round(glyph.advance);
    if (b.width > 0 && b.height > 0) {
        if (b.width + 2 * kSpacing > kMaxAtlas || b.height + 2 * kSpacing > kMaxAtlas) return false;
        if (m_shelfX + b.width + kSpacing > m_image.width) {
            m_shelfY += m_shelfHeight;
            m_shelfX = 0;
            m_shelfHeight = 0;
        }
        while (m_shelfX + b.width + kSpacing > m_image.width || m_shelfY + b.height + kSpacing > m_image.height) {
            if (m_image.width >= kMaxAtlas && m_image.height >= kMaxAtlas) {
                // Full: start again with the letters in use, once a scene.
                if (!restart()) {
                    ++m_dropped;
                    return false;
                }
                // Starting again drew the letters in use, this one among them.
                return m_data.find(key) != nullptr;
            }
            const int oldWidth = m_image.width;
            grow();
            if (m_image.width != oldWidth) {
                // A wider picture: the next letters start a fresh shelf at the bottom
                // (the old shelves keep their places).
                m_shelfY += m_shelfHeight;
                m_shelfX = 0;
                m_shelfHeight = 0;
            }
        }
        const int px = m_shelfX + kSpacing;
        const int py = m_shelfY + kSpacing;
        for (int y = 0; y < b.height; ++y) {
            for (int x = 0; x < b.width; ++x) {
                const std::uint8_t a = b.coverage[static_cast<std::size_t>(y * b.width + x)];
                std::uint8_t* p =
                    &m_image.pixels[(static_cast<std::size_t>(py + y) * static_cast<std::size_t>(m_image.width) +
                                     static_cast<std::size_t>(px + x)) *
                                    4];
                // White letters, premultiplied-free: colour comes from the text.
                p[0] = 255;
                p[1] = 255;
                p[2] = 255;
                p[3] = a;
            }
        }
        glyph.source = {static_cast<float>(px), static_cast<float>(py), static_cast<float>(b.width),
                        static_cast<float>(b.height)};
        glyph.offset = {static_cast<float>(b.left), static_cast<float>(m_data.ascent - b.top)};
        m_shelfX += b.width + kSpacing;
        m_shelfHeight = std::max(m_shelfHeight, b.height + kSpacing);
    }
    const auto it = std::lower_bound(m_data.glyphs.begin(), m_data.glyphs.end(), glyph.codepoint,
                                     [](const project::Glyph& a, char32_t v) { return a.codepoint < v; });
    m_data.glyphs.insert(it, glyph);
    return true;
}

void OutlineAtlas::newScene() {
    m_inUse.clear();
    m_restartedThisScene = false;
}

bool OutlineAtlas::restart() {
    if (m_restartedThisScene) return false;
    m_restartedThisScene = true;
    ++m_restarts;
    // The same size, cleared: a font that filled the picture once will again.
    std::fill(m_image.pixels.begin(), m_image.pixels.end(), std::uint8_t{0});
    m_data.glyphs.clear();
    m_tried.clear();
    m_shelfX = m_shelfY = m_shelfHeight = 0;
    m_dropped = 0;
    m_grew = true; // a new texture: what was drawn before keeps the old one
    std::vector<std::uint32_t> keep = m_inUse;
    std::sort(keep.begin(), keep.end());
    keep.erase(std::unique(keep.begin(), keep.end()), keep.end());
    m_inUse = keep;
    // "?" first (what missing letters are shown as), then the letters in use;
    // the letter being placed now is among them.
    const int question = m_font.glyphOf(U'?');
    if (question >= 0) keep.insert(keep.begin(), static_cast<std::uint32_t>(question));
    for (const std::uint32_t key : keep) {
        const auto it = std::lower_bound(m_tried.begin(), m_tried.end(), key);
        if (it != m_tried.end() && *it == key) continue;
        m_tried.insert(it, key);
        (void)place(key);
    }
    return true;
}

bool OutlineAtlas::want(std::uint32_t key) {
    m_inUse.push_back(key);
    const auto it = std::lower_bound(m_tried.begin(), m_tried.end(), key);
    if (it != m_tried.end() && *it == key) return false;
    m_tried.insert(it, key);
    return place(key);
}

std::vector<std::u32string> textParagraphs(std::string_view text) {
    std::vector<std::u32string> out(1);
    std::size_t pos = 0;
    while (pos < text.size()) {
        const char32_t c = utf8::next(text, pos);
        if (c == U'\n') {
            out.emplace_back();
        } else if (c == U'\t' || !(c < 0x20 || (c >= 0x7F && c < 0xA0))) {
            out.back().push_back(c);
        }
    }
    return out;
}

bool OutlineAtlas::add(std::string_view text, text::Direction direction) {
    m_grew = false;
    bool changed = false;
    for (const std::u32string& paragraph : textParagraphs(text)) {
        if (paragraph.empty()) continue;
        const auto shaped = text::shapeParagraph(m_font, paragraph, direction);
        const bool grew = m_grew;
        changed = addGlyphs(shaped->glyphs, 0) || changed;
        m_grew = m_grew || grew;
    }
    return changed;
}

bool OutlineAtlas::addGlyphs(std::span<const text::ShapedGlyph> glyphs, std::uint8_t face,
                             std::span<const std::uint32_t> styles) {
    m_grew = false;
    bool changed = false;
    const std::uint32_t kept = m_font.smooth ? (kStyleBold | kStyleItalic) : 0u;
    for (std::size_t i = 0; i < glyphs.size(); ++i) {
        const text::ShapedGlyph& g = glyphs[i];
        if (g.hidden || g.face != face) continue;
        const std::uint32_t style = i < styles.size() ? (styles[i] & kept) : 0u;
        if (want(g.glyph | style)) changed = true;
    }
    if (m_dropped > 0 && changed) {
        log::warn("A font at {} pixels has more letters in one scene than fit in one 4096 x 4096 picture: {} are not "
                  "drawn",
                  m_size, m_dropped);
    }
    // A long text drawn every scene: keep the list of letters in use short.
    if (m_inUse.size() > 4 * 65536) {
        std::sort(m_inUse.begin(), m_inUse.end());
        m_inUse.erase(std::unique(m_inUse.begin(), m_inUse.end()), m_inUse.end());
    }
    return changed;
}

} // namespace px::render
