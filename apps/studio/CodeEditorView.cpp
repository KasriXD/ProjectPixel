#include "CodeEditorView.hpp"

#include "Theme.hpp"
#include "UiHelpers.hpp"

#include "px/scripting/ApiReference.hpp"

#include <imgui_internal.h>
#include <imgui_stdlib.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <format>

namespace px::studio {

using editor::code::Completion;
using editor::code::CompletionKind;
using editor::code::Position;
using editor::code::TokenKind;

namespace {

int utf8Length(unsigned char c) {
    if (c < 0x80) return 1;
    if ((c & 0xe0) == 0xc0) return 2;
    if ((c & 0xf0) == 0xe0) return 3;
    if ((c & 0xf8) == 0xf0) return 4;
    return 1;
}

ImU32 tokenColor(TokenKind kind) {
    const ui::CodeColors& c = ui::codeColors();
    switch (kind) {
        case TokenKind::Plain: return c.plain;
        case TokenKind::Keyword: return c.keyword;
        case TokenKind::Constant: return c.constant;
        case TokenKind::Builtin: return c.builtin;
        case TokenKind::Number: return c.number;
        case TokenKind::String: return c.string;
        case TokenKind::Comment: return c.comment;
        case TokenKind::Operator: return c.op;
        case TokenKind::Function: return c.function;
        case TokenKind::Field: return c.field;
    }
    return c.plain;
}

struct KindLook {
    const char* letter;
    const char* word;
    ImU32 color;
};

KindLook kindLook(CompletionKind kind) {
    const ui::CodeColors& c = ui::codeColors();
    switch (kind) {
        case CompletionKind::Keyword: return {"k", "keyword", c.keyword};
        case CompletionKind::Global: return {"g", "global", c.builtin};
        case CompletionKind::Group: return {"G", "API", c.builtin};
        case CompletionKind::Function: return {"f", "function", c.function};
        case CompletionKind::Method: return {"m", "method", c.function};
        case CompletionKind::Property: return {"p", "property", c.field};
        case CompletionKind::Event: return {"e", "event", c.keyword};
        case CompletionKind::Component: return {"C", "component", c.constant};
        case CompletionKind::Field: return {"f", "field", c.field};
        case CompletionKind::Variable: return {"v", "name", c.plain};
    }
    return {"?", "", c.plain};
}

bool containsNoCase(std::string_view text, std::string_view what) {
    if (what.empty()) return true;
    const auto it = std::search(text.begin(), text.end(), what.begin(), what.end(), [](char a, char b) {
        return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
    });
    return it != text.end();
}

std::string_view trimmed(std::string_view s) {
    const std::size_t a = s.find_first_not_of(' ');
    return a == std::string_view::npos ? std::string_view{} : s.substr(a);
}

ImVec4 toVec4(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }

} // namespace

CodeEditorView::CodeEditorView() : m_source(editor::code::engineCompletionSource()) {}

void CodeEditorView::setText(std::string_view text) {
    m_text.setText(text);
    m_reportedVersion = m_text.version();
    closeSuggestions();
}

void CodeEditorView::reload(std::string_view text) {
    if (m_text.text() == text) return;
    const Position cursor = m_text.cursor();
    m_text.selectAll();
    m_text.insert(text);
    m_text.setCursor(cursor);
    m_reportedVersion = m_text.version();
    closeSuggestions();
}

bool CodeEditorView::takeChanged() {
    if (m_reportedVersion == m_text.version()) return false;
    m_reportedVersion = m_text.version();
    return true;
}

int CodeEditorView::cursorColumn() const {
    // Characters, not bytes, from 1.
    const std::string& line = m_text.line(m_text.cursor().line);
    int column = 1;
    for (int i = 0; i < m_text.cursor().column && i < static_cast<int>(line.size());
         i += utf8Length(static_cast<unsigned char>(line[static_cast<std::size_t>(i)]))) {
        ++column;
    }
    return column;
}

void CodeEditorView::gotoLine(int line) {
    m_text.setCursor({std::max(0, line - 1), 0});
    m_text.moveHome(false); // to the first character
    m_wantFocus = true;
    m_scrollToCursor = true;
    m_centreCursor = true;
    closeSuggestions();
}

void CodeEditorView::refreshCache() {
    if (m_cacheVersion == m_text.version()) return;
    m_cacheVersion = m_text.version();
    m_tokens.resize(static_cast<std::size_t>(m_text.lineCount()));
    editor::code::LineState state;
    m_widestLine = 0;
    for (int i = 0; i < m_text.lineCount(); ++i) {
        m_tokens[static_cast<std::size_t>(i)] = editor::code::tokenizeLine(m_text.line(i), state);
        m_widestLine = std::max(m_widestLine, m_text.line(i).size());
    }
}

void CodeEditorView::edited() {
    m_blinkStart = ImGui::GetTime();
    m_scrollToCursor = true;
}

void CodeEditorView::moved() {
    m_blinkStart = ImGui::GetTime();
    m_scrollToCursor = true;
}

// --- Suggestions ---

void CodeEditorView::closeSuggestions() {
    m_suggestions.clear();
    m_suggestIndex = 0;
    m_suggestTop = 0;
}

void CodeEditorView::updateSuggestions(bool force) {
    Position from;
    std::vector<Completion> list = editor::code::complete(m_text, m_source, from);
    const std::string word = m_text.textIn(from, m_text.cursor());
    if (!force) {
        if (!word.empty() && std::isdigit(static_cast<unsigned char>(word[0]))) list.clear();
        // Nothing to add to what is typed.
        if (list.size() == 1 && (list[0].label == word || list[0].insert == word)) list.clear();
    }
    m_suggestions = std::move(list);
    m_suggestFrom = from;
    m_suggestIndex = 0;
    m_suggestTop = 0;
}

void CodeEditorView::showSuggestions() { updateSuggestions(true); }

void CodeEditorView::acceptSuggestion() {
    if (m_suggestions.empty()) return;
    const Completion chosen = m_suggestions[static_cast<std::size_t>(std::clamp(m_suggestIndex, 0, static_cast<int>(m_suggestions.size()) - 1))];
    std::string insert = chosen.insert;
    int back = chosen.cursorBack;
    // The word may go on after the cursor ("addSc|ore"): it is replaced whole.
    Position to = m_text.cursor();
    const std::string& line = m_text.line(to.line);
    while (to.column < static_cast<int>(line.size()) && editor::code::isIdentifierChar(line[static_cast<std::size_t>(to.column)])) {
        ++to.column;
    }
    // Brackets that are already there are not added again.
    if (insert.ends_with("()") && to.column < static_cast<int>(line.size()) && line[static_cast<std::size_t>(to.column)] == '(') {
        insert.resize(insert.size() - 2);
        back = 0;
    }
    m_text.select(m_suggestFrom, to);
    m_text.insert(insert);
    for (int i = 0; i < back; ++i) m_text.moveLeft(false);
    closeSuggestions();
    edited();
}

// --- Typing ---

void CodeEditorView::typeCharacter(std::string_view character) {
    m_text.type(character);
    edited();
    const char c = character.size() == 1 ? character[0] : '\0';
    if (c != '\0' && (editor::code::isIdentifierChar(c) || c == '.' || c == ':' || c == '"' || c == '\'')) {
        updateSuggestions(false);
    } else {
        closeSuggestions();
    }
}

void CodeEditorView::typeText(std::string_view text) {
    for (std::size_t i = 0; i < text.size();) {
        const int n = utf8Length(static_cast<unsigned char>(text[i]));
        if (text[i] == '\n') {
            if (!m_suggestions.empty()) closeSuggestions();
            m_text.newline();
            edited();
        } else {
            typeCharacter(text.substr(i, static_cast<std::size_t>(n)));
        }
        i += static_cast<std::size_t>(n);
    }
}

void CodeEditorView::copy(bool cut) {
    // Without a selection, the whole line (as other code editors do).
    const std::string text = m_text.hasSelection() ? m_text.selectedText() : m_text.line(m_text.cursor().line) + "\n";
    ImGui::SetClipboardText(text.c_str());
    if (!cut) return;
    if (m_text.hasSelection()) {
        m_text.backspace();
    } else {
        m_text.deleteLines();
    }
    edited();
}

void CodeEditorView::paste() {
    const char* clip = ImGui::GetClipboardText();
    if (clip == nullptr || *clip == '\0') return;
    std::string text(clip);
    std::erase(text, '\r');
    m_text.insert(text);
    closeSuggestions();
    edited();
}

void CodeEditorView::handleKeyboard() {
    ImGuiIO& io = ImGui::GetIO();
    const bool ctrl = io.KeyCtrl;
    const bool shift = io.KeyShift;
    const bool alt = io.KeyAlt;
    const auto pressed = [](ImGuiKey key) { return ImGui::IsKeyPressed(key, true); };
    const auto chord = [](ImGuiKeyChord keys) { return ImGui::IsKeyChordPressed(keys, ImGuiInputFlags_Repeat); };
    const bool popup = !m_suggestions.empty();
    const int count = static_cast<int>(m_suggestions.size());

    if (popup) {
        if (pressed(ImGuiKey_UpArrow)) {
            m_suggestIndex = (m_suggestIndex + count - 1) % count;
            return;
        }
        if (pressed(ImGuiKey_DownArrow)) {
            m_suggestIndex = (m_suggestIndex + 1) % count;
            return;
        }
        if (pressed(ImGuiKey_PageUp)) {
            m_suggestIndex = std::max(0, m_suggestIndex - 8);
            return;
        }
        if (pressed(ImGuiKey_PageDown)) {
            m_suggestIndex = std::min(count - 1, m_suggestIndex + 8);
            return;
        }
        if (pressed(ImGuiKey_Escape)) {
            closeSuggestions();
            return;
        }
        if (pressed(ImGuiKey_Enter) || pressed(ImGuiKey_KeypadEnter) || (pressed(ImGuiKey_Tab) && !shift)) {
            const Completion& chosen = m_suggestions[static_cast<std::size_t>(m_suggestIndex)];
            const std::string typed = m_text.textIn(m_suggestFrom, m_text.cursor());
            // When the word is already complete, Enter is a new line and Tab indents.
            if (chosen.insert != typed && chosen.label != typed) {
                acceptSuggestion();
                return;
            }
            closeSuggestions();
        }
    }

    if (chord(ImGuiMod_Ctrl | ImGuiKey_Space)) {
        showSuggestions();
        return;
    }
    if (chord(ImGuiMod_Ctrl | ImGuiKey_Z)) {
        m_text.undo();
        closeSuggestions();
        edited();
        return;
    }
    if (chord(ImGuiMod_Ctrl | ImGuiKey_Y) || chord(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z)) {
        m_text.redo();
        closeSuggestions();
        edited();
        return;
    }
    if (chord(ImGuiMod_Ctrl | ImGuiKey_A)) {
        m_text.selectAll();
        closeSuggestions();
        return;
    }
    if (chord(ImGuiMod_Ctrl | ImGuiKey_C) || chord(ImGuiMod_Ctrl | ImGuiKey_Insert)) return copy(false);
    if (chord(ImGuiMod_Ctrl | ImGuiKey_X) || chord(ImGuiMod_Shift | ImGuiKey_Delete)) return copy(true);
    if (chord(ImGuiMod_Ctrl | ImGuiKey_V) || chord(ImGuiMod_Shift | ImGuiKey_Insert)) return paste();
    if (chord(ImGuiMod_Ctrl | ImGuiKey_Slash) || chord(ImGuiMod_Ctrl | ImGuiKey_KeypadDivide)) {
        m_text.toggleComment();
        edited();
        return;
    }
    if (chord(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_K)) {
        m_text.deleteLines();
        closeSuggestions();
        edited();
        return;
    }
    if (chord(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_D)) {
        m_text.duplicateLines();
        edited();
        return;
    }
    if (chord(ImGuiMod_Shift | ImGuiMod_Alt | ImGuiKey_F)) {
        m_text.formatIndentation();
        closeSuggestions();
        edited();
        return;
    }
    if (chord(ImGuiMod_Ctrl | ImGuiKey_RightBracket)) {
        m_text.indent();
        edited();
        return;
    }
    if (chord(ImGuiMod_Ctrl | ImGuiKey_LeftBracket)) {
        m_text.outdent();
        edited();
        return;
    }

    // Moving
    const auto move = [&](auto&& doMove) {
        closeSuggestions();
        doMove();
        moved();
    };
    if (pressed(ImGuiKey_LeftArrow)) return move([&] { m_text.moveLeft(shift, ctrl); });
    if (pressed(ImGuiKey_RightArrow)) return move([&] { m_text.moveRight(shift, ctrl); });
    if (pressed(ImGuiKey_UpArrow) && !alt) return move([&] { m_text.moveUp(shift); });
    if (pressed(ImGuiKey_DownArrow) && !alt) return move([&] { m_text.moveDown(shift); });
    if (pressed(ImGuiKey_PageUp)) return move([&] { m_text.moveUp(shift, m_pageLines); });
    if (pressed(ImGuiKey_PageDown)) return move([&] { m_text.moveDown(shift, m_pageLines); });
    if (pressed(ImGuiKey_Home)) return move([&] { ctrl ? m_text.moveToStart(shift) : m_text.moveHome(shift); });
    if (pressed(ImGuiKey_End)) return move([&] { ctrl ? m_text.moveToEnd(shift) : m_text.moveEnd(shift); });

    // Editing
    if (pressed(ImGuiKey_Enter) || pressed(ImGuiKey_KeypadEnter)) {
        closeSuggestions();
        m_text.newline();
        edited();
        return;
    }
    if (pressed(ImGuiKey_Tab) && !ctrl) {
        closeSuggestions();
        shift ? m_text.outdent() : m_text.indent();
        edited();
        return;
    }
    if (pressed(ImGuiKey_Backspace)) {
        m_text.backspace(ctrl);
        edited();
        if (!m_suggestions.empty()) updateSuggestions(false);
        return;
    }
    if (pressed(ImGuiKey_Delete)) {
        m_text.deleteForward(ctrl);
        closeSuggestions();
        edited();
        return;
    }
    if (pressed(ImGuiKey_Escape) && m_findOpen) {
        m_findOpen = false;
        return;
    }

    // Typed characters (Ctrl+Alt is AltGr on many keyboards: { [ ] } and others).
    if (!io.InputQueueCharacters.empty() && (!ctrl || alt)) {
        for (const ImWchar c : io.InputQueueCharacters) {
            if (c < 32 || c == 127) continue;
            char buffer[5] = {};
            const int n = ImTextCharToUtf8(buffer, c);
            typeCharacter(std::string_view(buffer, static_cast<std::size_t>(n)));
        }
        io.InputQueueCharacters.resize(0);
    }
}

// --- Mouse ---

float CodeEditorView::xOf(const Layout& layout, int line, int column) const {
    const std::string& text = m_text.line(line);
    const int end = std::clamp(column, 0, static_cast<int>(text.size()));
    return layout.origin.x + ImGui::CalcTextSize(text.data(), text.data() + end).x;
}

Position CodeEditorView::positionAt(const Layout& layout, ImVec2 mouse) const {
    const int lines = m_text.lineCount();
    const int line = std::clamp(static_cast<int>(std::floor((mouse.y - layout.origin.y) / layout.lineHeight)), 0, lines - 1);
    if (mouse.y > layout.origin.y + static_cast<float>(lines) * layout.lineHeight) {
        return {line, static_cast<int>(m_text.line(line).size())};
    }
    const std::string& text = m_text.line(line);
    const float x = mouse.x - layout.origin.x;
    float at = 0.0f;
    int column = 0;
    while (column < static_cast<int>(text.size())) {
        const int n = utf8Length(static_cast<unsigned char>(text[static_cast<std::size_t>(column)]));
        const float w = ImGui::CalcTextSize(text.data() + column, text.data() + column + n).x;
        if (x < at + w * 0.5f) break;
        at += w;
        column += n;
    }
    return {line, std::min(column, static_cast<int>(text.size()))};
}

void CodeEditorView::handleMouse(const Layout& layout, bool hovered) {
    ImGuiIO& io = ImGui::GetIO();
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    const ImRect area(window->InnerRect);
    const ImGuiID id = window->GetID("##text");
    ImGui::ItemAdd(area, id, nullptr, ImGuiItemFlags_NoNav);
    bool itemHovered = false;
    bool held = false;
    const bool inPopup = m_popupRect.Contains(io.MousePos);
    const bool pressed = !inPopup && ImGui::ButtonBehavior(area, id, &itemHovered, &held, ImGuiButtonFlags_PressedOnClick);
    const bool inGutter = io.MousePos.x < layout.gutterLeft + layout.gutterWidth;
    if (hovered && !inGutter && !inPopup) ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);

