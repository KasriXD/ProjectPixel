#include "px/text/Bidi.hpp"

#include "px/text/Unicode.hpp"

#include <algorithm>
#include <array>

// The steps follow UAX #9 (https://www.unicode.org/reports/tr9/) in its own
// order; each is named by its rule so it can be checked against the text.
namespace px::text {
namespace {

using C = BidiClass;

constexpr int kMaxDepth = 125;

bool isIsolateInitiator(C c) { return c == C::LRI || c == C::RLI || c == C::FSI; }
bool isRemoved(C c) { // X9
    return c == C::RLE || c == C::LRE || c == C::RLO || c == C::LRO || c == C::PDF || c == C::BN;
}
bool isNeutralOrIsolate(C c) { // NI in N1 and N2
    return c == C::B || c == C::S || c == C::WS || c == C::ON || c == C::LRI || c == C::RLI || c == C::FSI ||
           c == C::PDI;
}

// P2-P3 over [from, to): 0 for L, 1 for R/AL, -1 when there is no strong letter.
// Text inside isolates is skipped (and so is anything after an unmatched
// PDI when `stopAtPdi` asks to stop there, as for FSI).
int firstStrong(std::span<const C> classes, std::size_t from, std::size_t to, bool stopAtPdi) {
    int depth = 0;
    for (std::size_t i = from; i < to; ++i) {
        const C c = classes[i];
        if (isIsolateInitiator(c)) {
            ++depth;
        } else if (c == C::PDI) {
            if (depth > 0) {
                --depth;
            } else if (stopAtPdi) {
                return -1;
            }
        } else if (depth == 0) {
            if (c == C::L) return 0;
            if (c == C::R || c == C::AL) return 1;
            if (c == C::B) return -1;
        }
    }
    return -1;
}

// BD9: the matching PDI of each isolate initiator (-1: none).
std::vector<int> matchIsolates(std::span<const C> classes) {
    std::vector<int> match(classes.size(), -1);
    std::vector<std::size_t> open;
    for (std::size_t i = 0; i < classes.size(); ++i) {
        const C c = classes[i];
        if (isIsolateInitiator(c)) {
            open.push_back(i);
        } else if (c == C::PDI && !open.empty()) {
            match[open.back()] = static_cast<int>(i);
            match[i] = static_cast<int>(open.back());
            open.pop_back();
        } else if (c == C::B) {
            open.clear();
        }
    }
    return match;
}

class Resolver {
public:
    Resolver(std::span<const char32_t> text, Direction direction) : m_text(text) {
        const std::size_t n = text.size();
        m_original.resize(n);
        for (std::size_t i = 0; i < n; ++i)
            m_original[i] = bidiClass(text[i]);
        m_classes = m_original;
        m_levels.assign(n, 0);
        m_match = matchIsolates(m_original);
        if (direction == Direction::LeftToRight) {
            m_paragraph = 0;
        } else if (direction == Direction::RightToLeft) {
            m_paragraph = 1;
        } else {
            m_paragraph = std::max(firstStrong(m_original, 0, n, false), 0);
        }
    }

    BidiParagraph run() {
        explicitLevels();
        m_explicit = m_levels; // sos and eos compare these, not levels already resolved
        for (const std::vector<std::size_t>& sequence : isolatingRunSequences())
            resolveSequence(sequence);
        // Removed characters take the level before them (they draw nothing).
        int previous = m_paragraph;
        for (std::size_t i = 0; i < m_levels.size(); ++i) {
            if (isRemoved(m_original[i])) {
                m_levels[i] = static_cast<std::uint8_t>(previous);
            } else {
                previous = m_levels[i];
            }
        }
        return {m_paragraph, std::move(m_levels)};
    }

private:
    struct Status {
        int level;
        C override; // ON: none, L or R
        bool isolate;
    };

