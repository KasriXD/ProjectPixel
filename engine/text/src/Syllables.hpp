#pragma once

#include <cstdint>
#include <span>

namespace px::text::detail {

// The grammars that split text into syllables (HarfBuzz's Ragel machines:
// hb-ot-shaper-indic-machine.rl and its Khmer, Myanmar and USE siblings).
enum class Grammar : std::uint8_t { Indic, Khmer, Myanmar, Use };

// Splits `categories` (each letter's category in that grammar, HarfBuzz's
// numbers) into syllables: syllables[i] = (serial << 4) | kind, serial 1..15
// counting round, kind the number of the rule that matched (in the order
// the grammar lists them). Like Ragel's scanner, each syllable is the
// longest match of any rule, the earlier rule winning a tie.
void findSyllables(Grammar grammar, std::span<const std::uint8_t> categories, std::span<std::uint8_t> syllables);

} // namespace px::text::detail