    if (pressed) {
        closeSuggestions();
        m_wantFocus = true;
        m_blinkStart = ImGui::GetTime();
        const Position p = positionAt(layout, io.MousePos);
        const int clicks = io.MouseClickedCount[0];
        m_dragWords = false;
        if (inGutter || clicks >= 3) {
            // The whole line.
            const Position end = p.line + 1 < m_text.lineCount() ? Position{p.line + 1, 0}
                                                                 : Position{p.line, static_cast<int>(m_text.line(p.line).size())};
            m_text.select({p.line, 0}, end);
            m_dragging = false;
        } else if (clicks == 2) {
            const auto [from, to] = m_text.wordAt(p);
            if (from != to) {
                m_text.select(from, to);
            } else {
                m_text.setCursor(p);
            }
            m_dragStart = from;
            m_dragging = true;
            m_dragWords = true;
        } else {
            m_text.setCursor(p, io.KeyShift);
            m_dragStart = m_text.anchor();
            m_dragging = true;
        }
    }
    if (m_dragging) {
        if (!held && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            m_dragging = false;
        } else {
            Position p = positionAt(layout, io.MousePos);
            if (m_dragWords) {
                // Dragging after a double-click selects whole words.
                const auto [from, to] = m_text.wordAt(p);
                p = p < m_dragStart ? from : to;
                const auto [startFrom, startTo] = m_text.wordAt(m_dragStart);
                m_text.select(p < m_dragStart ? startTo : startFrom, p);
            } else {
                m_text.select(m_dragStart, p);
            }
            // Past the top or bottom: scroll on.
            if (io.MousePos.y < layout.clipMin.y) ImGui::SetScrollY(ImGui::GetScrollY() - layout.lineHeight);
            if (io.MousePos.y > layout.clipMax.y) ImGui::SetScrollY(ImGui::GetScrollY() + layout.lineHeight);
        }
    }
}

