#pragma once

#include "px/project/Font.hpp"
#include "px/project/OutlineFont.hpp"
#include "px/text/Bidi.hpp"
#include "px/text/Unicode.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

// Shaping: turning characters into the letters of an outline font, with the
// font's own rules (docs/text.md#right-to-left-and-joined-letters). Arabic
// letters take the form that joins their neighbours, letters become
// ligatures, accents and vowel marks sit where the font says, and pairs are
// kerned. The rules were compiled into the font by Studio
// (project::ShapingTables); this applies them the way OpenType says, in the
// order HarfBuzz (the shaper browsers use) does, so text looks as it does in
// a browser with the same font.
namespace px::text {

// One letter of shaped text. Positions are in font units.
struct ShapedGlyph {
    project::GlyphId glyph = 0;
    std::uint32_t cluster = 0; // the first character it shows (an index into the text given)
    std::int32_t advance = 0;  // how far the pen moves right after it
    std::int32_t x = 0;        // where it is drawn, from the pen (right)
    std::int32_t y = 0;        // (up)
    bool hidden = false;       // takes room but is not drawn (a space the font lacks)
    // Which of the paragraph's fonts it is a letter of (Faces::fonts; 0: the
    // text's own). A bitmap font's letters have glyph 0: the character is the
    // cluster's, and nothing is moved.
    std::uint8_t face = 0;
};

// Shapes `text[start, end)`, one run: one direction and one script. The rest
// of `text` is context (Arabic letters join across the run's edges). The
// glyphs come back in the order they are shown, left to right.
[[nodiscard]] std::vector<ShapedGlyph> shapeRun(const project::OutlineFont& font, std::span<const char32_t> text,
                                                std::size_t start, std::size_t end, bool rightToLeft, Script script);

// The script of every character, with Common and Inherited ones (spaces,
// digits, marks) taking the script of the letters around them.
[[nodiscard]] std::vector<Script> resolveScripts(std::span<const char32_t> text);

// OpenType's tag for a script ("arab"); 0 for Common and Unknown.
[[nodiscard]] std::uint32_t scriptTag(Script script);

// Characters shaped together, in reading order: a line may break between
// clusters (never inside one).
struct ShapedCluster {
    std::uint32_t start = 0; // its characters in the paragraph
    std::uint32_t end = 0;
    std::uint8_t level = 0;       // its bidi level (odd: right to left)
    bool space = false;           // only spaces (a place to break a line)
    bool tab = false;             // a tab (it, and the spaces before it, keep the paragraph's direction)
    std::uint32_t firstGlyph = 0; // its glyphs, in ShapedParagraph::glyphs, in the order shown
    std::uint32_t glyphCount = 0;
};

// One paragraph (no line breaks in it), shaped.
struct ShapedParagraph {
    int level = 0; // 0: reads left to right, 1: right to left
    std::vector<ShapedGlyph> glyphs;
    std::vector<ShapedCluster> clusters; // in reading order
};

// The fonts a paragraph is shaped with (docs/text.md#fallback-fonts): the
// text's own font first, then fonts for the letters it lacks. Each character
// takes the first that has it (marks and joiners the one before them; one
// none has: the text's own, which shows "?").
struct Faces {
    // nullptr first: the text's own font is a bitmap font, `bitmap`.
    std::span<const project::OutlineFont* const> fonts;
    const project::FontData* bitmap = nullptr;
};
inline constexpr std::size_t kMaxFaces = 9; // a text's own font and at most 8 fallback fonts

// Shapes a paragraph: bidi levels, script runs, each run shaped. A font read
// from a file (OutlineFont::serial != 0) remembers the last few hundred
// paragraphs it shaped, per thread, so texts drawn every frame are shaped once.
[[nodiscard]] std::shared_ptr<const ShapedParagraph>
shapeParagraph(const project::OutlineFont& font, std::u32string_view text, Direction direction = Direction::Auto);
// The same with fallback fonts: runs are split where the font changes too.
// Remembered when every font has a serial (OutlineFont::serial, FontData::serial).
[[nodiscard]] std::shared_ptr<const ShapedParagraph> shapeParagraph(const Faces& faces, std::u32string_view text,
                                                                    Direction direction = Direction::Auto);

} // namespace px::text
