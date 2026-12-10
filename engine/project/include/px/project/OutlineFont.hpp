#pragma once

#include "px/assets/AssetRegistry.hpp"
#include "px/core/FileSystem.hpp"
#include "px/core/Result.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Outline fonts ("*.pxfont", docs/text.md#outline-fonts): the shapes of the
// letters as lines and curves, so the engine can draw them at any size.
// Studio makes them from TrueType and OpenType fonts (fontbake::importFont);
// games carry only these, read by the strict decoder below, so a player's
// device never parses a font file from the internet (the reason bitmap fonts
// were made that way too, docs/text.md#why-games-carry-no-font-files).
namespace px::project {

inline constexpr int kOutlineFontVersion = 1;
inline constexpr std::size_t kMaxOutlineGlyphs = 65535;
inline constexpr std::size_t kMaxOutlineCommands = 4096; // in one letter
inline constexpr std::size_t kMaxOutlineKerning = 65536; // pairs
inline constexpr std::size_t kMaxOutlineFontBytes = 32u << 20;
inline constexpr int kMaxOutlineSize = 512; // pixels: the largest size letters are drawn at

// One step of a letter's outline, in font units (y up from the baseline).
struct OutlineCommand {
    enum class Kind : std::uint8_t { Move, Line, Curve };
    Kind kind = Kind::Move;
    std::int16_t x = 0; // the point the step goes to
    std::int16_t y = 0;
    std::int16_t cx = 0; // Curve: its control point (a quadratic curve)
    std::int16_t cy = 0;
};

struct OutlineGlyph {
    char32_t codepoint = 0;
    std::int16_t advance = 0;                            // how far the pen moves right after it
    std::int16_t xMin = 0, yMin = 0, xMax = 0, yMax = 0; // the box around the outline
    std::vector<OutlineCommand> commands; // contours, each starting with a Move; empty for blanks such as space
};

struct KerningPair {
    char32_t left = 0;
    char32_t right = 0;
    std::int16_t value = 0; // font units added to the pen between them (negative: closer)
};

struct OutlineFont {
    int unitsPerEm = 1000;
    int ascent = 800;  // font units above the baseline
    int descent = 200; // below (a positive number)
    int lineGap = 0;
    // How it is drawn: smooth (soft edges, at the screen's own pixels) or as
    // pixel art (each pixel fully on or off, at the game's pixels).
    bool smooth = true;
    int threshold = 128;              // pixel art: coverage (0..255) at which a pixel is on
    int size = 16;                    // the size texts use when they ask for none (game pixels)
    std::vector<OutlineGlyph> glyphs; // sorted by codepoint, no duplicates
    std::vector<KerningPair> kerning; // sorted by (left, right), no duplicates
    std::string source;               // what it was made from (a font's name and licence)

    [[nodiscard]] const OutlineGlyph* find(char32_t codepoint) const;
    // Font units between two letters (0 when the font says nothing).
    [[nodiscard]] int kern(char32_t left, char32_t right) const;
};

// The file: "PXOF", then the numbers above, little-endian (docs/project-format.md#outline-fonts).
[[nodiscard]] std::vector<std::uint8_t> encodeOutlineFont(const OutlineFont& font);
// Refuses anything out of order, out of range, or past the end, with a message that names `sourceName`.
[[nodiscard]] Result<OutlineFont> decodeOutlineFont(std::span<const std::uint8_t> bytes, std::string_view sourceName);
// Whether a file name is an outline font's (".pxfont").
[[nodiscard]] bool isOutlineFontPath(std::string_view path);
// A font asset whose file is an outline font.
[[nodiscard]] bool isOutlineFont(const assets::AssetRegistry& assets, assets::AssetId id);
[[nodiscard]] Result<OutlineFont> loadOutlineFont(const IFileSystem& fs, const assets::AssetRegistry& assets,
                                                  assets::AssetId id);

} // namespace px::project