// --- Drawing ---

void CodeEditorView::draw(ImFont* mono, ImVec2 size) {
    ImGuiIO& io = ImGui::GetIO();
    m_uiFont = ImGui::GetFont();
    const bool windowFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    if (windowFocused) {
        // Typing stays on while focus moves between the code and the find bar:
        // stopping and restarting text input as a key goes up can lose what is
        // typed next (seen with SDL on X11).
        GImGui->PlatformImeData.WantTextInput = true;
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_F)) openFind(false);
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_H)) openFind(true);
        if (ImGui::IsKeyChordPressed(ImGuiKey_F3)) findNext(false);
        if (ImGui::IsKeyChordPressed(ImGuiMod_Shift | ImGuiKey_F3)) findNext(true);
    }
    refreshCache();

    ImGui::BeginGroup();
    const float top = ImGui::GetCursorPosY();
    if (m_findOpen) drawFindBar();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    ImVec2 codeSize = size;
    if (codeSize.x <= 0.0f) codeSize.x = avail.x;
    codeSize.y = (size.y <= 0.0f ? avail.y : size.y - (ImGui::GetCursorPosY() - top));
    codeSize.y = std::max(codeSize.y, ImGui::GetFrameHeight() * 3.0f);

    const ui::CodeColors& colors = ui::codeColors();
    if (mono != nullptr) ImGui::PushFont(mono, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0f, 0.0f});
    ImGui::PushStyleColor(ImGuiCol_ChildBg, colors.background);
    ImGuiWindowFlags flags = ImGuiWindowFlags_HorizontalScrollbar | ImGuiWindowFlags_NoNavInputs | ImGuiWindowFlags_NoMove;
    // The wheel scrolls the suggestions, not the code, while the mouse is over them.
    if (m_popupRect.Contains(io.MousePos)) flags |= ImGuiWindowFlags_NoScrollWithMouse;
    ImGui::BeginChild("##code", codeSize, ImGuiChildFlags_None, flags);
    if (m_wantFocus) {
        ImGui::SetWindowFocus();
        m_wantFocus = false;
    }
    const bool wasFocused = m_focused;
    m_focused = ImGui::IsWindowFocused();
    if (!m_focused && wasFocused) closeSuggestions();
    ImGuiWindow* window = ImGui::GetCurrentWindow();

    Layout layout;
    layout.lineHeight = std::floor(ImGui::GetFontSize() * 1.45f);
    layout.charWidth = ImGui::CalcTextSize("M").x;
    int digits = 1;
    for (int n = m_text.lineCount(); n >= 10; n /= 10) ++digits;
    digits = std::max(digits, 3);
    layout.gutterWidth = std::floor(layout.charWidth * (static_cast<float>(digits) + 3.0f));
    layout.gutterLeft = window->Pos.x;
    layout.clipMin = {window->InnerRect.Min.x + layout.gutterWidth, window->InnerRect.Min.y};
    layout.clipMax = window->InnerRect.Max;
    const ImVec2 start = ImGui::GetCursorScreenPos();
    const float padTop = std::floor(layout.lineHeight * 0.25f);
    layout.origin = {start.x + layout.gutterWidth + layout.charWidth * 0.75f, start.y + padTop};
    const float visibleHeight = layout.clipMax.y - layout.clipMin.y;
    const float visibleWidth = layout.clipMax.x - layout.clipMin.x;
    m_pageLines = std::max(1, static_cast<int>(visibleHeight / layout.lineHeight) - 1);
    // The content: every line, and room to scroll the last ones up the view.
    ImGui::Dummy({layout.gutterWidth + layout.charWidth * (static_cast<float>(m_widestLine) + 6.0f),
                  padTop + static_cast<float>(m_text.lineCount()) * layout.lineHeight +
                      std::max(0.0f, visibleHeight - layout.lineHeight * 3.0f)});

    const bool hovered = ImGui::IsWindowHovered() && window->InnerRect.Contains(io.MousePos);
    if (m_focused) {
        // Escape would leave the code for the window around it, and Alt would
        // open the menus (Dear ImGui's keyboard navigation): the code keeps them.
        ImGui::SetKeyOwner(ImGuiKey_Escape, window->ID);
        ImGui::SetKeyOwner(ImGuiMod_Alt, window->ID);
        // Not on the frame it got focus: the key that opened it (Enter in a dialog) is not typed here.
        if (wasFocused) {
            handleKeyboard();
        } else {
            io.InputQueueCharacters.resize(0);
        }
        // Typing goes here (Studio's own shortcuts step aside, the keyboard on screen opens).
        ImGuiContext& g = *GImGui;
        g.PlatformImeData.WantVisible = true;
        g.PlatformImeData.WantTextInput = true;
        const Position c = m_text.cursor();
        g.PlatformImeData.InputPos = {xOf(layout, c.line, c.column), layout.origin.y + static_cast<float>(c.line) * layout.lineHeight};
        g.PlatformImeData.InputLineHeight = layout.lineHeight;
        g.PlatformImeData.ViewportId = window->Viewport->ID;
    }
    handleMouse(layout, hovered);
    refreshCache();

    if (m_scrollToCursor) {
        m_scrollToCursor = false;
        const Position c = m_text.cursor();
        const float y = padTop + static_cast<float>(c.line) * layout.lineHeight;
        const float scrollY = ImGui::GetScrollY();
        if (m_centreCursor) {
            if (y < scrollY || y + layout.lineHeight > scrollY + visibleHeight) {
                ImGui::SetScrollY(std::max(0.0f, y - visibleHeight * 0.4f));
            }
            m_centreCursor = false;
        } else if (y < scrollY) {
            ImGui::SetScrollY(y - padTop);
        } else if (y + layout.lineHeight > scrollY + visibleHeight) {
            ImGui::SetScrollY(y + layout.lineHeight - visibleHeight + padTop);
        }
        const float x = xOf(layout, c.line, c.column) - layout.origin.x; // in the text
        const float scrollX = ImGui::GetScrollX();
        const float textWidth = visibleWidth - layout.charWidth * 0.75f;
        if (x < scrollX + layout.charWidth) {
            ImGui::SetScrollX(std::max(0.0f, x - layout.charWidth * 8.0f));
        } else if (x > scrollX + textWidth - layout.charWidth * 2.0f) {
            ImGui::SetScrollX(x - textWidth + layout.charWidth * 8.0f);
        }
    }

    drawCode(layout);
    drawSuggestions(layout);
    drawHover(layout, hovered);

    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    if (mono != nullptr) ImGui::PopFont();
    ImGui::EndGroup();
}