    // X1-X8.
    void explicitLevels() {
        std::vector<Status> stack;
        stack.reserve(kMaxDepth + 2);
        stack.push_back({m_paragraph, C::ON, false});
        int overflowIsolates = 0;
        int overflowEmbeddings = 0;
        int validIsolates = 0;
        const auto nextOdd = [](int level) { return (level + 1) | 1; };
        const auto nextEven = [](int level) { return (level + 2) & ~1; };
        for (std::size_t i = 0; i < m_classes.size(); ++i) {
            const C c = m_original[i];
            switch (c) {
            case C::RLE:
            case C::LRE:
            case C::RLO:
            case C::LRO: {
                const bool rtl = c == C::RLE || c == C::RLO;
                const int level = rtl ? nextOdd(stack.back().level) : nextEven(stack.back().level);
                if (level <= kMaxDepth && overflowIsolates == 0 && overflowEmbeddings == 0) {
                    const C override = c == C::RLO ? C::R : (c == C::LRO ? C::L : C::ON);
                    stack.push_back({level, override, false});
                } else if (overflowIsolates == 0) {
                    ++overflowEmbeddings;
                }
                m_levels[i] = static_cast<std::uint8_t>(stack.back().level);
                break;
            }
            case C::RLI:
            case C::LRI:
            case C::FSI: {
                bool rtl = c == C::RLI;
                if (c == C::FSI) {
                    const std::size_t end = m_match[i] >= 0 ? static_cast<std::size_t>(m_match[i]) : m_classes.size();
                    rtl = firstStrong(m_original, i + 1, end, true) == 1;
                }
                m_levels[i] = static_cast<std::uint8_t>(stack.back().level);
                if (stack.back().override != C::ON) m_classes[i] = stack.back().override;
                const int level = rtl ? nextOdd(stack.back().level) : nextEven(stack.back().level);
                if (level <= kMaxDepth && overflowIsolates == 0 && overflowEmbeddings == 0) {
                    ++validIsolates;
                    stack.push_back({level, C::ON, true});
                } else {
                    ++overflowIsolates;
                }
                break;
            }
            case C::PDI:
                if (overflowIsolates > 0) {
                    --overflowIsolates;
                } else if (validIsolates > 0) {
                    overflowEmbeddings = 0;
                    while (!stack.back().isolate)
                        stack.pop_back();
                    stack.pop_back();
                    --validIsolates;
                }
                m_levels[i] = static_cast<std::uint8_t>(stack.back().level);
                if (stack.back().override != C::ON) m_classes[i] = stack.back().override;
                break;
            case C::PDF:
                if (overflowIsolates > 0) {
                    // nothing
                } else if (overflowEmbeddings > 0) {
                    --overflowEmbeddings;
                } else if (!stack.back().isolate && stack.size() >= 2) {
                    stack.pop_back();
                }
                m_levels[i] = static_cast<std::uint8_t>(stack.back().level);
                break;
            case C::B: m_levels[i] = static_cast<std::uint8_t>(m_paragraph); break;
            case C::BN: m_levels[i] = static_cast<std::uint8_t>(stack.back().level); break;
            default:
                m_levels[i] = static_cast<std::uint8_t>(stack.back().level);
                if (stack.back().override != C::ON) m_classes[i] = stack.back().override;
                break;
            }
        }
    }

    // X10 / BD13: level runs (removed characters ignored), joined across isolates.
    std::vector<std::vector<std::size_t>> isolatingRunSequences() {
        std::vector<std::vector<std::size_t>> runs;
        int runLevel = -1;
        for (std::size_t i = 0; i < m_classes.size(); ++i) {
            if (isRemoved(m_original[i])) continue;
            if (runs.empty() || m_levels[i] != runLevel) {
                runs.emplace_back();
                runLevel = m_levels[i];
            }
            runs.back().push_back(i);
        }
        std::vector<int> runStartingAt(m_classes.size(), -1);
        for (std::size_t r = 0; r < runs.size(); ++r)
            runStartingAt[runs[r].front()] = static_cast<int>(r);
        std::vector<std::vector<std::size_t>> sequences;
        for (std::size_t r = 0; r < runs.size(); ++r) {
            const std::size_t first = runs[r].front();
            if (m_original[first] == C::PDI && m_match[first] >= 0) continue; // joined to its initiator's
            std::vector<std::size_t> sequence = runs[r];
            for (;;) {
                const std::size_t last = sequence.back();
                if (!isIsolateInitiator(m_original[last]) || m_match[last] < 0) break;
                const int next = runStartingAt[static_cast<std::size_t>(m_match[last])];
                if (next < 0) break;
                const auto& run = runs[static_cast<std::size_t>(next)];
                sequence.insert(sequence.end(), run.begin(), run.end());
            }
            sequences.push_back(std::move(sequence));
        }
        return sequences;
    }

    int levelBefore(std::size_t index) const {
        for (std::size_t i = index; i-- > 0;) {
            if (!isRemoved(m_original[i])) return m_explicit[i];
        }
        return m_paragraph;
    }
    int levelAfter(std::size_t index) const {
        for (std::size_t i = index + 1; i < m_classes.size(); ++i) {
            if (!isRemoved(m_original[i])) return m_explicit[i];
        }
        return m_paragraph;
    }

    static C strongOf(C c) { // for N0-N2: numbers count as right to left
        if (c == C::EN || c == C::AN) return C::R;
        return c;
    }

