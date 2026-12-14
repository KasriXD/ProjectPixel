#include "px/render/Text.hpp"

#include "BuiltInFontFiles.hpp"

#include "px/core/Log.hpp"
#include "px/core/Utf8.hpp"
#include "px/text/Shaper.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <stdexcept>

namespace px::render {

const project::FontData& builtInFontData() {
    static const project::FontData font = [] {
        const auto file = embedded::findBuiltInFontFile("pixel-default.font.json");
        if (!file) throw std::logic_error("the built-in font is not compiled in");
        auto parsed = project::parseFont(file->content, "built-in font");
        if (!parsed) throw std::logic_error(parsed.error().message);
        return std::move(parsed.value());
    }();
    return font;
}

// --- FontCache ---------------------------------------------------------------------------

FontCache::FontCache(IRenderer2D& renderer, TextureCache& textures, const IFileSystem& files,
                     const assets::AssetRegistry& assets)
    : m_renderer(renderer), m_textures(textures), m_files(files), m_assets(assets) {}

FontCache::~FontCache() { clear(); }

void FontCache::clear() {
    for (auto& [key, a] : m_atlases) {
        if (a.texture != kNoTexture) m_renderer.destroyTexture(a.texture);
        for (TextureHandle t : a.outgrown)
            m_renderer.destroyTexture(t);
    }
    m_atlases.clear();
    m_outlines.clear();
    m_fonts.clear();
    m_failed.clear();
    if (m_builtInTexture != kNoTexture) {
        m_renderer.destroyTexture(m_builtInTexture);
        m_builtInTexture = kNoTexture;
    }
}

LoadedFont FontCache::builtIn() {
    if (m_builtInTexture == kNoTexture) {
        const auto file = embedded::findBuiltInFontFile("pixel-default.png");
        if (file) {
            const auto* bytes = reinterpret_cast<const std::uint8_t*>(file->content.data());
            auto image = assets::decodeImage(std::span(bytes, file->content.size()), "built-in font");
            if (image) m_builtInTexture = m_renderer.createTexture(image.value(), assets::TextureFilter::Nearest);
        }
        if (m_builtInTexture == kNoTexture) return {&builtInFontData(), m_textures.missingTexture()};
    }
    return {&builtInFontData(), m_builtInTexture};
}

const project::OutlineFont* FontCache::outline(assets::AssetId id) {
    if (id.isNil() || m_failed.contains(id) || !project::isOutlineFont(m_assets, id)) return nullptr;
    auto it = m_outlines.find(id);
    if (it == m_outlines.end()) {
        auto font = project::loadOutlineFont(m_files, m_assets, id);
        if (!font) {
            log::error("Font {}: {} (using the built-in font)", id.toString(), font.error().message);
            m_failed.insert(id);
            return nullptr;
        }
        it = m_outlines.emplace(id, std::make_unique<project::OutlineFont>(std::move(font.value()))).first;
    }
    return it->second.get();
}

void FontCache::beginScene() {
    ++m_scene;
    // Kept: the 16 most recent, and any drawn in the last 120 scenes (about two
    // seconds). What the last scene drew is never let go: a frame recorder may
    // still show it.
    constexpr std::size_t kKept = 16;
    constexpr std::uint64_t kScenes = 120;
    if (m_atlases.size() <= kKept) return;
    std::vector<std::uint64_t> ages;
    for (const auto& [key, a] : m_atlases)
        ages.push_back(a.lastScene);
    std::sort(ages.begin(), ages.end(), std::greater<>());
    const std::uint64_t newest = ages[kKept - 1];
    for (auto it = m_atlases.begin(); it != m_atlases.end();) {
        Atlas& a = it->second;
        if (a.lastScene < newest && a.lastScene + kScenes < m_scene) {
            if (a.texture != kNoTexture) m_renderer.destroyTexture(a.texture);
            for (TextureHandle t : a.outgrown)
                m_renderer.destroyTexture(t);
            it = m_atlases.erase(it);
        } else {
            ++it;
        }
    }
}

bool FontCache::isOutline(assets::AssetId id) { return outline(id) != nullptr; }

LoadedFont FontCache::get(assets::AssetId id, float size, float screenPixels, std::string_view text,
                          text::Direction direction) {
    const project::OutlineFont* font = outline(id);
    if (font == nullptr) return get(id);
    const int pixels =
        size > 0.0f ? std::clamp(static_cast<int>(std::lround(size)), 1, project::kMaxOutlineSize) : font->size;
    // Smooth letters are drawn at the screen's own pixels (whole steps up, so
    // they are never enlarged); pixel-art letters at the game's.
    const int detail =
        font->smooth ? std::clamp(static_cast<int>(std::ceil(std::max(screenPixels, 1.0f) - 0.01f)), 1, 8) : 1;
    Atlas& a = m_atlases[{id, pixels, detail}];
    a.lastScene = m_scene;
    if (!a.atlas) {
        a.atlas = std::make_unique<OutlineAtlas>(*font, pixels, detail);
        // Once a run (the phone checks read it), then quietly for each new size.
        const std::string line = std::format("Outline fonts: letters drawn by the engine, {} at {} pixels ({} picture "
                                             "pixels a game pixel, {})",
                                             m_assets.find(id) != nullptr ? m_assets.find(id)->name : id.toString(),
                                             pixels, detail, font->smooth ? "smooth" : "pixel art");
        if (!m_outlineLogged) {
            log::info("{}", line);
            m_outlineLogged = true;
        } else {
            log::debug("{}", line);
        }
    }
    const bool changed = a.atlas->add(text, direction);
    if (a.texture == kNoTexture || a.atlas->grew()) {
        if (a.texture != kNoTexture) a.outgrown.push_back(a.texture);
        a.texture = m_renderer.createTexture(a.atlas->image(), font->smooth ? assets::TextureFilter::Linear
                                                                            : assets::TextureFilter::Nearest);
    } else if (changed) {
        // New letters go where nothing was: what was drawn before still finds its own.
        m_renderer.updateTexture(a.texture, a.atlas->image());
    }
    if (a.texture == kNoTexture) return get({});
    return {&a.atlas->data(), a.texture};
}

LoadedFont FontCache::get(assets::AssetId id) {
    if (id.isNil() || m_failed.contains(id)) return builtIn();
    if (const project::OutlineFont* font = outline(id)) {
        static constexpr std::string_view kAscii = " !\"#$%&'()*+,-./0123456789:;<=>?@ABCDEFGHIJKLMNOPQRSTUVWXYZ"
                                                   "[\\]^_`abcdefghijklmnopqrstuvwxyz{|}~";
        return get(id, static_cast<float>(font->size), 1.0f, kAscii);
    }
    if (m_failed.contains(id)) return builtIn();
    auto it = m_fonts.find(id);
    if (it == m_fonts.end()) {
        auto font = project::loadFont(m_files, m_assets, id);
        if (!font) {
            log::error("Font {}: {} (using the built-in font)", id.toString(), font.error().message);
            m_failed.insert(id);
            return builtIn();
        }
        it = m_fonts.emplace(id, std::make_unique<project::FontData>(std::move(font.value()))).first;
    }
    return {it->second.get(), m_textures.get(it->second->texture)};
}

// --- layout ------------------------------------------------------------------------------

Vec2 anchorFactor(std::string_view anchor) {
    Vec2 f{0.0f, 0.0f};
    if (anchor == "center") return {0.5f, 0.5f};
    if (anchor.starts_with("bottom")) {
        f.y = 1.0f;
    } else if (!anchor.starts_with("top")) {
        f.y = 0.5f; // "left", "right"
    }
    if (anchor.ends_with("right")) {
        f.x = 1.0f;
    } else if (!anchor.ends_with("left")) {
        f.x = 0.5f; // "top", "bottom"
    }
    return f;
}

float alignFactor(std::string_view align) {
    if (align == "center") return 0.5f;
    if (align == "right") return 1.0f;
    return 0.0f;
}

namespace {

struct Letter {
    const project::Glyph* glyph; // nullptr: nothing to draw, advance only
    float advance;
    bool space;
};

struct Line {
    std::vector<Letter> letters;
    float width = 0.0f; // without trailing spaces
};

float trimmedWidth(const std::vector<Letter>& letters) {
    float width = 0.0f;
    float pending = 0.0f; // spaces not yet followed by a letter
    for (const Letter& l : letters) {
        if (l.space) {
            pending += l.advance;
        } else {
            width += pending + l.advance;
            pending = 0.0f;
        }
    }
    return width;
}

} // namespace

namespace {

// Text that needs more than one letter after another: right to left, or an
// outline font's rules. Lines break between clusters (characters shaped
// together), then each line is put in the order it is shown.
TextLayout layoutShaped(const project::FontData& font, std::string_view text, const TextLayoutOptions& options) {
    const float k = 1.0f / static_cast<float>(std::max(font.detail, 1));
    struct Piece {
        const project::Glyph* glyph; // nullptr: room only
        float dx;
        float dy;
        float advance;
    };
    struct Unit {
        float width = 0.0f;
        bool space = false;
        bool tab = false;
        std::uint8_t level = 0;
        std::uint32_t first = 0;
        std::uint32_t count = 0;
    };
    struct ShapedLine {
        std::vector<Unit> units;
        int level = 0;
        float width = 0.0f;
    };
    std::vector<Piece> pieces;
    std::vector<ShapedLine> lines;
    const float wrap = options.wrapWidth > 0.0f ? options.wrapWidth : 0.0f;
    const project::Glyph* question = font.find(U'?');
    const project::Glyph* spaceGlyph = font.find(U' ');
    const float spaceAdvance = (spaceGlyph != nullptr ? spaceGlyph->advance : static_cast<float>(font.size) * 0.5f) * k;
    for (const std::u32string& paragraph : textParagraphs(text)) {
        std::vector<Unit> units;
        int level = 0;
        if (font.outline != nullptr) {
            const project::OutlineFont& outline = *font.outline;
            const bool pixelArt = !outline.smooth;
            const float s = font.unitScale;
            const auto shaped = text::shapeParagraph(outline, paragraph, options.direction);
            level = shaped->level;
            for (const text::ShapedCluster& c : shaped->clusters) {
                Unit u{0.0f, c.space, c.tab, c.level, static_cast<std::uint32_t>(pieces.size()), c.glyphCount};
                for (std::uint32_t g = c.firstGlyph; g < c.firstGlyph + c.glyphCount; ++g) {
                    const text::ShapedGlyph& sg = shaped->glyphs[g];
                    const float own = static_cast<float>(outline.glyphs[sg.glyph].advance);
                    // Pixel art: each letter's advance and each rule's move on whole pixels.
                    const float advance =
                        pixelArt ? std::round(own * s) + std::round((static_cast<float>(sg.advance) - own) * s)
                                 : static_cast<float>(sg.advance) * s;
                    float dx = static_cast<float>(sg.x) * s;
                    float dy = -static_cast<float>(sg.y) * s;
                    if (pixelArt) {
                        dx = std::round(dx);
                        dy = std::round(dy);
                    }
                    pieces.push_back({sg.hidden ? nullptr : font.find(sg.glyph), dx * k, dy * k, advance * k});
                    u.width += advance * k;
                }
                units.push_back(u);
            }
        } else {
            // A bitmap font: one letter a character, in the order it is read,
            // mirrored where it reads right to left ("(" shows as ")").
            const text::BidiParagraph bidi = text::resolveBidi(paragraph, options.direction);
            level = bidi.level;
            for (std::size_t i = 0; i < paragraph.size(); ++i) {
                const char32_t c = paragraph[i];
                Unit u{0.0f,
                       c == U' ' || c == U'\t',
                       c == U'\t',
                       bidi.levels[i],
                       static_cast<std::uint32_t>(pieces.size()),
                       1};
                if (u.space) {
                    pieces.push_back({nullptr, 0.0f, 0.0f, c == U'\t' ? spaceAdvance * 4.0f : spaceAdvance});
                } else {
                    if (text::drawsNothing(c)) continue;
                    const project::Glyph* g = nullptr;
                    if ((bidi.levels[i] & 1) != 0) {
                        if (const char32_t m = text::mirror(c); m != 0) g = font.find(m);
                    }
                    if (g == nullptr) g = font.find(c);
                    if (g == nullptr) g = question;
                    if (g == nullptr) continue;
                    pieces.push_back({g, 0.0f, 0.0f, g->advance * k});
                }
                u.width = pieces.back().advance;
                units.push_back(u);
            }
        }
        // Lines, breaking at the last space (a word longer than the line breaks where it is).
        lines.push_back({{}, level, 0.0f});
        std::size_t breakAt = 0; // units before the last space + 1 (0: none)
        float width = 0.0f;
        for (const Unit& u : units) {
            ShapedLine* line = &lines.back();
            if (wrap > 0.0f && !u.space && width + u.width > wrap && !line->units.empty()) {
                std::vector<Unit> carried;
                if (breakAt > 0) {
                    carried.assign(line->units.begin() + static_cast<std::ptrdiff_t>(breakAt), line->units.end());
                    line->units.resize(breakAt - 1); // drop the space
                }
                while (!carried.empty() && carried.front().space)
                    carried.erase(carried.begin());
                lines.push_back({std::move(carried), level, 0.0f});
                line = &lines.back();
                breakAt = 0;
                width = 0.0f;
                for (const Unit& c : line->units)
                    width += c.width;
            }
            line->units.push_back(u);
            width += u.width;
            if (u.space) breakAt = line->units.size();
        }
    }

    TextLayout layout;
    layout.lines = static_cast<int>(lines.size());
    float widest = 0.0f;
    for (ShapedLine& line : lines) {
        // Spaces at the end of a line take no room.
        while (!line.units.empty() && line.units.back().space)
            line.units.pop_back();
        // Rule L1: tabs, and spaces before them, keep the paragraph's direction.
        bool beforeTab = false;
        for (std::size_t i = line.units.size(); i > 0; --i) {
            Unit& u = line.units[i - 1];
            if (u.tab) beforeTab = true;
            if (beforeTab && u.space) {
                u.level = static_cast<std::uint8_t>(line.level);
            } else {
                beforeTab = false;
            }
        }
        line.width = 0.0f;
        for (const Unit& u : line.units)
            line.width += u.width;
        widest = std::max(widest, line.width);
    }
    const float pad = std::max(options.padding, 0.0f);
    const float lineHeight = static_cast<float>(font.lineHeight) * k;
    const float step = lineHeight + options.lineSpacing;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const ShapedLine& line = lines[i];
        std::vector<std::uint8_t> levels(line.units.size());
        for (std::size_t u = 0; u < line.units.size(); ++u)
            levels[u] = line.units[u].level;
        float x = pad + (widest - line.width) * std::clamp(options.align, 0.0f, 1.0f);
        const float y = pad + static_cast<float>(i) * step;
        for (int index : text::visualOrder(levels)) {
            const Unit& u = line.units[static_cast<std::size_t>(index)];
            for (std::uint32_t p = u.first; p < u.first + u.count; ++p) {
                const Piece& piece = pieces[p];
                const project::Glyph* g = piece.glyph;
                if (g != nullptr && g->source.w > 0.0f && g->source.h > 0.0f) {
                    layout.glyphs.push_back({g->source,
                                             {x + piece.dx + g->offset.x * k, y + piece.dy + g->offset.y * k,
                                              g->source.w * k, g->source.h * k}});
                }
                x += piece.advance;
            }
        }
    }
    const float textHeight =
        lineHeight * static_cast<float>(lines.size()) + options.lineSpacing * static_cast<float>(lines.size() - 1);
    layout.size = {std::round(widest + 2.0f * pad), std::round(std::max(textHeight, 0.0f) + 2.0f * pad)};
    return layout;
}

// Whether a bitmap font's text needs the right-to-left order.
bool needsOrder(std::string_view text, text::Direction direction) {
    if (direction == text::Direction::RightToLeft) return true;
    if (std::none_of(text.begin(), text.end(), [](char c) { return static_cast<unsigned char>(c) >= 0xC0; })) {
        return false;
    }
    for (const std::u32string& p : textParagraphs(text)) {
        if (text::needsBidi(p)) return true;
    }
    return false;
}

} // namespace