void CodeEditorView::drawCode(const Layout& layout) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ui::CodeColors& colors = ui::codeColors();
    ImFont* font = ImGui::GetFont();
    const float fontSize = ImGui::GetFontSize();
    const float lh = layout.lineHeight;
    const float textY = std::floor((lh - fontSize) * 0.5f);
    const int lines = m_text.lineCount();
    const int first = std::max(0, static_cast<int>((layout.clipMin.y - layout.origin.y) / lh));
    const int last = std::min(lines - 1, static_cast<int>((layout.clipMax.y - layout.origin.y) / lh) + 1);
    const auto [selFrom, selTo] = m_text.selection();
    const bool hasSelection = m_text.hasSelection();
    const Position cursor = m_text.cursor();
    const float right = layout.clipMax.x;
    const float left = layout.clipMin.x;
    const ImU32 errorColor = ImGui::GetColorU32(ui::kErrorColor);
    const ImU32 runtimeColor = ImGui::GetColorU32(ui::kPlayColor);

    dl->PushClipRect(layout.clipMin, layout.clipMax, true);
    // Matches are shown while the find bar is open.
    const auto noMatches = m_matches.end();
    auto match = !m_findOpen ? noMatches : std::lower_bound(m_matches.begin(), m_matches.end(), Position{first, 0},
                                  [](const auto& m, const Position& p) { return m.first < p; });
    for (int line = first; line <= last; ++line) {
        const float y = layout.origin.y + static_cast<float>(line) * lh;
        const std::string& text = m_text.line(line);
        for (const Marker& marker : m_markers) {
            if (marker.line - 1 == line) dl->AddRectFilled({left, y}, {right, y + lh}, colors.errorLine);
        }
        if (!hasSelection && line == cursor.line && m_focused) {
            dl->AddRectFilled({left, y}, {right, y + lh}, colors.currentLine);
        }
        for (; match != noMatches && match->first.line == line; ++match) {
            dl->AddRectFilled({xOf(layout, line, match->first.column), y},
                              {xOf(layout, line, match->second.column), y + lh}, colors.findMatch, 2.0f);
        }
        if (hasSelection && line >= selFrom.line && line <= selTo.line) {
            const int c0 = line == selFrom.line ? selFrom.column : 0;
            const int c1 = line == selTo.line ? selTo.column : static_cast<int>(text.size());
            const float x1 = xOf(layout, line, c1) + (line != selTo.line ? layout.charWidth * 0.6f : 0.0f);
            dl->AddRectFilled({xOf(layout, line, c0), y}, {x1, y + lh}, colors.selection);
        }
        // The text, coloured by token (what lies between tokens in the plain colour).
        int at = 0;
        const auto put = [&](int from, int to, ImU32 color) {
            if (to <= from) return;
            const char* b = text.data() + from;
            const char* e = text.data() + to;
            if (std::all_of(b, e, [](char c) { return c == ' '; })) return;
            dl->AddText(font, fontSize, {xOf(layout, line, from), y + textY}, color, b, e);
        };
        const auto& tokens = m_tokens[static_cast<std::size_t>(line)];
        for (const editor::code::Token& token : tokens) {
            put(at, token.start, colors.plain);
            put(token.start, token.start + token.length, tokenColor(token.kind));
            at = token.start + token.length;
        }
        put(at, static_cast<int>(text.size()), colors.plain);
        // A wavy line under a line with an error.
        for (const Marker& marker : m_markers) {
            if (marker.line - 1 != line) continue;
            const std::size_t firstChar = text.find_first_not_of(' ');
            const float x0 = xOf(layout, line, firstChar == std::string::npos ? 0 : static_cast<int>(firstChar));
            const float x1 = std::max(xOf(layout, line, static_cast<int>(text.size())), x0 + layout.charWidth * 2.0f);
            const float base = y + lh - 3.0f;
            ImVector<ImVec2> points;
            for (float x = x0; x <= x1; x += 3.0f) points.push_back({x, base + ((static_cast<int>((x - x0) / 3.0f) % 2) != 0 ? -2.0f : 0.0f)});
            dl->AddPolyline(points.Data, points.Size, marker.runtime ? runtimeColor : errorColor, 1.0f);
        }
    }
    // The bracket at the cursor and its pair.
    if (const auto pair = m_text.bracketPair()) {
        for (const Position p : {pair->first, pair->second}) {
            if (p.line < first || p.line > last) continue;
            const float y = layout.origin.y + static_cast<float>(p.line) * lh;
            const float x = xOf(layout, p.line, p.column);
            dl->AddRect({x, y + 1.0f}, {xOf(layout, p.line, p.column + 1), y + lh - 1.0f}, colors.bracket, 2.0f);
        }
    }
    // The cursor, blinking.
    if (m_focused) {
        const double t = ImGui::GetTime() - m_blinkStart;
        const bool on = !ImGui::GetIO().ConfigInputTextCursorBlink || std::fmod(t, 1.1) < 0.65;
        if (on) {
            const float x = std::floor(xOf(layout, cursor.line, cursor.column));
            const float y = layout.origin.y + static_cast<float>(cursor.line) * lh;
            dl->AddRectFilled({x, y + 1.0f}, {x + std::max(2.0f, std::floor(fontSize / 9.0f)), y + lh - 1.0f}, colors.cursor);
        }
    }
    dl->PopClipRect();

    // The gutter: line numbers, and a dot on lines with an error. It stays put
    // while the code scrolls sideways.
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    dl->PushClipRect(window->InnerRect.Min, window->InnerRect.Max, true);
    dl->AddRectFilled({layout.gutterLeft, layout.clipMin.y}, {layout.gutterLeft + layout.gutterWidth, layout.clipMax.y},
                      colors.gutter);
    for (int line = first; line <= last; ++line) {
        const float y = layout.origin.y + static_cast<float>(line) * lh;
        char number[16];
        const auto end = std::format_to_n(number, sizeof(number) - 1, "{}", line + 1).out;
        const float w = ImGui::CalcTextSize(number, end).x;
        dl->AddText(font, fontSize, {layout.gutterLeft + layout.gutterWidth - layout.charWidth * 1.1f - w, y + textY},
                    line == cursor.line ? colors.lineNumberCurrent : colors.lineNumber, number, end);
        for (const Marker& marker : m_markers) {
            if (marker.line - 1 == line) {
                dl->AddCircleFilled({layout.gutterLeft + layout.charWidth * 0.9f, y + lh * 0.5f}, lh * 0.2f,
                                    marker.runtime ? runtimeColor : errorColor);
            }
        }
    }
    dl->PopClipRect();
}

