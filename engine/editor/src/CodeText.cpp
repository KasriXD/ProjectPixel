#include "px/editor/CodeText.hpp"

#include "px/editor/LuauSyntax.hpp"

#include <algorithm>
#include <cctype>

namespace px::editor::code {

namespace {

constexpr std::size_t kMaxUndo = 400;

bool isContinuation(char c) { return (static_cast<unsigned char>(c) & 0xC0) == 0x80; }

std::string_view leadingSpaces(std::string_view s) {
    std::size_t n = 0;
    while (n < s.size() && (s[n] == ' ' || s[n] == '\t')) ++n;
    return s.substr(0, n);
}

std::string_view trimmed(std::string_view s) {
    s.remove_prefix(leadingSpaces(s).size());
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    return s;
}

char closerOf(char c) {
    switch (c) {
        case '(': return ')';
        case '[': return ']';
        case '{': return '}';
        case '"': return '"';
        case '\'': return '\'';
        case '`': return '`';
        default: return 0;
    }
}

bool equalsFolded(char a, char b, bool matchCase) {
    if (matchCase) return a == b;
    return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
}

} // namespace

CodeText::CodeText() : m_lines{std::string()} {}

CodeText::CodeText(std::string_view text) { setText(text); }

void CodeText::setText(std::string_view text) {
    m_lines.clear();
    std::size_t start = 0;
    while (true) {
        const std::size_t end = text.find('\n', start);
        std::string_view line = text.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        // Tabs become spaces: the editor indents with spaces.
        std::string expanded;
        for (const char c : line) {
            if (c == '\t') {
                expanded.append(kIndent.size() - expanded.size() % kIndent.size(), ' ');
            } else {
                expanded += c;
            }
        }
        m_lines.push_back(std::move(expanded));
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    m_cursor = m_anchor = {};
    m_wantedColumn = -1;
    m_undo.clear();
    m_redo.clear();
    m_lastEdit = EditKind::Other;
    changed();
}

std::string CodeText::text() const {
    std::string out;
    for (std::size_t i = 0; i < m_lines.size(); ++i) {
        if (i > 0) out += '\n';
        out += m_lines[i];
    }
    return out;
}

void CodeText::changed() { ++m_version; }

// --- Cursor ---------------------------------------------------------------------------------------------

Position CodeText::clamp(Position p) const {
    p.line = std::clamp(p.line, 0, lineCount() - 1);
    const std::string& l = line(p.line);
    p.column = std::clamp(p.column, 0, static_cast<int>(l.size()));
    while (p.column > 0 && p.column < static_cast<int>(l.size()) && isContinuation(l[static_cast<std::size_t>(p.column)])) {
        --p.column;
    }
    return p;
}

std::pair<Position, Position> CodeText::selection() const {
    return m_cursor < m_anchor ? std::pair{m_cursor, m_anchor} : std::pair{m_anchor, m_cursor};
}

std::string CodeText::selectedText() const {
    const auto [a, b] = selection();
    return textIn(a, b);
}

std::string CodeText::textIn(Position from, Position to) const {
    from = clamp(from);
    to = clamp(to);
    if (to < from) std::swap(from, to);
    if (from.line == to.line) {
        return line(from.line).substr(static_cast<std::size_t>(from.column),
                                      static_cast<std::size_t>(to.column - from.column));
    }
    std::string out = line(from.line).substr(static_cast<std::size_t>(from.column));
    for (int l = from.line + 1; l < to.line; ++l) out += '\n' + line(l);
    out += '\n' + line(to.line).substr(0, static_cast<std::size_t>(to.column));
    return out;
}

void CodeText::setCursor(Position p, bool select) {
    m_cursor = clamp(p);
    if (!select) m_anchor = m_cursor;
    m_wantedColumn = -1;
    m_lastEdit = EditKind::Other;
}

void CodeText::select(Position anchor, Position cursor) {
    m_anchor = clamp(anchor);
    m_cursor = clamp(cursor);
    m_wantedColumn = -1;
    m_lastEdit = EditKind::Other;
}

void CodeText::selectAll() { select({0, 0}, {lineCount() - 1, static_cast<int>(m_lines.back().size())}); }

int CodeText::prevBoundary(Position p) const {
    const std::string& l = line(p.line);
    int c = p.column - 1;
    while (c > 0 && isContinuation(l[static_cast<std::size_t>(c)])) --c;
    return std::max(c, 0);
}

int CodeText::nextBoundary(Position p) const {
    const std::string& l = line(p.line);
    int c = p.column + 1;
    while (c < static_cast<int>(l.size()) && isContinuation(l[static_cast<std::size_t>(c)])) ++c;
    return std::min(c, static_cast<int>(l.size()));
}

void CodeText::moveLeft(bool select, bool word) {
    if (hasSelection() && !select) {
        setCursor(selection().first);
        return;
    }
    Position p = m_cursor;
    if (p.column == 0) {
        if (p.line > 0) p = {p.line - 1, static_cast<int>(line(p.line - 1).size())};
    } else if (word) {
        const std::string& l = line(p.line);
        int c = p.column;
        while (c > 0 && (l[static_cast<std::size_t>(c - 1)] == ' ')) --c;
        if (c > 0 && isIdentifierChar(l[static_cast<std::size_t>(c - 1)])) {
            while (c > 0 && isIdentifierChar(l[static_cast<std::size_t>(c - 1)])) --c;
        } else if (c > 0) {
            --c;
        }
        p.column = c;
    } else {
        p.column = prevBoundary(p);
    }
    setCursor(p, select);
}

void CodeText::moveRight(bool select, bool word) {
    if (hasSelection() && !select) {
        setCursor(selection().second);
        return;
    }
    Position p = m_cursor;
    const std::string& l = line(p.line);
    if (p.column >= static_cast<int>(l.size())) {
        if (p.line + 1 < lineCount()) p = {p.line + 1, 0};
    } else if (word) {
        int c = p.column;
        const int n = static_cast<int>(l.size());
        if (isIdentifierChar(l[static_cast<std::size_t>(c)])) {
            while (c < n && isIdentifierChar(l[static_cast<std::size_t>(c)])) ++c;
        } else {
            ++c;
        }
        while (c < n && l[static_cast<std::size_t>(c)] == ' ') ++c;
        p.column = c;
    } else {
        p.column = nextBoundary(p);
    }
    setCursor(p, select);
}

void CodeText::moveUp(bool select, int lines) {
    const int column = m_wantedColumn >= 0 ? m_wantedColumn : m_cursor.column;
    if (m_cursor.line == 0) {
        setCursor({0, 0}, select);
        return;
    }
    setCursor({std::max(0, m_cursor.line - lines), column}, select);
    m_wantedColumn = column;
}

void CodeText::moveDown(bool select, int lines) {
    const int column = m_wantedColumn >= 0 ? m_wantedColumn : m_cursor.column;
    if (m_cursor.line == lineCount() - 1) {
        setCursor({m_cursor.line, static_cast<int>(line(m_cursor.line).size())}, select);
        return;
    }
    setCursor({std::min(lineCount() - 1, m_cursor.line + lines), column}, select);
    m_wantedColumn = column;
}

void CodeText::moveHome(bool select) {
    const int first = static_cast<int>(leadingSpaces(line(m_cursor.line)).size());
    setCursor({m_cursor.line, m_cursor.column == first ? 0 : first}, select);
}

void CodeText::moveEnd(bool select) { setCursor({m_cursor.line, static_cast<int>(line(m_cursor.line).size())}, select); }
void CodeText::moveToStart(bool select) { setCursor({0, 0}, select); }
void CodeText::moveToEnd(bool select) {
    setCursor({lineCount() - 1, static_cast<int>(m_lines.back().size())}, select);
}

// --- Editing --------------------------------------------------------------------------------------------

void CodeText::beginEdit(EditKind kind, bool newWord) {
    // Typing (or deleting) on from where the last one ended is the same undo step,
    // up to the next word: a word and the spaces after it undo together.
    const bool merge = kind != EditKind::Other && kind == m_lastEdit && m_cursor == m_lastEditEnd && !hasSelection() &&
                       !newWord;
    if (!merge) {
        m_undo.push_back({m_lines, m_cursor, m_anchor});
        if (m_undo.size() > kMaxUndo) m_undo.erase(m_undo.begin());
    }
    m_redo.clear();
    m_lastEdit = kind;
}

void CodeText::eraseRange(Position from, Position to) {
    if (to < from) std::swap(from, to);
    std::string& first = m_lines[static_cast<std::size_t>(from.line)];
    const std::string tail = line(to.line).substr(static_cast<std::size_t>(to.column));
    first.resize(static_cast<std::size_t>(from.column));
    first += tail;
    m_lines.erase(m_lines.begin() + from.line + 1, m_lines.begin() + to.line + 1);
    m_cursor = m_anchor = from;
}

void CodeText::eraseSelection() {
    if (!hasSelection()) return;
    const auto [a, b] = selection();
    eraseRange(a, b);
}

void CodeText::insertRaw(std::string_view text) {
    std::string& l = m_lines[static_cast<std::size_t>(m_cursor.line)];
    const std::string tail = l.substr(static_cast<std::size_t>(m_cursor.column));
    l.resize(static_cast<std::size_t>(m_cursor.column));
    std::size_t start = 0;
    int lineIndex = m_cursor.line;
    while (true) {
        const std::size_t end = text.find('\n', start);
        std::string_view piece = text.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start);
        if (!piece.empty() && piece.back() == '\r') piece.remove_suffix(1);
        m_lines[static_cast<std::size_t>(lineIndex)] += piece;
        if (end == std::string_view::npos) break;
        m_lines.insert(m_lines.begin() + lineIndex + 1, std::string());
        ++lineIndex;
        start = end + 1;
    }
    m_cursor = {lineIndex, static_cast<int>(m_lines[static_cast<std::size_t>(lineIndex)].size())};
    m_lines[static_cast<std::size_t>(lineIndex)] += tail;
    m_anchor = m_cursor;
}

void CodeText::insert(std::string_view text) {
    beginEdit(EditKind::Other);
    eraseSelection();
    // Pasted tabs become spaces, like loaded ones.
    std::string expanded;
    for (const char c : text) {
        if (c == '\t') {
            expanded += kIndent;
        } else {
            expanded += c;
        }
    }
    insertRaw(expanded);
    m_wantedColumn = -1;
    m_lastEdit = EditKind::Other;
    changed();
}

void CodeText::setLineIndent(int lineIndex, int levels) {
    std::string& l = m_lines[static_cast<std::size_t>(lineIndex)];
    const int old = static_cast<int>(leadingSpaces(l).size());
    std::string indent;
    for (int i = 0; i < levels; ++i) indent += kIndent;
    l.replace(0, static_cast<std::size_t>(old), indent);
    const int delta = static_cast<int>(indent.size()) - old;
    if (m_cursor.line == lineIndex) m_cursor.column = std::max(0, m_cursor.column + delta);
    if (m_anchor.line == lineIndex) m_anchor.column = std::max(0, m_anchor.column + delta);
}

void CodeText::type(std::string_view ch) {
    if (ch.empty()) return;
    if (ch == "\n") {
        newline();
        return;
    }
    const char c = ch.size() == 1 ? ch[0] : 0;
    const char closer = closerOf(c);
    // A selection typed over with a bracket or quote is wrapped in it.
    if (closer != 0 && hasSelection()) {
        beginEdit(EditKind::Other);
        const auto [a, b] = selection();
        const std::string inner = textIn(a, b);
        eraseRange(a, b);
        insertRaw(std::string(1, c) + inner + closer);
        m_anchor = {a.line, a.column + 1};
        m_cursor = {m_cursor.line, m_cursor.column - 1};
        changed();
        return;
    }
    const std::string& l = line(m_cursor.line);
    const char next = m_cursor.column < static_cast<int>(l.size()) ? l[static_cast<std::size_t>(m_cursor.column)] : 0;
    const char prev = m_cursor.column > 0 ? l[static_cast<std::size_t>(m_cursor.column - 1)] : 0;
    // Typing the closing bracket or quote that is already there steps over it.
    if (!hasSelection() && c != 0 && next == c && (c == ')' || c == ']' || c == '}' || c == '"' || c == '\'' || c == '`')) {
        m_cursor.column += 1;
        m_anchor = m_cursor;
        m_lastEdit = EditKind::Other;
        return;
    }
    const bool wasCloser = closesBlock(trimmed(l));
    beginEdit(EditKind::Typing, c != ' ' && prev == ' ');
    eraseSelection();
    // Opening brackets and quotes get their closing one, unless a word follows (or,
    // for quotes, a word is just before: it's an apostrophe or the end of a string).
    const bool beforeSpace = next == 0 || next == ' ' || next == ')' || next == ']' || next == '}' || next == ',';
    const bool isQuote = c == '"' || c == '\'' || c == '`';
    if (closer != 0 && beforeSpace && !(isQuote && isIdentifierChar(prev))) {
        insertRaw(std::string(1, c) + closer);
        m_cursor.column -= 1;
        m_anchor = m_cursor;
    } else {
        insertRaw(ch);
    }
    // A line that becomes (or stops being) "end", "else", "}", ... gets its indentation from the blocks.
    const std::string_view now = trimmed(line(m_cursor.line));
    if (closesBlock(now) || wasCloser) {
        const std::vector<int> levels = indentLevels(m_lines);
        setLineIndent(m_cursor.line, levels[static_cast<std::size_t>(m_cursor.line)]);
        m_anchor = m_cursor;
    }
    m_lastEditEnd = m_cursor;
    m_wantedColumn = -1;
    changed();
}

void CodeText::newline() {
    beginEdit(EditKind::Other);
    eraseSelection();
    const int current = m_cursor.line;
    const std::string whole = line(current);
    const auto column = static_cast<std::size_t>(m_cursor.column);
    const char prev = column > 0 ? whole[column - 1] : 0;
    const char next = column < whole.size() ? whole[column] : 0;
    const bool betweenBrackets = (prev == '{' && next == '}') || (prev == '(' && next == ')') || (prev == '[' && next == ']');
    // The line left behind loses its trailing spaces; the rest moves down without its leading ones.
    std::string left = whole.substr(0, column);
    if (trimmed(left).empty()) {
        left.clear();
    } else {
        while (!left.empty() && left.back() == ' ') left.pop_back();
    }
    std::string rest = whole.substr(column);
    rest.erase(0, leadingSpaces(rest).size());
    m_lines[static_cast<std::size_t>(current)] = left;
    if (betweenBrackets) {
        // The closing bracket goes a line further down, the cursor on the empty line between.
        m_lines.insert(m_lines.begin() + current + 1, {std::string(), rest});
    } else {
        m_lines.insert(m_lines.begin() + current + 1, rest);
    }
    // Indentation from the blocks: the line just ended (if it closes one), the new one(s).
    const std::vector<int> levels = indentLevels(m_lines);
    m_cursor = m_anchor = {current, 0};
    if (closesBlock(trimmed(left))) setLineIndent(current, levels[static_cast<std::size_t>(current)]);
    setLineIndent(current + 1, levels[static_cast<std::size_t>(current + 1)]);
    if (betweenBrackets) setLineIndent(current + 2, levels[static_cast<std::size_t>(current + 2)]);
    m_cursor = m_anchor = {current + 1, static_cast<int>(leadingSpaces(line(current + 1)).size())};
    m_wantedColumn = -1;
    m_lastEdit = EditKind::Other;
    changed();
}

void CodeText::backspace(bool word) {
    if (hasSelection()) {
        beginEdit(EditKind::Other);
        eraseSelection();
        m_lastEdit = EditKind::Other;
        changed();
        return;
    }
    if (m_cursor == Position{0, 0}) return;
    beginEdit(EditKind::Deleting);
    const std::string& l = line(m_cursor.line);
    Position from = m_cursor;
    if (from.column == 0) {
        from = {from.line - 1, static_cast<int>(line(from.line - 1).size())};
    } else if (word) {
        Position save = m_cursor;
        moveLeft(false, true);
        from = m_cursor;
        m_cursor = m_anchor = save;
    } else if (leadingSpaces(l).size() >= static_cast<std::size_t>(m_cursor.column) && m_cursor.column > 0) {
        // In the indentation: back to the previous level.
        const int size = static_cast<int>(kIndent.size());
        from.column = ((m_cursor.column - 1) / size) * size;
    } else {
        from.column = prevBoundary(m_cursor);
        const char before = l[static_cast<std::size_t>(from.column)];
        const char after = m_cursor.column < static_cast<int>(l.size()) ? l[static_cast<std::size_t>(m_cursor.column)] : 0;
        if (closerOf(before) != 0 && closerOf(before) == after) {
            // An empty pair goes together.
            eraseRange(from, {m_cursor.line, m_cursor.column + 1});
            m_lastEditEnd = m_cursor;
            changed();
            return;
        }
    }
    eraseRange(from, m_cursor);
    m_lastEditEnd = m_cursor;
    m_wantedColumn = -1;
    changed();
}

void CodeText::deleteForward(bool word) {
    if (hasSelection()) {
        backspace();
        return;
    }
    const Position at = m_cursor;
    const Position end{lineCount() - 1, static_cast<int>(m_lines.back().size())};
    if (at == end) return;
    beginEdit(EditKind::Other);
    Position to = at;
    if (at.column >= static_cast<int>(line(at.line).size())) {
        to = {at.line + 1, 0};
    } else if (word) {
        moveRight(false, true);
        to = m_cursor;
        m_cursor = m_anchor = at;
    } else {
        to.column = nextBoundary(at);
    }
    eraseRange(at, to);
    m_lastEdit = EditKind::Other;
    changed();
}

std::pair<int, int> CodeText::selectedLines() const {
    auto [a, b] = selection();
    int last = b.line;
    if (b.column == 0 && b.line > a.line) --last; // a selection ending at a line's start leaves that line out
    return {a.line, last};
}

void CodeText::indent() {
    if (hasSelection() && selection().first.line != selection().second.line) {
        beginEdit(EditKind::Other);
        const auto [first, last] = selectedLines();
        for (int i = first; i <= last; ++i) {
            if (!trimmed(line(i)).empty()) m_lines[static_cast<std::size_t>(i)].insert(0, kIndent);
        }
        const int size = static_cast<int>(kIndent.size());
        for (Position* p : {&m_cursor, &m_anchor}) {
            if (p->line >= first && p->line <= last && !trimmed(line(p->line)).empty() && p->column > 0) p->column += size;
        }
        changed();
        return;
    }
    beginEdit(EditKind::Other);
    eraseSelection();
    const int size = static_cast<int>(kIndent.size());
    insertRaw(std::string(static_cast<std::size_t>(size - m_cursor.column % size), ' '));
    m_lastEdit = EditKind::Other;
    changed();
}

void CodeText::outdent() {
    beginEdit(EditKind::Other);
    const auto [first, last] = selectedLines();
    for (int i = first; i <= last; ++i) {
        std::string& l = m_lines[static_cast<std::size_t>(i)];
        const int remove = std::min(static_cast<int>(leadingSpaces(l).size()), static_cast<int>(kIndent.size()));
        l.erase(0, static_cast<std::size_t>(remove));
        for (Position* p : {&m_cursor, &m_anchor}) {
            if (p->line == i) p->column = std::max(0, p->column - remove);
        }
    }
    changed();
}

void CodeText::toggleComment() {
    beginEdit(EditKind::Other);
    const auto [first, last] = selectedLines();
    bool all = true;
    int column = 1 << 30;
    for (int i = first; i <= last; ++i) {
        const std::string_view t = trimmed(line(i));
        if (t.empty()) continue;
        all = all && t.starts_with("--");
        column = std::min(column, static_cast<int>(leadingSpaces(line(i)).size()));
    }
    if (column == 1 << 30) return;
    for (int i = first; i <= last; ++i) {
        std::string& l = m_lines[static_cast<std::size_t>(i)];
        if (trimmed(l).empty()) continue;
        int delta = 0;
        if (all) {
            const std::size_t at = leadingSpaces(l).size();
            const int remove = l.compare(at, 3, "-- ") == 0 ? 3 : 2;
            l.erase(at, static_cast<std::size_t>(remove));
            delta = -remove;
        } else {
            l.insert(static_cast<std::size_t>(column), "-- ");
            delta = 3;
        }
        for (Position* p : {&m_cursor, &m_anchor}) {
            if (p->line == i && p->column >= column) p->column = std::max(column, p->column + delta);
        }
    }
    changed();
}

void CodeText::formatIndentation() {
    beginEdit(EditKind::Other);
    const std::vector<int> levels = indentLevels(m_lines);
    for (int i = 0; i < lineCount(); ++i) {
        if (trimmed(line(i)).empty()) {
            m_lines[static_cast<std::size_t>(i)].clear();
            if (m_cursor.line == i) m_cursor.column = 0;
            if (m_anchor.line == i) m_anchor.column = 0;
        } else {
            setLineIndent(i, levels[static_cast<std::size_t>(i)]);
        }
    }
    m_cursor = clamp(m_cursor);
    m_anchor = clamp(m_anchor);
    changed();
}

void CodeText::deleteLines() {
    beginEdit(EditKind::Other);
    const auto [first, last] = selectedLines();
    m_lines.erase(m_lines.begin() + first, m_lines.begin() + last + 1);
    if (m_lines.empty()) m_lines.emplace_back();
    m_cursor = m_anchor = clamp({first, 0});
    changed();
}

void CodeText::duplicateLines() {
    beginEdit(EditKind::Other);
    const auto [first, last] = selectedLines();
    const std::vector<std::string> copy(m_lines.begin() + first, m_lines.begin() + last + 1);
    m_lines.insert(m_lines.begin() + last + 1, copy.begin(), copy.end());
    const int count = last - first + 1;
    m_cursor.line += count;
    m_anchor.line += count;
    changed();
}

// --- Undo -----------------------------------------------------------------------------------------------

bool CodeText::undo() {
    if (m_undo.empty()) return false;
    m_redo.push_back({m_lines, m_cursor, m_anchor});
    Snapshot s = std::move(m_undo.back());
    m_undo.pop_back();
    m_lines = std::move(s.lines);
    m_cursor = s.cursor;
    m_anchor = s.anchor;
    m_lastEdit = EditKind::Other;
    changed();
    return true;
}

bool CodeText::redo() {
    if (m_redo.empty()) return false;
    m_undo.push_back({m_lines, m_cursor, m_anchor});
    Snapshot s = std::move(m_redo.back());
    m_redo.pop_back();
    m_lines = std::move(s.lines);
    m_cursor = s.cursor;
    m_anchor = s.anchor;
    m_lastEdit = EditKind::Other;
    changed();
    return true;
}

// --- Find -----------------------------------------------------------------------------------------------

bool CodeText::matchesAt(Position p, std::string_view what, const FindOptions& options) const {
    const std::string& l = line(p.line);
    const auto at = static_cast<std::size_t>(p.column);
    if (what.empty() || at + what.size() > l.size()) return false;
    for (std::size_t i = 0; i < what.size(); ++i) {
        if (!equalsFolded(l[at + i], what[i], options.matchCase)) return false;
    }
    if (options.wholeWord) {
        if (at > 0 && isIdentifierChar(l[at - 1])) return false;
        if (at + what.size() < l.size() && isIdentifierChar(l[at + what.size()])) return false;
    }
    return true;
}

std::vector<std::pair<Position, Position>> CodeText::findAll(std::string_view what, const FindOptions& options) const {
    std::vector<std::pair<Position, Position>> found;
    if (what.empty() || what.find('\n') != std::string_view::npos) return found;
    for (int l = 0; l < lineCount(); ++l) {
        const int n = static_cast<int>(line(l).size());
        for (int c = 0; c + static_cast<int>(what.size()) <= n;) {
            if (matchesAt({l, c}, what, options)) {
                found.push_back({{l, c}, {l, c + static_cast<int>(what.size())}});
                c += static_cast<int>(what.size());
            } else {
                ++c;
            }
        }
    }
    return found;
}

bool CodeText::findNext(std::string_view what, const FindOptions& options, bool backwards) {
    const auto all = findAll(what, options);
    if (all.empty()) return false;
    const auto [selStart, selEnd] = selection();
    const std::pair<Position, Position>* pick = nullptr;
    if (!backwards) {
        for (const auto& m : all) {
            if (m.first >= selEnd && !(m.first == selStart && m.second == selEnd)) {
                pick = &m;
                break;
            }
        }
        if (pick == nullptr) pick = &all.front();
    } else {
        for (auto it = all.rbegin(); it != all.rend(); ++it) {
            if (it->first < selStart) {
                pick = &*it;
                break;
            }
        }
        if (pick == nullptr) pick = &all.back();
    }
    select(pick->first, pick->second);
    return true;
}

bool CodeText::replace(std::string_view what, std::string_view with, const FindOptions& options) {
    const auto [a, b] = selection();
    if (hasSelection() && a.line == b.line && b.column - a.column == static_cast<int>(what.size()) &&
        matchesAt(a, what, options)) {
        beginEdit(EditKind::Other);
        eraseRange(a, b);
        insertRaw(with);
        changed();
    }
    return findNext(what, options);
}

int CodeText::replaceAll(std::string_view what, std::string_view with, const FindOptions& options) {
    const auto all = findAll(what, options);
    if (all.empty()) return 0;
    beginEdit(EditKind::Other);
    // From the end, so earlier positions stay right.
    for (auto it = all.rbegin(); it != all.rend(); ++it) {
        std::string& l = m_lines[static_cast<std::size_t>(it->first.line)];
        l.replace(static_cast<std::size_t>(it->first.column), what.size(), with);
    }
    m_cursor = m_anchor = clamp(m_cursor);
    changed();
    return static_cast<int>(all.size());
}

// --- Reading --------------------------------------------------------------------------------------------

std::optional<std::pair<Position, Position>> CodeText::bracketPair() const {
    // Brackets in strings and comments do not count.
    std::vector<std::vector<Token>> tokens;
    LineState state;
    for (int i = 0; i < lineCount(); ++i) tokens.push_back(tokenizeLine(line(i), state));
    const auto bracketAt = [&](Position p) -> char {
        if (p.column < 0 || p.column >= static_cast<int>(line(p.line).size())) return 0;
        for (const Token& t : tokens[static_cast<std::size_t>(p.line)]) {
            if (t.kind == TokenKind::Operator && t.start == p.column && t.length == 1) {
                const char c = line(p.line)[static_cast<std::size_t>(p.column)];
                if (std::string_view("()[]{}").find(c) != std::string_view::npos) return c;
            }
        }
        return 0;
    };
    Position at = m_cursor;
    char c = bracketAt(at);
    if (c == 0) {
        at.column -= 1;
        c = bracketAt(at);
    }
    if (c == 0) return std::nullopt;
    const std::string_view opens = "([{";
    const std::string_view closes = ")]}";
    const bool forward = opens.find(c) != std::string_view::npos;
    const char want = forward ? closes[opens.find(c)] : opens[closes.find(c)];
    int depth = 0;
    Position p = at;
    while (true) {
        if (forward) {
            ++p.column;
            while (p.column >= static_cast<int>(line(p.line).size())) {
                if (++p.line >= lineCount()) return std::nullopt;
                p.column = 0;
                if (!line(p.line).empty()) break;
            }
        } else {
            --p.column;
            while (p.column < 0) {
                if (--p.line < 0) return std::nullopt;
                p.column = static_cast<int>(line(p.line).size()) - 1;
            }
        }
        const char here = bracketAt(p);
        if (here == c) {
            ++depth;
        } else if (here == want) {
            if (depth == 0) return std::pair{at, p};
            --depth;
        }
    }
}

std::pair<Position, Position> CodeText::wordAt(Position p) const {
    p = clamp(p);
    const std::string& l = line(p.line);
    int a = p.column;
    int b = p.column;
    while (a > 0 && isIdentifierChar(l[static_cast<std::size_t>(a - 1)])) --a;
    while (b < static_cast<int>(l.size()) && isIdentifierChar(l[static_cast<std::size_t>(b)])) ++b;
    return {{p.line, a}, {p.line, b}};
}

} // namespace px::editor::code