text::Direction directionOf(std::string_view name) {
    if (name == "ltr") return text::Direction::LeftToRight;
    if (name == "rtl") return text::Direction::RightToLeft;
    return text::Direction::Auto;
}

TextLayout layoutText(const project::FontData& font, std::string_view text, const TextLayoutOptions& options) {
    if (font.outline != nullptr || needsOrder(text, options.direction)) return layoutShaped(font, text, options);
    const project::Glyph* question = font.find(U'?');
    const project::Glyph* spaceGlyph = font.find(U' ');
    // A font made with more detail has that many texture pixels per font
    // pixel (docs/high-resolution.md#detail): its sizes are divided down here,
    // so the layout is in font pixels whatever the detail.
    const float k = 1.0f / static_cast<float>(std::max(font.detail, 1));
    const float spaceAdvance = (spaceGlyph != nullptr ? spaceGlyph->advance : static_cast<float>(font.size) * 0.5f) * k;

    std::vector<Line> lines(1);
    std::size_t breakAt = 0; // in the current line: letters before the last space + 1 (0: none)
    float width = 0.0f;      // of the current line, with spaces
    const float wrap = options.wrapWidth > 0.0f ? options.wrapWidth : 0.0f;
    std::size_t pos = 0;
    while (pos < text.size()) {
        const char32_t c = utf8::next(text, pos);
        if (c == U'\r') continue;
        if (c == U'\n') {
            lines.emplace_back();
            breakAt = 0;
            width = 0.0f;
            continue;
        }
        Letter letter{nullptr, 0.0f, false};
        if (c == U' ' || c == U'\t') {
            letter = {nullptr, c == U'\t' ? spaceAdvance * 4.0f : spaceAdvance, true};
        } else if (c < 0x20 || (c >= 0x7F && c < 0xA0)) {
            continue; // control characters
        } else {
            const project::Glyph* g = font.find(c);
            if (g == nullptr) g = question;
            if (g == nullptr) continue;
            letter = {g, g->advance * k, false};
        }
        Line* line = &lines.back();
        if (wrap > 0.0f && !letter.space && width + letter.advance > wrap && !line->letters.empty()) {
            // Break at the last space; a word longer than the line breaks where it is.
            std::vector<Letter> carried;
            if (breakAt > 0) {
                carried.assign(line->letters.begin() + static_cast<std::ptrdiff_t>(breakAt), line->letters.end());
                line->letters.resize(breakAt - 1); // drop the space
            }
            // Spaces right after the break do not start the next line.
            while (!carried.empty() && carried.front().space) carried.erase(carried.begin());
            lines.emplace_back();
            line = &lines.back();
            line->letters = std::move(carried);
            breakAt = 0;
            width = 0.0f;
            for (const Letter& l : line->letters) width += l.advance;
        }
        line->letters.push_back(letter);
        width += letter.advance;
        if (letter.space) breakAt = line->letters.size();
    }

    TextLayout layout;
    layout.lines = static_cast<int>(lines.size());
    float widest = 0.0f;
    for (Line& line : lines) {
        line.width = trimmedWidth(line.letters);
        widest = std::max(widest, line.width);
    }
    const float pad = std::max(options.padding, 0.0f);
    const float lineHeight = static_cast<float>(font.lineHeight) * k;
    const float step = lineHeight + options.lineSpacing;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        float x = pad + (widest - lines[i].width) * std::clamp(options.align, 0.0f, 1.0f);
        const float y = pad + static_cast<float>(i) * step;
        for (const Letter& l : lines[i].letters) {
            if (l.glyph != nullptr && l.glyph->source.w > 0.0f && l.glyph->source.h > 0.0f) {
                layout.glyphs.push_back({l.glyph->source,
                                         {x + l.glyph->offset.x * k, y + l.glyph->offset.y * k, l.glyph->source.w * k,
                                          l.glyph->source.h * k}});
            }
            x += l.advance;
        }
    }
    const float textHeight =
        lineHeight * static_cast<float>(lines.size()) + options.lineSpacing * static_cast<float>(lines.size() - 1);
    layout.size = {std::round(widest + 2.0f * pad), std::round(std::max(textHeight, 0.0f) + 2.0f * pad)};
    return layout;
}

