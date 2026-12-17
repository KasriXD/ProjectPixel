#include "px/text/Typing.hpp"

#include "px/text/Unicode.hpp"

#include <algorithm>

namespace px::text {

TypingTimeline typingTimeline(const RichText& text, double lettersPerSecond) {
    TypingTimeline out;
    std::size_t count = 0;
    for (const RichParagraph& p : text.paragraphs)
        count += p.text.size() + 1;
    if (count > 0) --count; // no line break after the last paragraph
    out.characters.reserve(count);
    out.appears.reserve(count);
    const auto speedOf = [&](std::uint16_t style) {
        return style < text.styles.size() ? static_cast<double>(text.styles[style].typingSpeed) : 1.0;
    };
    std::size_t pause = 0;
    double t = 0.0;
    // The pauses written before the character at `order` (they wait before it appears).
    const auto waitBefore = [&](std::uint32_t order) {
        while (pause < text.pauses.size() && text.pauses[pause].before <= order) {
            t += static_cast<double>(text.pauses[pause].seconds);
            ++pause;
        }
    };
    const auto add = [&](char32_t c, std::uint16_t style) {
        waitBefore(static_cast<std::uint32_t>(out.characters.size()));
        out.characters.push_back(c);
        out.appears.push_back(t);
        if (lettersPerSecond > 0.0) t += 1.0 / (lettersPerSecond * speedOf(style));
    };
    for (std::size_t p = 0; p < text.paragraphs.size(); ++p) {
        const RichParagraph& para = text.paragraphs[p];
        for (std::size_t i = 0; i < para.text.size(); ++i)
            add(para.text[i], i < para.styles.size() ? para.styles[i] : 0);
        if (p + 1 < text.paragraphs.size()) add(U'\n', para.breakStyle);
    }
    if (lettersPerSecond <= 0.0) {
        std::fill(out.appears.begin(), out.appears.end(), 0.0);
        return out;
    }
    // Pauses after the last character: typing goes on until they are over.
    const double last = out.appears.empty() ? 0.0 : out.appears.back();
    double after = 0.0;
    for (std::size_t i = pause; i < text.pauses.size(); ++i)
        after += static_cast<double>(text.pauses[i].seconds);
    out.duration = last + after;
    return out;
}

TypingProgress typingProgress(const TypingTimeline& timeline, double lettersPerSecond, double start, double now) {
    TypingProgress p;
    p.total = static_cast<std::uint32_t>(timeline.characters.size());
    if (lettersPerSecond <= 0.0 || start == kTypingSkipped) {
        p.shown = p.total;
        return p;
    }
    if (start < 0.0) { // not started yet: it starts at the end of this tick
        p.typing = true;
        return p;
    }
    const double elapsed = now - start;
    // Characters that have appeared: those whose time has come.
    const auto end = std::upper_bound(timeline.appears.begin(), timeline.appears.end(), elapsed);
    p.shown = static_cast<std::uint32_t>(end - timeline.appears.begin());
    p.typing = elapsed < timeline.duration || p.shown < p.total;
    return p;
}

bool typingSoundFor(char32_t c) {
    if (c == kIconCharacter) return true;
    if (c == U' ' || c == U'\t' || c == U'\n' || c == 0x00A0 || c == 0x3000) return false;
    return !drawsNothing(c);
}

} // namespace px::text
