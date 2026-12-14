#pragma once

#include "px/assets/Image.hpp"
#include "px/project/Font.hpp"
#include "px/project/OutlineFont.hpp"
#include "px/text/Bidi.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Drawing outline fonts (docs/text.md#outline-fonts): each letter is turned
// into pixels by the engine's own code, at the size it is shown, and kept in
// a picture of letters (an atlas) that grows as new letters are needed. The
// same pixels on every renderer and every device: plain arithmetic, no
// graphics chip and no system font code.
namespace px::render {

// A letter's pixels: coverage 0..255 (pixel art: 0 or 255).
struct GlyphBitmap {
    int width = 0;
    int height = 0;
    int left = 0; // from the pen to the bitmap's left edge (pixels)
    int top = 0;  // from the baseline up to the bitmap's top edge (pixels)
    std::vector<std::uint8_t> coverage;
};

// `pixelsPerUnit`: pixels per font unit (size / unitsPerEm). `threshold` 0:
// smooth edges; 1..255: pixel art, a pixel is on at that coverage or more.
[[nodiscard]] GlyphBitmap rasterizeGlyph(const project::OutlineGlyph& glyph, float pixelsPerUnit, int threshold = 0);

// A text's paragraphs as characters (UTF-8 read, "\r" and control characters
// other than tabs left out), split at new lines.
[[nodiscard]] std::vector<std::u32string> textParagraphs(std::string_view text);

// One font at one size: a growing picture of the letters drawn so far, and
// the bitmap font (project::FontData) that text layout reads. Its glyphs are
// the font's letters by number (project::GlyphId), found by shaping texts
// (text::shapeParagraph): an Arabic word needs its joined forms, not the
// letters its characters name.
class OutlineAtlas {
public:
    // `size`: game pixels; `detail`: picture pixels per game pixel (1 to 8),
    // so letters are sharp on screens with more pixels.
    OutlineAtlas(const project::OutlineFont& font, int size, int detail);

    // Draws the letters of `text` (read in `direction`) not drawn yet. True
    // when the picture changed (new letters, or it grew).
    bool add(std::string_view text, text::Direction direction = text::Direction::Auto);
    // Whether the picture grew in the last add() (a new texture is needed,
    // not only an update).
    [[nodiscard]] bool grew() const { return m_grew; }
    [[nodiscard]] const project::FontData& data() const { return m_data; }
    [[nodiscard]] const assets::Image& image() const { return m_image; }
    [[nodiscard]] int size() const { return m_size; }
    [[nodiscard]] int detail() const { return m_detail; }
    // Letters the picture had no room for (it stops at 4096 x 4096).
    [[nodiscard]] std::size_t dropped() const { return m_dropped; }

private:
    bool place(project::GlyphId id);
    void grow();

    const project::OutlineFont& m_font;
    int m_size = 16;
    int m_detail = 1;
    float m_scale = 1.0f; // picture pixels per font unit
    project::FontData m_data;
    assets::Image m_image;
    std::vector<project::GlyphId> m_tried; // sorted: letters asked for (drawn or not)
    int m_shelfX = 0;
    int m_shelfY = 0;
    int m_shelfHeight = 0;
    bool m_grew = false;
    std::size_t m_dropped = 0;
};

} // namespace px::render