void CodeEditorView::drawSuggestions(const Layout& layout) {
    m_popupRect = {};
    if (m_suggestions.empty() || !m_focused) return;
    ImGuiIO& io = ImGui::GetIO();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    ImFont* mono = ImGui::GetFont();
    const float fontSize = ImGui::GetFontSize();
    const float row = layout.lineHeight;
    const int count = static_cast<int>(m_suggestions.size());
    const int visible = std::min(count, 8);
    m_suggestIndex = std::clamp(m_suggestIndex, 0, count - 1);
    if (m_suggestIndex < m_suggestTop) m_suggestTop = m_suggestIndex;
    if (m_suggestIndex >= m_suggestTop + visible) m_suggestTop = m_suggestIndex - visible + 1;
    m_suggestTop = std::clamp(m_suggestTop, 0, count - visible);

    const Completion& chosen = m_suggestions[static_cast<std::size_t>(m_suggestIndex)];
    const float pad = std::floor(fontSize * 0.4f);
    const float width = std::min(layout.charWidth * 52.0f, window->InnerRect.GetWidth() - pad * 2.0f);
    // Below the list: what the chosen one is and does.
    ImFont* uiFont = m_uiFont != nullptr ? m_uiFont : mono;
    const float uiSize = fontSize;
    const float wrap = width - pad * 2.0f;
    const ImVec2 detailSize = chosen.detail.empty() ? ImVec2{0, 0}
                                                     : mono->CalcTextSizeA(fontSize, FLT_MAX, wrap, chosen.detail.c_str());
    const ImVec2 docSize = chosen.doc.empty() ? ImVec2{0, 0} : uiFont->CalcTextSizeA(uiSize, FLT_MAX, wrap, chosen.doc.c_str());
    const bool hasDoc = detailSize.y > 0.0f || docSize.y > 0.0f;
    const float docHeight = hasDoc ? detailSize.y + docSize.y + pad * (docSize.y > 0.0f && detailSize.y > 0.0f ? 3.0f : 2.0f) : 0.0f;
    const float height = static_cast<float>(visible) * row + pad + docHeight;

    const Position cursor = m_text.cursor();
    float x = xOf(layout, m_suggestFrom.line, m_suggestFrom.column) - layout.charWidth * 2.5f;
    float y = layout.origin.y + static_cast<float>(cursor.line + 1) * row + 2.0f;
    if (y + height > layout.clipMax.y) y = layout.origin.y + static_cast<float>(cursor.line) * row - height - 2.0f;
    y = std::max(y, window->InnerRect.Min.y);
    x = std::clamp(x, window->InnerRect.Min.x, std::max(window->InnerRect.Min.x, layout.clipMax.x - width));
    m_popupRect = ImRect({x, y}, {x + width, y + height});

    dl->PushClipRect(window->InnerRect.Min, window->InnerRect.Max, true);
    dl->AddRectFilled(m_popupRect.Min, m_popupRect.Max, ImGui::GetColorU32(ImGuiCol_PopupBg), 5.0f);
    dl->AddRect(m_popupRect.Min, m_popupRect.Max, ImGui::GetColorU32(ImGuiCol_Border), 5.0f);
    const float textY = std::floor((row - fontSize) * 0.5f);
    const bool mouseIn = m_popupRect.Contains(io.MousePos);
    for (int i = m_suggestTop; i < m_suggestTop + visible; ++i) {
        const Completion& c = m_suggestions[static_cast<std::size_t>(i)];
        const float ry = y + pad * 0.5f + static_cast<float>(i - m_suggestTop) * row;
        const ImRect rowRect({x + 2.0f, ry}, {x + width - 2.0f, ry + row});
        if (mouseIn && rowRect.Contains(io.MousePos) && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            m_suggestIndex = i;
            acceptSuggestion();
            m_wantFocus = true;
            dl->PopClipRect();
            return;
        }
        if (i == m_suggestIndex) {
            dl->AddRectFilled(rowRect.Min, rowRect.Max, ImGui::GetColorU32(ImGuiCol_Header), 3.0f);
        } else if (mouseIn && rowRect.Contains(io.MousePos)) {
            dl->AddRectFilled(rowRect.Min, rowRect.Max, ImGui::GetColorU32(ImGuiCol_HeaderHovered, 0.4f), 3.0f);
        }
        const KindLook look = kindLook(c.kind);
        const ImVec2 badge{x + pad, ry + row * 0.15f};
        const ImVec2 badgeEnd{badge.x + row * 0.7f, ry + row * 0.85f};
        dl->AddRectFilled(badge, badgeEnd, (look.color & 0x00ffffffu) | 0x40000000u, 3.0f);
        const float letterW = ImGui::CalcTextSize(look.letter).x;
        dl->AddText(mono, fontSize, {std::floor((badge.x + badgeEnd.x - letterW) * 0.5f), ry + textY}, look.color, look.letter);
        const float labelX = badgeEnd.x + pad;
        dl->AddText(mono, fontSize, {labelX, ry + textY}, ImGui::GetColorU32(ImGuiCol_Text), c.label.c_str());
        const float wordW = ImGui::CalcTextSize(look.word).x;
        const float labelEnd = labelX + ImGui::CalcTextSize(c.label.c_str()).x;
        if (x + width - pad - wordW > labelEnd + layout.charWidth * 2.0f) {
            dl->AddText(mono, fontSize, {x + width - pad - wordW, ry + textY}, ImGui::GetColorU32(ImGuiCol_TextDisabled), look.word);
        }
    }
    if (mouseIn && io.MouseWheel != 0.0f) {
        m_suggestTop = std::clamp(m_suggestTop - static_cast<int>(io.MouseWheel), 0, count - visible);
        m_suggestIndex = std::clamp(m_suggestIndex, m_suggestTop, m_suggestTop + visible - 1);
    }
    if (hasDoc) {
        float dy = y + pad * 0.5f + static_cast<float>(visible) * row + pad * 0.5f;
        dl->AddLine({x + 1.0f, dy}, {x + width - 1.0f, dy}, ImGui::GetColorU32(ImGuiCol_Border));
        dy += pad;
        if (detailSize.y > 0.0f) {
            dl->AddText(mono, fontSize, {x + pad, dy}, ImGui::GetColorU32(ui::codeColor()), chosen.detail.c_str(), nullptr, wrap);
            dy += detailSize.y + pad;
        }
        if (docSize.y > 0.0f) {
            dl->AddText(uiFont, uiSize, {x + pad, dy}, ImGui::GetColorU32(ImGuiCol_Text), chosen.doc.c_str(), nullptr, wrap);
        }
    }
    dl->PopClipRect();
}

