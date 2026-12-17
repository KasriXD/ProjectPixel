#pragma once

#include "px/text/RichText.hpp"

#include <cstdint>
#include <string>
#include <vector>

// Typing out (docs/text.md#typing-out): a text's letters appear one after
// another, at Text.typingSpeed letters a second, slower or faster where
// [speed=N] says and waiting where [pause=N] says. The text is laid out
// whole first, so words do not jump to the next line while it types.
namespace px::text {

// Text.typingStart values that are not a time.
inline constexpr double kTypingNotStarted = -1.0; // starts at the end of the game's tick (a new or spawned text)
inline constexpr double kTypingSkipped = -2.0;    // shown whole (entity:skipTyping)

struct TypingTimeline {
    // Every character in reading order (paragraphs one after another, each
    // line break a U'\n'; a picture is kIconCharacter) and when it appears,
    // in seconds after typing started.
    std::u32string characters;
    std::vector<double> appears;
    // From the start until the last character has appeared and the pauses
    // after it are over.
    double duration = 0.0;
};

// `lettersPerSecond` <= 0: everything at once (a duration of 0).
[[nodiscard]] TypingTimeline typingTimeline(const RichText& text, double lettersPerSecond);

struct TypingProgress {
    std::uint32_t shown = 0; // characters shown so far, in reading order
    std::uint32_t total = 0;
    bool typing = false; // not finished: letters still to come, or a pause after the last
};

// How far a text has typed at the game's time `now`, having started at
// `start` (or kTypingNotStarted, kTypingSkipped). Without typing
// (`lettersPerSecond` <= 0) or skipped, everything is shown; not started,
// nothing yet.
[[nodiscard]] TypingProgress typingProgress(const TypingTimeline& timeline, double lettersPerSecond, double start,
                                            double now);

// Whether typing `c` makes the typing sound (letters and pictures; not
// spaces, line breaks or characters that draw nothing).
[[nodiscard]] bool typingSoundFor(char32_t c);

} // namespace px::text
