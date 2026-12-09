#pragma once

#include "px/editor/CodeText.hpp"
#include "px/editor/LuauSyntax.hpp"

#include <imgui.h>
#include <imgui_internal.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Studio's script editor (docs/studio.md#the-script-editor): draws a
// px::editor::code::CodeText with Luau colours, line numbers, error marks and
// the bracket under the cursor, and turns keys and the mouse into its edits.
// Suggestions pop up while typing (API, components, the script's properties);
// Ctrl+F finds and replaces; the API panel lists everything a script can use.
namespace px::studio {

class CodeEditorView {
public:
    // A line to mark: a compile error, or an error raised while playing.
    struct Marker {
        int line = 0; // from 1
        std::string message;
        bool runtime = false;
    };

    CodeEditorView();

    // Loads a script (undo is cleared).
    void setText(std::string_view text);
    // The file changed on disk: the new text, the cursor kept where it can be.
    void reload(std::string_view text);
    [[nodiscard]] editor::code::CodeText& text() { return m_text; }
    [[nodiscard]] const editor::code::CodeText& text() const { return m_text; }
    // True once after each change to the text (by typing, the API panel, ...).
    [[nodiscard]] bool takeChanged();

    // The find bar (when open) and the code, filling `size` (0 = the rest).
    void draw(ImFont* mono, ImVec2 size);
    // The API panel: every part of the scripting API and every component, by
    // group and searchable; double-click (or Insert) puts one in the script.
    void drawApiPanel(ImFont* mono, ImVec2 size);

    void gotoLine(int line); // from 1; also focuses the editor
    void focus() { m_wantFocus = true; }
    [[nodiscard]] bool hasFocus() const { return m_focused; }
    void setMarkers(std::vector<Marker> markers) { m_markers = std::move(markers); }
    // Module scripts require("…") can name (suggested inside the quotes).
    void setModules(std::vector<std::string> names) { m_source.modules = std::move(names); }
    // A shader (docs/shaders.md) instead of a script: the shader language's
    // names are suggested and explained.
    void setShader(bool shader) { m_source.shader = shader; }
    [[nodiscard]] int cursorLine() const { return m_text.cursor().line + 1; }
    [[nodiscard]] int cursorColumn() const;

    // --- The same paths the keyboard and the panel use (the smoke test drives these) ---
    void typeText(std::string_view text); // character by character, as typed (suggestions open)
    void showSuggestions();               // Ctrl+Space
    [[nodiscard]] const std::vector<editor::code::Completion>& suggestions() const { return m_suggestions; }
    void acceptSuggestion();              // Enter or Tab while suggestions are shown
    void openFind(bool replace);          // Ctrl+F, Ctrl+H
    void closeFind() { m_findOpen = false; }
    void setFindText(std::string_view what);
    [[nodiscard]] int findMatchCount() const { return static_cast<int>(m_matches.size()); }
    void findNext(bool backwards = false); // F3, Shift+F3
    int replaceAll(std::string_view with);
    // Puts an API panel entry in the script: an event handler goes before the
    // script's `return` (or to the handler, if it is already there).
    void insertSnippet(const editor::code::Completion& snippet, bool handler);

private:
    struct Layout {
        ImVec2 origin;    // screen position of line 0, column 0 (scrolled)
        ImVec2 clipMin;   // the visible text area
        ImVec2 clipMax;
        float gutterLeft = 0.0f;
        float gutterWidth = 0.0f;
        float lineHeight = 0.0f;
        float charWidth = 0.0f;
    };

    void refreshCache();
    void handleKeyboard();
    void handleMouse(const Layout& layout, bool hovered);
    void drawCode(const Layout& layout);
    void drawSuggestions(const Layout& layout);
    void drawHover(const Layout& layout, bool hovered);
    void drawFindBar();
    void typeCharacter(std::string_view character);
    void updateSuggestions(bool force);
    void closeSuggestions();
    void edited(); // after any edit: matches, blinking, scroll to the cursor
    void moved();  // after a cursor move
    void copy(bool cut);
    void paste();
    void refreshMatches();
    [[nodiscard]] float xOf(const Layout& layout, int line, int column) const;
    [[nodiscard]] editor::code::Position positionAt(const Layout& layout, ImVec2 mouse) const;

    editor::code::CodeText m_text;
    editor::code::CompletionSource m_source;
    std::uint64_t m_reportedVersion = 0;

    // Colours: the tokens of each line, from the text's version.
    std::uint64_t m_cacheVersion = ~0ull;
    std::vector<std::vector<editor::code::Token>> m_tokens;
    std::size_t m_widestLine = 0;

    std::vector<Marker> m_markers;
    ImFont* m_uiFont = nullptr; // tooltips and explanations are not in the code font
    ImRect m_popupRect;         // where the suggestions were drawn (last frame)
    bool m_focused = false;
    bool m_wantFocus = false;
    bool m_scrollToCursor = false;
    bool m_centreCursor = false;
    bool m_dragging = false;
    bool m_dragWords = false;
    editor::code::Position m_dragStart;
    double m_blinkStart = 0.0;
    ImVec2 m_hoverMouse{-1, -1};
    float m_hoverTime = 0.0f;
    int m_pageLines = 20;

    // Suggestions
    std::vector<editor::code::Completion> m_suggestions;
    editor::code::Position m_suggestFrom;
    int m_suggestIndex = 0;
    int m_suggestTop = 0;

    // Find and replace
    bool m_findOpen = false;
    bool m_replaceOpen = false;
    bool m_focusFind = false;
    bool m_findFieldActive = false;    // last frame
    bool m_replaceFieldActive = false;
    std::string m_find;
    std::string m_replace;
    editor::code::FindOptions m_findOptions;
    std::vector<std::pair<editor::code::Position, editor::code::Position>> m_matches;
    std::uint64_t m_matchesVersion = ~0ull;
    std::string m_matchesFor;

    // API panel
    std::string m_apiSearch;
    int m_apiSelected = -1;      // index in scripting::apiReference()
    int m_componentSelected = -1; // index in m_source.components
};

} // namespace px::studio
