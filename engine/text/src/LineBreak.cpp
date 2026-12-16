#include "px/text/LineBreak.hpp"

#include "px/text/Unicode.hpp"

#include <initializer_list>

namespace px::text {
namespace {

using C = LineBreakClass;

bool in(C c, std::initializer_list<C> set) {
    for (C s : set) {
        if (c == s) return true;
    }
    return false;
}

struct Item {
    char32_t ch = 0;
    C raw = C::AL;         // after LB1
    C cls = C::AL;         // as the rules see it: a combining mark takes its base's class (LB9) or AL (LB10)
    bool absorbed = false; // LB9: a mark or joiner that goes with the character before it
    std::size_t base = 0;  // where its combining sequence starts
    bool eastAsian = false;
    bool pictograph = false;
};

} // namespace

std::vector<Break> lineBreaks(std::span<const char32_t> text) {
    const std::size_t n = text.size();
    std::vector<Break> out(n, Break::None);
    if (n == 0) return out;
    std::vector<Item> items(n);
    for (std::size_t i = 0; i < n; ++i) {
        Item& it = items[i];
        it.ch = text[i];
        const LineBreakProperties p = lineBreakProperties(text[i]);
        it.eastAsian = p.eastAsianWide;
        it.pictograph = p.pictograph;
        // LB1: classes the rules do not know.
        C c = p.cls;
        if (c == C::AI || c == C::SG || c == C::XX) {
            c = C::AL;
        } else if (c == C::SA) {
            const Category k = category(text[i]);
            c = k == Category::Mn || k == Category::Mc ? C::CM : C::AL;
        } else if (c == C::CJ) {
            c = C::NS;
        }
        it.raw = c;
        it.cls = c;
        it.base = i;
        if (c == C::CM || c == C::ZWJ) {
            // LB9: X (CM | ZWJ)* is X, unless X is a break or a space; LB10: otherwise AL.
            if (i > 0 && !in(items[i - 1].cls, {C::BK, C::CR, C::LF, C::NL, C::SP, C::ZW})) {
                it.absorbed = true;
                it.cls = items[i - 1].cls;
                it.base = items[i - 1].base;
            } else {
                it.cls = C::AL;
            }
        }
    }
    const auto before = [&](std::size_t k) -> std::ptrdiff_t {
        // The item before item k's combining sequence (-1: the start).
        return static_cast<std::ptrdiff_t>(items[k].base) - 1;
    };
    const auto nextAfter = [&](std::size_t i) -> std::ptrdiff_t {
        // The first item after item i's combining sequence (-1: the end).
        std::size_t m = i + 1;
        while (m < n && items[m].absorbed)
            ++m;
        return m < n ? static_cast<std::ptrdiff_t>(m) : -1;
    };
    // NU (NU | SY | IS)* ending at item k.
    const auto numberEndsAt = [&](std::ptrdiff_t k) {
        while (k >= 0) {
            const C c = items[static_cast<std::size_t>(k)].cls;
            if (c == C::NU) return true;
            if (c != C::SY && c != C::IS) return false;
            k = before(static_cast<std::size_t>(k));
        }
        return false;
    };
    const auto dotted = [&](std::size_t k) { return items[items[k].base].ch == 0x25CC; };
    const auto akLike = [&](std::size_t k) { return in(items[k].cls, {C::AK, C::AS}) || dotted(k); };

    for (std::size_t i = 1; i < n; ++i) {
        const Item& prev = items[i - 1];
        const Item& cur = items[i];
        const auto decide = [&]() -> Break {
            // LB4, LB5: after a line separator, a line ends (CR LF is one).
            if (prev.raw == C::BK) return Break::Mandatory;
            if (prev.raw == C::CR && cur.raw == C::LF) return Break::None;
            if (in(prev.raw, {C::CR, C::LF, C::NL})) return Break::Mandatory;
            // LB6, LB7: never before a line separator, a space or a zero width space.
            if (in(cur.raw, {C::BK, C::CR, C::LF, C::NL, C::SP, C::ZW})) return Break::None;
            // The last item before the spaces that come before this one.
            std::ptrdiff_t j = static_cast<std::ptrdiff_t>(i) - 1;
            while (j >= 0 && items[static_cast<std::size_t>(j)].raw == C::SP)
                --j;
            const bool hasBefore = j >= 0;
            const C pa = hasBefore ? items[static_cast<std::size_t>(j)].cls : C::XX;
            // LB8: after a zero width space (and spaces after it).
            if (hasBefore && items[static_cast<std::size_t>(j)].raw == C::ZW) return Break::Allowed;
            // LB8a: never after a zero width joiner.
            if (prev.raw == C::ZWJ) return Break::None;
            // LB9: marks stay with their letters.
            if (cur.absorbed) return Break::None;
            const C a = prev.cls;
            const C b = cur.cls;
            // LB11-LB13: word joiners, no-break spaces, closing punctuation.
            if (a == C::WJ || b == C::WJ) return Break::None;
            if (a == C::GL) return Break::None;
            if (b == C::GL && !in(a, {C::SP, C::BA, C::HY})) return Break::None;
            if (in(b, {C::CL, C::CP, C::EX, C::IS, C::SY})) return Break::None;
            // LB14: never after an opening bracket (and spaces after it).
            if (pa == C::OP) return Break::None;
            // LB15a: never after an opening quotation mark at the start of a quote.
            if (pa == C::QU && category(items[items[static_cast<std::size_t>(j)].base].ch) == Category::Pi) {
                const std::ptrdiff_t k = before(static_cast<std::size_t>(j));
                if (k < 0 || in(items[static_cast<std::size_t>(k)].cls,
                                {C::BK, C::CR, C::LF, C::NL, C::OP, C::QU, C::GL, C::SP, C::ZW})) {
                    return Break::None;
                }
            }
            // LB15b: never before a closing quotation mark at the end of a quote.
            if (b == C::QU && category(cur.ch) == Category::Pf) {
                const std::ptrdiff_t m = nextAfter(i);
                if (m < 0 ||
                    in(items[static_cast<std::size_t>(m)].cls, {C::SP, C::GL, C::WJ, C::CL, C::QU, C::CP, C::EX, C::IS,
                                                                C::SY, C::BK, C::CR, C::LF, C::NL, C::ZW})) {
                    return Break::None;
                }
            }
            // LB16, LB17.
            if (in(pa, {C::CL, C::CP}) && b == C::NS) return Break::None;
            if (pa == C::B2 && b == C::B2) return Break::None;
            // LB18: after spaces.
            if (a == C::SP) return Break::Allowed;
            // LB19, LB20: quotation marks; contingent breaks.
            if (a == C::QU || b == C::QU) return Break::None;
            if (a == C::CB || b == C::CB) return Break::Allowed;
            // LB21: not before hyphens, small kana and the like; not after BB.
            if (in(b, {C::BA, C::HY, C::NS}) || a == C::BB) return Break::None;
            // LB21a: not after a Hebrew letter and a hyphen.
            if (in(a, {C::HY, C::BA})) {
                const std::ptrdiff_t k = before(i - 1);
                if (k >= 0 && items[static_cast<std::size_t>(k)].cls == C::HL) return Break::None;
            }
            // LB21b, LB22.
            if (a == C::SY && b == C::HL) return Break::None;
            if (b == C::IN) return Break::None;
            // LB23, LB23a, LB24: letters, numbers and their prefixes and suffixes.
            if ((in(a, {C::AL, C::HL}) && b == C::NU) || (a == C::NU && in(b, {C::AL, C::HL}))) return Break::None;
            if ((a == C::PR && in(b, {C::ID, C::EB, C::EM})) || (in(a, {C::ID, C::EB, C::EM}) && b == C::PO)) {
                return Break::None;
            }
            if ((in(a, {C::PR, C::PO}) && in(b, {C::AL, C::HL})) || (in(a, {C::AL, C::HL}) && in(b, {C::PR, C::PO}))) {
                return Break::None;
            }
            // LB25, as tailored in UAX #14's example 7: numbers stay whole.
            if (in(a, {C::PR, C::PO}) && b == C::NU) return Break::None;
            if (in(a, {C::PR, C::PO}) && in(b, {C::OP, C::HY})) {
                const std::ptrdiff_t m = nextAfter(i);
                if (m >= 0 && items[static_cast<std::size_t>(m)].cls == C::NU) return Break::None;
            }
            if (in(a, {C::OP, C::HY}) && b == C::NU) return Break::None;
            if (in(b, {C::NU, C::SY, C::IS, C::CL, C::CP}) && numberEndsAt(static_cast<std::ptrdiff_t>(i) - 1)) {
                return Break::None;
            }
            if (in(b, {C::PO, C::PR})) {
                const std::ptrdiff_t k = in(a, {C::CL, C::CP}) ? before(i - 1) : static_cast<std::ptrdiff_t>(i) - 1;
                if (numberEndsAt(k)) return Break::None;
            }
            // LB26, LB27: Korean syllables.
            if ((a == C::JL && in(b, {C::JL, C::JV, C::H2, C::H3})) ||
                (in(a, {C::JV, C::H2}) && in(b, {C::JV, C::JT})) || (in(a, {C::JT, C::H3}) && b == C::JT)) {
                return Break::None;
            }
            if ((in(a, {C::JL, C::JV, C::JT, C::H2, C::H3}) && b == C::PO) ||
                (a == C::PR && in(b, {C::JL, C::JV, C::JT, C::H2, C::H3}))) {
                return Break::None;
            }
            // LB28: between letters.
            if (in(a, {C::AL, C::HL}) && in(b, {C::AL, C::HL})) return Break::None;
            // LB28a: inside orthographic syllables of Brahmic scripts.
            const bool bAk = in(b, {C::AK, C::AS}) || dotted(i);
            if (a == C::AP && bAk) return Break::None;
            if (akLike(i - 1) && in(b, {C::VF, C::VI})) return Break::None;
            if (a == C::VI && (b == C::AK || dotted(i))) {
                const std::ptrdiff_t k = before(i - 1);
                if (k >= 0 && akLike(static_cast<std::size_t>(k))) return Break::None;
            }
            if (akLike(i - 1) && bAk) {
                const std::ptrdiff_t m = nextAfter(i);
                if (m >= 0 && items[static_cast<std::size_t>(m)].cls == C::VF) return Break::None;
            }
            // LB29, LB30.
            if (a == C::IS && in(b, {C::AL, C::HL})) return Break::None;
            if (in(a, {C::AL, C::HL, C::NU}) && b == C::OP && !cur.eastAsian) return Break::None;
            if (a == C::CP && !items[prev.base].eastAsian && in(b, {C::AL, C::HL, C::NU})) return Break::None;
            // LB30a: flags are pairs of regional indicators.
            if (a == C::RI && b == C::RI) {
                std::size_t count = 0;
                for (std::ptrdiff_t k = static_cast<std::ptrdiff_t>(i) - 1;
                     k >= 0 && items[static_cast<std::size_t>(k)].cls == C::RI;
                     k = before(static_cast<std::size_t>(k))) {
                    ++count;
                }
                if (count % 2 == 1) return Break::None;
            }
            // LB30b: emoji with skin tones.
            if (b == C::EM) {
                const Item& base = items[prev.base];
                if (a == C::EB || (base.pictograph && category(base.ch) == Category::Cn)) return Break::None;
            }
            // LB31: everywhere else.
            return Break::Allowed;
        };
        out[i] = decide();
    }
    return out;
}

} // namespace px::text
