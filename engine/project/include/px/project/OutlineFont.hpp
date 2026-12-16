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
// letters as lines and curves, so the engine can draw them at any size, and
// (from version 2) the font's own rules for joining letters, ligatures,
// marks and kerning, compiled from its OpenType tables into the engine's own
// simple form (docs/text.md#right-to-left-and-joined-letters). Studio makes
// them from TrueType and OpenType fonts (fontbake::importFont); games carry
// only these, read by the strict decoder below, so a player's device never
// parses a font file from the internet (the reason bitmap fonts were made
// that way too, docs/text.md#why-games-carry-no-font-files).
namespace px::project {

inline constexpr int kOutlineFontVersion = 3; // versions 1 (0.47.0) and 2 (0.47.1) are still read
inline constexpr std::size_t kMaxOutlineGlyphs = 65535;
inline constexpr std::size_t kMaxOutlineCommands = 4096; // in one letter
inline constexpr std::size_t kMaxOutlineKerning = 65536; // version 1: kerning pairs
inline constexpr std::size_t kMaxOutlineFontBytes = 32u << 20;
inline constexpr int kMaxOutlineSize = 512; // pixels: the largest size letters are drawn at

// A letter of the font by number (its place in OutlineFont::glyphs).
using GlyphId = std::uint16_t;
inline constexpr std::uint16_t kNoSet = 0xFFFF;

// One step of a letter's outline, in font units (y up from the baseline).
struct OutlineCommand {
    enum class Kind : std::uint8_t { Move, Line, Curve };
    Kind kind = Kind::Move;
    std::int16_t x = 0; // the point the step goes to
    std::int16_t y = 0;
    std::int16_t cx = 0; // Curve: its control point (a quadratic curve)
    std::int16_t cy = 0;
};

// What a letter is to the font's rules (OpenType's GDEF glyph classes). Unknown: the font has no
// classes, so the shaper goes by the character; Component: in no class (no rule skips it).
enum class GlyphKind : std::uint8_t { Unknown, Base, Ligature, Mark, Component };

struct OutlineGlyph {
    // The character it shows (the first one, if several do; 0 for the forms
    // only the font's rules reach, such as an Arabic letter's joined form).
    char32_t codepoint = 0;
    std::int16_t advance = 0;                            // how far the pen moves after it
    std::int16_t xMin = 0, yMin = 0, xMax = 0, yMax = 0; // the box around the outline
    std::vector<OutlineCommand> commands; // contours, each starting with a Move; empty for blanks such as space
    GlyphKind kind = GlyphKind::Unknown;
    std::uint8_t markClass = 0; // the font's mark attachment class (0: none)
    // A font read from a file keeps its letters' outlines packed (version 3,
    // docs/project-format.md#outline-fonts) and unpacks one only when it is
    // drawn (OutlineFont::outline): a Chinese font has 30 000 letters and a
    // game draws a few hundred. Then `commands` is empty, and these say where
    // the letter's packed steps start in OutlineFont::packed and how many there are.
    std::uint32_t packedAt = 0;
    std::uint16_t packedSteps = 0;

