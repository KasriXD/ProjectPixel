#pragma once

#include <cstdint>
#include <span>
#include <vector>

// Putting mixed right-to-left and left-to-right text in the order a reader
// expects: Unicode's bidirectional algorithm (UAX #9, Unicode 15.1), checked
// against Unicode's own test cases (tests/test_text.cpp). It works out an
// embedding level for every character of a paragraph (even: left to right,
// odd: right to left); a line is then shown by reversing runs of levels.
namespace px::text {

enum class Direction : std::uint8_t {
    Auto,        // from the paragraph's first letter that has a direction (Hebrew, Arabic: right to left)
    LeftToRight, // the paragraph reads left to right
    RightToLeft, // the paragraph reads right to left
};

struct BidiParagraph {
    int level = 0;                    // 0: left to right, 1: right to left
    std::vector<std::uint8_t> levels; // one per character
};

// The levels of one paragraph's characters (rules P2-P3, X1-X10, W1-W7, N0-N2,
// I1-I2). Characters the algorithm removes (embedding controls, BN) take the
// level of the character before them. At most 125 levels deep, as Unicode says.
[[nodiscard]] BidiParagraph resolveBidi(std::span<const char32_t> text, Direction direction = Direction::Auto);

// Rule L1 for one line of the paragraph (`text` and `levels` are the line's
// part): tabs, separators and the spaces at the end of a line go back to the
// paragraph's level.
void applyLineLevels(std::span<const char32_t> text, std::span<std::uint8_t> levels, int paragraphLevel);

// Rule L2: the order to show a line's characters in, left to right on the
// screen (indices into `levels`).
[[nodiscard]] std::vector<int> visualOrder(std::span<const std::uint8_t> levels);

// Whether a text has anything right to left in it (a quick check: the
// algorithm is not needed for most texts).
[[nodiscard]] bool needsBidi(std::span<const char32_t> text);

} // namespace px::text
