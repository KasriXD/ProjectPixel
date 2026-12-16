#pragma once

#include "px/assets/Image.hpp"
#include "px/core/Result.hpp"
#include "px/project/Font.hpp"
#include "px/project/OutlineFont.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace px::fontbake {

// Ranges of characters to bake (inclusive).
using CharRange = std::pair<char32_t, char32_t>;

// Latin (ASCII, Latin-1, Latin Extended-A), Greek and Cyrillic.
[[nodiscard]] std::vector<CharRange> defaultRanges();

struct BakeOptions {
    int pixelSize = 16;      // the em square in pixels; pixel fonts look right at their design size
    std::vector<CharRange> ranges = defaultRanges();
    // Pixel fonts: every pixel fully on or off (no blur when scaled up).
    // Smooth: anti-aliased edges, for fonts drawn at their own size.
    bool smooth = false;
    int threshold = 128;     // pixel mode: coverage (0..255) at which a pixel is on
    int lineHeight = 0;      // from one line's top to the next (0: as the font says)
    // Picture pixels per game pixel (docs/high-resolution.md#detail): the
    // letters are made `detail` times larger and drawn as large as a
    // pixelSize font, sharp on screens with more pixels. 1 to 8; pixelSize
    // times detail at most 512.
    int detail = 1;
    int spacing = 1;         // empty pixels between letters in the image
    int maxImageSize = 2048;
};

struct BakedFont {
    project::FontData font; // font.texture is left nil: the caller makes the image a texture asset
    assets::Image image;    // white letters on transparent
    std::vector<char32_t> missing; // asked for but not in the font
    std::string familyName; // as the font names itself (may be empty)
};

// Bakes `ttf` (TrueType or OpenType, the first font of
// a collection). Only for files the user chose: not hardened against hostile data.
[[nodiscard]] Result<BakedFont> bakeFont(std::span<const std::uint8_t> ttf, const BakeOptions& options = {});

struct ImportOptions {
    // The characters to keep (empty: every character the font has). The
    // forms the font's rules make from them (joined Arabic letters,
    // ligatures) are kept too.
    std::vector<CharRange> ranges = defaultRanges();
    // How the engine draws it: smooth edges, or pixel art (on or off).
    bool smooth = true;
    int threshold = 128; // pixel art: coverage (0..255) at which a pixel is on
    int size = 16;       // the size in game pixels texts use when they ask for none
    bool kerning = true; // keep the font's kerning (letter pairs set closer or wider)
    // Keep the font's rules for joining letters, ligatures and marks
    // (docs/text.md#right-to-left-and-joined-letters).
    bool shaping = true;
};

struct ImportedFont {
    project::OutlineFont font;
    std::vector<char32_t> missing; // asked for but not in the font
    std::string familyName;
    std::vector<std::string> warnings; // parts of the font that could not be read (left out)
    std::vector<int> fontGlyphs;       // each kept letter's number in the font itself (to compare with other shapers)
};

// Character ranges of writing systems, for Studio's Import Font window.
struct CharacterSet {
    const char* name;
    std::vector<CharRange> ranges;
    // Letters that combine and move by the font's rules: only an outline font
    // with its rules shows them right (a bitmap font draws each by itself).
    bool needsRules = false;
    // Thousands of characters (Chinese, Japanese, Korean): Studio ticks it
    // only when asked, so a game does not carry a 10 MB font by surprise.
    bool big = false;
};
[[nodiscard]] const std::vector<CharacterSet>& characterSets();
// Whether a set's range is one several sets share (joiners, direction marks,
// the space, the dotted circle, the danda): it says nothing of what a font is made for.
[[nodiscard]] bool sharedCharacters(char32_t first, char32_t last);
// How many characters of each of characterSets() a font has (Studio shows
// them, and ticks the sets a font is made for). An error for a file that is
// not a font.
[[nodiscard]] Result<std::vector<std::size_t>> charactersInSets(std::span<const std::uint8_t> ttf);
// How many of `characters` a font has.
[[nodiscard]] Result<std::size_t> fontHasCharacters(std::span<const std::uint8_t> ttf,
                                                    std::span<const char32_t> characters);

// Turns `ttf` (TrueType or OpenType, the first font of a collection) into an
// outline font (docs/text.md#outline-fonts): the letters' outlines in font
// units, OpenType's cubic curves split into quadratic ones, and the font's
// rules (GSUB, GPOS, GDEF: joining, ligatures, marks, kerning) compiled into
// the engine's own form. Like bakeFont, only for files the user chose.
[[nodiscard]] Result<ImportedFont> importFont(std::span<const std::uint8_t> ttf, const ImportOptions& options = {});

} // namespace px::fontbake