    // Whether it has no outline (a space).
    [[nodiscard]] bool blank() const { return commands.empty() && packedSteps == 0; }
};

// Which letter shows a character (the font's character map).
struct CharacterGlyph {
    char32_t codepoint = 0;
    GlyphId glyph = 0;
};

// --- The font's rules, compiled (docs/project-format.md#outline-fonts) ---------------------

struct GlyphRange {
    GlyphId first = 0;
    GlyphId last = 0;
};

// A set of letters: sorted ranges that do not overlap.
struct GlyphSet {
    std::vector<GlyphRange> ranges;
    [[nodiscard]] bool contains(GlyphId glyph) const;
};

// A move in font units: where the letter is drawn (x, y) and how far the pen moves after it.
struct PositionValue {
    std::int16_t x = 0;
    std::int16_t y = 0;
    std::int16_t advance = 0;
    [[nodiscard]] bool empty() const { return x == 0 && y == 0 && advance == 0; }
};

struct Anchor {
    bool present = false;
    std::int16_t x = 0;
    std::int16_t y = 0;
};

// Kinds of rules: the first five change letters (OpenType's GSUB), the rest
// move them (GPOS).
enum class LookupKind : std::uint8_t {
    Single = 1,       // one letter becomes another
    Multiple = 2,     // one letter becomes several
    Ligature = 4,     // several letters become one
    Context = 6,      // other rules, where letters are in a given order
    ReverseChain = 8, // one letter becomes another, from the end of the text backwards
    SinglePosition = 11,
    PairPosition = 12, // kerning
    Cursive = 13,      // joined letters that meet at points (Nastaliq)
    MarkToBase = 14,
    MarkToLigature = 15,
    MarkToMark = 16,
    ContextPosition = 18,
};
[[nodiscard]] bool isPositioning(LookupKind kind);

struct NestedLookup {
    std::uint16_t position = 0; // in the matched input
    std::uint16_t lookup = 0;   // a rule of the same table
};

// Letters in order: each entry is a set (an index into ShapingTables::sets).
struct ContextRule {
    std::vector<std::uint16_t> backtrack; // before the input, nearest first
    std::vector<std::uint16_t> input;     // the input; the first one is where the rule starts
    std::vector<std::uint16_t> lookahead; // after the input
    std::vector<NestedLookup> lookups;    // what is done to the input
};

struct LigatureRule {
    std::vector<GlyphId> components; // two or more, the first included
    GlyphId glyph = 0;
};

struct PairRule {
    GlyphId first = 0;
    GlyphId second = 0;
    PositionValue a; // for the first letter
    PositionValue b; // for the second
};

struct ClassRange {
    GlyphId first = 0;
    GlyphId last = 0;
    std::uint16_t cls = 0;
};

// Kerning by classes of letters: values[(class1 * secondCount + class2) * 2 + 0/1].
struct PairClasses {
    std::uint16_t coverage = kNoSet; // the first letters it applies to (a set)
    std::vector<ClassRange> firstClasses;
    std::vector<ClassRange> secondClasses; // letters in no range are class 0
    std::uint16_t firstCount = 0;
    std::uint16_t secondCount = 0;
    std::vector<PositionValue> values;
    [[nodiscard]] static std::uint16_t classOf(const std::vector<ClassRange>& classes, GlyphId glyph);
};

struct CursiveGlyph {
    GlyphId glyph = 0;
    Anchor entry;
    Anchor exit;
};

struct MarkGlyph {
    GlyphId glyph = 0;
    std::uint16_t cls = 0;
    Anchor anchor;
};

// A base (or a ligature, or a mark marks attach to): its anchors, one per
// mark class (a ligature: one per mark class for each of its components).
struct BaseGlyph {
    GlyphId glyph = 0;
    std::uint16_t components = 1;
    std::vector<Anchor> anchors;
};

// One subtable of a rule: the parts of it its kind uses. The first subtable
// that applies to a letter wins, as in OpenType.
struct Subtable {
    std::vector<std::pair<GlyphId, GlyphId>> singles;                // Single, ReverseChain: sorted by the first
    std::vector<std::pair<GlyphId, std::vector<GlyphId>>> sequences; // Multiple: sorted by the first
    std::vector<LigatureRule> ligatures; // Ligature: sorted by their first component (the font's order kept)
    std::vector<ContextRule> rules;      // Context, ContextPosition, ReverseChain (one rule)
    std::vector<std::pair<GlyphId, PositionValue>> values; // SinglePosition: sorted
    std::vector<PairRule> pairs;                           // PairPosition: sorted by (first, second)
    std::vector<PairClasses> pairClasses;                  // PairPosition: at most one
    std::vector<CursiveGlyph> cursive;                     // Cursive: sorted
    std::vector<MarkGlyph> marks;                          // MarkTo...: sorted
    std::vector<BaseGlyph> bases;                          // MarkTo...: sorted
    std::uint16_t markClasses = 0;                         // MarkTo...: classes of marks
    // PairPosition: the second letter has values of its own in the font, so,
    // as in OpenType, the next pair starts after it (even when they are zero).
    bool skipSecond = false;
};

struct Lookup {
    LookupKind kind = LookupKind::Single;
    // OpenType's lookup flags: 1 right to left (cursive), 2 skip bases, 4 skip
    // ligatures, 8 skip marks, 0x10 use markFilter, high byte: only marks of that class.
    std::uint16_t flags = 0;
    std::uint16_t markFilter = kNoSet; // a set of marks (flag 0x10)
    std::vector<Subtable> subtables;
};

struct FeatureLookups {
    std::uint32_t tag = 0; // "liga", "init", "kern"...
    std::vector<std::uint16_t> lookups;
};

// The features of one script (its default language).
struct ScriptFeatures {
    std::uint32_t tag = 0; // "arab", "latn", "DFLT"...
    std::vector<FeatureLookups> features;
};

struct ShapingTables {
    std::vector<GlyphSet> sets;
    std::vector<Lookup> substitutions;
    std::vector<Lookup> positions;
    std::vector<ScriptFeatures> substitutionScripts;
    std::vector<ScriptFeatures> positionScripts;
    [[nodiscard]] bool empty() const { return substitutions.empty() && positions.empty(); }
};

// Four letters as OpenType writes tags ("liga" = 0x6C696761).
[[nodiscard]] constexpr std::uint32_t tag(const char (&t)[5]) {
    return (static_cast<std::uint32_t>(static_cast<unsigned char>(t[0])) << 24) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(t[1])) << 16) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(t[2])) << 8) |
           static_cast<std::uint32_t>(static_cast<unsigned char>(t[3]));
}
[[nodiscard]] std::string tagName(std::uint32_t tag);

