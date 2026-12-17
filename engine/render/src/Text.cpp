#include "px/render/Text.hpp"

#include "BuiltInFontFiles.hpp"

#include "px/core/Log.hpp"
#include "px/core/Utf8.hpp"
#include "px/text/LineBreak.hpp"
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
        for (const auto& [t, scene] : a.outgrown)
            m_renderer.destroyTexture(t);
    }
    m_atlases.clear();
    m_outlines.clear();
    m_fonts.clear();
    m_failed.clear();
    m_builtInData.reset();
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
    // A copy of its own: fallback fonts are set on it (FontData::fallbacks).
    if (!m_builtInData) {
        m_builtInData = std::make_unique<project::FontData>(builtInFontData());
        m_builtInData->serial = project::newOutlineFontSerial();
    }
    m_builtInData->fallbacks.clear(); // get(id, size, ...) sets them for a text
    return {m_builtInData.get(), m_builtInTexture};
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
    // Fallback fonts' letters are set again for each text (an atlas they name may go below).
    for (auto& [key, a] : m_atlases)
        if (a.atlas) a.atlas->setFallbacks({});
    for (auto& [key, f] : m_fonts)
        f->fallbacks.clear();
    if (m_builtInData) m_builtInData->fallbacks.clear();
    for (auto& [key, a] : m_atlases) {
        std::erase_if(a.outgrown, [&](const std::pair<TextureHandle, std::uint64_t>& o) {
            if (o.second + 1 >= m_scene) return false;
            m_renderer.destroyTexture(o.first);
            return true;
        });
    }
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
            for (const auto& [t, scene] : a.outgrown)
                m_renderer.destroyTexture(t);
            it = m_atlases.erase(it);
        } else {
            ++it;
        }
    }
}

bool FontCache::isOutline(assets::AssetId id) { return outline(id) != nullptr; }

TextIcon FontCache::icon(const text::IconRef& ref, const project::TilesetLibrary* tilesets) {
    const assets::AssetEntry* entry = m_assets.findByName(ref.name);
    if (entry == nullptr) {
        if (const auto id = assets::AssetId::parse(ref.name)) entry = m_assets.find(*id);
    }
    const auto missing = [&](std::string_view why) {
        if (m_reportedIcons.insert(ref.name).second) {
            log::warn("Rich text: the icon '{}' is drawn as a checkerboard: {}", ref.name, why);
        }
        TextIcon icon;
        icon.texture = m_textures.missingTexture();
        return icon;
    };
    if (entry == nullptr) return missing("the game has no picture or tileset of that name");
    TextIcon icon;
    if (entry->type == assets::AssetType::Tileset) {
        const project::TilesetLibrary::Entry* set = tilesets != nullptr ? tilesets->find(entry->id) : nullptr;
        if (set == nullptr) return missing("its tileset could not be read");
        const project::Tileset& tileset = set->tileset;
        const TileSheet sheet = m_textures.tiles(tileset.texture, tileset.tileSize);
        if (sheet.missing || sheet.texture == kNoTexture) return missing("its tileset's picture could not be read");
        int columns = sheet.columns;
        if (columns <= 0 && sheet.cell.x > 0.0f) {
            columns = static_cast<int>(static_cast<float>(m_textures.textureSize(sheet.texture).x) / sheet.cell.x);
        }
        const Rect source = sheet.source(std::max(ref.tile, 0), columns);
        if (columns <= 0 || source.w <= 0.0f || source.h <= 0.0f) {
            return missing(std::format("its tileset has no tile {}", std::max(ref.tile, 0)));
        }
        if (const Vec2i size = m_textures.textureSize(sheet.texture);
            sheet.rows <= 0 && source.bottom() > static_cast<float>(size.y)) {
            return missing(std::format("its tileset has no tile {}", std::max(ref.tile, 0)));
        }
        icon.texture = sheet.texture;
        icon.source = source;
        icon.size = tileset.tileSize;
        return icon;
    }
    if (entry->type != assets::AssetType::Texture) return missing("it is not a picture or a tileset");
    icon.texture = m_textures.get(entry->id);
    if (m_textures.isMissing(icon.texture)) return icon; // the texture cache reports it
    const Vec2i size = m_textures.textureSize(icon.texture);
    Rect source{0.0f, 0.0f, static_cast<float>(size.x), static_cast<float>(size.y)};
    if (ref.rect.w > 0.0f && ref.rect.h > 0.0f) {
        if (ref.rect.right() > source.w || ref.rect.bottom() > source.h) {
            return missing(std::format("its part {},{},{},{} is outside the {}x{} picture", ref.rect.x, ref.rect.y,
                                       ref.rect.w, ref.rect.h, size.x, size.y));
        }
        source = ref.rect;
    }
    const float detail = static_cast<float>(std::max(m_assets.detailOf(entry->id), 1));
    icon.source = source;
    icon.size = {source.w / detail, source.h / detail};
    return icon;
}

void FontCache::noteTextMotion() {
    if (m_motionLogged) return;
    m_motionLogged = true;
    log::info("Text effects: letters that wave, shake or type out, moved where they are drawn (the text is laid out "
              "whole first; moving texts are drawn every frame)");
}

void FontCache::setFallbacks(std::vector<assets::AssetId> fonts) {
    // Nil ids and a font listed twice are dropped; at most 8 others.
    m_fallbackIds.clear();
    for (const assets::AssetId& f : fonts) {
        if (f.isNil() || std::find(m_fallbackIds.begin(), m_fallbackIds.end(), f) != m_fallbackIds.end()) continue;
        if (m_fallbackIds.size() < text::kMaxFaces - 1) m_fallbackIds.push_back(f);
    }
}