    void resolveSequence(const std::vector<std::size_t>& seq) {
        const std::size_t n = seq.size();
        const int level = m_levels[seq.front()];
        const C sos = (std::max(level, levelBefore(seq.front())) % 2) != 0 ? C::R : C::L;
        const std::size_t last = seq.back();
        const int after = isIsolateInitiator(m_original[last]) ? m_paragraph : levelAfter(last);
        const C eos = (std::max(level, after) % 2) != 0 ? C::R : C::L;
        std::vector<C> t(n);
        for (std::size_t k = 0; k < n; ++k)
            t[k] = m_classes[seq[k]];

        // W1: marks take the class before them (ON after an isolate initiator or PDI).
        for (std::size_t k = 0; k < n; ++k) {
            if (t[k] != C::NSM) continue;
            if (k == 0) {
                t[k] = sos;
            } else {
                const C p = t[k - 1];
                t[k] = isIsolateInitiator(p) || p == C::PDI ? C::ON : p;
            }
        }
        // W2: European numbers after Arabic letters are Arabic numbers. W3: AL is R.
        {
            C strong = sos;
            for (std::size_t k = 0; k < n; ++k) {
                if (t[k] == C::L || t[k] == C::R || t[k] == C::AL) strong = t[k];
                if (t[k] == C::EN && strong == C::AL) t[k] = C::AN;
            }
            for (C& c : t) {
                if (c == C::AL) c = C::R;
            }
        }
        // W4: one separator between two numbers of the same kind joins them.
        for (std::size_t k = 1; k + 1 < n; ++k) {
            if (t[k] == C::ES && t[k - 1] == C::EN && t[k + 1] == C::EN) {
                t[k] = C::EN;
            } else if (t[k] == C::CS) {
                if (t[k - 1] == C::EN && t[k + 1] == C::EN)
                    t[k] = C::EN;
                else if (t[k - 1] == C::AN && t[k + 1] == C::AN)
                    t[k] = C::AN;
            }
        }
        // W5: terminators (%, $) next to European numbers are numbers.
        for (std::size_t k = 0; k < n; ++k) {
            if (t[k] != C::ET) continue;
            std::size_t end = k;
            while (end < n && t[end] == C::ET)
                ++end;
            const bool touches = (k > 0 && t[k - 1] == C::EN) || (end < n && t[end] == C::EN);
            if (touches) {
                for (std::size_t j = k; j < end; ++j)
                    t[j] = C::EN;
            }
            k = end - 1;
        }
        // W6: other separators and terminators are neutral.
        for (C& c : t) {
            if (c == C::ES || c == C::ET || c == C::CS) c = C::ON;
        }
        // W7: European numbers after left-to-right letters are left to right.
        {
            C strong = sos;
            for (std::size_t k = 0; k < n; ++k) {
                if (t[k] == C::L || t[k] == C::R) strong = t[k];
                if (t[k] == C::EN && strong == C::L) t[k] = C::L;
            }
        }
        const C embedding = (level % 2) != 0 ? C::R : C::L;
        resolveBrackets(seq, t, sos, embedding);
        // N1-N2: neutrals between letters of one direction take it; others the embedding's.
        for (std::size_t k = 0; k < n; ++k) {
            if (!isNeutralOrIsolate(t[k])) continue;
            std::size_t end = k;
            while (end < n && isNeutralOrIsolate(t[end]))
                ++end;
            const C before = k == 0 ? sos : strongOf(t[k - 1]);
            const C next = end == n ? eos : strongOf(t[end]);
            const C to = before == next ? before : embedding;
            for (std::size_t j = k; j < end; ++j)
                t[j] = to;
            k = end - 1;
        }
        // I1-I2.
        for (std::size_t k = 0; k < n; ++k) {
            int l = m_levels[seq[k]];
            if ((l % 2) == 0) {
                if (t[k] == C::R)
                    l += 1;
                else if (t[k] == C::AN || t[k] == C::EN)
                    l += 2;
            } else if (t[k] == C::L || t[k] == C::EN || t[k] == C::AN) {
                l += 1;
            }
            m_levels[seq[k]] = static_cast<std::uint8_t>(l);
        }
    }