void CodeEditorView::drawHover(const Layout& layout, bool hovered) {
    ImGuiIO& io = ImGui::GetIO();
    if (!hovered || m_dragging || m_popupRect.Contains(io.MousePos) || ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        m_hoverTime = 0.0f;
        return;
    }
    const ImVec2 mouse = io.MousePos;
    if (std::abs(mouse.x - m_hoverMouse.x) > 2.0f || std::abs(mouse.y - m_hoverMouse.y) > 2.0f) {
        m_hoverMouse = mouse;
        m_hoverTime = 0.0f;
        return;
    }
    m_hoverTime += io.DeltaTime;
    if (m_hoverTime < 0.45f) return;
    const int line = static_cast<int>(std::floor((mouse.y - layout.origin.y) / layout.lineHeight));
    if (line < 0 || line >= m_text.lineCount()) return;
    const bool inGutter = mouse.x < layout.clipMin.x;
    const float lineEnd = xOf(layout, line, static_cast<int>(m_text.line(line).size()));
    const auto tooltip = [&](const char* title, ImVec4 titleColor, const std::string& code, const std::string& text) {
        if (m_uiFont != nullptr) ImGui::PushFont(m_uiFont, 0.0f);
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 32.0f);
        if (title != nullptr) ImGui::TextColored(titleColor, "%s", title);
        if (!code.empty()) ImGui::TextColored(ui::codeColor(), "%s", code.c_str());
        if (!text.empty()) ImGui::TextUnformatted(text.c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
        if (m_uiFont != nullptr) ImGui::PopFont();
    };
    for (const Marker& marker : m_markers) {
        if (marker.line - 1 == line && (inGutter || mouse.x <= lineEnd + layout.charWidth)) {
            tooltip(marker.runtime ? "Error while playing" : "Error", marker.runtime ? ui::kPlayColor : ui::kErrorColor, {},
                    marker.message);
            return;
        }
    }
    if (inGutter || mouse.x > lineEnd) return;
    const Position at = positionAt(layout, mouse);
    const Completion about = editor::code::describeAt(m_text, at, m_source.shader);
    if (about.label.empty()) return;
    tooltip(nullptr, {}, about.detail, about.doc);
}

// --- Find and replace ---

void CodeEditorView::refreshMatches() {
    const std::string key = std::format("{}|{}{}", m_find, m_findOptions.matchCase ? 'c' : '-', m_findOptions.wholeWord ? 'w' : '-');
    if (m_matchesVersion == m_text.version() && m_matchesFor == key) return;
    m_matchesVersion = m_text.version();
    m_matchesFor = key;
    m_matches.clear();
    if (m_findOpen && !m_find.empty()) m_matches = m_text.findAll(m_find, m_findOptions);
}

void CodeEditorView::openFind(bool replace) {
    m_findOpen = true;
    m_replaceOpen = replace;
    m_focusFind = true;
    if (m_text.hasSelection()) {
        const auto [from, to] = m_text.selection();
        if (from.line == to.line) m_find = m_text.selectedText();
    }
    closeSuggestions();
    m_matchesVersion = ~0ull;
    refreshMatches();
}

void CodeEditorView::setFindText(std::string_view what) {
    m_findOpen = true;
    m_find = std::string(what);
    m_text.setCursor(m_text.selection().first);
    if (!m_find.empty()) m_text.findNext(m_find, m_findOptions);
    m_scrollToCursor = true;
    m_centreCursor = true;
    refreshMatches();
}

void CodeEditorView::findNext(bool backwards) {
    if (m_find.empty()) {
        openFind(false);
        return;
    }
    m_text.findNext(m_find, m_findOptions, backwards);
    m_scrollToCursor = true;
    m_centreCursor = true;
}

int CodeEditorView::replaceAll(std::string_view with) {
    if (m_find.empty()) return 0;
    const int n = m_text.replaceAll(m_find, with, m_findOptions);
    if (n > 0) edited();
    refreshMatches();
    return n;
}