FontCache::Atlas& FontCache::atlasFor(assets::AssetId id, const project::OutlineFont& font, int pixels, int detail) {
    Atlas& a = m_atlases[{id, pixels, detail}];
    if (a.atlas && a.lastScene != m_scene) a.atlas->newScene();
    a.lastScene = m_scene;
    if (!a.atlas) {
        a.atlas = std::make_unique<OutlineAtlas>(font, pixels, detail);
        // Once a run (the phone checks read it), then quietly for each new size.
        const std::string line = std::format("Outline fonts: letters drawn by the engine, {} at {} pixels ({} picture "
                                             "pixels a game pixel, {})",
                                             m_assets.find(id) != nullptr ? m_assets.find(id)->name : id.toString(),
                                             pixels, detail, font.smooth ? "smooth" : "pixel art");
        if (!m_outlineLogged) {
            log::info("{}", line);
            m_outlineLogged = true;
        } else {
            log::debug("{}", line);
        }
    }
    return a;
}

void FontCache::refresh(Atlas& a, const project::OutlineFont& font, bool changed) {
    if (a.texture == kNoTexture || a.atlas->grew()) {
        if (a.texture != kNoTexture) a.outgrown.emplace_back(a.texture, m_scene);
        a.texture = m_renderer.createTexture(a.atlas->image(), font.smooth ? assets::TextureFilter::Linear
                                                                           : assets::TextureFilter::Nearest);
    } else if (changed) {
        // New letters go where nothing was: what was drawn before still finds its own.
        m_renderer.updateTexture(a.texture, a.atlas->image());
    }
}

LoadedFont FontCache::get(assets::AssetId id, float size, float screenPixels, std::string_view text,
                          text::Direction direction) {
    return get(id, size, screenPixels, text::plainRichText(text), direction);
}

LoadedFont FontCache::get(assets::AssetId id, float size, float screenPixels, const text::RichText& rich,
                          text::Direction direction) {
    const project::OutlineFont* font = outline(id);
    // Smooth letters are drawn at the screen's own pixels (whole steps up, so
    // they are never enlarged); pixel-art letters at the game's.
    const auto detailOf = [&](const project::OutlineFont& f) {
        return f.smooth ? std::clamp(static_cast<int>(std::ceil(std::max(screenPixels, 1.0f) - 0.01f)), 1, 8) : 1;
    };
    // The fallback fonts this text may need: only when it has characters its own font lacks.
    std::array<const project::OutlineFont*, text::kMaxFaces> faces{};
    std::array<assets::AssetId, text::kMaxFaces> faceIds{};
    std::size_t faceCount = 1;
    LoadedFont bitmap;
    if (font == nullptr) {
        bitmap = get(id);
        if (m_fallbackIds.empty() || bitmap.data == nullptr) return bitmap;
    }
    if (!m_fallbackIds.empty()) {
        bool lacks = false;
        for (const text::RichParagraph& para : rich.paragraphs) {
            for (std::size_t i = 0; i < para.text.size() && !lacks; ++i) {
                const char32_t c = para.text[i];
                if (c < 0x80 && c != U'?') {
                    if (c >= 0x21 && c < 0x7F &&
                        (font != nullptr ? font->glyphOf(c) < 0 : bitmap.data->find(c) == nullptr))
                        lacks = true;
                    continue;
                }
                if (text::drawsNothing(c) || text::isMark(c)) continue;
                if (c == text::kIconCharacter && i < para.styles.size() && para.styles[i] < rich.styles.size() &&
                    rich.styles[para.styles[i]].icon >= 0)
                    continue; // a picture
                lacks = font != nullptr ? font->glyphOf(c) < 0 : bitmap.data->find(c) == nullptr;
            }
            if (lacks) break;
        }
        if (lacks) {
            for (assets::AssetId f : m_fallbackIds) {
                if (f == id || faceCount >= text::kMaxFaces) continue;
                const project::OutlineFont* fb = outline(f);
                if (fb == nullptr) continue;
                faces[faceCount] = fb;
                faceIds[faceCount] = f;
                ++faceCount;
            }
        }
    }
    // The text's own font: its atlas (outline) or its picture (bitmap).
    const project::FontData* data = nullptr;
    Atlas* own = nullptr;
    int pixels = 0;
    if (font != nullptr) {
        pixels =
            size > 0.0f ? std::clamp(static_cast<int>(std::lround(size)), 1, project::kMaxOutlineSize) : font->size;
        own = &atlasFor(id, *font, pixels, detailOf(*font));
        data = &own->atlas->data();
        faces[0] = font;
    } else {
        data = bitmap.data;
        // A bitmap font's fallbacks are drawn as large as its letters.
        pixels = std::clamp(data->size / std::max(data->detail, 1), 1, project::kMaxOutlineSize);
    }
    std::vector<const project::FontData*> fallbackData;
    std::array<Atlas*, text::kMaxFaces> atlases{};
    atlases[0] = own;
    for (std::size_t f = 1; f < faceCount; ++f) {
        atlases[f] = &atlasFor(faceIds[f], *faces[f], pixels, detailOf(*faces[f]));
        fallbackData.push_back(&atlases[f]->atlas->data());
    }
    // Set on the font's data for this text's layout (layoutText reads them).
    if (own != nullptr) {
        own->atlas->setFallbacks(std::move(fallbackData));
    } else if (data == m_builtInData.get()) {
        m_builtInData->fallbacks = std::move(fallbackData);
    } else if (auto it = m_fonts.find(id); it != m_fonts.end() && it->second.get() == data) {
        it->second->fallbacks = std::move(fallbackData);
    } else {
        faceCount = 1; // a font that cannot take them
    }
    // Shape each paragraph with the fonts, and draw the letters each needs.
    std::array<bool, text::kMaxFaces> changed{};
    std::array<bool, text::kMaxFaces> grew{};
    const text::Faces shapeFaces{std::span(faces.data(), faceCount), font == nullptr ? data : nullptr};
    std::vector<std::uint32_t> styles; // bold and slanted letters (rich text), for each glyph
    for (const text::RichParagraph& para : rich.paragraphs) {
        if (para.text.empty()) continue;
        const auto shaped = text::shapeParagraph(shapeFaces, para.text, direction);
        styles.clear();
        if (!rich.plain()) {
            styles.resize(shaped->glyphs.size(), 0);
            for (std::size_t g = 0; g < shaped->glyphs.size(); ++g) {
                const std::uint32_t c = shaped->glyphs[g].cluster;
                const std::uint16_t s = c < para.styles.size() ? para.styles[c] : 0;
                if (s >= rich.styles.size()) continue;
                styles[g] = (rich.styles[s].bold ? kStyleBold : 0u) | (rich.styles[s].italic ? kStyleItalic : 0u);
            }
        }
        for (std::size_t f = 0; f < faceCount; ++f) {
            if (atlases[f] == nullptr) continue;
            changed[f] =
                atlases[f]->atlas->addGlyphs(shaped->glyphs, static_cast<std::uint8_t>(f), styles) || changed[f];
            grew[f] = grew[f] || atlases[f]->atlas->grew();
        }
    }
    if (!rich.plain() && !m_richLogged) {
        log::info("Rich text: words in colours, bold, slanted, underlined or struck through, and pictures, inside "
                  "texts (bold and slanted letters of smooth fonts drawn by the engine)");
        m_richLogged = true;
    }
    if (faceCount > 1 && !m_fallbackLogged) {
        log::info("Fallback fonts: letters the text's font lacks drawn from {} other font{}", faceCount - 1,
                  faceCount == 2 ? "" : "s");
        m_fallbackLogged = true;
    }
    LoadedFont out = bitmap;
    for (std::size_t f = 0; f < faceCount; ++f) {
        Atlas* a = atlases[f];
        if (a == nullptr) continue;
        if (grew[f] && !a->atlas->grew()) {
            // It grew for an earlier paragraph: a new texture all the same.
            if (a->texture != kNoTexture) a->outgrown.emplace_back(a->texture, m_scene);
            a->texture = kNoTexture;
        }
        refresh(*a, *faces[f], changed[f]);
        if (f == 0) {
            out.data = data;
            out.texture = a->texture;
        } else {
            out.fallbacks[f - 1] = a->texture;
        }
    }
    if (out.texture == kNoTexture) return get({});
    return out;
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
        it->second->serial = project::newOutlineFontSerial();
    }
    it->second->fallbacks.clear(); // get(id, size, ...) sets them for a text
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
    std::uint32_t order = 0; // in reading order (typing out)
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