struct OutlineFont {
    int unitsPerEm = 1000;
    int ascent = 800;  // font units above the baseline
    int descent = 200; // below (a positive number)
    int lineGap = 0;
    // How it is drawn: smooth (soft edges, at the screen's own pixels) or as
    // pixel art (each pixel fully on or off, at the game's pixels).
    bool smooth = true;
    int threshold = 128;                    // pixel art: coverage (0..255) at which a pixel is on
    int size = 16;                          // the size texts use when they ask for none (game pixels)
    std::vector<OutlineGlyph> glyphs;       // by GlyphId
    std::vector<std::uint8_t> packed;       // the packed outlines of letters read from a file (OutlineGlyph::packedAt)
    std::vector<CharacterGlyph> characters; // sorted by codepoint, no duplicates
    ShapingTables shaping;
    std::string source; // what it was made from (a font's name and licence)
    // A number of its own, given when it is read from a file (0: made in
    // code). Shaped texts are remembered by it (text::shapeParagraph), so a
    // font changed after it was read must have it set to 0 or a new number.
    std::uint64_t serial = 0;

    // A letter's outline: its commands, or, for a letter read from a file,
    // its packed steps unpacked into `scratch` (empty: a blank or no such letter).
    [[nodiscard]] std::span<const OutlineCommand> outline(GlyphId glyph, std::vector<OutlineCommand>& scratch) const;
    // The letter of a character (nullptr: the font has none).
    [[nodiscard]] const OutlineGlyph* find(char32_t codepoint) const;
    // The number of the letter of a character (-1: none).
    [[nodiscard]] int glyphOf(char32_t codepoint) const;
    // Fills `characters` from each glyph's codepoint (fonts made in code, and version 1 files).
    void mapCharacters();
    // Kerning pairs the font's rules hold (explicit ones; classes count as their pairs).
    [[nodiscard]] std::size_t kerningPairs() const;
    // How many rules the font has (for Studio and logs).
    [[nodiscard]] std::size_t ruleCount() const { return shaping.substitutions.size() + shaping.positions.size(); }
};

// The file: "PXOF", then the numbers above, little-endian (docs/project-format.md#outline-fonts).
[[nodiscard]] std::vector<std::uint8_t> encodeOutlineFont(const OutlineFont& font);
// Version 3's packed outline of one letter (docs/project-format.md#outline-fonts):
// the steps' kinds, two bits each, then each point as the difference from the
// one before (from the box's bottom-left corner), zigzag-coded in 1 to 3 bytes
// of 7 bits. Appends to `out`.
void packOutline(const OutlineGlyph& box, std::span<const OutlineCommand> steps, std::vector<std::uint8_t>& out);
// Reads `count` packed steps at `bytes[pos]` into `out` (cleared first) and
// moves `pos` past them. Empty string: they are well made (the first a move,
// every point inside `box`); otherwise what is wrong.
[[nodiscard]] std::string unpackOutline(std::span<const std::uint8_t> bytes, std::size_t& pos, std::size_t count,
                                        const OutlineGlyph& box, std::vector<OutlineCommand>& out);
// A new number for OutlineFont::serial.
[[nodiscard]] std::uint64_t newOutlineFontSerial();
// Refuses anything out of order, out of range, or past the end, with a
// message that names `sourceName`. Reads versions 1 to 3. Every letter's
// outline is checked here; version 3's stay packed (OutlineFont::outline).
[[nodiscard]] Result<OutlineFont> decodeOutlineFont(std::span<const std::uint8_t> bytes, std::string_view sourceName);
// Whether a file name is an outline font's (".pxfont").
[[nodiscard]] bool isOutlineFontPath(std::string_view path);
// A font asset whose file is an outline font.
[[nodiscard]] bool isOutlineFont(const assets::AssetRegistry& assets, assets::AssetId id);
[[nodiscard]] Result<OutlineFont> loadOutlineFont(const IFileSystem& fs, const assets::AssetRegistry& assets,
                                                  assets::AssetId id);

} // namespace px::project
