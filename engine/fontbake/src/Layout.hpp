#pragma once

#include "px/project/OutlineFont.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

// Reading a font's OpenType layout tables (GDEF, GSUB, GPOS) into the
// engine's compiled rules (project::ShapingTables), in the font's own glyph
// numbers. Only the features the engine's shaper uses are kept, with the
// rules they use (docs/text.md#right-to-left-and-joined-letters).
namespace px::fontbake::layout {

struct FontLayout {
    project::ShapingTables tables;         // glyph numbers are the font's own
    std::vector<project::GlyphKind> kinds; // per glyph of the font (Unknown: no GDEF class)
    std::vector<std::uint8_t> markClasses; // per glyph of the font
    bool hasGlyphClasses = false;          // the font has GDEF glyph classes
    std::vector<std::string> warnings;     // tables that could not be read (left out)
};

// Throws nothing: a table that cannot be read is left out with a warning.
[[nodiscard]] FontLayout readLayout(std::span<const std::uint8_t> gdef, std::span<const std::uint8_t> gsub,
                                    std::span<const std::uint8_t> gpos, std::size_t glyphCount, bool kerning);

// The features the engine applies (the others, such as stylistic sets, are not kept).
[[nodiscard]] bool keepSubstitutionFeature(std::uint32_t tag);
[[nodiscard]] bool keepPositionFeature(std::uint32_t tag);

} // namespace px::fontbake::layout