    // BD16 and N0: bracket pairs take the direction of what they hold.
    void resolveBrackets(const std::vector<std::size_t>& seq, std::vector<C>& t, C sos, C embedding) {
        struct Opening {
            char32_t closer;
            std::size_t at;
        };
        std::vector<std::pair<std::size_t, std::size_t>> pairs;
        std::vector<Opening> stack;
        const auto canonical = [](char32_t c) -> char32_t {
            // U+2329/U+232A are canonically the same as U+3008/U+3009.
            if (c == 0x2329) return 0x3008;
            if (c == 0x232A) return 0x3009;
            return c;
        };
        for (std::size_t k = 0; k < seq.size(); ++k) {
            if (t[k] != C::ON) continue;
            char32_t pair = 0;
            const char32_t c = m_text[seq[k]];
            const Bracket b = bracket(c, &pair);
            if (b == Bracket::Opening) {
                if (stack.size() >= 63) break; // BD16: stop looking
                stack.push_back({canonical(pair), k});
            } else if (b == Bracket::Closing) {
                for (std::size_t s = stack.size(); s-- > 0;) {
                    if (stack[s].closer == canonical(c)) {
                        pairs.emplace_back(stack[s].at, k);
                        stack.resize(s);
                        break;
                    }
                }
            }
        }
        std::sort(pairs.begin(), pairs.end());
        for (const auto& [open, close] : pairs) {
            bool sameInside = false;
            bool oppositeInside = false;
            for (std::size_t k = open + 1; k < close; ++k) {
                const C s = strongOf(t[k]);
                if (s == embedding) {
                    sameInside = true;
                    break;
                }
                if (s == C::L || s == C::R) oppositeInside = true;
            }
            C to = C::ON;
            if (sameInside) {
                to = embedding;
            } else if (oppositeInside) {
                C before = sos;
                for (std::size_t k = open; k-- > 0;) {
                    const C s = strongOf(t[k]);
                    if (s == C::L || s == C::R) {
                        before = s;
                        break;
                    }
                }
                to = before != embedding ? before : embedding;
            }
            if (to == C::ON) continue;
            t[open] = to;
            t[close] = to;
            // Marks right after a bracket that changed follow it.
            // (Their class before W1: an override has already made them L or R.)
            for (std::size_t k = open + 1; k < seq.size() && m_classes[seq[k]] == C::NSM; ++k)
                t[k] = to;
            for (std::size_t k = close + 1; k < seq.size() && m_classes[seq[k]] == C::NSM; ++k)
                t[k] = to;
        }
    }

    std::span<const char32_t> m_text;
    std::vector<C> m_original;
    std::vector<C> m_classes;
    std::vector<std::uint8_t> m_levels;
    std::vector<std::uint8_t> m_explicit;
    std::vector<int> m_match;
    int m_paragraph = 0;
};

} // namespace

BidiParagraph resolveBidi(std::span<const char32_t> text, Direction direction) {
    if (text.empty()) return {direction == Direction::RightToLeft ? 1 : 0, {}};
    return Resolver(text, direction).run();
}

void applyLineLevels(std::span<const char32_t> text, std::span<std::uint8_t> levels, int paragraphLevel) {
    const std::size_t n = std::min(text.size(), levels.size());
    // L1: separators, and whitespace (with isolate controls and removed
    // characters) before them or at the end of the line.
    bool trailing = true;
    for (std::size_t i = n; i-- > 0;) {
        const C c = bidiClass(text[i]);
        if (c == C::S || c == C::B) {
            levels[i] = static_cast<std::uint8_t>(paragraphLevel);
            trailing = true;
        } else if (c == C::WS || isIsolateInitiator(c) || c == C::PDI || isRemoved(c)) {
            if (trailing) levels[i] = static_cast<std::uint8_t>(paragraphLevel);
        } else {
            trailing = false;
        }
    }
}

std::vector<int> visualOrder(std::span<const std::uint8_t> levels) {
    std::vector<int> order(levels.size());
    for (std::size_t i = 0; i < order.size(); ++i)
        order[i] = static_cast<int>(i);
    if (levels.empty()) return order;
    int highest = 0;
    int lowestOdd = 255;
    for (std::uint8_t l : levels) {
        highest = std::max<int>(highest, l);
        if ((l % 2) != 0) lowestOdd = std::min<int>(lowestOdd, l);
    }
    for (int level = highest; level >= lowestOdd; --level) {
        for (std::size_t i = 0; i < levels.size();) {
            if (levels[static_cast<std::size_t>(order[i])] < level) {
                // `order` is being rearranged: compare the levels of what is now at i.
                ++i;
                continue;
            }
            std::size_t end = i;
            while (end < levels.size() && levels[static_cast<std::size_t>(order[end])] >= level)
                ++end;
            std::reverse(order.begin() + static_cast<std::ptrdiff_t>(i),
                         order.begin() + static_cast<std::ptrdiff_t>(end));
            i = end;
        }
    }
    return order;
}

bool needsBidi(std::span<const char32_t> text) {
    for (char32_t c : text) {
        switch (bidiClass(c)) {
        case C::R:
        case C::AL:
        case C::AN:
        case C::RLE:
        case C::RLO:
        case C::RLI:
        case C::LRE:
        case C::LRO:
        case C::LRI:
        case C::FSI: return true;
        default: break;
        }
    }
    return false;
}

} // namespace px::text
