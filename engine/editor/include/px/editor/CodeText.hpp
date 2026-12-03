#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The text of a script in Studio's code editor (docs/studio.md#the-script-editor):
// lines, a cursor and selection, editing as a code editor does it (indentation,
// closing brackets, comments), undo, find and replace. No UI: Studio's
// CodeEditorView draws it and turns keys into these calls.
namespace px::editor::code {

// A place in the text: line and byte column, both from 0.
struct Position {
    int line = 0;
    int column = 0;
    auto operator<=>(const Position&) const = default;
};

struct FindOptions {
    bool matchCase = false;
    bool wholeWord = false;
};

class CodeText {
public:
    CodeText();
    explicit CodeText(std::string_view text);

    // Replaces everything (loading a file): the cursor goes to the start, undo is cleared.
    void setText(std::string_view text);
    [[nodiscard]] std::string text() const;
    [[nodiscard]] int lineCount() const { return static_cast<int>(m_lines.size()); }
    [[nodiscard]] const std::string& line(int index) const { return m_lines[static_cast<std::size_t>(index)]; }
    // Counts every change, so views know when to read the text again.
    [[nodiscard]] std::uint64_t version() const { return m_version; }

    // --- Cursor and selection ---
    [[nodiscard]] Position cursor() const { return m_cursor; }
    [[nodiscard]] Position anchor() const { return m_anchor; }
    [[nodiscard]] bool hasSelection() const { return m_cursor != m_anchor; }
    // The selection's start and end, in text order.
    [[nodiscard]] std::pair<Position, Position> selection() const;
    [[nodiscard]] std::string selectedText() const;
    // Moves the cursor (clamped to the text); with `select`, the anchor stays.
    void setCursor(Position p, bool select = false);
    void select(Position anchor, Position cursor);
    void selectAll();
    [[nodiscard]] Position clamp(Position p) const;

    void moveLeft(bool select, bool word = false);
    void moveRight(bool select, bool word = false);
    void moveUp(bool select, int lines = 1);
    void moveDown(bool select, int lines = 1);
    // Home goes to the first character of the line, then to its very start.
    void moveHome(bool select);
    void moveEnd(bool select);
    void moveToStart(bool select);
    void moveToEnd(bool select);

    // --- Editing (each is one undo step; typing a word is one step) ---
    // Puts text where the cursor is, replacing the selection (paste).
    void insert(std::string_view text);
    // One typed character, as a code editor does it: an opening bracket or quote
    // gets its closing one, typing a closing one that is already there steps over
    // it, and a selection typed over with a bracket or quote is wrapped in it.
    void type(std::string_view character);
    // Enter: a new line indented like this one, one level more after a line that
    // opens a block (then, do, function, repeat, {, ...); a line that closes one
    // (end, until, else, }) gets its indentation fixed first.
    void newline();
    // Backspace: the selection, else the character before the cursor (an empty
    // pair of brackets together, spaces back to the previous indentation level).
    void backspace(bool word = false);
    void deleteForward(bool word = false);
    // Tab: with a selection over lines, indents them; else spaces to the next level.
    void indent();
    // Shift+Tab: removes one level from the lines of the selection (or the cursor's line).
    void outdent();
    // Ctrl+/: "-- " in front of the lines, or taken away when every line has it.
    void toggleComment();
    // Re-indents every line from the blocks (then ... end, { ... }, ...).
    void formatIndentation();
    // Deletes the cursor's lines (Ctrl+Shift+K).
    void deleteLines();
    // Copies the cursor's lines below them (Ctrl+Shift+D).
    void duplicateLines();

    // --- Undo ---
    [[nodiscard]] bool canUndo() const { return !m_undo.empty(); }
    [[nodiscard]] bool canRedo() const { return !m_redo.empty(); }
    bool undo();
    bool redo();

    // --- Find and replace ---
    // Selects the next match after the cursor (or before it), going round the end.
    bool findNext(std::string_view what, const FindOptions& options, bool backwards = false);
    [[nodiscard]] std::vector<std::pair<Position, Position>> findAll(std::string_view what,
                                                                     const FindOptions& options) const;
    // Replaces the selection if it is a match, then selects the next one.
    bool replace(std::string_view what, std::string_view with, const FindOptions& options);
    // Every match, as one undo step; returns how many.
    int replaceAll(std::string_view what, std::string_view with, const FindOptions& options);

    // --- Reading ---
    // The bracket matching the one at the cursor or just before it.
    [[nodiscard]] std::optional<std::pair<Position, Position>> bracketPair() const;
    // The identifier around a position (start and end), empty if none.
    [[nodiscard]] std::pair<Position, Position> wordAt(Position p) const;
    [[nodiscard]] std::string textIn(Position from, Position to) const;
    // Indentation of each level (four spaces).
    static constexpr std::string_view kIndent = "    ";

private:
    struct Snapshot {
        std::vector<std::string> lines;
        Position cursor;
        Position anchor;
    };
    enum class EditKind { Other, Typing, Deleting };
    void beginEdit(EditKind kind, bool newWord = false);
    void changed();
    void eraseSelection();
    void insertRaw(std::string_view text);
    void eraseRange(Position from, Position to);
    void setLineIndent(int line, int levels);
    [[nodiscard]] int prevBoundary(Position p) const;
    [[nodiscard]] int nextBoundary(Position p) const;
    [[nodiscard]] bool matchesAt(Position p, std::string_view what, const FindOptions& options) const;
    [[nodiscard]] std::pair<int, int> selectedLines() const;

    std::vector<std::string> m_lines;
    Position m_cursor;
    Position m_anchor;
    int m_wantedColumn = -1; // keeps the column when moving up and down through short lines
    std::uint64_t m_version = 0;
    std::vector<Snapshot> m_undo;
    std::vector<Snapshot> m_redo;
    EditKind m_lastEdit = EditKind::Other;
    Position m_lastEditEnd{-1, -1};
};

} // namespace px::editor::code