void CodeEditorView::drawFindBar() {
    ImGuiIO& io = ImGui::GetIO();
    ImGui::PushID("find");
    // Enter and Escape in the boxes are the bar's: Enter finds the next match (or
    // replaces) and keeps typing in the box, Escape closes the bar. The boxes never
    // see them, so they stay active.
    const ImGuiID bar = ImGui::GetID("bar");
    bool findNow = false;
    bool replaceNow = false;
    if (m_findFieldActive || m_replaceFieldActive) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            ImGui::SetKeyOwner(ImGuiKey_Escape, bar, ImGuiInputFlags_LockThisFrame);
            m_findOpen = false;
            m_findFieldActive = m_replaceFieldActive = false;
            m_wantFocus = true;
            ImGui::PopID();
            return;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter)) {
            ImGui::SetKeyOwner(ImGuiKey_Enter, bar, ImGuiInputFlags_LockThisFrame);
            ImGui::SetKeyOwner(ImGuiKey_KeypadEnter, bar, ImGuiInputFlags_LockThisFrame);
            (m_findFieldActive ? findNow : replaceNow) = true;
        }
    }
    const float fieldWidth = std::clamp(ImGui::GetContentRegionAvail().x * 0.35f, 140.0f, 320.0f);
    if (m_focusFind) {
        ImGui::SetKeyboardFocusHere();
        m_focusFind = false;
    }
    ImGui::SetNextItemWidth(fieldWidth);
    ImGui::InputTextWithHint("##find", "Find", &m_find, ImGuiInputTextFlags_AutoSelectAll);
    m_findFieldActive = ImGui::IsItemActive();
    if (ImGui::IsItemEdited()) {
        // As you type: the first match from where the selection starts.
        m_text.setCursor(m_text.selection().first);
        if (!m_find.empty()) m_text.findNext(m_find, m_findOptions);
        m_scrollToCursor = true;
        m_centreCursor = true;
    }
    if (findNow) findNext(io.KeyShift);
    ui::explain("Find", "Type to find in this script. Enter: the next one; Shift+Enter: the one before.", "Ctrl+F");
    const auto toggle = [](const char* label, bool* value, const char* title, const char* text) {
        const bool on = *value;
        if (on) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
        ImGui::SameLine(0.0f, 3.0f);
        if (ImGui::Button(label)) *value = !*value;
        if (on) ImGui::PopStyleColor();
        ui::explain(title, text);
    };
    toggle("Aa", &m_findOptions.matchCase, "Match Case", "Find only where capitals and small letters match too.");
    toggle("Word", &m_findOptions.wholeWord, "Whole Words", "Find whole names only: \"speed\" does not find \"maxSpeed\".");
    refreshMatches();
    ImGui::SameLine(0.0f, 3.0f);
    if (ImGui::ArrowButton("##previous", ImGuiDir_Up)) findNext(true);
    ui::explain("Previous Match", "Selects the match before the cursor.", "Shift+F3");
    ImGui::SameLine(0.0f, 3.0f);
    if (ImGui::ArrowButton("##next", ImGuiDir_Down)) findNext(false);
    ui::explain("Next Match", "Selects the match after the cursor.", "F3");
    ImGui::SameLine();
    if (!m_find.empty()) {
        const auto selected = m_text.selection();
        const auto it = std::find(m_matches.begin(), m_matches.end(), selected);
        if (m_matches.empty()) {
            ImGui::TextColored(ui::kWarningColor, "No results");
        } else if (it != m_matches.end()) {
            ImGui::TextDisabled("%d of %d", static_cast<int>(it - m_matches.begin()) + 1, static_cast<int>(m_matches.size()));
        } else {
            ImGui::TextDisabled("%d found", static_cast<int>(m_matches.size()));
        }
        ImGui::SameLine();
    }
    if (ImGui::SmallButton(m_replaceOpen ? "Hide Replace" : "Replace...")) m_replaceOpen = !m_replaceOpen;
    ui::explain("Replace", "Shows the box to replace what is found.", "Ctrl+H");
    ImGui::SameLine();
    if (ImGui::SmallButton("x")) {
        m_findOpen = false;
        m_wantFocus = true;
    }
    ui::explain("Close", "Closes the find bar.", "Esc");
    if (!m_replaceOpen) m_replaceFieldActive = false;
    if (m_replaceOpen) {
        ImGui::SetNextItemWidth(fieldWidth);
        ImGui::InputTextWithHint("##replace", "Replace with", &m_replace);
        m_replaceFieldActive = ImGui::IsItemActive();
        ImGui::SameLine(0.0f, 3.0f);
        if ((ImGui::Button("Replace") || replaceNow) && !m_find.empty()) {
            if (m_text.replace(m_find, m_replace, m_findOptions)) edited();
            m_centreCursor = true;
        }
        ui::explain("Replace", "Replaces the selected match, then selects the next one.");
        ImGui::SameLine(0.0f, 3.0f);
        if (ImGui::Button("Replace All")) replaceAll(m_replace);
        ui::explain("Replace All", "Replaces every match at once (Ctrl+Z puts them back).");
    }
    ImGui::PopID();
}

// --- The API panel ---

void CodeEditorView::insertSnippet(const Completion& snippet, bool handler) {
    closeSuggestions();
    m_wantFocus = true;
    m_scrollToCursor = true;
    m_centreCursor = true;
    if (!handler) {
        m_text.insert(snippet.insert);
        for (int i = 0; i < snippet.cursorBack; ++i) m_text.moveLeft(false);
        edited();
        return;
    }
    // Already there: go to it.
    const std::string head = snippet.insert.substr(0, snippet.insert.find('(') + 1);
    for (int i = 0; i < m_text.lineCount(); ++i) {
        if (trimmed(m_text.line(i)).starts_with(head)) {
            m_text.setCursor({i, static_cast<int>(m_text.line(i).size())});
            return;
        }
    }
    // Before the script's `return`, else at the end.
    int at = -1;
    for (int i = m_text.lineCount() - 1; i >= 0; --i) {
        if (m_text.line(i).starts_with("return ")) {
            at = i;
            break;
        }
    }
    if (at >= 0) {
        m_text.setCursor({at, 0});
        m_text.insert(snippet.insert + "\n");
        for (int i = 0; i < snippet.cursorBack + 1; ++i) m_text.moveLeft(false);
    } else {
        m_text.moveToEnd(false);
        m_text.insert((m_text.line(m_text.cursor().line).empty() ? "" : "\n") + snippet.insert);
        for (int i = 0; i < snippet.cursorBack; ++i) m_text.moveLeft(false);
    }
    edited();
}

