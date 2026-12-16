#pragma once

#include <cstdint>
#include <span>
#include <vector>

// Where a line of text may break (docs/text.md#where-lines-break): Unicode's
// line breaking algorithm (UAX #14, Unicode 15.1), with its tailoring of
// numbers ("$1.50" and "12:30" stay whole) that Unicode's own test file
// uses. Between Chinese and Japanese characters a line may break anywhere
// (but not before "。" or after "「"); English breaks at spaces and after
// hyphens; Korean, which writes spaces, breaks at them. Thai, Lao, Khmer
// and Burmese words need a dictionary: they break only at spaces here.
namespace px::text {

enum class Break : std::uint8_t {
    None,      // the characters stay on one line
    Allowed,   // a line may end before this character
    Mandatory, // a line ends before it (after a line separator)
};

// For each character of `text` (one paragraph or more), whether a line may
// end before it. The first is always None; after the last a line always ends.
[[nodiscard]] std::vector<Break> lineBreaks(std::span<const char32_t> text);

} // namespace px::text
