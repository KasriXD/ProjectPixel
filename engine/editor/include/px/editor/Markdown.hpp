#pragma once

#include <string>
#include <string_view>
#include <vector>

// The guides (docs/*.md) for Studio's guide reader: the part of Markdown they
// use, read into blocks of styled text. No HTML; anything not understood is
// shown as plain text.
namespace px::editor::markdown {

enum SpanStyle : unsigned {
    kPlain = 0,
    kBold = 1u << 0,
    kItalic = 1u << 1,
    kCode = 1u << 2,
};

struct Span {
    std::string text;
    unsigned style = kPlain;
    std::string link; // the target of a link ("studio.md#saving", "https://...", "#anchor"); empty otherwise
};

enum class BlockKind { Heading, Paragraph, ListItem, Code, Table, Image, Rule, Quote };

struct Block {
    BlockKind kind = BlockKind::Paragraph;
    int level = 0;           // Heading: 1 to 6; ListItem: nesting depth from 0
    std::string marker;      // ListItem: "1." numbered, "" a bullet, " " more of the item above (no bullet)
    std::vector<Span> spans; // Heading, Paragraph, ListItem, Quote
    std::string text;        // Code: the lines; Image: the path as written
    std::string alt;         // Image
    std::string anchor;      // Heading: the slug links use ("the-start-page")
    std::vector<std::vector<std::vector<Span>>> rows; // Table: cells by row, the header first
};

struct Document {
    std::string title; // the first level-1 heading
    std::vector<Block> blocks;
};

[[nodiscard]] Document parse(std::string_view text);
// Bold, italic, code, links and escapes in one line of text.
[[nodiscard]] std::vector<Span> parseInline(std::string_view text);
// A heading's anchor as links write it: lowercase, spaces to hyphens, most punctuation left out.
[[nodiscard]] std::string slug(std::string_view heading);
// The spans' text without styles.
[[nodiscard]] std::string plainText(const std::vector<Span>& spans);

} // namespace px::editor::markdown
