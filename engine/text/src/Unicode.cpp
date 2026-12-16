#include "px/text/Unicode.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <tuple>
#include <vector>

namespace px::text {
namespace {

#include "UnicodeTables.inc"

std::uint32_t rangeValue(char32_t c) {
    if (c > 0x10FFFF) c = 0x10FFFF;
    const auto it = std::upper_bound(kRangeStarts.begin(), kRangeStarts.end(), static_cast<std::uint32_t>(c));
    return kRangeValues[static_cast<std::size_t>(it - kRangeStarts.begin()) - 1];
}

} // namespace

BidiClass bidiClass(char32_t c) { return static_cast<BidiClass>(rangeValue(c) & 0x1F); }
Category category(char32_t c) { return static_cast<Category>((rangeValue(c) >> 5) & 0x1F); }
Joining joining(char32_t c) { return static_cast<Joining>((rangeValue(c) >> 10) & 0x7); }
Script script(char32_t c) { return static_cast<Script>((rangeValue(c) >> 16) & 0xFF); }
bool drawsNothing(char32_t c) { return ((rangeValue(c) >> 13) & 1) != 0; }

LineBreakProperties lineBreakProperties(char32_t c) {
    if (c > 0x10FFFF) c = 0x10FFFF;
    const auto it = std::upper_bound(kLineBreakStarts.begin(), kLineBreakStarts.end(), static_cast<std::uint32_t>(c));
    const std::uint8_t v = kLineBreakValues[static_cast<std::size_t>(it - kLineBreakStarts.begin()) - 1];
    return {static_cast<LineBreakClass>(v & 0x3F), (v & 0x40) != 0, (v & 0x80) != 0};
}

bool isMark(char32_t c) {
    const Category k = category(c);
    return k == Category::Mn || k == Category::Mc || k == Category::Me;
}

bool rightToLeftScript(Script s) {
    static const std::array<bool, 256> table = [] {
        std::array<bool, 256> t{};
        for (std::uint32_t v : kRangeValues) {
            const auto b = static_cast<BidiClass>(v & 0x1F);
            if (b == BidiClass::R || b == BidiClass::AL) t[(v >> 16) & 0xFF] = true;
        }
        // Unassigned code points in right-to-left blocks are R too; only real scripts count.
        t[kScriptUnknown] = false;
        t[kScriptCommon] = false;
        t[kScriptInherited] = false;
        return t;
    }();
    return table[s];
}

std::string_view scriptCode(Script s) { return s < kScriptCodes.size() ? kScriptCodes[s] : "Zzzz"; }

Script scriptByCode(std::string_view code) {
    for (std::size_t i = 0; i < kScriptCodes.size(); ++i) {
        if (code == kScriptCodes[i]) return static_cast<Script>(i);
    }
    return kScriptUnknown;
}

int combiningClass(char32_t c) {
    if (c > 0x10FFFF) return 0;
    const auto it = std::upper_bound(kCombiningStarts.begin(), kCombiningStarts.end(), static_cast<std::uint32_t>(c));
    return kCombiningValues[static_cast<std::size_t>(it - kCombiningStarts.begin()) - 1];
}

char32_t mirror(char32_t c) {
    const auto it = std::lower_bound(kMirrors.begin(), kMirrors.end(), static_cast<std::uint32_t>(c),
                                     [](const std::array<std::uint32_t, 2>& m, std::uint32_t v) { return m[0] < v; });
    return it != kMirrors.end() && (*it)[0] == c ? static_cast<char32_t>((*it)[1]) : 0;
}

Bracket bracket(char32_t c, char32_t* pair) {
    const auto it = std::lower_bound(kBrackets.begin(), kBrackets.end(), static_cast<std::uint32_t>(c),
                                     [](const std::array<std::uint32_t, 3>& m, std::uint32_t v) { return m[0] < v; });
    if (it == kBrackets.end() || (*it)[0] != c) return Bracket::None;
    if (pair != nullptr) *pair = static_cast<char32_t>((*it)[1]);
    return (*it)[2] == 1 ? Bracket::Opening : Bracket::Closing;
}

bool decompose(char32_t c, char32_t& first, char32_t& second) {
    const auto it = std::lower_bound(kDecompositions.begin(), kDecompositions.end(), static_cast<std::uint32_t>(c),
                                     [](const std::array<std::uint32_t, 3>& m, std::uint32_t v) { return m[0] < v; });
    if (it == kDecompositions.end() || (*it)[0] != c) return false;
    first = static_cast<char32_t>((*it)[1]);
    second = static_cast<char32_t>((*it)[2]);
    return true;
}

char32_t compose(char32_t first, char32_t second) {
    const std::array<std::uint32_t, 3> key{static_cast<std::uint32_t>(first), static_cast<std::uint32_t>(second), 0};
    const auto it = std::lower_bound(kCompositions.begin(), kCompositions.end(), key,
                                     [](const std::array<std::uint32_t, 3>& a, const std::array<std::uint32_t, 3>& b) {
                                         return a[0] != b[0] ? a[0] < b[0] : a[1] < b[1];
                                     });
    return it != kCompositions.end() && (*it)[0] == first && (*it)[1] == second ? static_cast<char32_t>((*it)[2]) : 0;
}

char32_t arabicForm(char32_t letter, ArabicForm form, char32_t second) {
    const std::array<std::uint32_t, 4> key{static_cast<std::uint32_t>(letter), static_cast<std::uint32_t>(second),
                                           static_cast<std::uint32_t>(form), 0};
    const auto it = std::lower_bound(kArabicForms.begin(), kArabicForms.end(), key,
                                     [](const std::array<std::uint32_t, 4>& a, const std::array<std::uint32_t, 4>& b) {
                                         return std::tie(a[0], a[1], a[2]) < std::tie(b[0], b[1], b[2]);
                                     });
    return it != kArabicForms.end() && (*it)[0] == key[0] && (*it)[1] == key[1] && (*it)[2] == key[2]
               ? static_cast<char32_t>((*it)[3])
               : 0;
}

std::string_view unicodeVersion() { return kUnicodeVersion; }

ShapingCategories shapingCategories(char32_t c) {
    if (c > 0x10FFFF) return {};
    const auto it = std::upper_bound(kShapingStarts.begin(), kShapingStarts.end(), static_cast<std::uint32_t>(c));
    const std::uint16_t v = kShapingValues[static_cast<std::size_t>(it - kShapingStarts.begin()) - 1];
    return {static_cast<std::uint8_t>(v & 0x3F), static_cast<std::uint8_t>((v >> 6) & 0xF),
            static_cast<std::uint8_t>(v >> 10)};
}

std::span<const VowelConstraint> vowelConstraints(char32_t first) {
    static const std::vector<VowelConstraint> all = [] {
        std::vector<VowelConstraint> v;
        for (const auto& k : kVowelConstraints) {
            v.push_back({static_cast<char32_t>(k[0]), static_cast<char32_t>(k[1]), static_cast<char32_t>(k[2]),
                         static_cast<std::uint8_t>(k[3])});
        }
        return v;
    }();
    const auto lo = std::lower_bound(all.begin(), all.end(), first,
                                     [](const VowelConstraint& a, char32_t f) { return a.first < f; });
    auto hi = lo;
    while (hi != all.end() && hi->first == first)
        ++hi;
    return {all.data() + (lo - all.begin()), static_cast<std::size_t>(hi - lo)};
}

} // namespace px::text
