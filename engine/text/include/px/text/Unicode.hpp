#pragma once

#include <cstdint>
#include <span>
#include <string_view>

// The few properties of characters that putting text in order and joining
// letters need (docs/text.md#right-to-left-and-joined-letters), from the
// Unicode Character Database (tools/generate_unicode_tables.py).
namespace px::text {

// Unicode's bidirectional classes (UAX #9, table 4).
enum class BidiClass : std::uint8_t {
    L,
    R,
    AL,
    EN,
    ES,
    ET,
    AN,
    CS,
    NSM,
    BN,
    B,
    S,
    WS,
    ON,
    LRE,
    LRO,
    RLE,
    RLO,
    PDF,
    LRI,
    RLI,
    FSI,
    PDI
};

// General categories (Cn first: unassigned).
enum class Category : std::uint8_t {
    Cn,
    Lu,
    Ll,
    Lt,
    Lm,
    Lo,
    Mn,
    Mc,
    Me,
    Nd,
    Nl,
    No,
    Pc,
    Pd,
    Ps,
    Pe,
    Pi,
    Pf,
    Po,
    Sm,
    Sc,
    Sk,
    So,
    Zs,
    Zl,
    Zp,
    Cc,
    Cf,
    Cs,
    Co
};

// How a letter joins its neighbours (Arabic, Syriac, N'Ko, Mongolian...).
enum class Joining : std::uint8_t {
    None,        // U: never joins
    Causing,     // C: makes both neighbours join (the tatweel, a zero width joiner)
    Dual,        // D: joins on both sides
    Right,       // R: joins only to the letter before it (on its right in Arabic)
    Left,        // L: joins only to the letter after it
    Transparent, // T: marks: letters join across them
};

// A script by number; scriptCode() gives its ISO 15924 code ("Arab").
using Script = std::uint8_t;
inline constexpr Script kScriptUnknown = 0;   // Zzzz
inline constexpr Script kScriptCommon = 1;    // Zyyy: spaces, digits, punctuation
inline constexpr Script kScriptInherited = 2; // Zinh: marks that take the script before them

[[nodiscard]] BidiClass bidiClass(char32_t c);
[[nodiscard]] Category category(char32_t c);
[[nodiscard]] Joining joining(char32_t c);
[[nodiscard]] Script script(char32_t c);
[[nodiscard]] std::string_view scriptCode(Script s);
// Whether a script is written right to left (it has letters of bidi class R or AL).
[[nodiscard]] bool rightToLeftScript(Script s);
// kScriptUnknown when there is no such script.
[[nodiscard]] Script scriptByCode(std::string_view code);
[[nodiscard]] int combiningClass(char32_t c);
// Characters drawn as nothing at all (Default_Ignorable_Code_Point: joiners,
// direction marks, variation selectors...).
[[nodiscard]] bool drawsNothing(char32_t c);
[[nodiscard]] bool isMark(char32_t c); // Mn, Mc, Me
// The mirror image of a character shown right to left ("(" for ")"), or 0.
[[nodiscard]] char32_t mirror(char32_t c);
enum class Bracket : std::uint8_t { None, Opening, Closing };
// Whether `c` is a bracket, and its pair.
[[nodiscard]] Bracket bracket(char32_t c, char32_t* pair = nullptr);
// The Unicode version the tables come from ("15.1.0").
// Canonical decomposition, one step (e acute -> e, acute accent). False: none.
// `second` is 0 for a character that becomes a single other one.
[[nodiscard]] bool decompose(char32_t c, char32_t& first, char32_t& second);
// The character two compose into (0: none; composition exclusions left out).
[[nodiscard]] char32_t compose(char32_t first, char32_t second);
// Arabic presentation forms, for fonts that have them but no joining rules.
enum class ArabicForm : std::uint8_t { Alone, Final, Initial, Medial };
// The presentation form of a letter (0: none). `second`: alef after lam (a lam-alef ligature).
[[nodiscard]] char32_t arabicForm(char32_t letter, ArabicForm form, char32_t second = 0);
[[nodiscard]] std::string_view unicodeVersion();

// Line_Break classes (UAX #14, docs/text.md#where-lines-break), in the
// order of tools/generate_unicode_tables.py's list.
enum class LineBreakClass : std::uint8_t {
    XX,
    BK,
    CR,
    LF,
    NL,
    SP,
    ZW,
    WJ,
    GL,
    CB,
    CM,
    ZWJ,
    BA,
    BB,
    B2,
    HY,
    CL,
    CP,
    EX,
    IN,
    NS,
    OP,
    QU,
    IS,
    NU,
    PO,
    PR,
    SY,
    AI,
    AL,
    CJ,
    EB,
    EM,
    H2,
    H3,
    HL,
    ID,
    JL,
    JV,
    JT,
    RI,
    SA,
    AK,
    AP,
    AS,
    VF,
    VI,
    SG
};
struct LineBreakProperties {
    LineBreakClass cls = LineBreakClass::XX;
    bool eastAsianWide = false; // East_Asian_Width F, W or H
    bool pictograph = false;    // Extended_Pictographic
};
[[nodiscard]] LineBreakProperties lineBreakProperties(char32_t c);

// What the shapers of Indian and South-East Asian scripts need to know of a
// letter (HarfBuzz's numbers, engine/text/src/ShaperIndic.cpp):
struct ShapingCategories {
    std::uint8_t indic = 0;     // its kind for the Indic, Khmer and Myanmar shapers (0: other)
    std::uint8_t position = 14; // where it goes in a syllable (14: wherever it is)
    std::uint8_t use = 0;       // its kind for the Universal Shaping Engine (0: other)
};
[[nodiscard]] ShapingCategories shapingCategories(char32_t c);
// Vowel letters followed by a sign that together look like another vowel: a
// dotted circle goes between them (Microsoft's list). `kept`: letters after
// the first that stay before the circle; `third` is 0 for a pair.
struct VowelConstraint {
    char32_t first = 0;
    char32_t second = 0;
    char32_t third = 0;
    std::uint8_t kept = 0;
};
// The sequences that start with `first` (none: empty).
[[nodiscard]] std::span<const VowelConstraint> vowelConstraints(char32_t first);

} // namespace px::text
