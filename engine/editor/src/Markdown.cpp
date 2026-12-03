#include "px/editor/Markdown.hpp"

#include <algorithm>
#include <cctype>

namespace px::editor::markdown {

namespace {

bool isSpace(char c) { return c == ' ' || c == '\t'; }
bool isPunct(char c) { return std::ispunct(static_cast<unsigned char>(c)) != 0; }
bool isWordChar(char c) {
    const auto u = static_cast<unsigned char>(c);
    return std::isalnum(u) != 0 || u >= 0x80;
}

std::string_view trimLeft(std::string_view s) {
    std::size_t i = 0;
    while (i < s.size() && isSpace(s[i])) ++i;
    return s.substr(i);
}

std::string_view trim(std::string_view s) {
    s = trimLeft(s);
    while (!s.empty() && (isSpace(s.back()) || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

std::size_t indentOf(std::string_view s) {
    std::size_t n = 0;
    for (const char c : s) {
        if (c == ' ') {
            ++n;
        } else if (c == '\t') {
            n += 4;
        } else {
            break;
        }
    }
    return n;
}

void add(std::vector<Span>& out, std::string text, unsigned style, const std::string& link) {
    if (text.empty()) return;
    if (!out.empty() && out.back().style == style && out.back().link == link) {
        out.back().text += text;
        return;
    }
    out.push_back({std::move(text), style, link});
}

// The index of the `close` that ends a run starting at `from`, or npos.
std::size_t findClosing(std::string_view s, std::size_t from, std::string_view close) {
    for (std::size_t i = from; i + close.size() <= s.size(); ++i) {
        if (s[i] == '\\') {
            ++i;
            continue;
        }
        if (s[i] == '`') { // code spans hide what is inside them
            const std::size_t end = s.find('`', i + 1);
            if (end == std::string_view::npos) return std::string_view::npos;
            i = end;
            continue;
        }
        if (s.substr(i, close.size()) == close) return i;
    }
    return std::string_view::npos;
}

// `[text](target)` at `i`: the end of the text and of the target, or false.
bool findLink(std::string_view s, std::size_t i, std::size_t& textEnd, std::size_t& targetEnd) {
    int depth = 0;
    for (std::size_t j = i; j < s.size(); ++j) {
        if (s[j] == '\\') {
            ++j;
        } else if (s[j] == '[') {
            ++depth;
        } else if (s[j] == ']') {
            if (--depth == 0) {
                if (j + 1 >= s.size() || s[j + 1] != '(') return false;
                int parens = 0;
                for (std::size_t k = j + 1; k < s.size(); ++k) {
                    if (s[k] == '(') ++parens;
                    if (s[k] == ')' && --parens == 0) {
                        textEnd = j;
                        targetEnd = k;
                        return true;
                    }
                }
                return false;
            }
        }
    }
    return false;
}

void inlineInto(std::string_view s, unsigned style, const std::string& link, std::vector<Span>& out) {
    std::string plain;
    const auto flush = [&] {
        add(out, std::move(plain), style, link);
        plain.clear();
    };
    for (std::size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        if (c == '\\' && i + 1 < s.size() && isPunct(s[i + 1])) {
            plain += s[++i];
            continue;
        }
        if (c == '`') {
            std::size_t run = 1;
            while (i + run < s.size() && s[i + run] == '`') ++run;
            const std::string fence(run, '`');
            const std::size_t end = s.find(fence, i + run);
            if (end != std::string_view::npos) {
                flush();
                std::string_view code = s.substr(i + run, end - i - run);
                if (code.size() >= 2 && code.front() == ' ' && code.back() == ' ') code = code.substr(1, code.size() - 2);
                add(out, std::string(code), style | kCode, link);
                i = end + run - 1;
                continue;
            }
        }
        if (c == '!' && i + 1 < s.size() && s[i + 1] == '[') {
            std::size_t textEnd = 0;
            std::size_t targetEnd = 0;
            if (findLink(s, i + 1, textEnd, targetEnd)) {
                // A picture inside a line: its description.
                flush();
                add(out, std::string(s.substr(i + 2, textEnd - i - 2)), style | kItalic, link);
                i = targetEnd;
                continue;
            }
        }
        if (c == '[') {
            std::size_t textEnd = 0;
            std::size_t targetEnd = 0;
            if (findLink(s, i, textEnd, targetEnd)) {
                flush();
                std::string target(trim(s.substr(textEnd + 2, targetEnd - textEnd - 2)));
                // A title after the target ("x.md \"Title\"") is left out.
                if (const auto space = target.find(' '); space != std::string::npos) target.resize(space);
                inlineInto(s.substr(i + 1, textEnd - i - 1), style, target, out);
                i = targetEnd;
                continue;
            }
        }
        if ((c == '*' || c == '_') && i + 1 < s.size() && s[i + 1] == c) {
            const std::string close(2, c);
            const std::size_t end = findClosing(s, i + 2, close);
            if (end != std::string_view::npos && end > i + 2 && !isSpace(s[i + 2])) {
                flush();
                inlineInto(s.substr(i + 2, end - i - 2), style | kBold, link, out);
                i = end + 1;
                continue;
            }
        }
        if (c == '*' || c == '_') {
            // Underscores only around words (not in snake_case names).
            const bool opens = i + 1 < s.size() && !isSpace(s[i + 1]) && (c == '*' || i == 0 || !isWordChar(s[i - 1]));
            if (opens) {
                std::size_t end = i + 1;
                while ((end = findClosing(s, end, std::string(1, c))) != std::string_view::npos) {
                    const bool closes = !isSpace(s[end - 1]) &&
                                        (c == '*' || end + 1 >= s.size() || !isWordChar(s[end + 1]));
                    if (closes && !(end + 1 < s.size() && s[end + 1] == c)) break;
                    ++end;
                }
                if (end != std::string_view::npos && end > i + 1) {
                    flush();
                    inlineInto(s.substr(i + 1, end - i - 1), style | kItalic, link, out);
                    i = end;
                    continue;
                }
            }
        }
        plain += c;
    }
    flush();
}

bool isFence(std::string_view trimmed) { return trimmed.starts_with("```") || trimmed.starts_with("~~~"); }

bool isHeading(std::string_view line, int& level, std::string_view& text) {
    std::size_t n = 0;
    while (n < line.size() && line[n] == '#') ++n;
    if (n == 0 || n > 6 || (n < line.size() && !isSpace(line[n]))) return false;
    level = static_cast<int>(n);
    text = trim(line.substr(n));
    while (!text.empty() && text.back() == '#') text.remove_suffix(1);
    text = trim(text);
    return true;
}

bool isRule(std::string_view trimmed) {
    if (trimmed.size() < 3) return false;
    const char c = trimmed[0];
    if (c != '-' && c != '*' && c != '_') return false;
    return std::all_of(trimmed.begin(), trimmed.end(), [c](char x) { return x == c || isSpace(x); });
}

// "- text", "* text", "1. text": the marker ("" for bullets) and the text.
bool isListItem(std::string_view trimmed, std::string& marker, std::string_view& text) {
    if (trimmed.size() >= 2 && (trimmed[0] == '-' || trimmed[0] == '*' || trimmed[0] == '+') && isSpace(trimmed[1])) {
        marker.clear();
        text = trim(trimmed.substr(2));
        return true;
    }
    std::size_t n = 0;
    while (n < trimmed.size() && n < 9 && std::isdigit(static_cast<unsigned char>(trimmed[n])) != 0) ++n;
    if (n > 0 && n + 1 < trimmed.size() && (trimmed[n] == '.' || trimmed[n] == ')') && isSpace(trimmed[n + 1])) {
        marker = std::string(trimmed.substr(0, n)) + ".";
        text = trim(trimmed.substr(n + 2));
        return true;
    }
    return false;
}

bool isImageLine(std::string_view trimmed, std::string& alt, std::string& path) {
    if (!trimmed.starts_with("![")) return false;
    std::size_t textEnd = 0;
    std::size_t targetEnd = 0;
    if (!findLink(trimmed, 1, textEnd, targetEnd) || targetEnd + 1 != trimmed.size()) return false;
    alt = std::string(trimmed.substr(2, textEnd - 2));
    path = std::string(trim(trimmed.substr(textEnd + 2, targetEnd - textEnd - 2)));
    if (const auto space = path.find(' '); space != std::string::npos) path.resize(space);
    return true;
}

std::vector<std::string_view> tableCells(std::string_view line) {
    line = trim(line);
    if (line.starts_with('|')) line.remove_prefix(1);
    if (line.ends_with('|') && !line.ends_with("\\|")) line.remove_suffix(1);
    std::vector<std::string_view> cells;
    std::size_t start = 0;
    bool code = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        if (line[i] == '\\') {
            ++i;
        } else if (line[i] == '`') {
            code = !code;
        } else if (line[i] == '|' && !code) {
            cells.push_back(trim(line.substr(start, i - start)));
            start = i + 1;
        }
    }
    cells.push_back(trim(line.substr(start)));
    return cells;
}

bool isSeparatorRow(std::string_view line) {
    bool dash = false;
    for (const char c : line) {
        if (c == '-') {
            dash = true;
        } else if (c != '|' && c != ':' && !isSpace(c)) {
            return false;
        }
    }
    return dash;
}

// Does this line start a block other than a paragraph?
bool startsBlock(std::string_view line) {
    const std::string_view t = trim(line);
    int level = 0;
    std::string_view text;
    std::string marker;
    std::string alt;
    std::string path;
    return isFence(t) || isHeading(t, level, text) || t.starts_with('|') || t.starts_with('>') || isRule(t) ||
           isListItem(t, marker, text) || isImageLine(t, alt, path);
}

} // namespace

std::vector<Span> parseInline(std::string_view text) {
    std::vector<Span> out;
    inlineInto(text, kPlain, {}, out);
    return out;
}

std::string plainText(const std::vector<Span>& spans) {
    std::string s;
    for (const Span& span : spans) s += span.text;
    return s;
}

std::string slug(std::string_view heading) {
    std::string out;
    for (const char c : heading) {
        const auto u = static_cast<unsigned char>(c);
        if (u >= 0x80 || std::isalnum(u) != 0 || c == '_' || c == '-') {
            out += u < 0x80 ? static_cast<char>(std::tolower(u)) : c;
        } else if (c == ' ') {
            out += '-';
        }
    }
    return out;
}

Document parse(std::string_view text) {
    std::vector<std::string_view> lines;
    for (std::size_t start = 0; start <= text.size();) {
        std::size_t end = text.find('\n', start);
        if (end == std::string_view::npos) end = text.size();
        std::string_view line = text.substr(start, end - start);
        if (line.ends_with('\r')) line.remove_suffix(1);
        lines.push_back(line);
        start = end + 1;
    }

    Document doc;
    std::vector<std::size_t> listIndents; // indents of the list items that are open
    bool lastWasItem = false;             // the previous line belongs to a list item
    std::size_t i = 0;
    while (i < lines.size()) {
        const std::string_view line = lines[i];
        const std::string_view t = trim(line);
        if (t.empty()) {
            lastWasItem = false;
            ++i;
            continue;
        }
        const std::size_t indent = indentOf(line);
        int level = 0;
        std::string_view headingText;
        std::string marker;
        std::string_view itemText;
        std::string alt;
        std::string path;

        if (isFence(t)) {
            Block b;
            b.kind = BlockKind::Code;
            const std::string_view fence = t.substr(0, 3);
            ++i;
            std::string code;
            while (i < lines.size() && !trim(lines[i]).starts_with(fence)) {
                std::string_view l = lines[i];
                const std::size_t strip = std::min(indent, indentOf(l));
                l.remove_prefix(std::min(strip, l.size()));
                code += l;
                code += '\n';
                ++i;
            }
            if (!code.empty()) code.pop_back();
            b.text = std::move(code);
            ++i; // the closing fence
            doc.blocks.push_back(std::move(b));
            lastWasItem = false;
            continue;
        }
        if (isHeading(t, level, headingText)) {
            Block b;
            b.kind = BlockKind::Heading;
            b.level = level;
            b.spans = parseInline(headingText);
            b.anchor = slug(plainText(b.spans));
            if (level == 1 && doc.title.empty()) doc.title = plainText(b.spans);
            doc.blocks.push_back(std::move(b));
            listIndents.clear();
            lastWasItem = false;
            ++i;
            continue;
        }
        if (t.starts_with('|')) {
            Block b;
            b.kind = BlockKind::Table;
            while (i < lines.size() && trim(lines[i]).starts_with('|')) {
                if (!isSeparatorRow(trim(lines[i]))) {
                    std::vector<std::vector<Span>> row;
                    for (const std::string_view cell : tableCells(lines[i])) row.push_back(parseInline(cell));
                    b.rows.push_back(std::move(row));
                }
                ++i;
            }
            doc.blocks.push_back(std::move(b));
            lastWasItem = false;
            continue;
        }
        if (t.starts_with('>')) {
            std::string joined;
            while (i < lines.size() && trim(lines[i]).starts_with('>')) {
                const std::string_view q = trim(trim(lines[i]).substr(1));
                if (!joined.empty()) joined += ' ';
                joined += q;
                ++i;
            }
            Block b;
            b.kind = BlockKind::Quote;
            b.spans = parseInline(joined);
            doc.blocks.push_back(std::move(b));
            lastWasItem = false;
            continue;
        }
        if (isRule(t) && !isListItem(t, marker, itemText)) {
            Block rule;
            rule.kind = BlockKind::Rule;
            doc.blocks.push_back(std::move(rule));
            listIndents.clear();
            lastWasItem = false;
            ++i;
            continue;
        }
        if (isImageLine(t, alt, path)) {
            Block b;
            b.kind = BlockKind::Image;
            b.alt = std::move(alt);
            b.text = std::move(path);
            doc.blocks.push_back(std::move(b));
            lastWasItem = false;
            ++i;
            continue;
        }
        if (isListItem(t, marker, itemText)) {
            while (!listIndents.empty() && listIndents.back() >= indent) listIndents.pop_back();
            Block b;
            b.kind = BlockKind::ListItem;
            b.level = static_cast<int>(listIndents.size());
            b.marker = marker;
            listIndents.push_back(indent);
            std::string joined(itemText);
            ++i;
            // The item's text goes on over the next lines until a blank line or another block.
            while (i < lines.size() && !trim(lines[i]).empty() && !startsBlock(lines[i])) {
                joined += ' ';
                joined += trim(lines[i]);
                ++i;
            }
            b.spans = parseInline(joined);
            doc.blocks.push_back(std::move(b));
            lastWasItem = true;
            continue;
        }

        // A paragraph: lines until a blank line or another block.
        std::string joined(t);
        ++i;
        while (i < lines.size() && !trim(lines[i]).empty() && !startsBlock(lines[i])) {
            joined += ' ';
            joined += trim(lines[i]);
            ++i;
        }
        Block b;
        b.spans = parseInline(joined);
        if (indent > 0 && !listIndents.empty() && !lastWasItem) {
            // An indented paragraph after a list item belongs to it.
            while (listIndents.size() > 1 && listIndents.back() >= indent) listIndents.pop_back();
            b.kind = BlockKind::ListItem;
            b.level = static_cast<int>(listIndents.size()) - 1;
            b.marker = " "; // no bullet
        } else {
            listIndents.clear();
        }
        doc.blocks.push_back(std::move(b));
        lastWasItem = false;
    }
    return doc;
}

} // namespace px::editor::markdown