TextLayout layoutText(const project::FontData& font, const scene::Text& text) {
    TextLayoutOptions options;
    const float scale = text.scale > 0.0f ? text.scale : 1.0f;
    options.wrapWidth = text.wrapWidth > 0.0f ? text.wrapWidth / scale : 0.0f;
    options.lineSpacing = text.lineSpacing;
    options.padding = text.background.a > 0 ? text.padding : 0.0f;
    options.align = alignFactor(text.align);
    options.direction = directionOf(text.direction);
    return layoutText(font, text.text, options);
}

void drawTextLayout(IRenderer2D& renderer, const LoadedFont& font, const TextLayout& layout, const scene::Text& text,
                    Vec2 topLeft, float pixelScale, float snap) {
    const Vec2 origin{std::round(topLeft.x * snap) / snap, std::round(topLeft.y * snap) / snap};
    if (text.background.a > 0) {
        renderer.fillRect({origin.x, origin.y, layout.size.x * pixelScale, layout.size.y * pixelScale}, text.background);
    }
    const auto place = [&](const PlacedGlyph& g, float offset) {
        return Rect{origin.x + (g.dest.x + offset) * pixelScale, origin.y + (g.dest.y + offset) * pixelScale,
                    g.dest.w * pixelScale, g.dest.h * pixelScale};
    };
    if (text.shadow.a > 0) {
        for (const PlacedGlyph& g : layout.glyphs) {
            SpriteDraw d;
            d.texture = font.texture;
            d.source = g.source;
            d.dest = place(g, 1.0f);
            d.tint = text.shadow;
            renderer.drawSprite(d);
        }
    }
    for (const PlacedGlyph& g : layout.glyphs) {
        SpriteDraw d;
        d.texture = font.texture;
        d.source = g.source;
        d.dest = place(g, 0.0f);
        d.tint = text.color;
        renderer.drawSprite(d);
    }
}

} // namespace px::render
