#include "px/render/Text.hpp"

#include "BuiltInFontFiles.hpp"

#include "px/core/Log.hpp"
#include "px/core/Utf8.hpp"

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

LoadedFont FontCache::get(assets::AssetId id, float size, float screenPixels, std::string_view text) {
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
    const bool changed = a.atlas->add(text);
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

TextLayout layoutText(const project::FontData& font, std::string_view text, const TextLayoutOptions& options) {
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
    char32_t previous = 0; // the letter before, for kerning (0: none)
    while (pos < text.size()) {
        const char32_t c = utf8::next(text, pos);
        if (c == U'\r') continue;
        if (c == U'\n') {
            lines.emplace_back();
            breakAt = 0;
            width = 0.0f;
            previous = 0;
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
            // Kerning: the pair's own space, given to the letter before.
            if (previous != 0 && !lines.back().letters.empty() && !lines.back().letters.back().space) {
                const float kern = font.kern(previous, g->codepoint) * k;
                lines.back().letters.back().advance += kern;
                width += kern;
            }
        }
        previous = letter.space ? 0 : (letter.glyph != nullptr ? letter.glyph->codepoint : 0);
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
