#pragma once

#include "px/core/Color.hpp"
#include "px/core/Math.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Rich text (docs/text.md#rich-text): words in colours, bold, slanted,
// underlined or struck through, and little pictures (icons) inside a text,
// written with tags in square brackets:
//
//   "Find the [color=gold][b]golden key[/b][/color] [icon=key] to open the [i]door[/i]."
//
// A "[" that does not start a tag this knows is shown as written, so "[1]"
// and "[ok]" stay text; "[[" shows a "[" where a tag would otherwise start.
namespace px::text {

// The look of a stretch of rich text.
struct TextStyle {
    Color color{}; // the letters' colour, when hasColor (else the text's own)
    bool hasColor = false;
    bool bold = false;
    bool italic = false; // slanted
    bool underline = false;
    bool strike = false;    // a line through the middle
    std::int16_t icon = -1; // the character is a picture: RichText::icons[icon]

    bool operator==(const TextStyle&) const = default;
};

// A picture inside a text: [icon=NAME size=N tile=N rect=x,y,w,h].
struct IconRef {
    std::string name;  // a picture's or a tileset's name in the game's assets (or its id)
    float size = 0.0f; // how tall it is drawn, in the text's pixels (0: its own height)
    int tile = -1;     // a tileset's tile by number (-1: a whole picture)
    Rect rect{};       // a part of a picture, in its pixels (empty: all of it)

    bool operator==(const IconRef&) const = default;
};

// One paragraph (the text between new lines), as text layout reads it:
// carriage returns and control characters other than tabs left out, an
// icon as kIconCharacter.
struct RichParagraph {
    std::u32string text;
    std::vector<std::uint16_t> styles; // for each character: its look, RichText::styles[n]
};

struct RichText {
    std::vector<RichParagraph> paragraphs;
    std::vector<TextStyle> styles{TextStyle{}}; // [0]: the text's own look
    std::vector<IconRef> icons;

    // Whether everything has the text's own look (no tags took effect).
    [[nodiscard]] bool plain() const { return styles.size() <= 1; }
};

// What an icon is in a paragraph's characters (Unicode's "object replacement
// character": lines may break before and after it).
inline constexpr char32_t kIconCharacter = 0xFFFC;
// At most this many icons in one text: more [icon] tags are shown as written.
inline constexpr std::size_t kMaxRichIcons = 64;
// The largest icon, in the text's pixels.
inline constexpr float kMaxIconSize = 512.0f;

// Reads a text with tags. Never fails: what is not a tag is text.
[[nodiscard]] RichText parseRichText(std::string_view markup);
// A text without tags, in the same shape (a "[" is a "[").
[[nodiscard]] RichText plainRichText(std::string_view text);
// `text` written so that parseRichText shows it as it is: each "[" doubled.
// For words a player typed (a name) inside a rich text.
[[nodiscard]] std::string escapeRichText(std::string_view text);
// The words of a rich text without its tags (icons left out).
[[nodiscard]] std::string stripRichText(std::string_view markup);

// A colour by name ("red", "gold", ...) or "#rgb", "#rrggbb", "#rrggbbaa".
[[nodiscard]] std::optional<Color> parseTextColor(std::string_view text);
struct NamedColor {
    std::string_view name;
    Color color;
};
// The colour names [color=...] knows (for Studio's colour menu).
[[nodiscard]] std::span<const NamedColor> namedTextColors();

} // namespace px::text
