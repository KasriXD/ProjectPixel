#pragma once

#include "px/core/FileSystem.hpp"
#include "px/project/Font.hpp"
#include "px/project/OutlineFont.hpp"
#include "px/project/Tileset.hpp"
#include "px/render/OutlineText.hpp"
#include "px/render/Renderer2D.hpp"
#include "px/render/TextureCache.hpp"
#include "px/scene/Components.hpp"
#include "px/text/Bidi.hpp"
#include "px/text/RichText.hpp"
#include "px/text/Shaper.hpp"

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// Text with bitmap fonts (docs/text.md): laying out lines and drawing them.
namespace px::render {

// The texture asset id the built-in font's file names (it has no asset).
inline constexpr Guid kBuiltInFontTexture{0x707864656661'4c74ULL, 0x80666f6e74000001ULL};

struct LoadedFont {
    const project::FontData* data = nullptr;
    TextureHandle texture = kNoTexture;
    // The pictures of its fallback fonts' letters (FontData::fallbacks), as
    // ready for this text.
    std::array<TextureHandle, text::kMaxFaces - 1> fallbacks{};
    [[nodiscard]] TextureHandle textureOf(std::uint8_t face) const {
        return face == 0 ? texture : face <= fallbacks.size() ? fallbacks[face - 1] : kNoTexture;
    }
};

// A picture inside a rich text ([icon=...]), as found in the game.
struct TextIcon {
    TextureHandle texture = kNoTexture; // kNoTexture: room only
    Rect source{};                      // in the texture (empty: all of it)
    Vec2 size{};                        // drawn size, font pixels
};

// The built-in font ("Pixel Default", baked from Press Start 2P at 8 px).
[[nodiscard]] const project::FontData& builtInFontData();

// A game's fonts, read on first use. A font that cannot be loaded is reported
// once and the built-in one is used in its place.
class FontCache {
public:
    FontCache(IRenderer2D& renderer, TextureCache& textures, const IFileSystem& files,
              const assets::AssetRegistry& assets);
    ~FontCache();
    FontCache(const FontCache&) = delete;
    FontCache& operator=(const FontCache&) = delete;

    // nil: the built-in font. An outline font (docs/text.md#outline-fonts) at
    // its own size, sharp at one screen pixel a game pixel.
    [[nodiscard]] LoadedFont get(assets::AssetId id);
    // For a text: an outline font at `size` game pixels (0: the font's own),
    // drawn at `screenPixels` screen pixels a game pixel, with the letters of
    // `text` ready. Bitmap fonts ignore the size and the screen.
    // Outline fonts shape the text (`direction`: as the Text says) to know its letters.
    [[nodiscard]] LoadedFont get(assets::AssetId id, float size, float screenPixels, std::string_view text,
                                 text::Direction direction = text::Direction::Auto);
    // The same for a rich text (docs/text.md#rich-text): its bold and slanted
    // letters are drawn too.
    [[nodiscard]] LoadedFont get(assets::AssetId id, float size, float screenPixels, const text::RichText& text,
                                 text::Direction direction = text::Direction::Auto);
    // Fonts for the letters a text's font lacks (the project's
    // settings.display.fallbackFonts, docs/text.md#fallback-fonts): outline
    // fonts, tried in order. At most 8; others are left out.
    void setFallbacks(std::vector<assets::AssetId> fonts);
    // Logs once that texts move or type out (docs/text.md#text-effects),
    // for the phone checks.
    void noteTextMotion();
    [[nodiscard]] const std::vector<assets::AssetId>& fallbacks() const { return m_fallbackIds; }
    // Whether `id` is an outline font that loaded.
    [[nodiscard]] bool isOutline(assets::AssetId id);
    // The outline font itself (nullptr: not one, or it did not load).
    [[nodiscard]] const project::OutlineFont* outlineFont(assets::AssetId id) { return outline(id); }
    // Letter pictures made for outline fonts so far (tests, Studio).
    [[nodiscard]] std::size_t atlasCount() const { return m_atlases.size(); }
    [[nodiscard]] LoadedFont builtIn();
    // A rich text's icon (docs/text.md#rich-text): a picture by name (or id),
    // all of it or `rect` of it, or a tile of a tileset (from `tilesets`),
    // at its own size in game pixels. One the game does not have is the
    // missing-picture checkerboard, reported once.
    [[nodiscard]] TextIcon icon(const text::IconRef& ref, const project::TilesetLibrary* tilesets);
    void clear();
    // Called at the start of every scene drawn: lets go of letter pictures
    // of outline fonts not drawn for a while (a text whose size is tweened
    // would otherwise keep one picture for every size it passed).
    void beginScene();

private:
    IRenderer2D& m_renderer;
    TextureCache& m_textures;
    const IFileSystem& m_files;
    const assets::AssetRegistry& m_assets;
    std::unordered_map<assets::AssetId, std::unique_ptr<project::FontData>> m_fonts;
    std::unordered_set<assets::AssetId> m_failed;
    TextureHandle m_builtInTexture = kNoTexture;
    std::unique_ptr<project::FontData> m_builtInData;

    struct Atlas {
        std::unique_ptr<OutlineAtlas> atlas;
        TextureHandle texture = kNoTexture;
        // Textures the picture outgrew (or started again without), with the
        // scene it happened in: what that scene drew with them may still be
        // waiting to be shown (FrameRecorder), so they are freed two scenes on.
        std::vector<std::pair<TextureHandle, std::uint64_t>> outgrown;
        std::uint64_t lastScene = 0;
    };
    std::uint64_t m_scene = 0;
    bool m_outlineLogged = false;
    bool m_fallbackLogged = false;
    bool m_richLogged = false;
    bool m_motionLogged = false;
    std::unordered_set<std::string> m_reportedIcons;
    std::vector<assets::AssetId> m_fallbackIds;
    Atlas& atlasFor(assets::AssetId id, const project::OutlineFont& font, int pixels, int detail);
    void refresh(Atlas& a, const project::OutlineFont& font, bool changed);
    const project::OutlineFont* outline(assets::AssetId id);
    std::unordered_map<assets::AssetId, std::unique_ptr<project::OutlineFont>> m_outlines;
    std::map<std::tuple<assets::AssetId, int, int>, Atlas> m_atlases; // (font, size, detail)
};

// One letter placed in a text box (font pixels from the box's top-left).
struct PlacedGlyph {
    Rect source;
    Rect dest;
    // Whose picture it is in: 0 the text's own font, k its fallback font k
    // (LoadedFont::fallbacks[k - 1], docs/text.md#fallback-fonts).
    std::uint8_t face = 0;
    // Rich text (docs/text.md#rich-text): a picture instead of a letter
    // (TextLayout::icons[icon - 1]; 0: a letter), and a colour of its own
    // instead of the text's (the text's transparency still applies).
    std::uint16_t icon = 0;
    bool ownColor = false;
    Color color{};
    // Text effects (docs/text.md#text-effects): its character's place in
    // reading order (typing out shows the characters before the count), how
    // it moves (TextLayout::effects[effect - 1]; 0: it stays) and where its
    // letter starts along the line (a wave's place; a letter's pieces move together).
    std::uint32_t order = 0;
    std::uint16_t effect = 0;
    float effectX = 0.0f;
};

// A line under or through words (rich text's [u] and [s]).
struct TextDecoration {
    Rect rect; // font pixels from the box's top-left
    bool ownColor = false;
    Color color{};
    // The characters it goes under, left to right: where each one's part
    // ends and its place in reading order (typing out draws the parts shown).
    struct Part {
        float to = 0.0f;
        std::uint32_t order = 0;
    };
    std::vector<Part> parts;
    // Under moving letters, a line goes under one letter and moves with it.
    std::uint16_t effect = 0;
    float effectX = 0.0f;
};

// How rich text's [wave] and [shake] move letters (font pixels, seconds).
struct TextEffect {
    float wave = 0.0f;       // how far up and down
    float waveSpeed = 0.0f;  // waves a second
    float wavelength = 1.0f; // from one crest to the next
    float shake = 0.0f;      // how far in each direction
    float shakeSpeed = 0.0f; // new places a second
    bool operator==(const TextEffect&) const = default;
};

struct TextLayout {
    Vec2 size{};                    // of the box, padding included (font pixels)
    std::vector<PlacedGlyph> glyphs;
    std::vector<TextDecoration> decorations;
    std::vector<TextIcon> icons;
    std::vector<TextEffect> effects;
    // Moving letters of a pixel font move by its picture pixels, so they
    // stay sharp (font pixels; 0: smoothly).
    float effectStep = 0.0f;
    int lines = 0;
};

// Where a text's letters are at a moment (docs/text.md#text-effects).
struct TextMotion {
    double time = 0.0; // seconds, for waves and shakes (the game's effects clock)
    // Characters shown so far, in reading order (typing out; all of them by default).
    std::uint32_t shown = 0xFFFFFFFFu;
};

// How far a moving letter is from its place (font pixels).
[[nodiscard]] Vec2 effectOffset(const TextLayout& layout, std::uint16_t effect, float x, std::uint32_t order,
                                double time);

struct TextLayoutOptions {
    float wrapWidth = 0.0f;   // font pixels; longer lines break at spaces (0: only at "\n")
    float lineSpacing = 0.0f; // extra font pixels between lines
    float padding = 0.0f;     // around the text
    float align = 0.0f;       // 0 left, 0.5 centred, 1 right
    // Which way paragraphs read (docs/text.md#right-to-left-and-joined-letters).
    text::Direction direction = text::Direction::Auto;
    // Rich text (docs/text.md#rich-text): the text read with its tags; the
    // text given to layoutText is then not read (nullptr: a plain text).
    const text::RichText* rich = nullptr;
    // Finds an icon's picture and its own size (font pixels). Not set, or
    // a size of 0: a square as tall as a line, with nothing drawn.
    std::function<TextIcon(const text::IconRef&)> icon;
};

// A Text's direction ("auto", "ltr", "rtl").
[[nodiscard]] text::Direction directionOf(std::string_view name);

// Lays out UTF-8 text. Characters the font lacks are shown as "?" (or
// skipped if it has none); broken UTF-8 likewise. Right-to-left text is put
// in the order it is read (Unicode's bidirectional algorithm), and outline
// fonts shape it with their own rules (joined letters, ligatures, marks,
// kerning); left-to-right text in a bitmap font is laid out as it always was.
[[nodiscard]] TextLayout layoutText(const project::FontData& font, std::string_view text,
                                    const TextLayoutOptions& options = {});

// A Text component's layout options (its wrap width is in world or screen
// units, so it is divided by its scale here).
[[nodiscard]] TextLayoutOptions textLayoutOptions(const scene::Text& text);
// A Text component's layout (a rich text's icons are empty squares: see
// TextLayoutOptions::icon).
[[nodiscard]] TextLayout layoutText(const project::FontData& font, const scene::Text& text);

// 0..1 across and down for an anchor name ("top-left" .. "bottom-right").
[[nodiscard]] Vec2 anchorFactor(std::string_view anchor);
// 0, 0.5 or 1 for an align name.
[[nodiscard]] float alignFactor(std::string_view align);

// Draws a laid-out text with its top-left at `topLeft` (screen pixels),
// `pixelScale` screen pixels per font pixel, with the Text's colours. The
// top-left goes on a whole pixel (`snap` of them per screen pixel: Camera2D::snap).
// `motion` moves waving and shaking letters and hides those not typed yet.
void drawTextLayout(IRenderer2D& renderer, const LoadedFont& font, const TextLayout& layout, const scene::Text& text,
                    Vec2 topLeft, float pixelScale, float snap = 1.0f, const TextMotion& motion = {});

} // namespace px::render