// How many picture pixels a bold letter of a bitmap or pixel-art font is
// drawn again to the right of itself (rich text's [b]): one for small
// letters, more for big ones.
int boldSmear(const project::FontData& f) {
    return std::max(1, static_cast<int>(std::lround(static_cast<double>(f.size) / 16.0)));
}

// Bold and slanted letters of bitmap and pixel-art fonts are made where they
// are drawn (smooth outline fonts have letters drawn that way: kStyleBold).
constexpr std::uint8_t kSmearBold = 1;  // drawn again, a picture pixel further right each time
constexpr std::uint8_t kBandItalic = 2; // rows moved right by a picture pixel every 4 rows up

// Text that needs more than one letter after another: right to left, an
// outline font's rules, or rich text. Lines break between clusters
// (characters shaped together), then each line is put in the order it is shown.
TextLayout layoutShaped(const project::FontData& font, const text::RichText& rich, const TextLayoutOptions& options) {
    const float k = 1.0f / static_cast<float>(std::max(font.detail, 1));
    struct Piece {
        const project::Glyph* glyph; // nullptr: room only
        float dx;
        float dy;
        float advance;
        float k = 1.0f;          // font pixels per picture pixel of its font
        std::uint8_t face = 0;   // 0: the text's own font; else a fallback font (FontData::fallbacks)
        std::uint16_t style = 0; // its look (rich.styles)
        std::uint16_t icon = 0;  // a picture (icons[icon - 1]) instead of a letter
        std::uint8_t drawn = 0;  // kSmearBold, kBandItalic
        std::uint8_t smear = 0;  // picture pixels a bold letter is drawn again to its right
    };
    struct Unit {
        float width = 0.0f;
        bool space = false;
        bool tab = false;
        std::uint8_t level = 0;
        std::uint32_t first = 0;
        std::uint32_t count = 0;
        bool breakBefore = false; // a line may end before it (docs/text.md#where-lines-break)
        bool mandatory = false;   // a line ends before it (after a line separator)
        std::uint16_t style = 0;  // the look of its first character
        std::uint32_t order = 0;  // its first character's place in reading order (typing out)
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
    const float lineHeight = static_cast<float>(font.lineHeight) * k;
    const float ascent = static_cast<float>(font.ascent) * k;
    const std::size_t styleCount = rich.styles.size();
    const auto styleOf = [&](std::uint16_t s) -> const text::TextStyle& { return rich.styles[s < styleCount ? s : 0]; };
    // The pictures inside the text, found in the game and sized.
    std::vector<TextIcon> icons;
    icons.reserve(rich.icons.size());
    for (const text::IconRef& ref : rich.icons) {
        TextIcon icon = options.icon ? options.icon(ref) : TextIcon{};
        if (!(icon.size.x > 0.0f && icon.size.y > 0.0f)) {
            const float side = std::max(1.0f, std::round(ascent));
            icon.size = {side, side};
        }
        if (ref.size > 0.0f) icon.size = {icon.size.x * ref.size / icon.size.y, ref.size};
        icons.push_back(icon);
    }
    const auto iconOf = [&](std::uint16_t style) -> int {
        const int i = styleOf(style).icon;
        return i >= 0 && static_cast<std::size_t>(i) < icons.size() ? i : -1;
    };
    const auto addIcon = [&](Unit& u, int icon) {
        u.width = icons[static_cast<std::size_t>(icon)].size.x;
        u.count = 1;
        pieces.push_back({nullptr, 0.0f, 0.0f, u.width, k, 0, u.style, static_cast<std::uint16_t>(icon + 1)});
    };
    // Waves and shakes (docs/text.md#text-effects): one TextEffect for each
    // look that moves, sized from the font's letters.
    const float em = static_cast<float>(font.size) * k;
    std::vector<TextEffect> effects;
    std::vector<std::uint16_t> effectOfStyle(styleCount, 0);
    for (std::size_t i = 0; i < styleCount; ++i) {
        const text::TextStyle& st = rich.styles[i];
        if (!st.wave && !st.shake) continue;
        TextEffect e;
        if (st.wave) {
            e.wave = st.waveHeight > 0.0f ? st.waveHeight : std::max(1.0f, em * 0.2f);
            e.waveSpeed = 1.5f * st.waveSpeed;
            e.wavelength = std::max(4.0f * em, 1.0f);
        }
        if (st.shake) {
            e.shake = st.shakeAmount > 0.0f ? st.shakeAmount : std::max(1.0f, em * 0.08f);
            e.shakeSpeed = 15.0f * st.shakeSpeed;
        }
        auto found = std::find(effects.begin(), effects.end(), e);
        if (found == effects.end()) found = effects.insert(effects.end(), e);
        effectOfStyle[i] = static_cast<std::uint16_t>(found - effects.begin() + 1);
    }
    const auto effectOf = [&](std::uint16_t style) -> std::uint16_t {
        return style < styleCount ? effectOfStyle[style] : 0;
    };
    std::uint32_t paragraphStart = 0; // the paragraph's first character in reading order
    for (const text::RichParagraph& para : rich.paragraphs) {
        const std::u32string& paragraph = para.text;
        const auto charStyle = [&](std::size_t i) -> std::uint16_t {
            return i < para.styles.size() ? para.styles[i] : 0;
        };
        std::vector<Unit> units;
        int level = 0;
        const std::vector<text::Break> breaks = text::lineBreaks(paragraph);
        const auto breakOf = [&](std::size_t i) { return i < breaks.size() ? breaks[i] : text::Break::None; };
        if (font.outline != nullptr || !font.fallbacks.empty()) {
            // The text's own font, then its fallback fonts (docs/text.md#fallback-fonts).
            std::array<const project::OutlineFont*, text::kMaxFaces> outlines{};
            std::array<const project::FontData*, text::kMaxFaces> datas{};
            const std::size_t faceCount = std::min(font.fallbacks.size() + 1, text::kMaxFaces);
            datas[0] = &font;
            outlines[0] = font.outline;
            for (std::size_t f = 1; f < faceCount; ++f) {
                datas[f] = font.fallbacks[f - 1];
                outlines[f] = datas[f] != nullptr ? datas[f]->outline : nullptr;
            }
            const text::Faces faces{std::span(outlines.data(), faceCount), font.outline == nullptr ? &font : nullptr};
            const auto shaped = text::shapeParagraph(faces, paragraph, options.direction);
            level = shaped->level;
            for (const text::ShapedCluster& c : shaped->clusters) {
                Unit u{0.0f, c.space, c.tab, c.level, static_cast<std::uint32_t>(pieces.size()), 0};
                u.breakBefore = breakOf(c.start) != text::Break::None;
                u.mandatory = breakOf(c.start) == text::Break::Mandatory;
                u.style = charStyle(c.start);
                u.order = paragraphStart + static_cast<std::uint32_t>(c.start);
                if (const int icon = iconOf(u.style); icon >= 0) {
                    addIcon(u, icon);
                    units.push_back(u);
                    continue;
                }
                for (std::uint32_t g = c.firstGlyph; g < c.firstGlyph + c.glyphCount; ++g) {
                    const text::ShapedGlyph& sg = shaped->glyphs[g];
                    const project::FontData* fd = sg.face < faceCount ? datas[sg.face] : nullptr;
                    if (fd == nullptr) continue;
                    const std::uint16_t styleIndex = charStyle(sg.cluster);
                    const text::TextStyle& st = styleOf(styleIndex);
                    const float kf = 1.0f / static_cast<float>(std::max(fd->detail, 1));
                    if (fd->outline == nullptr) {
                        // The text's own bitmap font: a letter a character, mirrored where
                        // it reads right to left ("(" shows as ")").
                        const char32_t ch = paragraph[sg.cluster];
                        const std::uint8_t smear = st.bold ? static_cast<std::uint8_t>(boldSmear(*fd)) : 0;
                        const float extra = static_cast<float>(smear) * k;
                        if (ch == U' ' || ch == U'\t') {
                            pieces.push_back({nullptr, 0.0f, 0.0f,
                                              (ch == U'\t' ? spaceAdvance * 4.0f : spaceAdvance) + extra, k, 0,
                                              styleIndex});
                        } else {
                            if (text::drawsNothing(ch)) continue;
                            const project::Glyph* bg = nullptr;
                            if ((c.level & 1) != 0) {
                                if (const char32_t m = text::mirror(ch); m != 0) bg = font.find(m);
                            }
                            if (bg == nullptr) bg = font.find(ch);
                            if (bg == nullptr) bg = question;
                            if (bg == nullptr) continue;
                            pieces.push_back(
                                {bg, 0.0f, 0.0f, bg->advance * k + extra, k, 0, styleIndex, 0,
                                 static_cast<std::uint8_t>((st.bold ? kSmearBold : 0) | (st.italic ? kBandItalic : 0)),
                                 smear});
                        }
                        u.width += pieces.back().advance;
                        ++u.count;
                        continue;
                    }
                    const project::OutlineFont& outline = *fd->outline;
                    const bool pixelArt = !outline.smooth;
                    const float s = fd->unitScale;
                    const float own =
                        sg.glyph < outline.glyphs.size() ? static_cast<float>(outline.glyphs[sg.glyph].advance) : 0.0f;
                    // Pixel art: each letter's advance and each rule's move on whole pixels.
                    float advance = pixelArt
                                        ? std::round(own * s) + std::round((static_cast<float>(sg.advance) - own) * s)
                                        : static_cast<float>(sg.advance) * s;
                    float dx = static_cast<float>(sg.x) * s;
                    float dy = -static_cast<float>(sg.y) * s;
                    if (pixelArt) {
                        dx = std::round(dx);
                        dy = std::round(dy);
                    }
                    // Bold and slanted (rich text): a smooth font's own letters drawn
                    // that way, if the font cache drew them; else made where drawn.
                    const project::Glyph* glyph = nullptr;
                    std::uint8_t drawn = 0;
                    std::uint8_t smear = 0;
                    if (st.bold || st.italic) {
                        if (!pixelArt && !sg.hidden) {
                            glyph = fd->find(sg.glyph | (st.bold ? kStyleBold : 0u) | (st.italic ? kStyleItalic : 0u));
                        }
                        if (glyph != nullptr || (!pixelArt && sg.hidden)) {
                            if (st.bold) advance += static_cast<float>(boldStrength(outline)) * s;
                        } else {
                            drawn =
                                static_cast<std::uint8_t>((st.bold ? kSmearBold : 0) | (st.italic ? kBandItalic : 0));
                            smear = st.bold ? static_cast<std::uint8_t>(boldSmear(*fd)) : 0;
                            advance += static_cast<float>(smear);
                        }
                    }
                    if (glyph == nullptr && !sg.hidden) glyph = fd->find(sg.glyph);
                    // A fallback font's letters sit on the text's own baseline.
                    const float baseline =
                        sg.face == 0 ? 0.0f : static_cast<float>(font.ascent) * k - static_cast<float>(fd->ascent) * kf;
                    pieces.push_back({sg.hidden ? nullptr : glyph, dx * kf, dy * kf + baseline, advance * kf, kf,
                                      sg.face, styleIndex, 0, drawn, smear});
                    u.width += advance * kf;
                    ++u.count;
                }
                if (u.count == 0 && !c.space && font.outline == nullptr) continue; // as a bitmap font always did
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
                u.breakBefore = breakOf(i) != text::Break::None;
                u.mandatory = breakOf(i) == text::Break::Mandatory;
                u.style = charStyle(i);
                u.order = paragraphStart + static_cast<std::uint32_t>(i);
                if (const int icon = iconOf(u.style); icon >= 0) {
                    addIcon(u, icon);
                    units.push_back(u);
                    continue;
                }
                const text::TextStyle& st = styleOf(u.style);
                const std::uint8_t smear = st.bold ? static_cast<std::uint8_t>(boldSmear(font)) : 0;
                const float extra = static_cast<float>(smear) * k;
                if (u.space) {
                    pieces.push_back({nullptr, 0.0f, 0.0f, (c == U'\t' ? spaceAdvance * 4.0f : spaceAdvance) + extra, k,
                                      0, u.style});
                } else {
                    if (text::drawsNothing(c)) continue;
                    const project::Glyph* g = nullptr;
                    if ((bidi.levels[i] & 1) != 0) {
                        if (const char32_t m = text::mirror(c); m != 0) g = font.find(m);
                    }
                    if (g == nullptr) g = font.find(c);
                    if (g == nullptr) g = question;
                    if (g == nullptr) continue;
                    pieces.push_back(
                        {g, 0.0f, 0.0f, g->advance * k + extra, k, 0, u.style, 0,
                         static_cast<std::uint8_t>((st.bold ? kSmearBold : 0) | (st.italic ? kBandItalic : 0)), smear});
                }
                u.width = pieces.back().advance;
                units.push_back(u);
            }
        }
        // Lines, breaking at the last place Unicode's rules allow (after a
        // space, after a hyphen, between Chinese or Japanese characters); a
        // word longer than the line breaks where it is.
        lines.push_back({{}, level, 0.0f});
        std::size_t breakAt = 0; // units before the last place a line may end (0: none)
        float width = 0.0f;
        for (const Unit& u : units) {
            ShapedLine* line = &lines.back();
            if (u.mandatory) {
                lines.push_back({{}, level, 0.0f});
                line = &lines.back();
                breakAt = 0;
                width = 0.0f;
            } else if (wrap > 0.0f && !u.space && width + u.width > wrap && !line->units.empty()) {
                const std::size_t at = u.breakBefore ? line->units.size() : breakAt;
                std::vector<Unit> carried;
                if (at > 0) {
                    carried.assign(line->units.begin() + static_cast<std::ptrdiff_t>(at), line->units.end());
                    line->units.resize(at); // its spaces at the end take no room (below)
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
            if (u.breakBefore && !line->units.empty()) breakAt = line->units.size();
            line->units.push_back(u);
            width += u.width;
        }
        paragraphStart += static_cast<std::uint32_t>(paragraph.size()) + 1; // its line break is one
    }

    TextLayout layout;
    layout.lines = static_cast<int>(lines.size());
    layout.icons = icons;
    layout.effects = std::move(effects);
    layout.effectStep = font.outline != nullptr && font.outline->smooth ? 0.0f : k;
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
    const float step = lineHeight + options.lineSpacing;
    // Icons sit with their middles at the middle of the letters (from the
    // line's top to the baseline); a taller one makes its line taller.
    const float iconMiddle = ascent * 0.5f;
    const auto iconTop = [&](const TextIcon& icon) { return std::floor(iconMiddle - icon.size.y * 0.5f + 0.5f); };
    // Lines under and through words: as thick as a 14th of the letters' size.
    const float thickness = std::max(1.0f, std::round(em / 14.0f));
    const float underlineGap = std::max(1.0f, std::round(em * 0.08f));
    // The line through words goes through the middle of the small letters:
    // the font's "x" (a fixed height would miss the middle of pixel fonts,
    // whose small letters are often as tall as capitals).
    float xHeight = em * 0.5f;
    if (font.outline != nullptr) {
        if (const project::OutlineGlyph* x = font.outline->find(U'x'); x != nullptr && !x->blank()) {
            xHeight = static_cast<float>(x->yMax) * font.unitScale * k;
        }
    } else if (const project::Glyph* x = font.find(U'x'); x != nullptr && x->source.h > 0.0f) {
        xHeight = (static_cast<float>(font.ascent) - x->offset.y) * k;
    }
    const float strikeHeight = std::round(xHeight * 0.5f + thickness * 0.5f);
    float extraSoFar = 0.0f; // how much taller than plain lines the lines so far are (icons)
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const ShapedLine& line = lines[i];
        std::vector<std::uint8_t> levels(line.units.size());
        float above = 0.0f;       // how far the line's icons reach above the letters' top
        float below = lineHeight; // and down from it
        for (std::size_t u = 0; u < line.units.size(); ++u) {
            levels[u] = line.units[u].level;
            const Unit& unit = line.units[u];
            for (std::uint32_t p = unit.first; p < unit.first + unit.count; ++p) {
                if (pieces[p].icon == 0) continue;
                const TextIcon& icon = icons[pieces[p].icon - 1u];
                above = std::min(above, iconTop(icon));
                below = std::max(below, iconTop(icon) + icon.size.y);
            }
        }
        const float extraAbove = std::ceil(-above);
        const float box = std::max(lineHeight, std::ceil(extraAbove + below));
        float x = pad + (widest - line.width) * std::clamp(options.align, 0.0f, 1.0f);
        const float y = pad + static_cast<float>(i) * step + extraSoFar;
        const float lettersTop = y + extraAbove;
        const float baselineY = lettersTop + ascent;
        extraSoFar += box - lineHeight;
        struct Span {
            float from;
            float to;
            std::uint16_t style;
            std::uint32_t order;
        };
        std::vector<Span> spans;
        for (int index : text::visualOrder(levels)) {
            const Unit& u = line.units[static_cast<std::size_t>(index)];
            const float unitStart = x;
            for (std::uint32_t p = u.first; p < u.first + u.count; ++p) {
                const Piece& piece = pieces[p];
                const text::TextStyle& st = styleOf(piece.style);
                if (piece.icon != 0) {
                    const TextIcon& icon = icons[piece.icon - 1u];
                    PlacedGlyph pg;
                    pg.source = icon.source;
                    pg.dest = {x, lettersTop + iconTop(icon), icon.size.x, icon.size.y};
                    pg.icon = piece.icon;
                    pg.order = u.order;
                    pg.effect = effectOf(piece.style);
                    pg.effectX = unitStart;
                    if (icon.texture != kNoTexture) layout.glyphs.push_back(pg);
                    x += piece.advance;
                    continue;
                }
                const project::Glyph* g = piece.glyph;
                const float kp = piece.k;
                if (g != nullptr && g->source.w > 0.0f && g->source.h > 0.0f) {
                    const float gx = x + piece.dx + g->offset.x * kp;
                    const float gy = lettersTop + piece.dy + g->offset.y * kp;
                    PlacedGlyph base;
                    base.face = piece.face;
                    base.ownColor = st.hasColor;
                    base.color = st.color;
                    base.order = u.order;
                    base.effect = effectOf(piece.style);
                    base.effectX = unitStart;
                    const int copies = (piece.drawn & kSmearBold) != 0 ? piece.smear : 0;
                    for (int c = 0; c <= copies; ++c) {
                        const float ox = gx + static_cast<float>(c) * kp;
                        if ((piece.drawn & kBandItalic) == 0) {
                            PlacedGlyph pg = base;
                            pg.source = g->source;
                            pg.dest = {ox, gy, g->source.w * kp, g->source.h * kp};
                            layout.glyphs.push_back(pg);
                            continue;
                        }
                        // Slanted: rows moved right a picture pixel every 4 rows above the baseline.
                        const int rows = std::max(1, static_cast<int>(std::lround(g->source.h)));
                        const float baseRow = std::round((baselineY - gy) / kp);
                        const auto shiftOf = [&](int r) {
                            return static_cast<int>(std::floor((baseRow - static_cast<float>(r)) / 4.0f));
                        };
                        for (int r0 = 0; r0 < rows;) {
                            const int shift = shiftOf(r0);
                            int r1 = r0 + 1;
                            while (r1 < rows && shiftOf(r1) == shift)
                                ++r1;
                            PlacedGlyph pg = base;
                            pg.source = {g->source.x, g->source.y + static_cast<float>(r0), g->source.w,
                                         static_cast<float>(r1 - r0)};
                            pg.dest = {ox + static_cast<float>(shift) * kp, gy + static_cast<float>(r0) * kp,
                                       g->source.w * kp, static_cast<float>(r1 - r0) * kp};
                            layout.glyphs.push_back(pg);
                            r0 = r1;
                        }
                    }
                }
                x += piece.advance;
            }
            spans.push_back({unitStart, x, u.style, u.order});
        }
        // Lines under and through words ([u], [s]): one for each run of units
        // that have it in the same colour (under moving letters, one a letter).
        const auto decorate = [&](bool (*has)(const text::TextStyle&), float top) {
            for (std::size_t s = 0; s < spans.size();) {
                const text::TextStyle& st = styleOf(spans[s].style);
                if (!has(st)) {
                    ++s;
                    continue;
                }
                const std::uint16_t effect = effectOf(spans[s].style);
                std::size_t e = s + 1;
                while (effect == 0 && e < spans.size()) {
                    const text::TextStyle& next = styleOf(spans[e].style);
                    if (!has(next) || next.hasColor != st.hasColor || (st.hasColor && next.color != st.color) ||
                        effectOf(spans[e].style) != 0) {
                        break;
                    }
                    ++e;
                }
                const float from = std::min(spans[s].from, spans[e - 1].to);
                const float to = std::max(spans[s].from, spans[e - 1].to);
                if (to > from) {
                    TextDecoration d;
                    d.rect = {from, top, to - from, thickness};
                    d.ownColor = st.hasColor;
                    d.color = st.color;
                    for (std::size_t p = s; p < e; ++p)
                        d.parts.push_back({spans[p].to, spans[p].order});
                    d.effect = effect;
                    d.effectX = spans[s].from;
                    layout.decorations.push_back(std::move(d));
                }
                s = e;
            }
        };
        decorate([](const text::TextStyle& st) { return st.underline; }, baselineY + underlineGap);
        decorate([](const text::TextStyle& st) { return st.strike; }, baselineY - strikeHeight);
    }
    const float textHeight = lineHeight * static_cast<float>(lines.size()) +
                             options.lineSpacing * static_cast<float>(lines.size() - 1) + extraSoFar;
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
    if (options.rich != nullptr) return layoutShaped(font, *options.rich, options);
    if (font.outline != nullptr || !font.fallbacks.empty() || needsOrder(text, options.direction))
        return layoutShaped(font, text::plainRichText(text), options);
    const project::Glyph* question = font.find(U'?');
    const project::Glyph* spaceGlyph = font.find(U' ');
    // A font made with more detail has that many texture pixels per font
    // pixel (docs/high-resolution.md#detail): its sizes are divided down here,
    // so the layout is in font pixels whatever the detail.
    const float k = 1.0f / static_cast<float>(std::max(font.detail, 1));
    const float spaceAdvance = (spaceGlyph != nullptr ? spaceGlyph->advance : static_cast<float>(font.size) * 0.5f) * k;

    std::vector<Line> lines(1);
    std::size_t breakAt = 0; // in the current line: letters before the last place a line may end (0: none)
    float width = 0.0f;      // of the current line, with spaces
    const float wrap = options.wrapWidth > 0.0f ? options.wrapWidth : 0.0f;
    // Where lines may end (docs/text.md#where-lines-break), needed only to wrap.
    std::u32string characters;
    std::vector<text::Break> breaks;
    if (wrap > 0.0f) {
        for (std::size_t at = 0; at < text.size();)
            characters.push_back(utf8::next(text, at));
        breaks = text::lineBreaks(characters);
    }
    std::size_t pos = 0;
    std::size_t index = 0;   // of the character, in `characters`
    std::uint32_t order = 0; // in reading order, as text::plainRichText counts (typing out)
    while (pos < text.size()) {
        const char32_t c = utf8::next(text, pos);
        const bool breakBefore = index < breaks.size() && breaks[index] != text::Break::None;
        ++index;
        if (c == U'\r') continue;
        if (c == U'\n') {
            lines.emplace_back();
            breakAt = 0;
            width = 0.0f;
            ++order;
            continue;
        }
        Letter letter{nullptr, 0.0f, false, order};
        if (c == U' ' || c == U'\t') {
            letter = {nullptr, c == U'\t' ? spaceAdvance * 4.0f : spaceAdvance, true, order};
        } else if (c < 0x20 || (c >= 0x7F && c < 0xA0)) {
            continue; // control characters
        } else {
            const project::Glyph* g = font.find(c);
            if (g == nullptr) g = question;
            if (g == nullptr) {
                ++order;
                continue;
            }
            letter = {g, g->advance * k, false, order};
        }
        ++order;
        Line* line = &lines.back();
        if (wrap > 0.0f && !letter.space && width + letter.advance > wrap && !line->letters.empty()) {
            // Break at the last place a line may end; a word longer than the line breaks where it is.
            const std::size_t at = breakBefore ? line->letters.size() : breakAt;
            std::vector<Letter> carried;
            if (at > 0) {
                carried.assign(line->letters.begin() + static_cast<std::ptrdiff_t>(at), line->letters.end());
                line->letters.resize(at); // its spaces at the end take no room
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
        if (breakBefore && !line->letters.empty()) breakAt = line->letters.size();
        line->letters.push_back(letter);
        width += letter.advance;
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
                PlacedGlyph pg;
                pg.source = l.glyph->source;
                pg.dest = {x + l.glyph->offset.x * k, y + l.glyph->offset.y * k, l.glyph->source.w * k,
                           l.glyph->source.h * k};
                pg.order = l.order;
                layout.glyphs.push_back(pg);
            }
            x += l.advance;
        }
    }
    const float textHeight =
        lineHeight * static_cast<float>(lines.size()) + options.lineSpacing * static_cast<float>(lines.size() - 1);
    layout.size = {std::round(widest + 2.0f * pad), std::round(std::max(textHeight, 0.0f) + 2.0f * pad)};
    return layout;
}

TextLayoutOptions textLayoutOptions(const scene::Text& text) {
    TextLayoutOptions options;
    const float scale = text.scale > 0.0f ? text.scale : 1.0f;
    options.wrapWidth = text.wrapWidth > 0.0f ? text.wrapWidth / scale : 0.0f;
    options.lineSpacing = text.lineSpacing;
    options.padding = text.background.a > 0 ? text.padding : 0.0f;
    options.align = alignFactor(text.align);
    options.direction = directionOf(text.direction);
    return options;
}

TextLayout layoutText(const project::FontData& font, const scene::Text& text) {
    TextLayoutOptions options = textLayoutOptions(text);
    if (!text.richText) return layoutText(font, text.text, options);
    const text::RichText rich = text::parseRichText(text.text);
    options.rich = &rich;
    return layoutText(font, text.text, options);
}

namespace {

// A number from -1 to 1 for each letter, moment and direction: the same on
// every device (an integer hash, no random numbers).
float shakeValue(std::uint32_t order, std::int64_t moment, std::uint32_t axis) {
    std::uint64_t h = (static_cast<std::uint64_t>(order) << 32) ^ static_cast<std::uint64_t>(moment) ^
                      (static_cast<std::uint64_t>(axis) * 0x9E3779B97F4A7C15ull);
    h ^= h >> 33;
    h *= 0xFF51AFD7ED558CCDull;
    h ^= h >> 33;
    h *= 0xC4CEB9FE1A85EC53ull;
    h ^= h >> 33;
    return static_cast<float>(static_cast<double>(h >> 40) / static_cast<double>(1u << 23) - 1.0);
}

} // namespace

Vec2 effectOffset(const TextLayout& layout, std::uint16_t effect, float x, std::uint32_t order, double time) {
    if (effect == 0 || effect > layout.effects.size()) return {};
    const TextEffect& e = layout.effects[effect - 1u];
    Vec2 offset{};
    if (e.wave > 0.0f) {
        // A wave running along the line: letters further right rise later.
        constexpr double kTau = 6.283185307179586;
        const double turns = std::fmod(time * static_cast<double>(e.waveSpeed), 1.0) -
                             static_cast<double>(x) / static_cast<double>(e.wavelength);
        offset.y -= e.wave * static_cast<float>(std::sin(kTau * turns));
    }
    if (e.shake > 0.0f) {
        // A new place every 1/shakeSpeed seconds, different for each letter.
        const auto moment = static_cast<std::int64_t>(std::floor(time * static_cast<double>(e.shakeSpeed)));
        offset.x += e.shake * shakeValue(order, moment, 0);
        offset.y += e.shake * shakeValue(order, moment, 1);
    }
    if (layout.effectStep > 0.0f) {
        offset.x = std::round(offset.x / layout.effectStep) * layout.effectStep;
        offset.y = std::round(offset.y / layout.effectStep) * layout.effectStep;
    }
    return offset;
}

void drawTextLayout(IRenderer2D& renderer, const LoadedFont& font, const TextLayout& layout, const scene::Text& text,
                    Vec2 topLeft, float pixelScale, float snap, const TextMotion& motion) {
    const Vec2 origin{std::round(topLeft.x * snap) / snap, std::round(topLeft.y * snap) / snap};
    if (text.background.a > 0) {
        renderer.fillRect({origin.x, origin.y, layout.size.x * pixelScale, layout.size.y * pixelScale}, text.background);
    }
    // Typing out: the characters shown so far; waves and shakes: where they are.
    const auto shown = [&](std::uint32_t order) { return order < motion.shown; };
    const auto moved = [&](Rect r, std::uint16_t effect, float x, std::uint32_t order) {
        if (effect == 0) return r;
        const Vec2 offset = effectOffset(layout, effect, x, order, motion.time);
        r.x += offset.x;
        r.y += offset.y;
        return r;
    };
    // A line's parts under the characters shown so far (all: the whole line).
    std::vector<Rect> parts;
    const auto decorationParts = [&](const TextDecoration& d) -> const std::vector<Rect>& {
        parts.clear();
        const Rect whole = moved(d.rect, d.effect, d.effectX, d.parts.empty() ? 0u : d.parts.front().order);
        if (std::all_of(d.parts.begin(), d.parts.end(),
                        [&](const TextDecoration::Part& p) { return shown(p.order); })) {
            parts.push_back(whole);
            return parts;
        }
        float from = whole.x;
        float start = -1.0f; // where the part being drawn starts (-1: none)
        for (const TextDecoration::Part& p : d.parts) {
            const float to = p.to + (whole.x - d.rect.x);
            if (shown(p.order)) {
                if (start < 0.0f) start = from;
            } else if (start >= 0.0f) {
                parts.push_back({start, whole.y, from - start, whole.h});
                start = -1.0f;
            }
            from = to;
        }
        if (start >= 0.0f) parts.push_back({start, whole.y, from - start, whole.h});
        return parts;
    };
    const auto place = [&](const Rect& r, float offset) {
        return Rect{origin.x + (r.x + offset) * pixelScale, origin.y + (r.y + offset) * pixelScale, r.w * pixelScale,
                    r.h * pixelScale};
    };
    // Lines under and through words: on whole pixels, so they stay sharp.
    const auto lineRect = [&](const Rect& r, float offset) {
        const Rect p = place(r, offset);
        const auto round = [snap](float v) { return std::round(v * snap) / snap; };
        const float top = round(p.y);
        return Rect{round(p.x), top, round(p.right()) - round(p.x), std::max(round(p.bottom()) - top, 1.0f / snap)};
    };
    // A colour of its own (rich text) keeps the text's transparency.
    const auto own = [&](Color c) {
        c.a = static_cast<std::uint8_t>((static_cast<int>(c.a) * static_cast<int>(text.color.a) + 127) / 255);
        return c;
    };
    const auto textureOf = [&](const PlacedGlyph& g) {
        if (g.icon == 0) return font.textureOf(g.face);
        return g.icon <= layout.icons.size() ? layout.icons[g.icon - 1u].texture : kNoTexture;
    };
    if (text.shadow.a > 0) {
        for (const TextDecoration& d : layout.decorations) {
            for (const Rect& r : decorationParts(d))
                renderer.fillRect(lineRect(r, 1.0f), text.shadow);
        }
        for (const PlacedGlyph& g : layout.glyphs) {
            if (!shown(g.order)) continue;
            SpriteDraw d;
            d.texture = textureOf(g);
            if (d.texture == kNoTexture) continue;
            d.source = g.source;
            d.dest = place(moved(g.dest, g.effect, g.effectX, g.order), 1.0f);
            d.tint = text.shadow;
            renderer.drawSprite(d);
        }
    }
    for (const TextDecoration& d : layout.decorations) {
        for (const Rect& r : decorationParts(d))
            renderer.fillRect(lineRect(r, 0.0f), d.ownColor ? own(d.color) : text.color);
    }
    for (const PlacedGlyph& g : layout.glyphs) {
        if (!shown(g.order)) continue;
        SpriteDraw d;
        d.texture = textureOf(g);
        if (d.texture == kNoTexture) continue;
        d.source = g.source;
        d.dest = place(moved(g.dest, g.effect, g.effectX, g.order), 0.0f);
        // Pictures keep their own colours (and the text's transparency).
        d.tint = g.icon != 0 ? own(colors::white) : g.ownColor ? own(g.color) : text.color;
        renderer.drawSprite(d);
    }
}
} // namespace px::render