void CodeEditorView::drawApiPanel(ImFont* mono, ImVec2 size) {
    const auto api = scripting::apiReference();
    ImGui::BeginChild("##api", size, ImGuiChildFlags_Borders);
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextWithHint("##search", "Search the API", &m_apiSearch);
    ui::explain("Search", "Finds functions, events and components by name or by what they do.");
    const float detailHeight = ImGui::GetTextLineHeightWithSpacing() * 7.0f;
    ImGui::BeginChild("##list", {0.0f, -detailHeight});
    const bool searching = !m_apiSearch.empty();

    int shown = 0;
    std::vector<std::string_view> groups;
    for (const scripting::ApiMember& m : api) {
        if (std::find(groups.begin(), groups.end(), m.group) == groups.end()) groups.push_back(m.group);
    }
    // The ones most scripts use first.
    static constexpr std::array<std::string_view, 6> kFirst = {"Lifecycle", "Entity", "Game", "World", "Input", "Events"};
    std::stable_sort(groups.begin(), groups.end(), [](std::string_view a, std::string_view b) {
        const auto rank = [](std::string_view g) {
            const auto it = std::find(kFirst.begin(), kFirst.end(), g);
            return static_cast<int>(it - kFirst.begin());
        };
        return rank(a) < rank(b);
    });
    const std::string behaviour = editor::code::behaviourName(m_text);
    const auto insertMember = [&](int index) {
        const scripting::ApiMember& m = api[static_cast<std::size_t>(index)];
        insertSnippet(editor::code::apiSnippet(m, behaviour), m.kind == scripting::ApiKind::Event);
    };
    for (const std::string_view group : groups) {
        std::vector<int> members;
        for (std::size_t i = 0; i < api.size(); ++i) {
            const scripting::ApiMember& m = api[i];
            if (m.group != group) continue;
            if (searching && !containsNoCase(m.name, m_apiSearch) && !containsNoCase(m.group, m_apiSearch) &&
                !containsNoCase(m.description, m_apiSearch)) {
                continue;
            }
            members.push_back(static_cast<int>(i));
        }
        if (members.empty()) continue;
        ++shown;
        if (searching) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
        const std::string header = std::string(group == "Lifecycle" ? "Handlers" : group);
        if (!ui::coloredHeader(std::format("{}##{}", header, group).c_str(), group)) continue;
        for (const int index : members) {
            const scripting::ApiMember& m = api[static_cast<std::size_t>(index)];
            std::string label;
            switch (m.kind) {
                case scripting::ApiKind::Function: label = std::format("{}.{}", m.group, m.name); break;
                case scripting::ApiKind::Method: label = std::format(":{}()", m.name); break;
                case scripting::ApiKind::Property: label = std::format(".{}", m.name); break;
                case scripting::ApiKind::Event: label = std::format("{}()", m.name); break;
                case scripting::ApiKind::Global: label = std::format("{}()", m.name); break;
            }
            if (mono != nullptr) ImGui::PushFont(mono, 0.0f);
            const bool clicked = ImGui::Selectable(std::format("{}##api{}", label, index).c_str(), m_apiSelected == index,
                                                   ImGuiSelectableFlags_AllowDoubleClick);
            if (mono != nullptr) ImGui::PopFont();
            if (clicked) {
                m_apiSelected = index;
                m_componentSelected = -1;
                if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) insertMember(index);
            }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) {
                ImGui::BeginTooltip();
                ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
                ImGui::TextColored(ui::codeColor(), "%.*s", static_cast<int>(m.signature.size()), m.signature.data());
                ImGui::TextUnformatted(m.description.data(), m.description.data() + m.description.size());
                switch (m.availability) {
                    case scripting::ApiAvailability::AuthorityOnly: ImGui::TextDisabled("Server scripts only."); break;
                    case scripting::ApiAvailability::ClientOnly:
                        ImGui::TextDisabled("Client scripts only (Player Screen, Player Setup, Loads First).");
                        break;
                    case scripting::ApiAvailability::OwnOnClient:
                        ImGui::TextDisabled("Client scripts use it only on their own items.");
                        break;
                    case scripting::ApiAvailability::Everywhere: break;
                }
                ImGui::TextDisabled("Double-click to put it in the script.");
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
            }
        }
    }
    // Components: what get("Name", "field") and friends can name.
    std::vector<int> components;
    for (std::size_t i = 0; i < m_source.components.size(); ++i) {
        const auto& c = m_source.components[i];
        bool fieldMatch = false;
        for (const auto& f : c.fields) fieldMatch = fieldMatch || containsNoCase(f.name, m_apiSearch);
        if (!searching || containsNoCase(c.name, m_apiSearch) || containsNoCase(c.doc, m_apiSearch) || fieldMatch) {
            components.push_back(static_cast<int>(i));
        }
    }
    if (!components.empty()) {
        if (searching) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
        if (ui::coloredHeader("Components##components", "Components")) {
            for (const int index : components) {
                const auto& c = m_source.components[static_cast<std::size_t>(index)];
                if (mono != nullptr) ImGui::PushFont(mono, 0.0f);
                if (ImGui::Selectable(std::format("{}##component{}", c.name, index).c_str(), m_componentSelected == index)) {
                    m_componentSelected = index;
                    m_apiSelected = -1;
                }
                if (mono != nullptr) ImGui::PopFont();
            }
        }
    }
    if (shown == 0 && components.empty()) ImGui::TextDisabled("Nothing matches.");
    ImGui::EndChild();

    ImGui::Separator();
    ImGui::BeginChild("##detail");
    if (m_apiSelected >= 0 && m_apiSelected < static_cast<int>(api.size())) {
        const scripting::ApiMember& m = api[static_cast<std::size_t>(m_apiSelected)];
        if (ImGui::SmallButton("Insert")) insertMember(m_apiSelected);
        ui::explain("Insert", m.kind == scripting::ApiKind::Event
                                  ? "Adds this handler to the script (before its return), or goes to it if it is there."
                                  : "Puts this in the script where the cursor is.");
        ImGui::PushTextWrapPos(0.0f);
        if (mono != nullptr) ImGui::PushFont(mono, 0.0f);
        ImGui::TextColored(ui::codeColor(), "%.*s", static_cast<int>(m.signature.size()), m.signature.data());
        if (mono != nullptr) ImGui::PopFont();
        ImGui::TextUnformatted(m.description.data(), m.description.data() + m.description.size());
        if (m.availability == scripting::ApiAvailability::AuthorityOnly) {
            ImGui::TextColored(ui::kDimColor, "Runs where the game is decided: on the server in multiplayer.");
        }
        ImGui::PopTextWrapPos();
    } else if (m_componentSelected >= 0 && m_componentSelected < static_cast<int>(m_source.components.size())) {
        const auto& c = m_source.components[static_cast<std::size_t>(m_componentSelected)];
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(toVec4(ui::codeColors().constant), "%s", c.name.c_str());
        ImGui::TextUnformatted(c.doc.c_str());
        for (const auto& f : c.fields) {
            if (mono != nullptr) ImGui::PushFont(mono, 0.0f);
            ImGui::TextColored(toVec4(ui::codeColors().field), "%s", f.name.c_str());
            if (mono != nullptr) ImGui::PopFont();
            if (!f.doc.empty()) {
                ImGui::SameLine();
                ImGui::TextDisabled("%s", f.doc.c_str());
            }
        }
        ImGui::PopTextWrapPos();
    } else {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("Everything a script can use. Click one to read about it; double-click puts it in the script.");
        ImGui::PopTextWrapPos();
    }
    ImGui::EndChild();
    ImGui::EndChild();
}

} // namespace px::studio
